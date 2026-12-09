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
QString Connector::chooseAddress(const QStringList &addresses)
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
        } else if (a.protocol() == QAbstractSocket::IPv6Protocol && firstV6.isEmpty()) {
            firstV6 = s;
        }
    }
    return !firstV4.isEmpty() ? firstV4 : firstV6;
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
    m_address = chooseAddress(addrs);
    if (m_address.isEmpty()) {
        fail(QStringLiteral("%1 n'a communiqué aucune adresse joignable.").arg(m_hostName));
        return;
    }
    log::info(QStringLiteral("Connexion à %1 via %2").arg(m_hostName, m_address));
    checkPaired();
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
    emit status(QStringLiteral("Connexion à %1…").arg(m_hostName));
    QProcess *p = runStream({QStringLiteral("list"), m_address}, 20000);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_timeout.stop();
        p->deleteLater();
        if (m_done)
            return;
        if (st == QProcess::NormalExit && code == 0)
            launch();
        else
            pair();
    });
}

void Connector::pair()
{
    emit status(QStringLiteral("Première connexion à %1 : appairage automatique…").arg(m_hostName));
    m_pin = QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(10000), 4, 10, QLatin1Char('0'));
    if (m_sig)
        m_sig->signal(m_hostConn, m_session, {{QStringLiteral("kind"), QStringLiteral("pair_request")},
                                              {QStringLiteral("pin"), m_pin},
                                              {QStringLiteral("client_name"), QSysInfo::machineHostName()}});
    QProcess *p = runStream({QStringLiteral("pair"), m_address, QStringLiteral("--pin"), m_pin}, 60000);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_timeout.stop();
        const QString out = QString::fromUtf8(p->readAll());
        p->deleteLater();
        if (m_done)
            return;
        if (st == QProcess::NormalExit && code == 0) {
            launch();
        } else {
            log::warn(QStringLiteral("Appairage échoué : %1").arg(out.right(500)));
            fail(QStringLiteral("L'appairage avec %1 n'a pas abouti. Réessaie dans un instant.").arg(m_hostName));
        }
    });
}

void Connector::onSignal(const QJsonObject &payload)
{
    if (payload.value(QStringLiteral("kind")).toString() != QLatin1String("pair_result"))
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

void Connector::launch()
{
    emit status(QStringLiteral("Ouverture de %1…").arg(m_hostName));
    QSettings st;
    QStringList args{QStringLiteral("stream"), m_address, QStringLiteral("Desktop")};

    QString res = st.value(QStringLiteral("client/resolution"), QStringLiteral("native")).toString();
    if (res == QLatin1String("native")) {
        if (const QScreen *s = QGuiApplication::primaryScreen()) {
            const QSize px = s->size() * s->devicePixelRatio();
            res = QStringLiteral("%1x%2").arg(px.width()).arg(px.height());
        } else {
            res = QStringLiteral("1920x1080");
        }
    }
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
    args << QStringLiteral("--resolution") << res;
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
         << (st.value(QStringLiteral("client/window_mode")).toString() == QLatin1String("windowed")
                 ? QStringLiteral("windowed") : QStringLiteral("fullscreen"));
    const int mbps = st.value(QStringLiteral("client/bitrate"), 0).toInt();
    if (mbps > 0)
        args << QStringLiteral("--bitrate") << QString::number(mbps * 1000);
    args << (st.value(QStringLiteral("client/overlay")).toString() == QLatin1String("on")
                 ? QStringLiteral("--performance-overlay") : QStringLiteral("--no-performance-overlay"));
    args << QStringLiteral("--absolute-mouse");   // souris de bureau à distance

    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ARDENLINK_HOTKEYS"), hotkeySpec());
    p.setProcessEnvironment(env);
    p.setProgram(streamBinary());
    p.setArguments(args);
    if (!p.startDetached()) {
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
