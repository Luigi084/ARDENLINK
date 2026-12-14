// ARDENLINK - Luigi Laplace - GPLv3
#include "HostSetup.h"
#include "Api.h"
#include "Config.h"
#include "HostInfo.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#  include <QDir>
#  include <QFile>
#  include <QRandomGenerator>
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace ardenlink::host {

static QString agentBinary()
{
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ardenlinkd.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ardenlinkd");
#endif
}

#ifdef Q_OS_WIN
// Windows : l'agent est lancé en administrateur (demande UAC). Pas de console à lire : les données
// d'inscription passent par un fichier du dossier temporaire de l'utilisateur (effacé par l'agent),
// les messages de l'agent reviennent par un autre fichier. L'appli reste réactive pendant l'attente.
static int runElevatedWin(const QStringList &args, const QByteArray &payload, QString *output, int timeoutMs)
{
    const QString tag = QString::number(QRandomGenerator::system()->generate64(), 16);
    const QString outFile = QDir::tempPath() + QStringLiteral("/ardenlink-sortie-%1.txt").arg(tag);
    const QString payloadFile = QDir::tempPath() + QStringLiteral("/ardenlink-inscription-%1.json").arg(tag);
    QStringList full = args;
    full << QStringLiteral("--output") << QDir::toNativeSeparators(outFile);
    if (!payload.isEmpty()) {
        QFile f(payloadFile);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(payload) != payload.size()) {
            if (output) *output = QStringLiteral("Écriture impossible dans le dossier temporaire.");
            return -1;
        }
        f.close();
        full << QStringLiteral("--payload") << QDir::toNativeSeparators(payloadFile);
    }
    QString params;
    for (const QString &a : full)
        params += QLatin1Char('"') + QString(a).replace(QLatin1Char('"'), QStringLiteral("\\\"")) + QStringLiteral("\" ");
    const std::wstring file = QDir::toNativeSeparators(agentBinary()).toStdWString();
    const std::wstring par = params.trimmed().toStdWString();

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NO_CONSOLE;
    sei.lpVerb = L"runas";
    sei.lpFile = file.c_str();
    sei.lpParameters = par.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) {
        const DWORD err = GetLastError();
        QFile::remove(payloadFile);
        if (output) *output = QStringLiteral("Lancement de l'agent impossible (erreur %1).").arg(err);
        return err == ERROR_CANCELLED ? 126 : -1;
    }
    QElapsedTimer t;
    t.start();
    while (WaitForSingleObject(sei.hProcess, 50) == WAIT_TIMEOUT) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
        if (t.elapsed() > timeoutMs) {
            CloseHandle(sei.hProcess);
            if (output) *output = QStringLiteral("L'agent ne répond pas (délai dépassé).");
            return -1;
        }
    }
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    QFile::remove(payloadFile);   // normalement déjà effacé par l'agent
    QFile f(outFile);
    if (output && f.open(QIODevice::ReadOnly))
        *output = QString::fromUtf8(f.readAll()).trimmed();
    f.close();
    QFile::remove(outFile);
    return static_cast<int>(code);
}
#endif

// Lance l'agent en administrateur avec une fenêtre de mot de passe graphique.
// Retourne le code de sortie ; 126/127 = demande refusée ou annulée (pkexec).
static int runElevated(const QString &command, const QByteArray &stdinData, QString *output)
{
#ifdef Q_OS_WIN
    // l'installation du moteur (téléchargement, pilotes) peut prendre quelques minutes
    return runElevatedWin({command}, stdinData, output, 900000);
#endif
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
#elif !defined(Q_OS_WIN)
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
#elif defined(Q_OS_WIN)
    return runElevatedWin(args, {}, output, 900000);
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
#elif defined(Q_OS_WIN)
    s.supported = QFileInfo::exists(agentBinary());
    const AgentConfig pub = AgentConfig::loadPublic(AgentConfig::defaultPath());
    s.installed = !pub.deviceId.isEmpty();
    s.deviceId = pub.deviceId;
    s.name = pub.name;
    s.streaming = !pub.streamUser.isEmpty();
    QProcess p;
    p.start(QStringLiteral("sc.exe"), {QStringLiteral("query"), QStringLiteral("ARDENLINK")});
    s.active = p.waitForFinished(3000) && QString::fromLocal8Bit(p.readAll()).contains(QLatin1String("RUNNING"));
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
#ifdef Q_OS_WIN
    return false;   // Windows : l'écran virtuel suit le client, pas de réglage « PC dédié »
#endif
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
