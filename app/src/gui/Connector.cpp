// ARDENLINK - Luigi Laplace - GPLv3
#include "Connector.h"
#include "StreamWindow.h"
#include "Api.h"
#include "Tunnel.h"
#include "Hotkeys.h"
#include "Log.h"
#include "Signaling.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QJsonArray>
#include <QNetworkInterface>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QScreen>
#include <QSettings>
#include <QSysInfo>
#include <QThread>

namespace ardenlink {

Connector::Connector(Signaling *sig, Api *api, QString hostConn, QString session, QString hostName, QJsonObject offer,
                     QObject *parent)
    : QObject(parent), m_sig(sig), m_api(api), m_hostConn(std::move(hostConn)), m_session(std::move(session)),
      m_hostName(std::move(hostName)), m_offer(std::move(offer))
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_proc)
            m_proc->kill();
    });
}

Connector::~Connector()
{
    if (m_proc && m_proc->state() != QProcess::NotRunning)
        m_proc->kill();
}

QString Connector::streamBinary()
{
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ardenlink-stream.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ardenlink-stream");
#endif
}

// Réseau local d'abord : une adresse IPv4 de l'hôte dans le même sous-réseau /24 qu'une des nôtres.
// Sinon (connexion depuis l'extérieur) : son adresse IPv4 publique (redirections de ports sur sa box),
// puis une adresse IPv6 publique, puis la première adresse annoncée.
QString Connector::chooseAddress(const QStringList &addresses, const QString &publicV4)
{
    QList<quint32> mine;
    for (const QHostAddress &a : QNetworkInterface::allAddresses())
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback())
            mine << a.toIPv4Address();
    QString firstV4, firstV6;
    for (const QString &s : addresses) {
        const QHostAddress a(s);
        if (a.protocol() == QAbstractSocket::IPv4Protocol) {
            for (quint32 m : mine)
                if ((m & 0xFFFFFF00u) == (a.toIPv4Address() & 0xFFFFFF00u))
                    return s;
            if (firstV4.isEmpty())
                firstV4 = s;
        } else if (a.protocol() == QAbstractSocket::IPv6Protocol && firstV6.isEmpty() && !a.isLinkLocal()
                   && !a.isUniqueLocalUnicast()) {
            firstV6 = s;
        }
    }
    if (!publicV4.isEmpty())
        return publicV4;
    return !firstV6.isEmpty() ? firstV6 : firstV4;
}

void Connector::start()
{
    if (!QFileInfo::exists(streamBinary())) {
        fail(QStringLiteral("Le module d'affichage d'ARDENLINK est absent de cette installation."));
        return;
    }
    if (!m_offer.value(QStringLiteral("streaming")).toBool()) {
        fail(QStringLiteral("Le moteur de streaming n'est pas prêt sur %1.\n\n"
                            "Sur ce PC : Réglages → Hôte → « Installer le moteur de streaming », "
                            "et vérifie qu'une session est ouverte.").arg(m_hostName));
        return;
    }
    QStringList addrs;
    for (const auto &a : m_offer.value(QStringLiteral("addresses")).toArray())
        addrs << a.toString();
    m_publicV4 = m_offer.value(QStringLiteral("public")).toObject().value(QStringLiteral("ipv4")).toString();
    // Réseau local d'abord ; sinon, tunnel négocié par le serveur (aucune redirection de ports) ;
    // en dernier recours, l'adresse publique de l'hôte (redirections sur sa box).
    const QString lan = chooseAddress(addrs);
    if (!isLanAddress(lan) && m_offer.value(QStringLiteral("tunnel")).toBool()
        && QSettings().value(QStringLiteral("client/tunnel"), QStringLiteral("on")).toString() != QLatin1String("off")) {
        startTunnel();
        return;
    }
    m_address = chooseAddress(addrs, m_publicV4);
    proceed();
}

bool Connector::isLanAddress(const QString &address)
{
    const QHostAddress a(address);
    if (a.protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    for (const QHostAddress &m : QNetworkInterface::allAddresses())
        if (m.protocol() == QAbstractSocket::IPv4Protocol && !m.isLoopback()
            && (m.toIPv4Address() & 0xFFFFFF00u) == (a.toIPv4Address() & 0xFFFFFF00u))
            return true;
    return false;
}

void Connector::startTunnel()
{
    emit status(QStringLiteral("Ouverture du tunnel vers %1…").arg(m_hostName));
    if (!m_api) {
        tunnelFailed(QStringLiteral("serveur indisponible"));
        return;
    }
    m_api->get(QStringLiteral("/ice"), [this, guard = QPointer<Connector>(this)](const ApiResult &r) {
        if (!guard || m_done)
            return;
        const QJsonArray ice = r.ok() ? r.body.value(QStringLiteral("ice_servers")).toArray() : QJsonArray();
        m_tunnel = new tunnel::Peer(tunnel::Peer::Role::Client, ice, this);
        QString err;
        if (!m_tunnel->start(&err)) {
            m_tunnel->deleteLater();
            m_tunnel = nullptr;
            tunnelFailed(err);
            return;
        }
        connect(m_tunnel, &tunnel::Peer::localSignal, this, [this](const QJsonObject &m) {
            if (m_sig)
                m_sig->signal(m_hostConn, m_session, {{QStringLiteral("kind"), QStringLiteral("tunnel")}, {QStringLiteral("msg"), m}});
        });
        connect(m_tunnel, &tunnel::Peer::connected, this, [this] {
            if (m_done || !m_tunnelPending)
                return;
            m_tunnelPending = false;
            m_address = m_tunnel->localAddress();
            log::info(QStringLiteral("Tunnel vers %1 ouvert (%2)").arg(m_hostName, m_tunnel->route()));
            proceed();
        });
        connect(m_tunnel, &tunnel::Peer::failed, this, [this](const QString &why) {
            if (m_tunnelPending)
                tunnelFailed(why);
        });
        m_tunnelPending = true;
        QTimer::singleShot(25000, this, [this] {
            if (m_tunnelPending)
                tunnelFailed(QStringLiteral("délai dépassé"));
        });
    });
}

void Connector::tunnelFailed(const QString &why)
{
    m_tunnelPending = false;
    log::warn(QStringLiteral("Tunnel vers %1 impossible : %2").arg(m_hostName, why));
    if (m_tunnel) {
        m_tunnel->deleteLater();
        m_tunnel = nullptr;
    }
    if (!m_publicV4.isEmpty()) {
        // dernier recours : adresse publique (fonctionne si les ports sont redirigés sur la box de l'hôte)
        m_address = m_publicV4;
        proceed();
        return;
    }
    fail(QStringLiteral("Impossible de joindre %1 depuis ce réseau (tunnel : %2).").arg(m_hostName, why));
}

void Connector::proceed()
{
    if (m_address.isEmpty()) {
        fail(QStringLiteral("%1 n'a communiqué aucune adresse joignable.").arg(m_hostName));
        return;
    }
    log::info(QStringLiteral("Connexion à %1 via %2%3").arg(m_hostName, m_address,
              m_tunnel ? QStringLiteral(" (tunnel)") : m_address == m_publicV4 ? QStringLiteral(" (depuis l'extérieur)") : QString()));

    // Mode tuiles : écran plus large que ce que l'encodeur de l'hôte sait faire (Vega : 4096),
    // hôte sans AV1 mais avec un 2e moteur -> deux moitiés côte à côte, une par moteur.
    // Toujours avec le port : l'affichage reconnaît un PC à son adresse seule, et les deux moteurs
    // du même PC partagent cette adresse (le 1er pouvait être confondu avec le 2e).
    auto withPort = [](const QString &a, int port) {
        return QHostAddress(a).protocol() == QAbstractSocket::IPv6Protocol ? QStringLiteral("[%1]:%2").arg(a).arg(port)
                                                                            : QStringLiteral("%1:%2").arg(a).arg(port);
    };
    m_targets = {{withPort(m_address, 47989), 1}};
    const QStringList wh = clientResolution().split(QLatin1Char('x'));
    const int w = wh.value(0).toInt(), h = wh.value(1).toInt();
    bool hostHasAv1 = false;
    for (const auto &e : m_offer.value(QStringLiteral("encoders")).toArray())
        hostHasAv1 |= e.toString().compare(QLatin1String("av1"), Qt::CaseInsensitive) == 0;
    const int tilePort = m_offer.value(QStringLiteral("tiles")).toObject().value(QStringLiteral("port")).toInt();
    const bool tilesAllowed = QSettings().value(QStringLiteral("client/tiles"), QStringLiteral("on")).toString() != QLatin1String("off");
    if (w > 4096 && h > 0 && !hostHasAv1 && tilePort > 0 && tilesAllowed) {
        m_tiles = true;
        m_tileScreen = QSize(w, h);
        const QString a2 = withPort(m_address, tilePort);
        m_targets << Target{a2, 2};
        log::info(QStringLiteral("Mode tuiles : %1x%2 en deux moitiés (2e moteur %3)").arg(w).arg(h).arg(a2));
    }
    m_targetIndex = 0;
    checkPaired();
}

QString Connector::clientResolution() const
{
    QString res = QSettings().value(QStringLiteral("client/resolution"), QStringLiteral("native")).toString();
    if (res == QLatin1String("native")) {
        if (const QScreen *s = QGuiApplication::primaryScreen()) {
            const QSize px = s->size() * s->devicePixelRatio();
            res = QStringLiteral("%1x%2").arg(px.width()).arg(px.height());
        } else {
            res = QStringLiteral("1920x1080");
        }
    }
    return res;
}

QProcess *Connector::runStream(const QStringList &args, int timeoutMs)
{
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    m_proc = p;
    p->start(streamBinary(), args);
    m_timeout.start(timeoutMs);
    return p;
}

void Connector::checkPaired()
{
    emit status(m_targetIndex == 0 ? QStringLiteral("Connexion à %1…").arg(m_hostName)
                                   : QStringLiteral("Connexion à %1 (2e moitié de l'écran)…").arg(m_hostName));
    QProcess *p = runStream({QStringLiteral("list"), m_targets.at(m_targetIndex).address}, 20000);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_timeout.stop();
        p->deleteLater();
        if (m_done)
            return;
        if (st == QProcess::NormalExit && code == 0)
            nextTarget();
        else
            pair();
    });
}

void Connector::nextTarget()
{
    if (++m_targetIndex < m_targets.size()) {
        checkPaired();
        return;
    }
    if (m_tiles)
        requestLayout();
    else
        launch();
}

void Connector::requestLayout()
{
    emit status(QStringLiteral("Préparation de l'écran de %1 en %2 x %3…")
                    .arg(m_hostName).arg(m_tileScreen.width()).arg(m_tileScreen.height()));
    if (m_sig)
        m_sig->signal(m_hostConn, m_session, {{QStringLiteral("kind"), QStringLiteral("layout_request")},
                                              {QStringLiteral("width"), m_tileScreen.width()},
                                              {QStringLiteral("height"), m_tileScreen.height()},
                                              {QStringLiteral("fps"), QSettings().value(QStringLiteral("client/fps"), QStringLiteral("60")).toInt()}});
    QTimer::singleShot(30000, this, [this] {
        fail(QStringLiteral("%1 n'a pas préparé son écran à temps.").arg(m_hostName));
    });
}

void Connector::pair()
{
    emit status(QStringLiteral("Première connexion à %1 : appairage automatique…").arg(m_hostName));
    m_pin = QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(10000), 4, 10, QLatin1Char('0'));
    const Target &t = m_targets.at(m_targetIndex);
    if (m_sig)
        m_sig->signal(m_hostConn, m_session, {{QStringLiteral("kind"), QStringLiteral("pair_request")},
                                              {QStringLiteral("pin"), m_pin},
                                              {QStringLiteral("instance"), t.instance},
                                              {QStringLiteral("client_name"), QSysInfo::machineHostName()}});
    QProcess *p = runStream({QStringLiteral("pair"), t.address, QStringLiteral("--pin"), m_pin}, 60000);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_timeout.stop();
        const QString out = QString::fromUtf8(p->readAll());
        p->deleteLater();
        if (m_done)
            return;
        if (st == QProcess::NormalExit && code == 0) {
            nextTarget();
        } else {
            log::warn(QStringLiteral("Appairage échoué : %1").arg(out.right(500)));
            fail(QStringLiteral("L'appairage avec %1 n'a pas abouti. Réessaie dans un instant.").arg(m_hostName));
        }
    });
}

void Connector::onSignal(const QJsonObject &payload)
{
    const QString kind = payload.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("tunnel")) {
        if (m_tunnel)
            m_tunnel->applyRemote(payload.value(QStringLiteral("msg")).toObject());
        return;
    }
    if (kind == QLatin1String("layout_ready")) {
        if (m_done || !m_tiles)
            return;
        if (payload.value(QStringLiteral("ok")).toBool()) {
            launchTiles();
        } else {
            log::warn(QStringLiteral("Mode tuiles refusé : %1").arg(payload.value(QStringLiteral("message")).toString()));
            fail(QStringLiteral("%1 ne peut pas passer en %2 x %3.\n\n%4\n\n"
                                "Pour te connecter quand même (en définition réduite) : Réglages → Client → « Mode tuiles » sur Non.")
                     .arg(m_hostName).arg(m_tileScreen.width()).arg(m_tileScreen.height())
                     .arg(payload.value(QStringLiteral("message")).toString()));
        }
        return;
    }
    if (kind != QLatin1String("pair_result"))
        return;
    if (!payload.value(QStringLiteral("ok")).toBool()) {
        log::warn(QStringLiteral("Appairage refusé par l'hôte : %1").arg(payload.value(QStringLiteral("message")).toString()));
        if (m_proc)
            m_proc->kill();   // déclenche l'échec ci-dessus
    }
}

static QString hotkeySpec()
{
    Hotkeys hk;
    hk.load();
    return hk.toStreamSpec();
}

QStringList Connector::streamArgs(const QString &address, const QString &resolution, bool windowed) const
{
    QSettings st;
    QStringList args{QStringLiteral("stream"), address, QStringLiteral("Desktop")};
    args << QStringLiteral("--resolution") << resolution;
    args << QStringLiteral("--fps") << st.value(QStringLiteral("client/fps"), QStringLiteral("60")).toString();
    const QString codec = st.value(QStringLiteral("client/codec"), QStringLiteral("auto")).toString();
    args << QStringLiteral("--video-codec")
         << (codec == QLatin1String("av1") ? QStringLiteral("AV1")
             : codec == QLatin1String("hevc") ? QStringLiteral("HEVC")
             : codec == QLatin1String("h264") ? QStringLiteral("H.264") : QStringLiteral("auto"));
    args << QStringLiteral("--video-decoder")
         << (st.value(QStringLiteral("client/decoder")).toString() == QLatin1String("sw") ? QStringLiteral("software")
                                                                                           : QStringLiteral("auto"));
    args << QStringLiteral("--display-mode")
         << (windowed || st.value(QStringLiteral("client/window_mode")).toString() == QLatin1String("windowed")
                 ? QStringLiteral("windowed") : QStringLiteral("fullscreen"));
    const int mbps = st.value(QStringLiteral("client/bitrate"), 0).toInt();
    if (mbps > 0)
        args << QStringLiteral("--bitrate") << QString::number(mbps * 1000);
    args << (st.value(QStringLiteral("client/overlay")).toString() == QLatin1String("on")
                 ? QStringLiteral("--performance-overlay") : QStringLiteral("--no-performance-overlay"));
    args << QStringLiteral("--absolute-mouse");   // souris de bureau à distance
    return args;
}

// Mode tuiles : deux fenêtres sans bord, collées, chacune affiche une moitié de l'écran de l'hôte.
// Quand l'une se ferme (raccourci pour quitter, coupure), l'autre est fermée aussi.
class TileSession : public QObject {
public:
    explicit TileSession(QObject *parent) : QObject(parent) {}
    // le tunnel vit aussi longtemps que l'affichage
    void adopt(QObject *o)
    {
        if (o)
            o->setParent(this);
    }
    bool start(const QString &program, const QList<QStringList> &args, const QList<QProcessEnvironment> &envs)
    {
        for (int i = 0; i < args.size(); ++i) {
            auto *p = new QProcess(this);
            p->setProcessChannelMode(QProcess::ForwardedChannels);
            p->setProcessEnvironment(envs.at(i));
            connect(p, &QProcess::finished, this, [this] { stopAll(); });
            connect(p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
                if (e == QProcess::FailedToStart)
                    stopAll();
            });
            m_procs << p;
            p->start(program, args.at(i));
            if (!p->waitForStarted(10000))
                return false;
            if (i + 1 < args.size())
                QThread::msleep(1500);   // la 1re moitié ouvre sa session avant la 2e
        }
        return true;
    }

private:
    void stopAll()
    {
        bool running = false;
        for (QProcess *p : std::as_const(m_procs)) {
            if (p->state() != QProcess::NotRunning) {
                p->terminate();
                running = true;
            }
        }
        if (!running) {
            deleteLater();
            return;
        }
        QTimer::singleShot(3000, this, [this] {
            for (QProcess *p : std::as_const(m_procs))
                if (p->state() != QProcess::NotRunning)
                    p->kill();
            deleteLater();
        });
    }
    QList<QProcess *> m_procs;
};

// Fenêtre d'ARDENLINK pour l'affichage : Windows, en plein écran (réglage par défaut)
static bool useStreamWindow()
{
    return StreamWindow::supported() &&
           QSettings().value(QStringLiteral("client/window_mode")).toString() != QLatin1String("windowed");
}

void Connector::launch()
{
    emit status(QStringLiteral("Ouverture de %1…").arg(m_hostName));
    QString res = clientResolution();
    // Les encodeurs sans AV1 (ex. Vega : VCE 4.0) s'arrêtent à 4096 pixels de large :
    // on garde les proportions de l'écran et on réduit (5120x1440 -> 3840x1080).
    bool hostHasAv1 = false;
    for (const auto &e : m_offer.value(QStringLiteral("encoders")).toArray())
        hostHasAv1 |= e.toString().compare(QLatin1String("av1"), Qt::CaseInsensitive) == 0;
    if (!hostHasAv1) {
        const QStringList wh = res.split(QLatin1Char('x'));
        int w = wh.value(0).toInt(), h = wh.value(1).toInt();
        if (w > 4096 && h > 0) {
            while (w > 4096) {
                w = w * 3 / 4;
                h = h * 3 / 4;
            }
            w &= ~1;
            h &= ~1;
            res = QStringLiteral("%1x%2").arg(w).arg(h);
        }
    }

    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ARDENLINK_HOTKEYS"), hotkeySpec());
    p.setProcessEnvironment(env);
    // Windows, plein écran : l'affichage s'ouvre dans la fenêtre d'ARDENLINK (barre des tâches
    // cachée, raccourcis clavier vers le PC distant, fenêtres du PC client posables par-dessus)
    if (useStreamWindow()) {
        QScreen *screen = QGuiApplication::primaryScreen();
        auto *win = new StreamWindow(QStringLiteral("%1 - ARDENLINK").arg(m_hostName), screen);
        win->adopt(m_tunnel);
        QStringList wargs = streamArgs(m_targets.first().address, res, true);
        const int i = wargs.indexOf(QStringLiteral("--video-codec"));
        if (i >= 0 && hostHasAv1 && res.section(QLatin1Char('x'), 0, 0).toInt() > 4096 && wargs.value(i + 1) == QLatin1String("auto"))
            wargs[i + 1] = QStringLiteral("AV1");
        const QSize px = win->pixelSize();
        if (!win->start(streamBinary(), {wargs}, {env}, {QRect(QPoint(0, 0), px)})) {
            win->close();
            fail(QStringLiteral("Impossible d'ouvrir l'affichage de %1.").arg(m_hostName));
            return;
        }
        m_done = true;
        emit finished(true, {});
        return;
    }
    p.setProgram(streamBinary());
    QStringList args = streamArgs(m_targets.first().address, res, false);
    // au-delà de 4096 pixels de large, seul l'AV1 est sûr côté encodeur (H.264 / HEVC limités à 4096
    // sur la plupart des cartes) : imposé si l'hôte le sait faire et que le codec est en automatique
    if (hostHasAv1 && res.section(QLatin1Char('x'), 0, 0).toInt() > 4096) {
        const int i = args.indexOf(QStringLiteral("--video-codec"));
        if (i >= 0 && args.value(i + 1) == QLatin1String("auto"))
            args[i + 1] = QStringLiteral("AV1");
    }
    p.setArguments(args);
    if (m_tunnel) {
        // par le tunnel : l'affichage est suivi, le tunnel se ferme avec lui
        auto *holder = new TileSession(QCoreApplication::instance());
        holder->adopt(m_tunnel);
        if (!holder->start(streamBinary(), {p.arguments()}, {env})) {
            holder->deleteLater();
            fail(QStringLiteral("Impossible d'ouvrir l'affichage de %1.").arg(m_hostName));
            return;
        }
    } else if (!p.startDetached()) {
        fail(QStringLiteral("Impossible d'ouvrir l'affichage de %1.").arg(m_hostName));
        return;
    }
    m_done = true;
    emit finished(true, {});
}

void Connector::launchTiles()
{
    emit status(QStringLiteral("Ouverture de %1 en %2 x %3…").arg(m_hostName).arg(m_tileScreen.width()).arg(m_tileScreen.height()));
    const QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen) {
        fail(QStringLiteral("Écran introuvable."));
        return;
    }
    // coordonnées en pixels réels (l'affichage est une appli compatible haute densité)
    const qreal dpr = screen->devicePixelRatio();
    const QRect g = screen->geometry();
    const int x = qRound(g.x() * dpr), y = qRound(g.y() * dpr);
    const int W = m_tileScreen.width(), H = m_tileScreen.height(), half = W / 2;

    QList<QStringList> args;
    QList<QProcessEnvironment> envs;
    for (int i = 0; i < 2; ++i) {
        const int tw = i == 0 ? half : W - half;
        args << streamArgs(m_targets.at(i).address, QStringLiteral("%1x%2").arg(tw).arg(H), true);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("ARDENLINK_HOTKEYS"), hotkeySpec());
        env.insert(QStringLiteral("ARDENLINK_WINDOW"), QStringLiteral("%1,%2,%3,%4").arg(x + (i == 0 ? 0 : half)).arg(y).arg(tw).arg(H));
        env.insert(QStringLiteral("ARDENLINK_TILE"), QStringLiteral("1"));   // souris partagée entre les moitiés
        if (i == 1)
            env.insert(QStringLiteral("ARDENLINK_NO_AUDIO"), QStringLiteral("1"));
        envs << env;
    }
    // Windows : une seule fenêtre (celle d'ARDENLINK), les deux moitiés y sont posées côte à côte
    if (useStreamWindow()) {
        auto *win = new StreamWindow(QStringLiteral("%1 - ARDENLINK").arg(m_hostName), const_cast<QScreen *>(screen));
        win->adopt(m_tunnel);
        if (!win->start(streamBinary(), args, envs, {QRect(0, 0, half, H), QRect(half, 0, W - half, H)})) {
            win->close();
            fail(QStringLiteral("Impossible d'ouvrir l'affichage de %1.").arg(m_hostName));
            return;
        }
        m_done = true;
        emit finished(true, {});
        return;
    }
    auto *tiles = new TileSession(QCoreApplication::instance());
    tiles->adopt(m_tunnel);
    if (!tiles->start(streamBinary(), args, envs)) {
        tiles->deleteLater();
        fail(QStringLiteral("Impossible d'ouvrir l'affichage de %1.").arg(m_hostName));
        return;
    }
    m_done = true;
    emit finished(true, {});
}

void Connector::fail(const QString &message)
{
    if (m_done)
        return;
    m_done = true;
    emit finished(false, message);
}

} // namespace ardenlink
