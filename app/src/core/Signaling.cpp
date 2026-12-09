// ARDENLINK - Luigi Laplace - GPLv3
#include "Signaling.h"
#include "Log.h"
#include "Version.h"

#include <QJsonDocument>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <algorithm>

namespace ardenlink {

static constexpr int kWatchdogMs = 70000;   // le serveur envoie un ping toutes les 25 s
static constexpr int kMaxBackoffMs = 60000;

Signaling::Signaling(QUrl url, QString token, QObject *parent)
    : QObject(parent), m_url(std::move(url)), m_token(std::move(token))
{
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, &Signaling::open);

    m_watchdog.setSingleShot(true);
    m_watchdog.setInterval(kWatchdogMs);
    connect(&m_watchdog, &QTimer::timeout, this, [this] {
        log::warn(QStringLiteral("Aucune nouvelle du serveur depuis 70 s, reconnexion"));
        m_ws.abort();
    });

    connect(&m_ws, &QWebSocket::connected, this, [this] {
        m_watchdog.start();
        QJsonObject auth{{QStringLiteral("type"), QStringLiteral("auth")}, {QStringLiteral("token"), m_token}};
        m_ws.sendTextMessage(QString::fromUtf8(QJsonDocument(auth).toJson(QJsonDocument::Compact)));
    });

    connect(&m_ws, &QWebSocket::textMessageReceived, this, &Signaling::onText);

    connect(&m_ws, &QWebSocket::disconnected, this, [this] {
        m_watchdog.stop();
        const bool wasReady = m_ready;
        m_ready = false;
        m_connId.clear();
        if (!m_running)
            return;   // arret volontaire : ni message ni reconnexion
        const auto code = m_ws.closeCode();
        // 4001 = remplace par une autre session, 4002 = jeton refuse, 4003 = PC retire du compte
        if (code == 4002 || code == 4003) {
            const QString why = code == 4002 ? QStringLiteral("jeton refuse par le serveur")
                                             : QStringLiteral("ce PC a ete retire du compte");
            m_running = false;
            emit fatal(why);
            return;
        }
        const QString reason = m_ws.closeReason().isEmpty() ? m_ws.errorString() : m_ws.closeReason();
        if (wasReady)
            emit disconnected(reason);
        scheduleReconnect();
    });
}

Signaling::~Signaling()
{
    stop();
}

void Signaling::start()
{
    m_running = true;
    m_backoffMs = 1000;
    open();
}

void Signaling::stop()
{
    m_running = false;
    m_reconnect.stop();
    m_watchdog.stop();
    m_ws.close();
}

void Signaling::open()
{
    if (!m_running)
        return;
    QNetworkRequest req(m_url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ARDENLINK/%1").arg(QString::fromUtf8(kVersion)));
    m_ws.open(req);
}

void Signaling::scheduleReconnect()
{
    if (!m_running)
        return;
    const int jitter = QRandomGenerator::global()->bounded(m_backoffMs / 4 + 1);
    const int delay = m_backoffMs + jitter;
    log::info(QStringLiteral("Nouvelle tentative de connexion dans %1 s").arg(delay / 1000.0, 0, 'f', 1));
    m_reconnect.start(delay);
    m_backoffMs = std::min(m_backoffMs * 2, kMaxBackoffMs);
}

bool Signaling::send(const QJsonObject &msg)
{
    if (m_ws.state() != QAbstractSocket::ConnectedState)
        return false;
    m_ws.sendTextMessage(QString::fromUtf8(QJsonDocument(msg).toJson(QJsonDocument::Compact)));
    return true;
}

bool Signaling::signal(const QString &to, const QString &session, const QJsonObject &payload)
{
    return send({{QStringLiteral("type"), QStringLiteral("signal")},
                 {QStringLiteral("to"), to},
                 {QStringLiteral("session"), session},
                 {QStringLiteral("payload"), payload}});
}

void Signaling::onText(const QString &text)
{
    m_watchdog.start();
    const auto doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isObject())
        return;
    const QJsonObject msg = doc.object();
    const QString type = msg.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("ping")) {
        send({{QStringLiteral("type"), QStringLiteral("pong")}, {QStringLiteral("t"), msg.value(QStringLiteral("t"))}});
        return;
    }
    if (type == QLatin1String("hello")) {
        m_ready = true;
        m_backoffMs = 1000;
        m_connId = msg.value(QStringLiteral("conn_id")).toString();
        emit ready(msg);
        return;
    }
    if (type == QLatin1String("error")) {
        const QString code = msg.value(QStringLiteral("code")).toString();
        if (code == QLatin1String("auth") || code == QLatin1String("revoked")) {
            // la fermeture qui suit (4002 / 4003) declenchera fatal()
            log::error(msg.value(QStringLiteral("message")).toString());
            return;
        }
    }
    emit message(msg);
}

} // namespace ardenlink
