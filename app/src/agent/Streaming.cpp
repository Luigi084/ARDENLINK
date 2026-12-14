// ARDENLINK - Luigi Laplace - GPLv3
#include "Streaming.h"
#include "Log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSysInfo>
#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QRandomGenerator>
#include <QSslConfiguration>
#include <QStandardPaths>
#include <QTimer>

#ifndef Q_OS_WIN
#  include <grp.h>
#  include <pwd.h>
#  include <unistd.h>
#endif

namespace ardenlink {

#ifndef Q_OS_WIN   // Linux ; Windows : StreamingWin.cpp (moteur Apollo)

static constexpr const char *kSunshineUnit = "app-dev.lizardbyte.app.Sunshine";
static constexpr const char *kTileUnit = "ardenlink-tuile2";

// Sorties des écrans virtuels ARDENLINK, dans l'ordre (drm.edid_firmware=DP-1:edid/ardenlink-...).
static QStringList virtualOutputs()
{
    QStringList outs;
    QFile f(QStringLiteral("/proc/cmdline"));
    if (f.open(QIODevice::ReadOnly))
        for (const QString &a : QString::fromUtf8(f.readAll()).split(QLatin1Char(' '), Qt::SkipEmptyParts))
            if (a.startsWith(QLatin1String("drm.edid_firmware=")) && a.contains(QLatin1String("ardenlink")))
                for (const QString &e : a.mid(18).trimmed().split(QLatin1Char(',')))
                    if (e.contains(QLatin1String("ardenlink")))
                        outs << e.section(QLatin1Char(':'), 0, 0);
    return outs;
}

// Mode tuiles sur un hôte à deux cartes graphiques : nœud de rendu (/dev/dri/renderD129) d'une autre
// carte que celle de l'écran filmé. Le 2e moteur y encode sa moitié : chaque carte n'encode que la
// moitié de l'écran (deux fois plus d'images par seconde), et le bureau reste un seul écran.
static QString otherRenderNode(const QString &output)
{
    const QDir drm(QStringLiteral("/sys/class/drm"));
    const QStringList conn = drm.entryList({QStringLiteral("card*-") + (output.isEmpty() ? QStringLiteral("*") : output)}, QDir::Dirs | QDir::System, QDir::Name);
    if (conn.isEmpty())
        return {};
    const QString card = conn.first().section(QLatin1Char('-'), 0, 0);
    const QString dev = QFileInfo(drm.filePath(card + QStringLiteral("/device"))).canonicalFilePath();
    for (const QString &r : drm.entryList({QStringLiteral("renderD*")}, QDir::Dirs | QDir::System, QDir::Name)) {
        const QString rdev = QFileInfo(drm.filePath(r + QStringLiteral("/device"))).canonicalFilePath();
        if (rdev.isEmpty() || rdev == dev)
            continue;
        // même pilote (amdgpu) : les deux cartes partagent leurs images (dma-buf)
        if (QFileInfo(rdev + QStringLiteral("/driver")).canonicalFilePath() != QFileInfo(dev + QStringLiteral("/driver")).canonicalFilePath())
            continue;
        return QStringLiteral("/dev/dri/") + r;
    }
    return {};
}
static constexpr const char *kReleasesApi = "https://api.github.com/repos/Luigi084/ARDENLINK/releases?per_page=30";

namespace streaming {

// Lance une commande, ajoute sa sortie au journal ; retourne le code de sortie.
static int run(const QString &program, const QStringList &args, QString *log, int timeoutMs = 600000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    if (!p.waitForStarted(5000)) {
        if (log) *log += QStringLiteral("[%1 introuvable]\n").arg(program);
        return -1;
    }
    p.waitForFinished(timeoutMs);
    const QString out = QString::fromUtf8(p.readAll()).trimmed();
    if (log && !out.isEmpty())
        *log += out.right(2000) + QLatin1Char('\n');
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

QString pkexecUser()
{
#ifndef Q_OS_WIN
    bool ok = false;
    const uint uid = qEnvironmentVariable("PKEXEC_UID").toUInt(&ok);
    if (ok) {
        if (const passwd *pw = getpwuid(uid))
            return QString::fromLocal8Bit(pw->pw_name);
    }
    // lance avec sudo depuis un terminal
    const QString sudoUser = qEnvironmentVariable("SUDO_USER");
    if (!sudoUser.isEmpty() && sudoUser != QLatin1String("root"))
        return sudoUser;
#endif
    return {};
}

static QString randomHex(int bytes)
{
    QString s;
    for (int i = 0; i < bytes; ++i)
        s += QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(256), 2, 16, QLatin1Char('0'));
    return s;
}

#ifdef Q_OS_LINUX
struct UserInfo { uint uid = 0; uint gid = 0; QString home; bool ok = false; };
static UserInfo userInfo(const QString &name)
{
    UserInfo u;
    if (const passwd *pw = getpwnam(name.toLocal8Bit().constData())) {
        u.uid = pw->pw_uid;
        u.gid = pw->pw_gid;
        u.home = QString::fromLocal8Bit(pw->pw_dir);
        u.ok = true;
    }
    return u;
}

// Ecrit un fichier appartenant a l'utilisateur (dossiers crees au besoin).
static bool writeUserFile(const UserInfo &u, const QString &path, const QByteArray &content, QString *log)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (log) *log += QStringLiteral("Ecriture impossible : %1\n").arg(path);
        return false;
    }
    f.write(content);
    f.close();
    // proprietaire : l'utilisateur, pour lui et pour chaque dossier cree sous son dossier personnel
    for (QString p = path; p.startsWith(u.home + QLatin1Char('/')); p = QFileInfo(p).absolutePath())
        if (::chown(p.toLocal8Bit().constData(), u.uid, u.gid) != 0)
            break;
    return true;
}
#endif

bool tilesInstalled(const QString &desktopUser)
{
#ifdef Q_OS_LINUX
    const UserInfo u = userInfo(desktopUser);
    return u.ok && QFileInfo::exists(u.home + QStringLiteral("/.config/systemd/user/%1.service").arg(QString::fromLatin1(kTileUnit)));
#else
    Q_UNUSED(desktopUser);
    return false;
#endif
}

void clearTileSession(const QString &desktopUser)
{
#ifdef Q_OS_LINUX
    const UserInfo u = userInfo(desktopUser);
    if (u.ok)
        QFile::remove(QStringLiteral("/run/user/%1/ardenlink-session").arg(u.uid));
#else
    Q_UNUSED(desktopUser);
#endif
}

QString modeScript()
{
#ifdef ARDENLINK_LIBEXECDIR
    const QString packaged = QStringLiteral(ARDENLINK_LIBEXECDIR "/ardenlink-mode");
    if (QFileInfo::exists(packaged))
        return packaged;
#endif
    return QStringLiteral("/usr/local/bin/ardenlink-mode");
}

int runInSession(const QString &desktopUser, const QStringList &command, QString *log, int timeoutMs)
{
#ifdef Q_OS_LINUX
    const UserInfo u = userInfo(desktopUser);
    if (!u.ok || command.isEmpty())
        return -1;
    const QString runtime = QStringLiteral("/run/user/%1").arg(u.uid);
    // le socket Wayland de la session (wayland-0, wayland-1...)
    QString wayland;
    for (const QString &n : QDir(runtime).entryList({QStringLiteral("wayland-*")}, QDir::System | QDir::Files | QDir::Hidden))
        if (!n.endsWith(QLatin1String(".lock"))) {
            wayland = n;
            break;
        }
    // Lance la commande directement sous l'identite de l'utilisateur, avec l'environnement de sa
    // session graphique (pas de PAM ni de bus systemd : fiable depuis le service de l'agent).
    QProcessEnvironment env;
    env.insert(QStringLiteral("HOME"), u.home);
    env.insert(QStringLiteral("USER"), desktopUser);
    env.insert(QStringLiteral("LOGNAME"), desktopUser);
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/bin:/usr/bin:/bin"));
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
    env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("unix:path=%1/bus").arg(runtime));
    env.insert(QStringLiteral("XDG_SESSION_TYPE"), QStringLiteral("wayland"));
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
    if (!wayland.isEmpty())
        env.insert(QStringLiteral("WAYLAND_DISPLAY"), wayland);

    QProcess p;
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(u.home);
    p.setProcessChannelMode(QProcess::MergedChannels);
    const uid_t uid = u.uid;
    const gid_t gid = u.gid;
    const QByteArray name = desktopUser.toLocal8Bit();
    p.setChildProcessModifier([uid, gid, name]() {
        if (::initgroups(name.constData(), gid) != 0 || ::setgid(gid) != 0 || ::setuid(uid) != 0)
            ::_exit(126);
    });
    p.start(command.first(), command.mid(1));
    if (!p.waitForStarted(5000)) {
        if (log) *log += QStringLiteral("[%1 introuvable]\n").arg(command.first());
        return -1;
    }
    p.waitForFinished(timeoutMs);
    const QString out = QString::fromUtf8(p.readAll()).trimmed();
    if (log && !out.isEmpty())
        *log += out.right(2000) + QLatin1Char('\n');
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 126 && log)
        *log += QStringLiteral("Impossible de prendre l'identite de %1.\n").arg(desktopUser);
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
#else
    Q_UNUSED(desktopUser); Q_UNUSED(command); Q_UNUSED(log); Q_UNUSED(timeoutMs);
    return -1;
#endif
}

#ifdef Q_OS_LINUX
// Moteur ARDENLINK (Sunshine recompile, pre-version « moteur-* » du depot) : URL du paquet RPM.
static QString moteurRpmUrl(QString *log)
{
    QProcess p;
    p.start(QStringLiteral("curl"), {QStringLiteral("-fsSL"), QString::fromLatin1(kReleasesApi)});
    if (!p.waitForFinished(60000) || p.exitCode() != 0) {
        if (log) *log += QStringLiteral("Liste des versions du moteur indisponible.\n");
        return {};
    }
    for (const auto &r : QJsonDocument::fromJson(p.readAllStandardOutput()).array()) {
        const QJsonObject rel = r.toObject();
        if (!rel.value(QStringLiteral("tag_name")).toString().startsWith(QLatin1String("moteur-")))
            continue;
        for (const auto &a : rel.value(QStringLiteral("assets")).toArray()) {
            const QString url = a.toObject().value(QStringLiteral("browser_download_url")).toString();
            if (url.endsWith(QLatin1String(".x86_64.rpm")))
                return url;
        }
    }
    return {};
}
#endif

bool setup(AgentConfig &cfg, const QString &desktopUser, QString *log)
{
#ifdef Q_OS_LINUX
    if (desktopUser.isEmpty() || desktopUser == QLatin1String("root")) {
        if (log) *log += QStringLiteral("Utilisateur de la session graphique inconnu.\n");
        return false;
    }

    const UserInfo user = userInfo(desktopUser);
    if (!user.ok) {
        if (log) *log += QStringLiteral("Utilisateur %1 introuvable.\n").arg(desktopUser);
        return false;
    }

    // 1. Paquet du moteur : Sunshine recompile par ARDENLINK (zone de capture pour le mode tuiles),
    //    sinon celui du depot COPR officiel de LizardByte (« beta » suit les nouvelles versions de Fedora)
    {
        QProcess q;
        q.start(QStringLiteral("rpm"), {QStringLiteral("-q"), QStringLiteral("Sunshine")});
        q.waitForFinished(30000);
        const QString installed = q.exitCode() == 0 ? QString::fromUtf8(q.readAllStandardOutput()).trimmed() : QString();
        const QString url = moteurRpmUrl(log);
        // installe si absent, si c'est le paquet officiel, ou si une nouvelle compilation ARDENLINK existe
        const bool upToDate = !installed.isEmpty() && url.endsWith(QLatin1Char('/') + installed + QStringLiteral(".rpm"));
        if (!upToDate) {
            if (!url.isEmpty()) {
                log::info(QStringLiteral("Installation du moteur de streaming ARDENLINK..."));
                // rpm seul d'abord (aucune mise à jour du système entraînée), dnf si une dépendance manque
                const QString tmp = QStringLiteral("/tmp/ardenlink-moteur.rpm");
                const bool got = run(QStringLiteral("curl"), {QStringLiteral("-fsSL"), QStringLiteral("-o"), tmp, url}, log, 300000) == 0;
                const bool installed = got && (run(QStringLiteral("rpm"), {QStringLiteral("-U"), QStringLiteral("--replacepkgs"), QStringLiteral("--nosignature"), tmp}, log) == 0
                                               || run(QStringLiteral("dnf"), {QStringLiteral("install"), QStringLiteral("-y"), tmp}, log) == 0);
                QFile::remove(tmp);
                if (installed) {
                    // le depot COPR remplacerait notre version a sa prochaine mise a jour
                    run(QStringLiteral("dnf"), {QStringLiteral("copr"), QStringLiteral("disable"), QStringLiteral("lizardbyte/beta")}, nullptr, 60000);
                } else if (log) {
                    *log += QStringLiteral("Moteur ARDENLINK non installe (le mode tuiles ne sera pas disponible).\n");
                }
            }
        }
    }
    QString sunshine = QStandardPaths::findExecutable(QStringLiteral("sunshine"));
    if (sunshine.isEmpty()) {
        log::info(QStringLiteral("Installation de Sunshine (moteur de streaming)..."));
        run(QStringLiteral("dnf"), {QStringLiteral("copr"), QStringLiteral("enable"), QStringLiteral("-y"),
                                    QStringLiteral("lizardbyte/beta")}, log);
        if (run(QStringLiteral("dnf"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("Sunshine")}, log) != 0) {
            if (log) *log += QStringLiteral("Installation du paquet Sunshine impossible.\n");
            return false;
        }
        sunshine = QStandardPaths::findExecutable(QStringLiteral("sunshine"));
        if (sunshine.isEmpty()) {
            if (log) *log += QStringLiteral("Sunshine installe mais introuvable.\n");
            return false;
        }
    }

    // 2. Capture d'ecran directe (KMS), indispensable sous Wayland et sans session active au premier plan
    const QString real = QFileInfo(sunshine).canonicalFilePath();
    run(QStringLiteral("setcap"), {QStringLiteral("cap_sys_admin+p"), real}, log);

    // 3. Clavier / souris / manette virtuels
    run(QStringLiteral("usermod"), {QStringLiteral("-aG"), QStringLiteral("input"), desktopUser}, log);

    // 4. Pare-feu (si firewalld tourne) : ports de Sunshine. L'API web (47990) reste locale.
    if (run(QStringLiteral("firewall-cmd"), {QStringLiteral("--state")}, nullptr, 10000) == 0) {
        QStringList args{QStringLiteral("--permanent")};
        // 1er moteur (base 47989) puis 2e moteur du mode tuiles (base 49989) : memes decalages
        for (int base : {47989, kTileBasePort}) {
            for (int off : {-5, 0, 21})
                args << QStringLiteral("--add-port=%1/tcp").arg(base + off);
            for (int off : {9, 10, 11, 13, 21})
                args << QStringLiteral("--add-port=%1/udp").arg(base + off);
        }
        run(QStringLiteral("firewall-cmd"), args, log, 30000);
        run(QStringLiteral("firewall-cmd"), {QStringLiteral("--reload")}, log, 30000);
    }

    // 5. Identifiants aleatoires de l'API locale (jamais affiches ; seul l'agent s'en sert)
    if (cfg.streamUser.isEmpty() || cfg.streamPassword.isEmpty()) {
        cfg.streamUser = QStringLiteral("ardenlink");
        cfg.streamPassword = randomHex(24);
    }
    if (run(QStringLiteral("runuser"), {QStringLiteral("-l"), desktopUser, QStringLiteral("-c"),
            QStringLiteral("sunshine --creds %1 %2").arg(cfg.streamUser, cfg.streamPassword)}, log, 60000) != 0) {
        if (log) *log += QStringLiteral("Enregistrement des identifiants Sunshine impossible.\n");
        return false;
    }

    // 6. Pas d'icone Sunshine dans la barre des taches (ARDENLINK est la seule appli visible), capture KMS
    run(QStringLiteral("runuser"), {QStringLiteral("-l"), desktopUser, QStringLiteral("-c"),
        QStringLiteral("mkdir -p ~/.config/sunshine && touch ~/.config/sunshine/sunshine.conf && "
                       "(grep -q '^system_tray' ~/.config/sunshine/sunshine.conf || "
                       "echo 'system_tray = disabled' >> ~/.config/sunshine/sunshine.conf) && "
                       // capture KMS (droit cap_sys_admin pose plus haut) : la capture « wayland »
                       // ne fonctionne pas sous KDE (KWin n'offre pas wlr-screencopy)
                       "(grep -q '^capture' ~/.config/sunshine/sunshine.conf || "
                       "echo 'capture = kms' >> ~/.config/sunshine/sunshine.conf)")}, log, 30000);

    // 6b. Ecran de l'hote adapte au client a chaque session : commande de preparation du 1er moteur
    const QStringList outputs = virtualOutputs();
    {
        const QString confPath = user.home + QStringLiteral("/.config/sunshine/sunshine.conf");
        QFile f(confPath);
        QStringList lines;
        if (f.open(QIODevice::ReadOnly))
            lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
        f.close();
        lines.erase(std::remove_if(lines.begin(), lines.end(), [](const QString &l) {
                        return l.startsWith(QLatin1String("global_prep_cmd")) && l.contains(QLatin1String("ardenlink-mode"));
                    }), lines.end());
        while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
            lines.removeLast();
        if (!std::any_of(lines.begin(), lines.end(), [](const QString &l) { return l.startsWith(QLatin1String("global_prep_cmd")); }))
            lines << QStringLiteral("global_prep_cmd = [{\"do\":\"%1\",\"undo\":\"\"}]").arg(modeScript());
        // le moteur filme l'écran virtuel (et non une autre sortie)
        lines.erase(std::remove_if(lines.begin(), lines.end(), [](const QString &l) {
                        return l.startsWith(QLatin1String("output_name"));
                    }), lines.end());
        if (!outputs.isEmpty())
            lines << QStringLiteral("output_name = %1").arg(outputs.first());
        writeUserFile(user, confPath, (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8(), log);
    }

    // 6c. Mode tuiles : le 1er moteur filme la zone de ardenlink-zone-1 (ecran entier si absente),
    //     un 2e moteur (ports decales, son propre appairage) filme celle de ardenlink-zone-2.
    const QString units = user.home + QStringLiteral("/.config/systemd/user/");
    writeUserFile(user, units + QString::fromLatin1(kSunshineUnit) + QStringLiteral(".service.d/ardenlink.conf"),
                  "# ARDENLINK : zone de capture du mode tuiles\n[Service]\nEnvironment=ARDENLINK_CROP_FILE=%t/ardenlink-zone-1\n", log);
    const QString t2 = user.home + QStringLiteral("/.config/sunshine/tuile2/");
    QString host = QSysInfo::machineHostName();
    writeUserFile(user, t2 + QStringLiteral("sunshine.conf"), QStringLiteral(
        "# ARDENLINK : 2e moteur du mode tuiles (moitie droite de l'ecran). Fichier gere par ARDENLINK.\n"
        "sunshine_name = %1 (tuile 2)\n"
        "port = %2\n"
        "file_state = %3sunshine_state.json\n"
        "credentials_file = %4/.config/sunshine/sunshine_state.json\n"
        "file_apps = %3apps.json\n"
        "log_path = %3sunshine.log\n"
        "pkey = %3credentials/cakey.pem\n"
        "cert = %3credentials/cacert.pem\n"
        "system_tray = disabled\n"
        "capture = kms\n%5").arg(host).arg(kTileBasePort).arg(t2, user.home,
            !outputs.isEmpty() ? QStringLiteral("output_name = %1\n").arg(outputs.first()) : QString()).toUtf8(), log);
    const QString encodeNode = otherRenderNode(outputs.value(0));
    if (log && !encodeNode.isEmpty())
        *log += QStringLiteral("Mode tuiles : la moitié droite est encodée par %1\n").arg(encodeNode);
    writeUserFile(user, units + QString::fromLatin1(kTileUnit) + QStringLiteral(".service"), QStringLiteral(
        "# ARDENLINK : 2e moteur du mode tuiles. Fichier gere par ARDENLINK.\n"
        "[Unit]\n"
        "Description=ARDENLINK - moteur de streaming (tuile 2)\n"
        "StartLimitIntervalSec=500\n"
        "StartLimitBurst=5\n"
        "After=graphical-session.target %1.service\n"
        "\n"
        "[Service]\n"
        "ExecStartPre=/bin/sleep 8\n"
        "Environment=ARDENLINK_CROP_FILE=%t/ardenlink-zone-2\n"
        "%3"
        "ExecStart=%2 %h/.config/sunshine/tuile2/sunshine.conf\n"
        "Restart=on-failure\n"
        "RestartSec=5s\n"
        "\n"
        "[Install]\n"
        "WantedBy=graphical-session.target\n").arg(QString::fromLatin1(kSunshineUnit), sunshine,
            encodeNode.isEmpty() ? QString() : QStringLiteral("Environment=ARDENLINK_ENCODE_DEVICE=%1\n").arg(encodeNode)).toUtf8(), log);

    // 6d. Souris virtuelle du moteur (libvirtualhid, 1209:0003) sans acceleration sous KDE :
    //     en mode tuiles, un glisser d'une moitie a l'autre passe en deplacements relatifs,
    //     qui doivent arriver 1:1 pour que le curseur de l'hote suive celui du client.
    for (const auto &kv : {std::pair<const char *, const char *>{"PointerAccelerationProfile", "1"},
                           std::pair<const char *, const char *>{"PointerAcceleration", "0"}}) {
        runInSession(desktopUser, {QStringLiteral("kwriteconfig6"), QStringLiteral("--file"), QStringLiteral("kcminputrc"),
                                   QStringLiteral("--group"), QStringLiteral("Libinput"), QStringLiteral("--group"), QStringLiteral("4617"),
                                   QStringLiteral("--group"), QStringLiteral("3"), QStringLiteral("--group"), QStringLiteral("libvirtualhid Mouse"),
                                   QStringLiteral("--key"), QString::fromLatin1(kv.first), QString::fromLatin1(kv.second)}, nullptr, 15000);
    }

    // 7. Services utilisateur : demarrent avec la session graphique
    const QString machine = desktopUser + QStringLiteral("@");
    run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("-M"), machine, QStringLiteral("daemon-reload")}, log, 60000);
    for (const char *unit : {kSunshineUnit, kTileUnit}) {
        run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("-M"), machine, QStringLiteral("enable"),
                                          QString::fromLatin1(unit)}, log, 60000);
        run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("-M"), machine, QStringLiteral("restart"),
                                          QString::fromLatin1(unit)}, log, 60000);
    }

    cfg.desktopUser = desktopUser;
    return true;
#else
    Q_UNUSED(cfg); Q_UNUSED(desktopUser);
    if (log) *log += QStringLiteral("Bientot disponible sur ce systeme.\n");
    return false;
#endif
}

} // namespace streaming

#endif // !Q_OS_WIN

// ---------- appairage automatique ----------

PairingApprover::PairingApprover(QString user, QString password, int apiPort, QObject *parent)
    : QObject(parent), m_user(std::move(user)), m_password(std::move(password)), m_apiPort(apiPort)
{
    m_nam.setTransferTimeout(30000);
}

QNetworkRequest PairingApprover::request(const QString &path) const
{
    QNetworkRequest req(QUrl(QStringLiteral("https://127.0.0.1:%1%2").arg(m_apiPort).arg(path)));
#ifndef Q_OS_WIN
    req.setRawHeader("Authorization", "Basic " + (m_user + QLatin1Char(':') + m_password).toUtf8().toBase64());
#endif
    // Windows (Apollo) : cookie de session obtenu par /api/login, garde par m_nam
    // certificat auto-signe de Sunshine : connexion locale uniquement (127.0.0.1)
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    req.setSslConfiguration(ssl);
    return req;
}

void PairingApprover::approve(const QString &pin, const QString &clientName, int timeoutMs,
                              std::function<void(bool, const QString &)> done)
{
    if (m_user.isEmpty()) {
        done(false, QStringLiteral("moteur de streaming non configure sur cet hote"));
        return;
    }
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
    withLogin([=, this](bool ok) {
        if (!ok) {
            done(false, QStringLiteral("identifiants du moteur refuses"));
            return;
        }
        poll(pin, clientName, deadline, done);
    });
}

void PairingApprover::closeRunningApp(std::function<void()> done)
{
    if (m_user.isEmpty()) {
        done();
        return;
    }
    withLogin([this, done](bool) {
        QNetworkRequest req = request(QStringLiteral("/api/apps/close"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(5000);
        QNetworkReply *reply = m_nam.post(req, QByteArrayLiteral("{}"));
        connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
                log::warn(QStringLiteral("Moteur (port %1) : fermeture de la session impossible : %2")
                              .arg(m_apiPort).arg(reply->errorString()));
            done();
        });
    });
}

void PairingApprover::withLogin(std::function<void(bool)> next)
{
#ifdef Q_OS_WIN
    // Apollo : l'API locale demande une session (cookie « auth ») ouverte par /api/login
    QNetworkRequest req = request(QStringLiteral("/api/login"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setTransferTimeout(5000);
    const QJsonObject body{{QStringLiteral("username"), m_user}, {QStringLiteral("password"), m_password}};
    QNetworkReply *reply = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, next]() {
        reply->deleteLater();
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (!ok)
            log::warn(QStringLiteral("Moteur : connexion a l'API locale refusee (%1)").arg(reply->errorString()));
        next(ok);
    });
#else
    next(true);   // Sunshine : identifiants envoyes a chaque requete
#endif
}

#ifdef Q_OS_WIN
// Apollo : un client tout juste appaire n'a que le droit de voir l'image. On lui donne le clavier,
// la souris, la manette, le presse-papiers, et l'ecran virtuel a sa definition a chaque connexion.
void PairingApprover::grantClient(const QString &clientName, std::function<void(bool)> done)
{
    QNetworkReply *reply = m_nam.get(request(QStringLiteral("/api/clients/list")));
    connect(reply, &QNetworkReply::finished, this, [=, this]() {
        reply->deleteLater();
        const QJsonArray certs = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("named_certs")).toArray();
        QString uuid;
        for (const auto &v : certs)   // le dernier du nom (le plus recent)
            if (v.toObject().value(QStringLiteral("name")).toString() == clientName.left(128))
                uuid = v.toObject().value(QStringLiteral("uuid")).toString();
        if (uuid.isEmpty()) {
            log::warn(QStringLiteral("Moteur : client \"%1\" introuvable apres l'appairage").arg(clientName));
            done(false);
            return;
        }
        constexpr quint32 inputs = 0x1Fu << 8;          // manette, tactile, stylet, souris, clavier
        constexpr quint32 clipboard = 0x3u << 16;       // presse-papiers dans les deux sens
        constexpr quint32 actions = 0x7u << 24;         // lister, voir, lancer
        const QJsonObject body{
            {QStringLiteral("uuid"), uuid},
            {QStringLiteral("name"), clientName.left(128)},
            {QStringLiteral("display_mode"), QString()},
            {QStringLiteral("perm"), static_cast<qint64>(inputs | clipboard | actions)},
            {QStringLiteral("enable_legacy_ordering"), true},
            {QStringLiteral("allow_client_commands"), false},
            {QStringLiteral("always_use_virtual_display"), true},
        };
        QNetworkRequest req = request(QStringLiteral("/api/clients/update"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        QNetworkReply *post = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(post, &QNetworkReply::finished, this, [post, done]() {
            post->deleteLater();
            done(QJsonDocument::fromJson(post->readAll()).object().value(QStringLiteral("status")).toBool());
        });
    });
}
#endif

void PairingApprover::poll(const QString &pin, const QString &clientName, qint64 deadline,
                           std::function<void(bool, const QString &)> done)
{
#ifdef Q_OS_WIN
    // Apollo : le PIN est envoye directement ; refuse tant que la demande du client n'est pas arrivee
    QNetworkRequest req = request(QStringLiteral("/api/pin"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QJsonObject body{{QStringLiteral("pin"), pin}, {QStringLiteral("name"), clientName.left(128)}};
    QNetworkReply *post = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(post, &QNetworkReply::finished, this, [=, this]() {
        post->deleteLater();
        const int code = post->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok = QJsonDocument::fromJson(post->readAll()).object().value(QStringLiteral("status")).toBool();
        if (ok) {
            grantClient(clientName, [done](bool granted) {
                if (!granted)
                    log::warn(QStringLiteral("Moteur : droits du client non mis a jour (clavier / souris)"));
                done(true, QStringLiteral("appaire"));
            });
            return;
        }
        if (QDateTime::currentMSecsSinceEpoch() > deadline) {
            done(false, code == 401 ? QStringLiteral("identifiants du moteur refuses")
                                    : QStringLiteral("aucune demande d'appairage recue"));
            return;
        }
        QTimer::singleShot(700, this, [=, this] { poll(pin, clientName, deadline, done); });
    });
#else
    QNetworkReply *reply = m_nam.get(request(QStringLiteral("/api/pin")));
    connect(reply, &QNetworkReply::finished, this, [=, this]() {
        reply->deleteLater();
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        const QJsonArray pend = doc.object().value(QStringLiteral("pairings")).toArray();

        // la demande du client : celle qui porte son nom, sinon la seule en attente
        QString pairingId;
        for (const auto &v : pend)
            if (v.toObject().value(QStringLiteral("name")).toString() == clientName)
                pairingId = v.toObject().value(QStringLiteral("id")).toString();
        if (pairingId.isEmpty() && pend.size() == 1)
            pairingId = pend.first().toObject().value(QStringLiteral("id")).toString();

        if (pairingId.isEmpty()) {
            if (QDateTime::currentMSecsSinceEpoch() > deadline) {
                const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                done(false, code == 401 ? QStringLiteral("identifiants Sunshine refuses")
                                        : QStringLiteral("aucune demande d'appairage recue"));
                return;
            }
            QTimer::singleShot(700, this, [=, this] { poll(pin, clientName, deadline, done); });
            return;
        }

        QNetworkRequest req = request(QStringLiteral("/api/pin"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        const QJsonObject body{{QStringLiteral("pairing_id"), pairingId}, {QStringLiteral("pin"), pin},
                               {QStringLiteral("name"), clientName.left(128)}};
        QNetworkReply *post = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(post, &QNetworkReply::finished, this, [=]() {
            post->deleteLater();
            const bool ok = QJsonDocument::fromJson(post->readAll()).object().value(QStringLiteral("status")).toBool();
            done(ok, ok ? QStringLiteral("appaire") : QStringLiteral("PIN refuse par Sunshine"));
        });
    });
#endif
}

} // namespace ardenlink
