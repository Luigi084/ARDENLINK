// ARDENLINK - Luigi Laplace - GPLv3
#include "Connector.h"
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

Connector::Connector(Signaling *sig, QString hostConn, QString session, QString hostName, QJsonObject offer,
                     QObject *parent)
    : QObject(parent), m_sig(sig), m_hostConn(std::move(hostConn)), m_session(std::move(session)),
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
    const QString publicV4 = m_offer.value(QStringLiteral("public")).toObject().value(QStringLiteral("ipv4")).toString();
    m_address = chooseAddress(addrs, publicV4);
    if (m_address.isEmpty()) {
        fail(QStringLiteral("%1 n'a communiqué aucune adresse joignable.").arg(m_hostName));
        return;
    }
    log::info(QStringLiteral("Connexion à %1 via %2%3").arg(m_hostName, m_address,
              m_address == publicV4 ? QStringLiteral(" (depuis l'extérieur)") : QString()));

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
                                              {QStringLiteral("height"), m_tileScreen.height()}});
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
    p.setProgram(streamBinary());
    p.setArguments(streamArgs(m_targets.first().address, res, false));
    if (!p.startDetached()) {
        fail(QStringLiteral("Impossible d'ouvrir l'affichage de %1.").arg(m_hostName));
        return;
    }
    m_done = true;
    emit finished(true, {});
}

// Mode tuiles : deux fenêtres sans bord, collées, chacune affiche une moitié de l'écran de l'hôte.
// Quand l'une se ferme (raccourci pour quitter, coupure), l'autre est fermée aussi.
class TileSession : public QObject {
public:
    explicit TileSession(QObject *parent) : QObject(parent) {}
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
        if (i == 1)
            env.insert(QStringLiteral("ARDENLINK_NO_AUDIO"), QStringLiteral("1"));
        envs << env;
    }
    auto *tiles = new TileSession(QCoreApplication::instance());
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
