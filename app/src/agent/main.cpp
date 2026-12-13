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
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSysInfo>

#ifndef Q_OS_WIN
#  include <csignal>
#  include <unistd.h>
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
    QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("try-restart"), QStringLiteral("ardenlinkd")});
    console::print(QStringLiteral("Moteur de streaming pret."));
    return 0;
}

// « PC dédié à l'hébergement » : on | off | status
static int cmdDedicated(const QString &cfgPath, const QString &action)
{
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
    p.addOptions({optName, optServer, optConfig});
    p.process(app);

    const QString cmd = p.positionalArguments().value(0, QStringLiteral("run"));
    const QString cfgPath = p.value(optConfig);

    if (cmd == QLatin1String("run"))
        return cmdRun(app, cfgPath);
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
