// ARDENLINK - Luigi Laplace - GPLv3
#include "HostSetup.h"
#include "Api.h"
#include "Config.h"
#include "HostInfo.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

namespace ardenlink::host {

static QString agentBinary()
{
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ardenlinkd.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ardenlinkd");
#endif
}

// Lance l'agent en administrateur avec une fenêtre de mot de passe graphique.
// Retourne le code de sortie ; 126/127 = demande refusée ou annulée (pkexec).
static int runElevated(const QString &command, const QByteArray &stdinData, QString *output)
{
#ifdef Q_OS_LINUX
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("pkexec"), {agentBinary(), command});
    if (!p.waitForStarted(5000)) {
        if (output) *output = QStringLiteral("pkexec introuvable (paquet polkit).");
        return -1;
    }
    if (!stdinData.isEmpty())
        p.write(stdinData);
    p.closeWriteChannel();
    p.waitForFinished(120000);   // laisse le temps de taper le mot de passe
    if (output) *output = QString::fromUtf8(p.readAll()).trimmed();
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
#else
    Q_UNUSED(command); Q_UNUSED(stdinData);
    if (output) *output = QStringLiteral("Hébergement depuis l'appli : bientôt disponible sur ce système.");
    return -1;
#endif
}

// Variante à plusieurs arguments (ex. « dedicated on »).
static int runElevatedArgs(const QStringList &args, QString *output)
{
#ifdef Q_OS_LINUX
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("pkexec"), QStringList{agentBinary()} + args);
    if (!p.waitForStarted(5000)) {
        if (output) *output = QStringLiteral("pkexec introuvable (paquet polkit).");
        return -1;
    }
    p.closeWriteChannel();
    p.waitForFinished(900000);   // la reconstruction de l'image de démarrage peut prendre quelques minutes
    if (output) *output = QString::fromUtf8(p.readAll()).trimmed();
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
#else
    Q_UNUSED(args);
    if (output) *output = QStringLiteral("Disponible bientôt sur ce système.");
    return -1;
#endif
}

Status status()
{
    Status s;
#ifdef Q_OS_LINUX
    s.supported = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty() &&
                  QFileInfo::exists(agentBinary());
    const AgentConfig pub = AgentConfig::loadPublic(AgentConfig::defaultPath());
    s.installed = !pub.deviceId.isEmpty();
    s.deviceId = pub.deviceId;
    s.name = pub.name;
    s.streaming = !pub.streamUser.isEmpty();
    QProcess p;
    p.start(QStringLiteral("systemctl"), {QStringLiteral("is-active"), QStringLiteral("--quiet"), QStringLiteral("ardenlinkd")});
    s.active = p.waitForFinished(3000) && p.exitCode() == 0;
#endif
    return s;
}

bool enable(const QString &server, const QString &clientToken, const QString &name, QString *error)
{
    const HostInfo info = HostInfo::detect();
    Api api(server);
    api.setToken(clientToken);
    const ApiResult r = api.enroll(name, info.os, info.gpuSummary());
    if (!r.ok()) {
        if (error) *error = QStringLiteral("Inscription refusée par le serveur : %1").arg(r.error);
        return false;
    }
    const QString deviceId = r.body.value(QStringLiteral("device_id")).toString();
    const QJsonObject payload{
        {QStringLiteral("server"), server},
        {QStringLiteral("device_id"), deviceId},
        {QStringLiteral("host_token"), r.body.value(QStringLiteral("host_token")).toString()},
        {QStringLiteral("name"), name},
    };
    QString out;
    const int rc = runElevated(QStringLiteral("install"), QJsonDocument(payload).toJson(QJsonDocument::Compact), &out);
    if (rc != 0) {
        api.delSync(QStringLiteral("/devices/") + deviceId);   // pas de PC fantôme sur le compte
        if (error)
            *error = (rc == 126 || rc == 127) ? QStringLiteral("Autorisation administrateur annulée ou refusée.")
                                              : QStringLiteral("Installation du service impossible : %1").arg(out);
        return false;
    }
    return true;
}

bool disable(const QString &server, const QString &clientToken, QString *error)
{
    const Status s = status();
    QString out;
    const int rc = runElevated(QStringLiteral("uninstall"), {}, &out);
    if (rc != 0) {
        if (error)
            *error = (rc == 126 || rc == 127) ? QStringLiteral("Autorisation administrateur annulée ou refusée.")
                                              : QStringLiteral("Arrêt du service impossible : %1").arg(out);
        return false;
    }
    if (!s.deviceId.isEmpty()) {
        Api api(server);
        api.setToken(clientToken);
        api.delSync(QStringLiteral("/devices/") + s.deviceId);
    }
    return true;
}

bool setupStreaming(QString *error)
{
    QString out;
    const int rc = runElevated(QStringLiteral("setup-streaming"), {}, &out);
    if (rc != 0) {
        if (error)
            *error = (rc == 126 || rc == 127) ? QStringLiteral("Autorisation administrateur annulée ou refusée.")
                                              : QStringLiteral("Configuration du moteur de streaming impossible :\n%1").arg(out.right(1500));
        return false;
    }
    return true;
}

bool isDedicated()
{
    return QFileInfo::exists(QStringLiteral("/etc/ardenlink/dedie"));
}

bool setDedicated(bool on, bool *rebootNeeded, QString *error)
{
    QString out;
    const int rc = runElevatedArgs({QStringLiteral("dedicated"), on ? QStringLiteral("on") : QStringLiteral("off")}, &out);
    if (rebootNeeded)
        *rebootNeeded = out.contains(QLatin1String("REDEMARRAGE"));
    out.remove(QStringLiteral("REDEMARRAGE"));
    if (rc != 0) {
        if (error)
            *error = (rc == 126 || rc == 127) ? QStringLiteral("Autorisation administrateur annulée ou refusée.")
                                              : QStringLiteral("Réglage incomplet :\n%1").arg(out.trimmed().right(1500));
        return false;
    }
    if (error)
        *error = out.trimmed();   // remarques éventuelles (ex. gestionnaire de connexion non pris en charge)
    return true;
}

} // namespace ardenlink::host
