// ARDENLINK - Luigi Laplace - GPLv3
#include "Dedicated.h"
#include "Streaming.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace ardenlink::dedicated {

namespace {

constexpr const char *kEdidName = "ardenlink-virtuel.bin";
constexpr const char *kFirmwareDir = "/usr/lib/firmware/edid";
constexpr const char *kDracutConf = "/etc/dracut.conf.d/ardenlink-edid.conf";
const QStringList kSleepTargets{QStringLiteral("sleep.target"), QStringLiteral("suspend.target"),
                                QStringLiteral("hibernate.target"), QStringLiteral("hybrid-sleep.target"),
                                QStringLiteral("suspend-then-hibernate.target")};

int run(const QString &prog, const QStringList &args, QString *log, int timeoutMs = 300000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(prog, args);
    if (!p.waitForStarted(10000)) {
        if (log) *log += QStringLiteral("[%1 introuvable]\n").arg(prog);
        return -1;
    }
    p.waitForFinished(timeoutMs);
    const QString out = QString::fromUtf8(p.readAll()).trimmed();
    if (log && p.exitCode() != 0 && !out.isEmpty())
        *log += QStringLiteral("%1 : %2\n").arg(prog, out.right(800));
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

QString output(const QString &prog, const QStringList &args)
{
    QProcess p;
    p.start(prog, args);
    p.waitForFinished(30000);
    return QString::fromUtf8(p.readAllStandardOutput());
}

QString readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

bool writeFile(const QString &path, const QString &content, QString *log)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (log) *log += QStringLiteral("Écriture impossible : %1\n").arg(path);
        return false;
    }
    f.write(content.toUtf8());
    return true;
}

// Remplace (ou ajoute) une section d'un fichier INI ; lines vide = section retirée.
QString replaceSection(const QString &ini, const QString &section, const QStringList &lines)
{
    QStringList out;
    bool inSection = false;
    for (const QString &l : ini.split(QLatin1Char('\n'))) {
        const QString t = l.trimmed();
        if (t.startsWith(QLatin1Char('[')) && t.endsWith(QLatin1Char(']'))) {
            inSection = t.mid(1, t.size() - 2).compare(section, Qt::CaseInsensitive) == 0;
            if (inSection)
                continue;
        }
        if (!inSection)
            out << l;
    }
    while (!out.isEmpty() && out.last().trimmed().isEmpty())
        out.removeLast();
    if (!lines.isEmpty()) {
        if (!out.isEmpty())
            out << QString();
        out << QStringLiteral("[%1]").arg(section) << lines;
    }
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

// Fixe des clés dans une section d'un fichier INI, en gardant le reste.
QString setKeys(const QString &ini, const QString &section, const QList<QPair<QString, QString>> &keys)
{
    QStringList lines;
    bool inSection = false, found = false;
    for (const QString &l : ini.split(QLatin1Char('\n'))) {
        const QString t = l.trimmed();
        if (t.startsWith(QLatin1Char('[')) && t.endsWith(QLatin1Char(']'))) {
            inSection = t.mid(1, t.size() - 2).compare(section, Qt::CaseInsensitive) == 0;
            lines << l;
            if (inSection) {
                found = true;
                for (const auto &kv : keys)
                    lines << kv.first + QLatin1Char('=') + kv.second;
            }
            continue;
        }
        if (inSection && std::any_of(keys.begin(), keys.end(), [&](const auto &kv) {
                return t.startsWith(kv.first + QLatin1Char('=')) || t.startsWith(QLatin1Char('#') + kv.first);
            }))
            continue;
        lines << l;
    }
    if (!found) {
        lines << QStringLiteral("[%1]").arg(section);
        for (const auto &kv : keys)
            lines << kv.first + QLatin1Char('=') + kv.second;
    }
    return lines.join(QLatin1Char('\n'));
}

QString displayManager()
{
    const QString target = QFileInfo(QStringLiteral("/etc/systemd/system/display-manager.service")).symLinkTarget();
    return QFileInfo(target).completeBaseName();   // plasmalogin, sddm, gdm...
}

QString plasmaSession()
{
    for (const char *dir : {"/usr/share/wayland-sessions", "/usr/share/xsessions"}) {
        if (QFileInfo::exists(QStringLiteral("%1/plasma.desktop").arg(QLatin1String(dir))))
            return QStringLiteral("plasma.desktop");
    }
    const QStringList any = QDir(QStringLiteral("/usr/share/wayland-sessions")).entryList({QStringLiteral("*.desktop")});
    return any.isEmpty() ? QStringLiteral("plasma.desktop") : any.first();
}

// ------------------------------------------------------------------ ouverture de session automatique

bool setAutologin(const QString &user, bool on, QString *log)
{
    const QString dm = displayManager();
    const QStringList section{QStringLiteral("User=%1").arg(user), QStringLiteral("Session=%1").arg(plasmaSession()),
                              QStringLiteral("Relogin=true")};
    if (dm == QLatin1String("plasmalogin")) {
        // Plasma Login Manager ne lit parfois que le fichier principal : les deux sont écrits.
        const QString main = QStringLiteral("/etc/plasmalogin.conf");
        const QString drop = QStringLiteral("/etc/plasmalogin.conf.d/ardenlink-autologin.conf");
        if (on) {
            return writeFile(main, replaceSection(readFile(main), QStringLiteral("Autologin"), section), log)
                && writeFile(drop, replaceSection(QString(), QStringLiteral("Autologin"), section), log);
        }
        QFile::remove(drop);
        return writeFile(main, replaceSection(readFile(main), QStringLiteral("Autologin"), {}), log);
    }
    if (dm == QLatin1String("sddm")) {
        const QString drop = QStringLiteral("/etc/sddm.conf.d/ardenlink-autologin.conf");
        if (on)
            return writeFile(drop, replaceSection(QString(), QStringLiteral("Autologin"), section), log);
        QFile::remove(drop);
        return true;
    }
    if (dm == QLatin1String("gdm")) {
        const QString conf = QStringLiteral("/etc/gdm/custom.conf");
        const QList<QPair<QString, QString>> keys = on
            ? QList<QPair<QString, QString>>{{QStringLiteral("AutomaticLoginEnable"), QStringLiteral("True")},
                                             {QStringLiteral("AutomaticLogin"), user}}
            : QList<QPair<QString, QString>>{{QStringLiteral("AutomaticLoginEnable"), QStringLiteral("False")}};
        return writeFile(conf, setKeys(readFile(conf), QStringLiteral("daemon"), keys), log);
    }
    if (log)
        *log += QStringLiteral("Gestionnaire de connexion « %1 » non pris en charge : ouverture de session automatique "
                               "à régler à la main.\n").arg(dm.isEmpty() ? QStringLiteral("inconnu") : dm);
    return on ? false : true;
}

// ------------------------------------------------------------------ écran virtuel

QStringList currentKernelArgs()
{
    // arguments du noyau par défaut (grubby), sinon ceux du démarrage en cours
    const QString info = output(QStringLiteral("grubby"), {QStringLiteral("--info=DEFAULT")});
    static const QRegularExpression re(QStringLiteral("^args=\"(.*)\"$"), QRegularExpression::MultilineOption);
    const auto m = re.match(info);
    const QString args = m.hasMatch() ? m.captured(1) : readFile(QStringLiteral("/proc/cmdline")).trimmed();
    return args.split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

// Sorties de l'écran virtuel déjà configurées (« DP-1 » dans drm.edid_firmware=DP-1:edid/ardenlink-...)
QStringList configuredOutputs(const QStringList &args)
{
    QStringList outs;
    for (const QString &a : args) {
        if (!a.startsWith(QLatin1String("drm.edid_firmware=")) || !a.contains(QLatin1String("ardenlink")))
            continue;
        for (const QString &e : a.mid(18).split(QLatin1Char(',')))
            if (e.contains(QLatin1String("ardenlink")))
                outs << e.section(QLatin1Char(':'), 0, 0);
    }
    return outs;
}

// Carte graphique d'une sortie (« card1 » pour DP-1), vide si inconnue
QString cardOf(const QString &output)
{
    const QStringList entries = QDir(QStringLiteral("/sys/class/drm")).entryList({QStringLiteral("card*-") + output}, QDir::Dirs | QDir::System);
    return entries.isEmpty() ? QString() : entries.first().section(QLatin1Char('-'), 0, 0);
}

// Première sortie libre : DisplayPort de préférence (les Vega / RDNA en ont plusieurs).
// otherCard : seulement sur une autre carte que celle-ci.
QString freeOutput(const QString &otherCard = QString())
{
    QString hdmi;
    const QStringList entries = QDir(QStringLiteral("/sys/class/drm")).entryList({QStringLiteral("card*-*")}, QDir::Dirs | QDir::System, QDir::Name);
    for (const QString &e : entries) {
        const QString card = e.section(QLatin1Char('-'), 0, 0);
        const QString name = e.section(QLatin1Char('-'), 1);   // card1-DP-1 -> DP-1
        if (!otherCard.isEmpty() && card == otherCard)
            continue;
        if (readFile(QStringLiteral("/sys/class/drm/%1/status").arg(e)).trimmed() != QLatin1String("disconnected"))
            continue;
        if (name.startsWith(QLatin1String("DP-")))
            return name;
        if (hdmi.isEmpty() && name.startsWith(QLatin1String("HDMI")))
            hdmi = name;
    }
    return hdmi;
}

QString packagedEdid()
{
#ifdef ARDENLINK_DATADIR
    const QString p = QStringLiteral(ARDENLINK_DATADIR "/") + QLatin1String(kEdidName);
    if (QFileInfo::exists(p))
        return p;
#endif
    return {};
}

bool setVirtualDisplay(bool on, QString *log, bool *reboot)
{
    if (QStandardPaths::findExecutable(QStringLiteral("grubby")).isEmpty()) {
        if (log) *log += QStringLiteral("grubby introuvable : écran virtuel non configuré (réservé à Fedora pour l'instant).\n");
        return !on;
    }
    const QStringList args = currentKernelArgs();
    const QStringList old = configuredOutputs(args);
    QStringList outputs = old;
    const QString firmwarePath = QStringLiteral("%1/%2").arg(QLatin1String(kFirmwareDir), QLatin1String(kEdidName));
    bool edidChanged = false;

    if (on) {
        const QString src = packagedEdid();
        if (src.isEmpty()) {
            if (log) *log += QStringLiteral("Description de l'écran virtuel absente de l'installation.\n");
            return false;
        }
        QDir().mkpath(QLatin1String(kFirmwareDir));
        QFile a(src), b(firmwarePath);
        const QByteArray want = a.open(QIODevice::ReadOnly) ? a.readAll() : QByteArray();
        const QByteArray have = b.open(QIODevice::ReadOnly) ? b.readAll() : QByteArray();
        b.close();
        if (want != have) {
            // nouvelle description (ex. définitions ajoutées) : l'image de démarrage doit être refaite
            edidChanged = true;
            QFile::remove(firmwarePath);
            if (!QFile::copy(src, firmwarePath)) {
                if (log) *log += QStringLiteral("Copie impossible vers %1\n").arg(firmwarePath);
                return false;
            }
        }
        writeFile(QLatin1String(kDracutConf), QStringLiteral("install_items+=\" %1 \"\n").arg(firmwarePath), log);
        if (outputs.isEmpty()) {
            const QString first = freeOutput();
            if (first.isEmpty()) {
                if (log) *log += QStringLiteral("Aucune sortie vidéo libre pour l'écran virtuel.\n");
                return false;
            }
            outputs << first;
        }
        // 2e carte graphique : un 2e écran virtuel, pour que chaque moitié du mode tuiles
        // soit filmée et encodée par sa propre carte (deux fois plus d'images par seconde)
        if (outputs.size() < 2) {
            const QString card = cardOf(outputs.first());
            const QString second = card.isEmpty() ? QString() : freeOutput(card);
            if (!second.isEmpty())
                outputs << second;
        }
        while (outputs.size() > 2)
            outputs.removeLast();
        writeFile(QLatin1String(kVirtualOutputFile), outputs.join(QLatin1Char('\n')) + QLatin1Char('\n'), log);
    }

    // arguments voulus ; tout ancien argument ARDENLINK est retiré
    QStringList wanted;
    if (on) {
        QStringList fw;
        for (const QString &o : outputs)
            fw << QStringLiteral("%1:edid/%2").arg(o, QLatin1String(kEdidName));
        wanted << QStringLiteral("drm.edid_firmware=") + fw.join(QLatin1Char(','));
        for (const QString &o : outputs)
            wanted << QStringLiteral("video=%1:e").arg(o);
    }
    QStringList remove;
    for (const QString &a : args) {
        const bool ours = (a.startsWith(QLatin1String("drm.edid_firmware=")) && a.contains(QLatin1String("ardenlink")))
                          || std::any_of(old.begin(), old.end(), [&](const QString &o) { return a == QStringLiteral("video=%1:e").arg(o); });
        if (ours && !wanted.contains(a))
            remove << a;
    }
    QStringList add;
    for (const QString &w : wanted)
        if (!args.contains(w))
            add << w;
    if (!remove.isEmpty())
        run(QStringLiteral("grubby"), {QStringLiteral("--update-kernel=ALL"), QStringLiteral("--remove-args=") + remove.join(QLatin1Char(' '))}, log);
    if (!add.isEmpty())
        run(QStringLiteral("grubby"), {QStringLiteral("--update-kernel=ALL"), QStringLiteral("--args=") + add.join(QLatin1Char(' '))}, log);

    if (!on) {
        QFile::remove(QLatin1String(kDracutConf));
        QFile::remove(QLatin1String(kVirtualOutputFile));
    }
    const bool changed = !remove.isEmpty() || !add.isEmpty();
    if (changed || edidChanged || (on && !readFile(QStringLiteral("/proc/cmdline")).contains(wanted.value(0)))) {
        // image de démarrage : le pilote de la carte graphique doit y trouver la description de l'écran
        run(QStringLiteral("dracut"), {QStringLiteral("-f"), QStringLiteral("--regenerate-all")}, log, 900000);
        if (reboot) *reboot = true;
    }
    return true;
}

}  // namespace

bool isEnabled()
{
    return QFileInfo::exists(QLatin1String(kFlagFile));
}

bool enable(const QString &desktopUser, QString *log, bool *rebootNeeded)
{
    if (rebootNeeded) *rebootNeeded = false;
    if (desktopUser.isEmpty()) {
        if (log) *log += QStringLiteral("Utilisateur de la session inconnu.\n");
        return false;
    }
    bool ok = true;

    // 1. Ouverture de session automatique
    ok &= setAutologin(desktopUser, true, log);

    // 2. Jamais de veille (au niveau du système : aucune appli ne peut la déclencher)
    run(QStringLiteral("systemctl"), QStringList{QStringLiteral("mask")} + kSleepTargets, log);

    // 3. Ni écran éteint, ni verrouillage, ni mise en veille par KDE
    const QList<QStringList> kde{
        {QStringLiteral("kscreenlockerrc"), QStringLiteral("Daemon"), QString(), QStringLiteral("Autolock"), QStringLiteral("false")},
        {QStringLiteral("kscreenlockerrc"), QStringLiteral("Daemon"), QString(), QStringLiteral("LockOnResume"), QStringLiteral("false")},
        {QStringLiteral("powerdevilrc"), QStringLiteral("AC"), QStringLiteral("SuspendAndShutdown"), QStringLiteral("AutoSuspendAction"), QStringLiteral("0")},
        {QStringLiteral("powerdevilrc"), QStringLiteral("AC"), QStringLiteral("Display"), QStringLiteral("TurnOffDisplayWhenIdle"), QStringLiteral("false")},
        {QStringLiteral("powerdevilrc"), QStringLiteral("AC"), QStringLiteral("Display"), QStringLiteral("DimDisplayWhenIdle"), QStringLiteral("false")},
    };
    for (const QStringList &k : kde) {
        QStringList cmd{QStringLiteral("kwriteconfig6"), QStringLiteral("--file"), k[0], QStringLiteral("--group"), k[1]};
        if (!k[2].isEmpty())
            cmd << QStringLiteral("--group") << k[2];
        cmd << QStringLiteral("--key") << k[3] << k[4];
        streaming::runInSession(desktopUser, cmd, nullptr, 15000);
    }

    // 4. Écran virtuel (définition adaptée au client à chaque connexion)
    ok &= setVirtualDisplay(true, log, rebootNeeded);

    writeFile(QLatin1String(kFlagFile), desktopUser + QLatin1Char('\n'), log);
    return ok;
}

bool disable(const QString &desktopUser, QString *log, bool *rebootNeeded)
{
    if (rebootNeeded) *rebootNeeded = false;
    bool ok = true;
    if (!desktopUser.isEmpty())
        ok &= setAutologin(desktopUser, false, log);
    run(QStringLiteral("systemctl"), QStringList{QStringLiteral("unmask")} + kSleepTargets, log);
    ok &= setVirtualDisplay(false, log, rebootNeeded);
    QFile::remove(QLatin1String(kFlagFile));
    return ok;
}

}  // namespace ardenlink::dedicated
