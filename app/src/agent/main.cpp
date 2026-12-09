// ARDENLINK - Luigi Laplace - GPLv3
//
// ardenlinkd : agent hote ARDENLINK.
//
//   ardenlinkd enroll [--name NOM] [--server URL]   inscrit ce PC sur ton compte (une seule fois)
//   ardenlinkd run                                   fait tourner l'agent (utilise par le service)
//   ardenlinkd status                                etat de l'inscription et du serveur
//   ardenlinkd info                                  capacites detectees (GPU, encodeurs, adresses)

#include "Agent.h"
#include "Api.h"
#include "Config.h"
#include "Console.h"
#include "HostInfo.h"
#include "Log.h"
#include "Version.h"

#include <QCommandLineParser>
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

    if (!cfg.save(cfgPath, &err)) {
        console::print(err);
        return 1;
    }
    console::print(QStringLiteral("PC \"%1\" inscrit sur le compte. Configuration : %2").arg(name, cfgPath));
    console::print(QStringLiteral("Demarre le service : sudo systemctl enable --now ardenlinkd"));
    return 0;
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
    p.addPositionalArgument(QStringLiteral("commande"), QStringLiteral("enroll | run | status | info  (defaut : run)"));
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

    console::print(QStringLiteral("Commande inconnue : %1").arg(cmd));
    p.showHelp(1);
}
