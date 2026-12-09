// ARDENLINK - Luigi Laplace - GPLv3
#include "Config.h"
#include "Version.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace ardenlink {

static QString envOr(const char *name, const QString &fallback)
{
    const QString v = qEnvironmentVariable(name);
    return v.isEmpty() ? fallback : v;
}

QJsonObject readJson(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.exists())
        return {};
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Lecture impossible de %1 : %2").arg(path, f.errorString());
        return {};
    }
    QJsonParseError pe{};
    const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("JSON invalide dans %1 : %2").arg(path, pe.errorString());
        return {};
    }
    return doc.object();
}

bool writePrivateJson(const QString &path, const QJsonObject &obj, QString *error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Ecriture impossible de %1 : %2").arg(path, f.errorString());
        return false;
    }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = QStringLiteral("Ecriture impossible de %1 : %2").arg(path, f.errorString());
        return false;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

// ---------- agent ----------

QString AgentConfig::defaultPath()
{
#ifdef Q_OS_WIN
    const QString base = envOr("PROGRAMDATA", QStringLiteral("C:/ProgramData"));
    return envOr("ARDENLINK_AGENT_CONFIG", base + QStringLiteral("/ARDENLINK/agent.json"));
#else
    return envOr("ARDENLINK_AGENT_CONFIG", QStringLiteral("/etc/ardenlink/agent.json"));
#endif
}

AgentConfig AgentConfig::load(const QString &path, QString *error)
{
    const auto o = readJson(path, error);
    AgentConfig c;
    c.server = o.value(QStringLiteral("server")).toString(QString::fromUtf8(kDefaultServer));
    c.deviceId = o.value(QStringLiteral("device_id")).toString();
    c.hostToken = o.value(QStringLiteral("host_token")).toString();
    c.name = o.value(QStringLiteral("name")).toString();
    c.desktopUser = o.value(QStringLiteral("desktop_user")).toString();
    c.streamUser = o.value(QStringLiteral("stream_user")).toString();
    c.streamPassword = o.value(QStringLiteral("stream_password")).toString();
    return c;
}

bool AgentConfig::save(const QString &path, QString *error) const
{
    QJsonObject o;
    o[QStringLiteral("server")] = server;
    o[QStringLiteral("device_id")] = deviceId;
    o[QStringLiteral("host_token")] = hostToken;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("desktop_user")] = desktopUser;
    o[QStringLiteral("stream_user")] = streamUser;
    o[QStringLiteral("stream_password")] = streamPassword;
    return writePrivateJson(path, o, error);
}

QString AgentConfig::publicPath(const QString &configPath)
{
    const QFileInfo fi(configPath);
    return fi.absolutePath() + QStringLiteral("/agent.pub.json");
}

bool AgentConfig::savePublic(const QString &configPath, QString *error) const
{
    QJsonObject o;
    o[QStringLiteral("server")] = server;
    o[QStringLiteral("device_id")] = deviceId;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("streaming_configured")] = !streamUser.isEmpty();
    const QString path = publicPath(configPath);
    if (!writePrivateJson(path, o, error))
        return false;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                QFileDevice::ReadGroup | QFileDevice::ReadOther);
    return true;
}

AgentConfig AgentConfig::loadPublic(const QString &configPath)
{
    const auto o = readJson(publicPath(configPath), nullptr);
    AgentConfig c;
    c.server = o.value(QStringLiteral("server")).toString();
    c.deviceId = o.value(QStringLiteral("device_id")).toString();
    c.name = o.value(QStringLiteral("name")).toString();
    if (o.value(QStringLiteral("streaming_configured")).toBool())
        c.streamUser = QStringLiteral("(configure)");   // marqueur uniquement : le vrai identifiant reste prive
    return c;
}

// ---------- client ----------

QString ClientConfig::defaultPath()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return envOr("ARDENLINK_CLIENT_CONFIG", base + QStringLiteral("/ardenlink/client.json"));
}

ClientConfig ClientConfig::load(const QString &path, QString *error)
{
    const auto o = readJson(path, error);
    ClientConfig c;
    c.server = o.value(QStringLiteral("server")).toString(QString::fromUtf8(kDefaultServer));
    c.email = o.value(QStringLiteral("email")).toString();
    c.clientToken = o.value(QStringLiteral("client_token")).toString();
    return c;
}

bool ClientConfig::save(const QString &path, QString *error) const
{
    QJsonObject o;
    o[QStringLiteral("server")] = server;
    o[QStringLiteral("email")] = email;
    o[QStringLiteral("client_token")] = clientToken;
    return writePrivateJson(path, o, error);
}

} // namespace ardenlink
