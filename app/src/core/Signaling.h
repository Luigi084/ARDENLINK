// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

namespace ardenlink {

// Connexion WebSocket permanente au serveur ARDENLINK (presence + signalisation).
// - S'authentifie par le premier message (jamais de jeton dans l'URL).
// - Repond aux ping du serveur, detecte une connexion morte (70 s sans rien recu).
// - Se reconnecte tout seul avec un delai croissant (1 s -> 60 s, avec alea).
class Signaling : public QObject {
    Q_OBJECT
public:
    Signaling(QUrl url, QString token, QObject *parent = nullptr);
    ~Signaling() override;

    void start();
    void stop();
    bool isReady() const { return m_ready; }
    QString connId() const { return m_connId; }

    // Envoie un message JSON (ignore si pas connecte ; retourne false dans ce cas).
    bool send(const QJsonObject &msg);
    // Raccourci : relais de signalisation vers une autre connexion du compte.
    bool signal(const QString &to, const QString &session, const QJsonObject &payload);

signals:
    void ready(const QJsonObject &hello);         // authentifie, message "hello" recu
    void message(const QJsonObject &msg);         // tout autre message (hors ping)
    void disconnected(const QString &reason);
    void fatal(const QString &reason);            // jeton refuse ou PC retire : pas de reconnexion

private:
    void open();
    void scheduleReconnect();
    void onText(const QString &text);

    QUrl m_url;
    QString m_token;
    QWebSocket m_ws;
    QTimer m_reconnect;
    QTimer m_watchdog;
    int m_backoffMs = 1000;
    bool m_running = false;
    bool m_ready = false;
    QString m_connId;
};

} // namespace ardenlink
