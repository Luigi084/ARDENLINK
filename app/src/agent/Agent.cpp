// ARDENLINK - Luigi Laplace - GPLv3
#include "Agent.h"
#include "Log.h"
#include "Tunnel.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QProcess>
#include <algorithm>

namespace ardenlink {

static constexpr int kRefreshMs = 60000;

Agent::Agent(AgentConfig cfg, QObject *parent)
    : QObject(parent), m_cfg(std::move(cfg))
{
    m_api = std::make_unique<Api>(m_cfg.server);
    m_api->setToken(m_cfg.hostToken);
    m_sig = std::make_unique<Signaling>(m_api->wsUrl(), m_cfg.hostToken);
    m_pairing = std::make_unique<PairingApprover>(m_cfg.streamUser, m_cfg.streamPassword);
    // 2e moteur du mode tuiles : memes identifiants (fichier partage), API sur son propre port
    m_pairing2 = std::make_unique<PairingApprover>(m_cfg.streamUser, m_cfg.streamPassword, streaming::kTileApiPort);

    connect(m_sig.get(), &Signaling::ready, this, [this](const QJsonObject &) {
        log::info(QStringLiteral("En ligne sur %1 (PC \"%2\")").arg(m_cfg.server, m_cfg.name));
        publishInfo();
    });
    connect(m_sig.get(), &Signaling::disconnected, this, [](const QString &why) {
        log::warn(QStringLiteral("Deconnecte du serveur : %1").arg(why));
    });
    connect(m_sig.get(), &Signaling::fatal, this, [this](const QString &why) {
        log::error(QStringLiteral("Arret : %1. Reinscris ce PC avec : sudo ardenlinkd enroll").arg(why));
        emit finished(2);
    });
    connect(m_sig.get(), &Signaling::message, this, &Agent::onMessage);

    // Adresse IPv4 publique, vue par Cloudflare devant le serveur ARDENLINK (/cdn-cgi/trace) ;
    // relue toutes les 10 minutes (adresse dynamique possible).
    m_publicTimer.setInterval(10 * 60 * 1000);
    connect(&m_publicTimer, &QTimer::timeout, this, &Agent::refreshPublicAddress);
    QTimer::singleShot(0, this, &Agent::refreshPublicAddress);
    m_publicTimer.start();

    m_refresh.setInterval(kRefreshMs);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        HostInfo fresh = m_info;
        fresh.refreshDynamic();
        if (fresh.toJson() != m_info.toJson()) {
            m_info = fresh;
            if (m_sig->isReady())
                m_sig->send({{QStringLiteral("type"), QStringLiteral("host_info")},
                             {QStringLiteral("info"), m_info.toJson()}});
            log::info(QStringLiteral("Capacites mises a jour"));
        }
    });
}

void Agent::start()
{
    m_info = HostInfo::detect();
    log::info(QStringLiteral("Hote : %1, %2").arg(m_info.hostname, m_info.os));
    log::info(QStringLiteral("GPU : %1").arg(m_info.gpus.isEmpty() ? QStringLiteral("non detecte") : m_info.gpus.join(QStringLiteral(" | "))));
    for (auto it = m_info.encoders.begin(); it != m_info.encoders.end(); ++it) {
        QStringList c;
        for (const auto &v : it.value().toArray())
            c << v.toString();
        log::info(QStringLiteral("Encodeurs %1 : %2").arg(it.key(), c.isEmpty() ? QStringLiteral("aucun") : c.join(QStringLiteral(", "))));
    }
    log::info(QStringLiteral("Adresses : %1").arg(m_info.addresses.join(QStringLiteral(", "))));
    m_sig->start();
    m_refresh.start();
}

void Agent::stop()
{
    m_refresh.stop();
    m_sig->stop();
}

void Agent::publishInfo()
{
    m_sig->send({{QStringLiteral("type"), QStringLiteral("host_info")}, {QStringLiteral("info"), m_info.toJson()}});
}

void Agent::onMessage(const QJsonObject &msg)
{
    const QString type = msg.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("connect_request"))
        onConnectRequest(msg);
    else if (type == QLatin1String("signal"))
        onSignal(msg);
    else if (type == QLatin1String("error"))
        log::warn(QStringLiteral("Serveur : %1").arg(msg.value(QStringLiteral("message")).toString()));
}

void Agent::onConnectRequest(const QJsonObject &msg)
{
    const QString from = msg.value(QStringLiteral("from")).toString();
    const QString session = msg.value(QStringLiteral("session")).toString();
    log::info(QStringLiteral("Demande de connexion (session %1)").arg(session.left(8)));
    // etat a jour : le moteur demarre avec la session graphique, souvent apres l'agent
    m_info.refreshDynamic();

    // Phase 1 : l'hote annonce ses adresses directes et l'etat du moteur de streaming.
    // Phase 2 : echange de candidats ICE et tunnel pair a pair (avec relais TURN).
    QJsonObject offer{
        {QStringLiteral("kind"), QStringLiteral("host_offer")},
        {QStringLiteral("addresses"), QJsonArray::fromStringList(m_info.addresses)},
        {QStringLiteral("streaming"), m_info.streamingEngine},
        {QStringLiteral("streaming_configured"), !m_cfg.streamUser.isEmpty()},
        {QStringLiteral("encoders"), m_info.encoders},
    };
    // connexion depuis l'exterieur sans redirection : tunnel pair a pair negocie par le serveur
    offer.insert(QStringLiteral("tunnel"), true);
    // connexion depuis l'exterieur : adresse IPv4 publique (redirections de ports sur la box)
    if (!m_publicV4.isEmpty())
        offer.insert(QStringLiteral("public"), QJsonObject{{QStringLiteral("ipv4"), m_publicV4}});
    // mode tuiles disponible : 2e moteur installe (ecrans plus larges que l'encodeur)
    const bool tiles = !m_cfg.desktopUser.isEmpty() && streaming::tilesInstalled(m_cfg.desktopUser);
    if (tiles)
        offer.insert(QStringLiteral("tiles"), QJsonObject{{QStringLiteral("port"), streaming::kTileBasePort}});
    if (!m_cfg.desktopUser.isEmpty())
        streaming::clearTileSession(m_cfg.desktopUser);
    // nouvelle session a chaque connexion : l'ecran de l'hote prend la definition du client
    m_pairing->closeRunningApp([this, from, session, offer, tiles]() {
        if (!tiles) {
            m_sig->signal(from, session, offer);
            return;
        }
        m_pairing2->closeRunningApp([this, from, session, offer]() { m_sig->signal(from, session, offer); });
    });
}

void Agent::refreshPublicAddress()
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st != QProcess::NormalExit || code != 0)
            return;
        for (const QString &line : QString::fromUtf8(p->readAllStandardOutput()).split(QLatin1Char('\n'))) {
            if (!line.startsWith(QLatin1String("ip=")))
                continue;
            const QHostAddress a(line.mid(3).trimmed());
            if (a.protocol() != QAbstractSocket::IPv4Protocol || a.isLoopback())
                return;
            // adresse privee ou CGNAT : pas joignable depuis l'exterieur
            const quint32 v = a.toIPv4Address();
            if ((v >> 24) == 10 || (v >> 20) == 0xAC1 || (v >> 16) == 0xC0A8 || (v >> 22) == (100u << 2 | 1u))
                return;
            const QString ip = a.toString();
            if (ip != m_publicV4) {
                m_publicV4 = ip;
                log::info(QStringLiteral("Adresse publique : %1").arg(ip));
            }
            return;
        }
    });
    QString base = m_cfg.server;
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    p->start(QStringLiteral("curl"), {QStringLiteral("-4"), QStringLiteral("-fsS"), QStringLiteral("--max-time"),
                                      QStringLiteral("10"), base + QStringLiteral("/cdn-cgi/trace")});
}

// Tunnel demande par un client hors du reseau local : un pair WebRTC par session.
// Les messages de negociation arrives avant les serveurs ICE sont mis de cote.
void Agent::onTunnelSignal(const QString &from, const QString &session, const QJsonObject &msg)
{
    auto it = m_tunnels.find(session);
    if (it == m_tunnels.end()) {
        if (msg.value(QStringLiteral("t")).toString() != QLatin1String("sdp"))
            return;   // pas de tunnel en cours pour cette session
        TunnelSlot slot;
        slot.pending << msg;
        m_tunnels.insert(session, slot);
        log::info(QStringLiteral("Tunnel demande (session %1)").arg(session.left(8)));
        m_api->get(QStringLiteral("/ice"), [this, from, session](const ApiResult &r) {
            auto it2 = m_tunnels.find(session);
            if (it2 == m_tunnels.end())
                return;
            const QJsonArray ice = r.ok() ? r.body.value(QStringLiteral("ice_servers")).toArray() : QJsonArray();
            auto *peer = new tunnel::Peer(tunnel::Peer::Role::Host, ice, this);
            it2->peer = peer;
            connect(peer, &tunnel::Peer::localSignal, this, [this, from, session](const QJsonObject &m) {
                m_sig->signal(from, session, {{QStringLiteral("kind"), QStringLiteral("tunnel")}, {QStringLiteral("msg"), m}});
            });
            connect(peer, &tunnel::Peer::failed, this, [this, session](const QString &) {
                // tunnel ferme (fin de session, coupure) : on libere tout
                if (auto t = m_tunnels.take(session); t.peer)
                    t.peer->deleteLater();
            });
            const QList<QJsonObject> pending = it2->pending;
            it2->pending.clear();
            for (const QJsonObject &m : pending)
                peer->applyRemote(m);
        });
        return;
    }
    if (it->peer)
        it->peer->applyRemote(msg);
    else
        it->pending << msg;
}

void Agent::onSignal(const QJsonObject &msg)
{
    const QString from = msg.value(QStringLiteral("from")).toString();
    const QString session = msg.value(QStringLiteral("session")).toString();
    const QJsonObject payload = msg.value(QStringLiteral("payload")).toObject();
    const QString kind = payload.value(QStringLiteral("kind")).toString();

    if (kind == QLatin1String("tunnel")) {
        onTunnelSignal(from, session, payload.value(QStringLiteral("msg")).toObject());
        return;
    }
    if (kind == QLatin1String("pair_request")) {
        // Le client lance l'appairage avec ce PIN ; on le valide aupres de Sunshine des que sa demande arrive.
        const QString pin = payload.value(QStringLiteral("pin")).toString();
        const QString name = payload.value(QStringLiteral("client_name")).toString();
        if (pin.size() != 4 || !std::all_of(pin.begin(), pin.end(), [](QChar c) { return c.isDigit(); })) {
            m_sig->signal(from, session, {{QStringLiteral("kind"), QStringLiteral("pair_result")},
                                          {QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("PIN invalide")}});
            return;
        }
        const int instance = payload.value(QStringLiteral("instance")).toInt(1);
        log::info(QStringLiteral("Appairage demande par \"%1\" (moteur %2)").arg(name).arg(instance));
        PairingApprover *approver = instance == 2 ? m_pairing2.get() : m_pairing.get();
        approver->approve(pin, name, 45000, [this, from, session](bool ok, const QString &message) {
            log::info(QStringLiteral("Appairage : %1").arg(message));
            m_sig->signal(from, session, {{QStringLiteral("kind"), QStringLiteral("pair_result")},
                                          {QStringLiteral("ok"), ok}, {QStringLiteral("message"), message}});
        });
        return;
    }
    if (kind == QLatin1String("layout_request")) {
        // Mode tuiles : ecran de l'hote a la definition du client, coupe en deux zones de capture
        const int w = payload.value(QStringLiteral("width")).toInt();
        const int h = payload.value(QStringLiteral("height")).toInt();
        const int fps = qBound(24, payload.value(QStringLiteral("fps")).toInt(60), 240);
        // les deux moteurs repartent d'une session neuve juste avant le lancement des deux moitiés
        m_pairing->closeRunningApp([this, from, session, w, h, fps]() {
            m_pairing2->closeRunningApp([this, from, session, w, h, fps]() {
                QString out;
                bool ok = false;
                if (w >= 640 && w <= 16384 && h >= 480 && h <= 8640 && !m_cfg.desktopUser.isEmpty()) {
                    ok = streaming::runInSession(m_cfg.desktopUser, {streaming::modeScript(), QStringLiteral("--tiles"),
                                                 QString::number(w), QString::number(h), QString::number(fps)}, &out, 30000) == 0;
                }
                log::info(QStringLiteral("Mode tuiles %1x%2 : %3").arg(w).arg(h).arg(ok ? QStringLiteral("pret") : out.trimmed().right(300)));
                m_sig->signal(from, session, {{QStringLiteral("kind"), QStringLiteral("layout_ready")}, {QStringLiteral("ok"), ok},
                                              {QStringLiteral("message"), ok ? QString() : out.trimmed().right(300)}});
            });
        });
        return;
    }
    log::info(QStringLiteral("Signal recu : %1").arg(kind));
}

} // namespace ardenlink
