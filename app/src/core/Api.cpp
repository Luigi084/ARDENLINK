// ARDENLINK - Luigi Laplace - GPLv3
#include "Api.h"
#include "Version.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace ardenlink {

Api::Api(QString server, QObject *parent)
    : QObject(parent), m_server(std::move(server))
{
    while (m_server.endsWith(QLatin1Char('/')))
        m_server.chop(1);
    m_nam.setTransferTimeout(15000);
}

QUrl Api::wsUrl() const
{
    QString s = m_server;
    if (s.startsWith(QLatin1String("https://")))
        s.replace(0, 8, QStringLiteral("wss://"));
    else if (s.startsWith(QLatin1String("http://")))
        s.replace(0, 7, QStringLiteral("ws://"));
    return QUrl(s + QStringLiteral("/api/v1/ws"));
}

void Api::send(const QByteArray &verb, const QString &path, const QJsonObject *body, Callback cb)
{
    QNetworkRequest req(QUrl(m_server + QStringLiteral("/api/v1") + path));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ARDENLINK/%1").arg(QString::fromUtf8(kVersion)));
    if (!m_token.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());

    QByteArray payload;
    if (body) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        payload = QJsonDocument(*body).toJson(QJsonDocument::Compact);
    }

    QNetworkReply *reply = m_nam.sendCustomRequest(req, verb, payload);
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
        reply->deleteLater();
        ApiResult r;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        const auto doc = QJsonDocument::fromJson(data);
        if (doc.isObject())
            r.body = doc.object();

        if (r.status == 0) {
            r.error = QStringLiteral("Serveur injoignable : %1").arg(reply->errorString());
        } else if (!r.ok()) {
            // FastAPI renvoie {"detail": "..."} ; les erreurs de validation renvoient une liste.
            const auto detail = r.body.value(QStringLiteral("detail"));
            r.error = detail.isString() ? detail.toString()
                                        : QStringLiteral("Erreur HTTP %1").arg(r.status);
        }
        if (cb)
            cb(r);
    });
}

ApiResult Api::sendSync(const QByteArray &verb, const QString &path, const QJsonObject *body)
{
    ApiResult out;
    QEventLoop loop;
    send(verb, path, body, [&](const ApiResult &r) { out = r; loop.quit(); });
    loop.exec();
    return out;
}

void Api::get(const QString &path, Callback cb) { send("GET", path, nullptr, std::move(cb)); }
void Api::post(const QString &path, const QJsonObject &body, Callback cb) { send("POST", path, &body, std::move(cb)); }
void Api::patch(const QString &path, const QJsonObject &body, Callback cb) { send("PATCH", path, &body, std::move(cb)); }
void Api::del(const QString &path, Callback cb) { send("DELETE", path, nullptr, std::move(cb)); }

ApiResult Api::getSync(const QString &path) { return sendSync("GET", path, nullptr); }
ApiResult Api::postSync(const QString &path, const QJsonObject &body) { return sendSync("POST", path, &body); }
ApiResult Api::delSync(const QString &path) { return sendSync("DELETE", path, nullptr); }

ApiResult Api::login(const QString &email, const QString &password, const QString &label)
{
    QJsonObject b{{QStringLiteral("email"), email},
                  {QStringLiteral("password"), password},
                  {QStringLiteral("label"), label}};
    auto r = postSync(QStringLiteral("/login"), b);
    if (r.ok())
        m_token = r.body.value(QStringLiteral("token")).toString();
    return r;
}

ApiResult Api::logout()
{
    auto r = postSync(QStringLiteral("/logout"), QJsonObject{});
    m_token.clear();
    return r;
}

ApiResult Api::enroll(const QString &name, const QString &os, const QString &gpu)
{
    QJsonObject b{{QStringLiteral("name"), name}, {QStringLiteral("os"), os}, {QStringLiteral("gpu"), gpu}};
    return postSync(QStringLiteral("/devices"), b);
}

} // namespace ardenlink
