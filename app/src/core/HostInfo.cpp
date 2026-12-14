// ARDENLINK - Luigi Laplace - GPLv3
#include "HostInfo.h"
#include "Version.h"

#include <QDir>
#include <QHostAddress>
#include <QJsonArray>
#include <QMap>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTcpSocket>

namespace ardenlink {

// Lance une commande et retourne sa sortie standard ("" si absente ou en echec).
static QString run(const QString &program, const QStringList &args, int timeoutMs = 4000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(program, args);
    if (!p.waitForStarted(1500))
        return {};
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    return QString::fromUtf8(p.readAllStandardOutput());
}

static QStringList detectGpus()
{
    QStringList out;
#if defined(Q_OS_LINUX)
    // lspci -mm : champs entre guillemets ; classe en 2e position, fabricant en 3e, modele en 4e
    const QString txt = run(QStringLiteral("lspci"), {QStringLiteral("-mm")});
    static const QRegularExpression field(QStringLiteral("\"([^\"]*)\""));
    for (const QString &line : txt.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        QStringList f;
        auto it = field.globalMatch(line);
        while (it.hasNext())
            f << it.next().captured(1);
        if (f.size() < 3)
            continue;
        const QString &cls = f[0];
        if (cls.startsWith(QLatin1String("VGA")) || cls.startsWith(QLatin1String("Display")) ||
            cls.startsWith(QLatin1String("3D")))
            out << (f[1] + QLatin1Char(' ') + f[2]).simplified();
    }
#elif defined(Q_OS_WIN)
    const QString txt = run(QStringLiteral("powershell"),
        {QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
         QStringLiteral("(Get-CimInstance Win32_VideoController).Name")}, 8000);
    for (const QString &l : txt.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        if (!l.trimmed().isEmpty())
            out << l.trimmed();
#elif defined(Q_OS_MACOS)
    const QString txt = run(QStringLiteral("system_profiler"), {QStringLiteral("SPDisplaysDataType")}, 8000);
    static const QRegularExpression chip(QStringLiteral("Chipset Model:\\s*(.+)"));
    auto it = chip.globalMatch(txt);
    while (it.hasNext())
        out << it.next().captured(1).trimmed();
#endif
    return out;
}

static QJsonObject detectEncoders()
{
    QJsonObject out;
#if defined(Q_OS_LINUX)
    // vainfo liste les couples profil/point d'entree ; "EncSlice" = encodage materiel.
    const QDir dri(QStringLiteral("/dev/dri"));
    for (const QString &node : dri.entryList({QStringLiteral("renderD*")}, QDir::System)) {
        const QString txt = run(QStringLiteral("vainfo"),
            {QStringLiteral("--display"), QStringLiteral("drm"),
             QStringLiteral("--device"), dri.filePath(node)}, 6000);
        QStringList codecs;
        for (const QString &line : txt.split(QLatin1Char('\n'))) {
            if (!line.contains(QLatin1String("VAEntrypointEncSlice")))
                continue;
            if (line.contains(QLatin1String("VAProfileH264")) && !codecs.contains(QLatin1String("h264")))
                codecs << QStringLiteral("h264");
            else if (line.contains(QLatin1String("VAProfileHEVC")) && !codecs.contains(QLatin1String("hevc")))
                codecs << QStringLiteral("hevc");
            else if (line.contains(QLatin1String("VAProfileAV1")) && !codecs.contains(QLatin1String("av1")))
                codecs << QStringLiteral("av1");
        }
        if (!txt.isEmpty())
            out[node] = QJsonArray::fromStringList(codecs);
    }
#elif defined(Q_OS_WIN)
    // Encodeurs materiels (AMF / NVENC / Quick Sync) deduits du nom de la carte : l'AV1 (et les
    // definitions au-dela de 4096 pixels) arrive avec les Radeon RX 7000, GeForce RTX 40, Intel Arc.
    static const QRegularExpression av1(QStringLiteral(
        "RX\\s*[79]\\d{3}|Radeon\\s+(Pro\\s+)?W7\\d{3}|Radeon\\s+8\\d0M|RTX\\s*(PRO\\s*)?[45]0\\d0|RTX\\s*[45]\\d{3}|Ada Generation|Blackwell|"
        "\\bArc\\b|Core\\(TM\\) Ultra|Graphics\\s+B\\d"), QRegularExpression::CaseInsensitiveOption);
    for (const QString &gpu : detectGpus()) {
        if (gpu.contains(QLatin1String("Microsoft"), Qt::CaseInsensitive) || gpu.contains(QLatin1String("Virtual"), Qt::CaseInsensitive))
            continue;   // adaptateur de base, ecran virtuel
        QStringList codecs{QStringLiteral("h264"), QStringLiteral("hevc")};
        if (av1.match(gpu).hasMatch())
            codecs << QStringLiteral("av1");
        out[gpu] = QJsonArray::fromStringList(codecs);
    }
#endif
    // macOS (VideoToolbox) : detection ajoutee avec le moteur de streaming.
    return out;
}

static QStringList detectAddresses()
{
    // adresses imposees (hote derriere un reseau particulier, tests) : ARDENLINK_ADVERTISE_ADDRESSES="a,b"
    const QString forced = qEnvironmentVariable("ARDENLINK_ADVERTISE_ADDRESSES");
    if (!forced.isEmpty())
        return forced.split(QLatin1Char(','), Qt::SkipEmptyParts);
    QStringList out;
    for (const QNetworkInterface &itf : QNetworkInterface::allInterfaces()) {
        const auto flags = itf.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning) ||
            (flags & QNetworkInterface::IsLoopBack))
            continue;
        // interfaces virtuelles sans interet pour une connexion entrante
        const QString n = itf.name();
        if (n.startsWith(QLatin1String("docker")) || n.startsWith(QLatin1String("veth")) ||
            n.startsWith(QLatin1String("virbr")) || n.startsWith(QLatin1String("br-")))
            continue;
        for (const QNetworkAddressEntry &e : itf.addressEntries()) {
            const QHostAddress a = e.ip();
            if (a.protocol() == QAbstractSocket::IPv4Protocol) {
                // reseaux prives RFC 1918 (QHostAddress::isPrivateUse n'existe qu'a partir de Qt 6.6)
                const quint32 v = a.toIPv4Address();
                const bool priv = (v >> 24) == 10 || (v >> 20) == 0xAC1 || (v >> 16) == 0xC0A8;
                if (priv)
                    out << a.toString();
            } else if (a.protocol() == QAbstractSocket::IPv6Protocol) {
                // IPv6 publique uniquement (2000::/3) ; pas de lien-local ni d'adresse unique locale
                if (a.isGlobal() && !a.isUniqueLocalUnicast() && !a.isLinkLocal()) {
                    const quint8 first = a.toIPv6Address()[0];
                    if ((first & 0xE0) == 0x20)
                        out << a.toString();
                }
            }
        }
    }
    out.removeDuplicates();
    return out;
}

static bool portOpen(quint16 port)
{
    QTcpSocket s;
    s.connectToHost(QHostAddress::LocalHost, port);
    const bool ok = s.waitForConnected(300);
    s.abort();
    return ok;
}

HostInfo HostInfo::detect()
{
    HostInfo h;
    h.hostname = QSysInfo::machineHostName();
    h.os = QSysInfo::prettyProductName();
    h.gpus = detectGpus();
    h.encoders = detectEncoders();
    h.addresses = detectAddresses();
    h.streamingEngine = portOpen(47989);   // moteur de streaming (phase 1 : Sunshine) a l'ecoute
    return h;
}

void HostInfo::refreshDynamic()
{
    addresses = detectAddresses();
    streamingEngine = portOpen(47989);
}

QString HostInfo::gpuSummary() const
{
    // Regroupe les GPU identiques : "2x Vega 10 XL/XT [Radeon RX Vega 56/64]"
    QMap<QString, int> count;
    QStringList order;
    for (QString g : gpus) {
        g.remove(QStringLiteral("Advanced Micro Devices, Inc. [AMD/ATI] "));
        g.remove(QStringLiteral("NVIDIA Corporation "));
        g.remove(QStringLiteral("Intel Corporation "));
        if (!count.contains(g))
            order << g;
        count[g]++;
    }
    QStringList parts;
    for (const QString &g : order)
        parts << (count[g] > 1 ? QStringLiteral("%1x %2").arg(count[g]).arg(g) : g);
    return parts.join(QStringLiteral(" + ")).left(120);
}

QJsonObject HostInfo::toJson() const
{
    return {
        {QStringLiteral("version"), QString::fromUtf8(kVersion)},
        {QStringLiteral("hostname"), hostname},
        {QStringLiteral("os"), os},
        {QStringLiteral("gpus"), QJsonArray::fromStringList(gpus)},
        {QStringLiteral("encoders"), encoders},
        {QStringLiteral("addresses"), QJsonArray::fromStringList(addresses)},
        {QStringLiteral("streaming"), streamingEngine},
    };
}

} // namespace ardenlink
