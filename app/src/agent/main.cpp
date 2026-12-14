// ARDENLINK - Luigi Laplace - GPLv3
//
// ardenlinkd : agent hote ARDENLINK.
//
//   ardenlinkd enroll [--name NOM] [--server URL]   inscrit ce PC sur ton compte (une seule fois)
//   ardenlinkd run                                   fait tourner l'agent (utilise par le service)
//   ardenlinkd status                                etat de l'inscription et du serveur
//   ardenlinkd info                                  capacites detectees (GPU, encodeurs, adresses)
//   ardenlinkd install    (root, JSON sur stdin)     utilise par l'appli : ecrit la config et active le service
//   ardenlinkd uninstall  (root)                     utilise par l'appli : arrete le service et efface la config
//   ardenlinkd setup-streaming (root)                installe / configure le moteur de streaming (Sunshine)

#include "Agent.h"
#include "Api.h"
#include "Config.h"
#include "Console.h"
#include "Dedicated.h"
#include "HostInfo.h"
#include "Log.h"
#include "Streaming.h"
#include "Version.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTextStream>
#include <QThread>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSysInfo>

#ifndef Q_OS_WIN
#  include <csignal>
#  include <unistd.h>
#else
#  include <QMetaObject>
#  include <thread>
#  include <windows.h>
#endif

using namespace ardenlink;

static int cmdInfo()
{
    const HostInfo h = HostInfo::detect();
    console::print(QString::fromUtf8(QJsonDocument(h.toJson()).toJson(QJsonDocument::Indented)));
    console::print(QStringLiteral("Resume GPU : %1").arg(h.gpuSummary()));
    return 0;
}

static int cmdStatus(const QString &cfgPath)
{
    QString err;
    const AgentConfig cfg = AgentConfig::load(cfgPath, &err);
    if (!err.isEmpty()) {
        console::print(err);
        return 1;
    }
    console::print(QStringLiteral("Configuration : %1").arg(cfgPath));
    console::print(QStringLiteral("Serveur       : %1").arg(cfg.server));
    if (!cfg.isEnrolled()) {
        console::print(QStringLiteral("Ce PC n'est pas inscrit. Lance : sudo ardenlinkd enroll"));
        return 1;
    }
    console::print(QStringLiteral("PC            : %1 (%2)").arg(cfg.name, cfg.deviceId));
    Api api(cfg.server);
    const auto r = api.health();
    console::print(r.ok() ? QStringLiteral("Serveur       : joignable (version %1)").arg(r.body.value(QStringLiteral("version")).toString())
                          : QStringLiteral("Serveur       : %1").arg(r.error));
    return r.ok() ? 0 : 1;
}

static int cmdEnroll(const QString &cfgPath, QString name, QString server)
{
    QString err;
    AgentConfig cfg = AgentConfig::load(cfgPath, &err);
    if (!err.isEmpty()) {
        console::print(err);
        return 1;
    }
    if (!server.isEmpty())
        cfg.server = server;
    if (cfg.isEnrolled()) {
        const QString a = console::prompt(QStringLiteral("Ce PC est deja inscrit sous le nom \"%1\". Le reinscrire ? [o/N] ").arg(cfg.name));
        if (!a.startsWith(QLatin1Char('o'), Qt::CaseInsensitive))
            return 0;
    }

    // Verifie qu'on pourra ecrire la configuration AVANT de creer quoi que ce soit sur le serveur.
    {
        const QFileInfo fi(cfgPath);
        const QFileInfo dir(fi.absolutePath());
        const bool writable = fi.exists() ? fi.isWritable() : (!dir.exists() || dir.isWritable());
        if (!writable) {
            console::print(QStringLiteral("Impossible d'ecrire %1. Lance la commande avec sudo.").arg(cfgPath));
            return 1;
        }
    }

    const HostInfo info = HostInfo::detect();
    if (name.isEmpty()) {
        const QString def = info.hostname;
        name = console::prompt(QStringLiteral("Nom de ce PC [%1] : ").arg(def));
        if (name.isEmpty())
            name = def;
    }

    Api api(cfg.server);
    const auto h = api.health();
    if (!h.ok()) {
        console::print(QStringLiteral("Serveur %1 : %2").arg(cfg.server, h.error));
        return 1;
    }

    const QString email = console::prompt(QStringLiteral("E-mail du compte ARDENLINK : "));
    const QString password = console::promptHidden(QStringLiteral("Mot de passe : "));
    auto r = api.login(email, password, QStringLiteral("inscription de %1").arg(name));
    if (!r.ok()) {
        console::print(QStringLiteral("Connexion refusee : %1").arg(r.error));
        return 1;
    }

    r = api.enroll(name, info.os, info.gpuSummary());
    if (!r.ok()) {
        console::print(QStringLiteral("Inscription refusee : %1").arg(r.error));
        api.logout();
        return 1;
    }
    cfg.deviceId = r.body.value(QStringLiteral("device_id")).toString();
    cfg.hostToken = r.body.value(QStringLiteral("host_token")).toString();
    cfg.name = name;
    api.logout();   // le jeton client ne sert qu'a l'inscription ; l'agent n'utilise que le jeton du PC

    if (!cfg.save(cfgPath, &err) || !cfg.savePublic(cfgPath, &err)) {
        console::print(err);
        return 1;
    }
    console::print(QStringLiteral("PC \"%1\" inscrit sur le compte. Configuration : %2").arg(name, cfgPath));
    console::print(QStringLiteral("Demarre le service : sudo systemctl enable --now ardenlinkd"));
    return 0;
}

// ---------- installation du service (appelee par l'appli via pkexec, sans terminal) ----------

static bool isRoot()
{
#ifdef Q_OS_WIN
    return true;   // l'elevation est geree par l'appli (UAC)
#else
    return geteuid() == 0;
#endif
}

static int systemctl(const QStringList &args)
{
    QProcess p;
    p.start(QStringLiteral("systemctl"), args);
    if (!p.waitForFinished(30000))
        return -1;
    return p.exitCode();
}

#ifdef Q_OS_WIN
static constexpr const wchar_t *kServiceName = L"ARDENLINK";

static QString scExe()
{
    return QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"))) +
           QStringLiteral("/System32/sc.exe");
}

static int sc(const QStringList &args, QString *out = nullptr)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(scExe(), args);
    if (!p.waitForFinished(60000))
        return -1;
    if (out)
        *out = QString::fromLocal8Bit(p.readAll());
    return p.exitCode();
}

// Le fichier de configuration (jeton de l'hote, identifiants du moteur) n'est lisible que par
// le système et les administrateurs ; le fichier public (nom, identifiant du PC) reste lisible.
static void restrictConfig(const QString &cfgPath)
{
    QProcess::execute(QStringLiteral("icacls"), {QDir::toNativeSeparators(cfgPath), QStringLiteral("/inheritance:r"),
                                                 QStringLiteral("/grant:r"), QStringLiteral("*S-1-5-18:F"),
                                                 QStringLiteral("/grant:r"), QStringLiteral("*S-1-5-32-544:F")});
}

static bool restartService(QString *out)
{
    sc({QStringLiteral("stop"), QStringLiteral("ARDENLINK")});
    for (int i = 0; i < 20; ++i) {   // attend l'arret (le service garde son fichier ouvert)
        QString q;
        sc({QStringLiteral("query"), QStringLiteral("ARDENLINK")}, &q);
        if (!q.contains(QLatin1String("STOP_PENDING")) && !q.contains(QLatin1String("RUNNING")))
            break;
        QThread::msleep(500);
    }
    return sc({QStringLiteral("start"), QStringLiteral("ARDENLINK")}, out) == 0;
}

// Données d'inscription : fichier écrit par l'appli dans le dossier temporaire de l'utilisateur
// (lu puis effacé : jamais en argument, visible dans la liste des processus)
static QByteArray readPayload(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = f.readAll();
    f.close();
    QFile::remove(path);
    return raw;
}

static QString g_payloadPath;
#endif

static int cmdInstall(const QString &cfgPath)
{
#ifdef Q_OS_LINUX
    if (!isRoot()) {
        console::print(QStringLiteral("install doit etre lance en root (l'appli passe par pkexec)."));
        return 1;
    }
    // Donnees d'inscription fournies par l'appli sur l'entree standard (jamais en argument : visibles par ps).
    QTextStream in(stdin);
    const QByteArray raw = in.readAll().toUtf8();
    const auto doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        console::print(QStringLiteral("JSON d'installation invalide"));
        return 1;
    }
    const auto o = doc.object();
    AgentConfig cfg;
    cfg.server = o.value(QStringLiteral("server")).toString();
    cfg.deviceId = o.value(QStringLiteral("device_id")).toString();
    cfg.hostToken = o.value(QStringLiteral("host_token")).toString();
    cfg.name = o.value(QStringLiteral("name")).toString();
    if (!cfg.isEnrolled() || !cfg.hostToken.startsWith(QLatin1String("alh_")) ||
        !cfg.server.startsWith(QLatin1String("http"))) {
        console::print(QStringLiteral("Donnees d'installation incompletes"));
        return 1;
    }
    // Moteur de streaming (Sunshine) : installe et configure dans la session de l'utilisateur.
    // Un echec ici n'empeche pas l'hebergement : il pourra etre relance depuis l'appli.
    {
        const AgentConfig old = AgentConfig::load(cfgPath);
        cfg.streamUser = old.streamUser;
        cfg.streamPassword = old.streamPassword;
        QString slog;
        if (!streaming::setup(cfg, streaming::pkexecUser(), &slog))
            console::print(QStringLiteral("Moteur de streaming non configure :\n%1").arg(slog.right(1500)));
    }

    QString err;
    if (!cfg.save(cfgPath, &err) || !cfg.savePublic(cfgPath, &err)) {
        console::print(err);
        return 1;
    }

    // Service systemd. Si le paquet installe deja son service (/usr/lib/systemd/system), on l'utilise tel quel :
    // un service propre dans /etc pointant sur un binaire qui peut disparaitre (compilation locale) est a eviter.
    const QString unitPath = QStringLiteral("/etc/systemd/system/ardenlinkd.service");
    const bool packaged = QFile::exists(QStringLiteral("/usr/lib/systemd/system/ardenlinkd.service")) ||
                          QFile::exists(QStringLiteral("/usr/local/lib/systemd/system/ardenlinkd.service"));
    if (packaged) {
        QFile::remove(unitPath);   // ancien service ecrit par une version precedente
    } else {
        QFile unit(unitPath);
        if (!unit.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            console::print(QStringLiteral("Ecriture impossible de %1").arg(unitPath));
            return 1;
        }
        QTextStream u(&unit);
        u << "[Unit]\n"
             "Description=ARDENLINK - agent hote (Luigi Laplace)\n"
             "After=network-online.target\n"
             "Wants=network-online.target\n\n"
             "[Service]\n"
             "Type=simple\n"
             "ExecStart=" << QCoreApplication::applicationFilePath() << " run\n"
             "Restart=always\n"
             "RestartSec=5\n"
             "NoNewPrivileges=true\n"
             "PrivateTmp=true\n"
             "ProtectSystem=full\n\n"
             "[Install]\n"
             "WantedBy=multi-user.target\n";
        u.flush();
        unit.close();
    }

    systemctl({QStringLiteral("daemon-reload")});
    if (systemctl({QStringLiteral("enable"), QStringLiteral("ardenlinkd")}) != 0 ||
        systemctl({QStringLiteral("restart"), QStringLiteral("ardenlinkd")}) != 0) {
        console::print(QStringLiteral("Le service n'a pas pu etre demarre (voir : journalctl -u ardenlinkd)"));
        return 1;
    }
    console::print(QStringLiteral("PC \"%1\" heberge, service actif.").arg(cfg.name));
    return 0;
#elif defined(Q_OS_WIN)
    const auto doc = QJsonDocument::fromJson(readPayload(g_payloadPath));
    if (!doc.isObject()) {
        console::print(QStringLiteral("Donnees d'installation illisibles"));
        return 1;
    }
    const auto o = doc.object();
    AgentConfig cfg;
    cfg.server = o.value(QStringLiteral("server")).toString();
    cfg.deviceId = o.value(QStringLiteral("device_id")).toString();
    cfg.hostToken = o.value(QStringLiteral("host_token")).toString();
    cfg.name = o.value(QStringLiteral("name")).toString();
    if (!cfg.isEnrolled() || !cfg.hostToken.startsWith(QLatin1String("alh_")) ||
        !cfg.server.startsWith(QLatin1String("http"))) {
        console::print(QStringLiteral("Donnees d'installation incompletes"));
        return 1;
    }
    QDir().mkpath(QFileInfo(cfgPath).absolutePath());
    {
        const AgentConfig old = AgentConfig::load(cfgPath);
        cfg.streamUser = old.streamUser;
        cfg.streamPassword = old.streamPassword;
        QString slog;
        if (!streaming::setup(cfg, streaming::pkexecUser(), &slog))
            console::print(QStringLiteral("Moteur de streaming non configure :\n%1").arg(slog.right(1500)));
    }
    QString err;
    if (!cfg.save(cfgPath, &err) || !cfg.savePublic(cfgPath, &err)) {
        console::print(err);
        return 1;
    }
    restrictConfig(cfgPath);

    // Service Windows : démarre avec le PC (compte système), redémarre s'il s'arrête
    const QString bin = QStringLiteral("\"%1\" service").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    QString out;
    if (sc({QStringLiteral("query"), QStringLiteral("ARDENLINK")}) == 0)
        sc({QStringLiteral("config"), QStringLiteral("ARDENLINK"), QStringLiteral("binPath="), bin,
            QStringLiteral("start="), QStringLiteral("auto")}, &out);
    else if (sc({QStringLiteral("create"), QStringLiteral("ARDENLINK"), QStringLiteral("binPath="), bin,
                 QStringLiteral("start="), QStringLiteral("auto"), QStringLiteral("DisplayName="), QStringLiteral("ARDENLINK")}, &out) != 0) {
        console::print(QStringLiteral("Creation du service impossible : %1").arg(out.trimmed()));
        return 1;
    }
    sc({QStringLiteral("description"), QStringLiteral("ARDENLINK"), QStringLiteral("ARDENLINK - acces a distance a ce PC (Luigi Laplace)")});
    sc({QStringLiteral("failure"), QStringLiteral("ARDENLINK"), QStringLiteral("reset="), QStringLiteral("86400"),
        QStringLiteral("actions="), QStringLiteral("restart/5000/restart/5000/restart/30000")});
    if (!restartService(&out)) {
        console::print(QStringLiteral("Le service n'a pas pu etre demarre : %1").arg(out.trimmed()));
        return 1;
    }
    console::print(QStringLiteral("PC \"%1\" heberge, service actif.").arg(cfg.name));
    return 0;
#else
    Q_UNUSED(cfgPath);
    console::print(QStringLiteral("Installation du service : bientot disponible sur ce systeme."));
    return 1;
#endif
}

static int cmdUninstall(const QString &cfgPath)
{
#ifdef Q_OS_LINUX
    if (!isRoot()) {
        console::print(QStringLiteral("uninstall doit etre lance en root (l'appli passe par pkexec)."));
        return 1;
    }
    systemctl({QStringLiteral("disable"), QStringLiteral("--now"), QStringLiteral("ardenlinkd")});
    QFile::remove(QStringLiteral("/etc/systemd/system/ardenlinkd.service"));
    systemctl({QStringLiteral("daemon-reload")});
    QFile::remove(cfgPath);
    QFile::remove(AgentConfig::publicPath(cfgPath));
    console::print(QStringLiteral("Hebergement desactive sur ce PC."));
    return 0;
#elif defined(Q_OS_WIN)
    sc({QStringLiteral("stop"), QStringLiteral("ARDENLINK")});
    QThread::msleep(1500);
    sc({QStringLiteral("delete"), QStringLiteral("ARDENLINK")});
    // le moteur reste installé (pilotes), mais ne démarre plus avec Windows
    sc({QStringLiteral("stop"), QStringLiteral("ApolloService")});
    sc({QStringLiteral("config"), QStringLiteral("ApolloService"), QStringLiteral("start="), QStringLiteral("demand")});
    QFile::remove(cfgPath);
    QFile::remove(AgentConfig::publicPath(cfgPath));
    console::print(QStringLiteral("Hebergement desactive sur ce PC."));
    return 0;
#else
    Q_UNUSED(cfgPath);
    console::print(QStringLiteral("Bientot disponible sur ce systeme."));
    return 1;
#endif
}

static int cmdSetupStreaming(const QString &cfgPath)
{
    if (!isRoot()) {
        console::print(QStringLiteral("setup-streaming doit etre lance en root (l'appli passe par pkexec)."));
        return 1;
    }
    QString err;
    AgentConfig cfg = AgentConfig::load(cfgPath, &err);
    if (!cfg.isEnrolled()) {
        console::print(QStringLiteral("Ce PC n'est pas encore heberge."));
        return 1;
    }
    QString user = streaming::pkexecUser();
    if (user.isEmpty())
        user = cfg.desktopUser;
    QString slog;
    if (!streaming::setup(cfg, user, &slog)) {
        console::print(slog.right(3000));
        return 1;
    }
    if (!cfg.save(cfgPath, &err) || !cfg.savePublic(cfgPath, &err)) {
        console::print(err);
        return 1;
    }
#ifdef Q_OS_WIN
    restrictConfig(cfgPath);
    restartService(nullptr);
#else
    QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("try-restart"), QStringLiteral("ardenlinkd")});
#endif
    console::print(QStringLiteral("Moteur de streaming pret."));
    return 0;
}

// « PC dédié à l'hébergement » : on | off | status
static int cmdDedicated(const QString &cfgPath, const QString &action)
{
#ifdef Q_OS_WIN
    Q_UNUSED(cfgPath);
    console::print(action == QLatin1String("status") ? QStringLiteral("off") : QStringLiteral("Non disponible sous Windows (l'ecran virtuel suit le client)."));
    return action == QLatin1String("status") ? 0 : 1;
#endif
    if (action == QLatin1String("status")) {
        console::print(dedicated::isEnabled() ? QStringLiteral("on") : QStringLiteral("off"));
        return 0;
    }
    if (!isRoot()) {
        console::print(QStringLiteral("dedicated doit etre lance en root (l'appli passe par pkexec)."));
        return 1;
    }
    QString err;
    const AgentConfig cfg = AgentConfig::load(cfgPath, &err);
    QString user = streaming::pkexecUser();
    if (user.isEmpty())
        user = cfg.desktopUser;
    QString dlog;
    bool reboot = false;
    bool ok;
    if (action == QLatin1String("on"))
        ok = dedicated::enable(user, &dlog, &reboot);
    else if (action == QLatin1String("off"))
        ok = dedicated::disable(user, &dlog, &reboot);
    else {
        console::print(QStringLiteral("Usage : ardenlinkd dedicated on|off|status"));
        return 1;
    }
    if (!dlog.trimmed().isEmpty())
        console::print(dlog.trimmed().right(3000));
    if (reboot)
        console::print(QStringLiteral("REDEMARRAGE"));
    return ok ? 0 : 1;
}

static int cmdRun(QCoreApplication &app, const QString &cfgPath)
{
    QString err;
    const AgentConfig cfg = AgentConfig::load(cfgPath, &err);
    if (!err.isEmpty()) {
        log::error(err);
        return 1;
    }
    if (!cfg.isEnrolled()) {
        log::error(QStringLiteral("Ce PC n'est pas inscrit. Lance : sudo ardenlinkd enroll"));
        return 1;
    }
    log::info(QStringLiteral("ARDENLINK agent %1").arg(QString::fromUtf8(kVersion)));

#ifndef Q_OS_WIN
    // arret propre sur SIGTERM (systemctl stop) et SIGINT (Ctrl+C)
    for (int s : {SIGTERM, SIGINT})
        std::signal(s, [](int) { QCoreApplication::quit(); });
#endif

    Agent agent(cfg);
    QObject::connect(&agent, &Agent::finished, &app, [&app](int code) { app.exit(code); });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &agent, &Agent::stop);
    agent.start();
    const int rc = app.exec();
    log::info(QStringLiteral("Agent arrete"));
    return rc;
}

#ifdef Q_OS_WIN
// ---------- service Windows ----------
// Le gestionnaire de services est servi par un fil à part ; l'agent (Qt) tourne dans le fil principal.
static SERVICE_STATUS_HANDLE g_svc = nullptr;

static void reportService(DWORD state, DWORD exitCode = 0)
{
    if (!g_svc)
        return;
    SERVICE_STATUS st{};
    st.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    st.dwCurrentState = state;
    st.dwControlsAccepted = state == SERVICE_RUNNING ? (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN) : 0;
    st.dwWin32ExitCode = exitCode ? ERROR_SERVICE_SPECIFIC_ERROR : NO_ERROR;
    st.dwServiceSpecificExitCode = exitCode;
    st.dwWaitHint = state == SERVICE_STOP_PENDING ? 10000 : 0;
    SetServiceStatus(g_svc, &st);
}

static DWORD WINAPI serviceControl(DWORD control, DWORD, LPVOID, LPVOID)
{
    if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) {
        reportService(SERVICE_STOP_PENDING);
        QMetaObject::invokeMethod(QCoreApplication::instance(), "quit", Qt::QueuedConnection);
        return NO_ERROR;
    }
    return control == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED;
}

static void WINAPI serviceMain(DWORD, LPWSTR *)
{
    g_svc = RegisterServiceCtrlHandlerExW(kServiceName, serviceControl, nullptr);
    reportService(SERVICE_RUNNING);
}

static int runService(QCoreApplication &app, const QString &cfgPath)
{
    log::setFile(QFileInfo(cfgPath).absolutePath() + QStringLiteral("/agent.log"));
    std::thread dispatcher([] {
        SERVICE_TABLE_ENTRYW table[] = {{const_cast<LPWSTR>(kServiceName), serviceMain}, {nullptr, nullptr}};
        if (!StartServiceCtrlDispatcherW(table))
            log::error(QStringLiteral("Lancement hors du gestionnaire de services (erreur %1)").arg(GetLastError()));
    });
    const int rc = cmdRun(app, cfgPath);
    reportService(SERVICE_STOPPED, static_cast<DWORD>(rc));
    if (!g_svc) {
        // pas lancé par le gestionnaire de services : le fil s'est déjà arrêté
    }
    dispatcher.join();
    return rc;
}
#endif

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("ardenlinkd"));
    QCoreApplication::setApplicationVersion(QString::fromUtf8(kVersion));

    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("ARDENLINK - agent hote (Luigi Laplace)"));
    p.addHelpOption();
    p.addVersionOption();
    p.addPositionalArgument(QStringLiteral("commande"), QStringLiteral("enroll | run | status | info | install | uninstall | setup-streaming  (defaut : run)"));
    QCommandLineOption optName(QStringLiteral("name"), QStringLiteral("Nom du PC sur le compte."), QStringLiteral("nom"));
    QCommandLineOption optServer(QStringLiteral("server"), QStringLiteral("Adresse du serveur ARDENLINK."), QStringLiteral("url"));
    QCommandLineOption optConfig(QStringLiteral("config"), QStringLiteral("Fichier de configuration."), QStringLiteral("fichier"),
                                 AgentConfig::defaultPath());
    QCommandLineOption optPayload(QStringLiteral("payload"), QStringLiteral("Fichier des donnees d'installation (appli, Windows)."), QStringLiteral("fichier"));
    QCommandLineOption optOutput(QStringLiteral("output"), QStringLiteral("Fichier de sortie des messages (appli, Windows)."), QStringLiteral("fichier"));
    p.addOptions({optName, optServer, optConfig, optPayload, optOutput});
    p.process(app);
    if (p.isSet(optOutput))
        console::setOutputFile(p.value(optOutput));
#ifdef Q_OS_WIN
    g_payloadPath = p.value(optPayload);
#endif

    const QString cmd = p.positionalArguments().value(0, QStringLiteral("run"));
    const QString cfgPath = p.value(optConfig);

    if (cmd == QLatin1String("run"))
        return cmdRun(app, cfgPath);
#ifdef Q_OS_WIN
    if (cmd == QLatin1String("service"))
        return runService(app, cfgPath);
#endif
    if (cmd == QLatin1String("enroll"))
        return cmdEnroll(cfgPath, p.value(optName), p.value(optServer));
    if (cmd == QLatin1String("status"))
        return cmdStatus(cfgPath);
    if (cmd == QLatin1String("info"))
        return cmdInfo();
    if (cmd == QLatin1String("install"))
        return cmdInstall(cfgPath);
    if (cmd == QLatin1String("uninstall"))
        return cmdUninstall(cfgPath);
    if (cmd == QLatin1String("setup-streaming"))
        return cmdSetupStreaming(cfgPath);
    if (cmd == QLatin1String("dedicated"))
        return cmdDedicated(cfgPath, p.positionalArguments().value(1, QStringLiteral("status")));

    console::print(QStringLiteral("Commande inconnue : %1").arg(cmd));
    p.showHelp(1);
}
