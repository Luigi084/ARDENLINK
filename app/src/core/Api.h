// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>

namespace ardenlink {

// Resultat d'un appel a l'API.
struct ApiResult {
    int status = 0;           // code HTTP (0 = serveur injoignable)
    QJsonObject body;
    QString error;            // message lisible si echec
    bool ok() const { return status >= 200 && status < 300; }
};

// Client de l'API HTTP ARDENLINK (/api/v1).
// Toutes les methodes existent en version asynchrone (rappel) et synchrone (pour la ligne de commande).
class Api : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const ApiResult &)>;

    explicit Api(QString server, QObject *parent = nullptr);

    QString server() const { return m_server; }
    void setToken(const QString &token) { m_token = token; }
    QString token() const { return m_token; }
    QUrl wsUrl() const;

    // --- asynchrone ---
    void get(const QString &path, Callback cb);
    void post(const QString &path, const QJsonObject &body, Callback cb);
    void patch(const QString &path, const QJsonObject &body, Callback cb);
    void del(const QString &path, Callback cb);

    // --- synchrone (boucle d'evenements locale ; ne pas utiliser dans l'agent en marche) ---
    ApiResult getSync(const QString &path);
    ApiResult postSync(const QString &path, const QJsonObject &body);
    ApiResult delSync(const QString &path);

    // --- raccourcis ---
    ApiResult health() { return getSync(QStringLiteral("/health")); }
    ApiResult login(const QString &email, const QString &password, const QString &label);
    ApiResult logout();
    ApiResult enroll(const QString &name, const QString &os, const QString &gpu);

private:
    void send(const QByteArray &verb, const QString &path, const QJsonObject *body, Callback cb);
    ApiResult sendSync(const QByteArray &verb, const QString &path, const QJsonObject *body);

    QString m_server;
    QString m_token;
    QNetworkAccessManager m_nam;
};

} // namespace ardenlink
