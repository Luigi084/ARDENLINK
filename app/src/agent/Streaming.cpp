// ARDENLINK - Luigi Laplace - GPLv3
#include "Streaming.h"
#include "Log.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QRandomGenerator>
#include <QSslConfiguration>
#include <QStandardPaths>
#include <QTimer>

#ifndef Q_OS_WIN
#  include <pwd.h>
#endif

namespace ardenlink {

static constexpr const char *kSunshineUnit = "app-dev.lizardbyte.app.Sunshine";
static constexpr int kApiPort = 47990;

namespace streaming {

// Lance une commande, ajoute sa sortie au journal ; retourne le code de sortie.
static int run(const QString &program, const QStringList &args, QString *log, int timeoutMs = 600000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    if (!p.waitForStarted(5000)) {
        if (log) *log += QStringLiteral("[%1 introuvable]\n").arg(program);
        return -1;
    }
    p.waitForFinished(timeoutMs);
    const QString out = QString::fromUtf8(p.readAll()).trimmed();
    if (log && !out.isEmpty())
        *log += out.right(2000) + QLatin1Char('\n');
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

QString pkexecUser()
{
#ifndef Q_OS_WIN
    bool ok = false;
    const uint uid = qEnvironmentVariable("PKEXEC_UID").toUInt(&ok);
    if (ok) {
        if (const passwd *pw = getpwuid(uid))
            return QString::fromLocal8Bit(pw->pw_name);
    }
    // lance avec sudo depuis un terminal
    const QString sudoUser = qEnvironmentVariable("SUDO_USER");
    if (!sudoUser.isEmpty() && sudoUser != QLatin1String("root"))
        return sudoUser;
#endif
    return {};
}

static QString randomHex(int bytes)
{
    QString s;
    for (int i = 0; i < bytes; ++i)
        s += QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(256), 2, 16, QLatin1Char('0'));
    return s;
}

bool setup(AgentConfig &cfg, const QString &desktopUser, QString *log)
{
#ifdef Q_OS_LINUX
    if (desktopUser.isEmpty() || desktopUser == QLatin1String("root")) {
        if (log) *log += QStringLiteral("Utilisateur de la session graphique inconnu.\n");
        return false;
    }

    // 1. Paquet Sunshine (depot COPR officiel de LizardByte ; « beta » suit les nouvelles versions de Fedora)
    QString sunshine = QStandardPaths::findExecutable(QStringLiteral("sunshine"));
    if (sunshine.isEmpty()) {
        log::info(QStringLiteral("Installation de Sunshine (moteur de streaming)..."));
        run(QStringLiteral("dnf"), {QStringLiteral("copr"), QStringLiteral("enable"), QStringLiteral("-y"),
                                    QStringLiteral("lizardbyte/beta")}, log);
        if (run(QStringLiteral("dnf"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("Sunshine")}, log) != 0) {
            if (log) *log += QStringLiteral("Installation du paquet Sunshine impossible.\n");
            return false;
        }
        sunshine = QStandardPaths::findExecutable(QStringLiteral("sunshine"));
        if (sunshine.isEmpty()) {
            if (log) *log += QStringLiteral("Sunshine installe mais introuvable.\n");
            return false;
        }
    }

    // 2. Capture d'ecran directe (KMS), indispensable sous Wayland et sans session active au premier plan
    const QString real = QFileInfo(sunshine).canonicalFilePath();
    run(QStringLiteral("setcap"), {QStringLiteral("cap_sys_admin+p"), real}, log);

    // 3. Clavier / souris / manette virtuels
    run(QStringLiteral("usermod"), {QStringLiteral("-aG"), QStringLiteral("input"), desktopUser}, log);

    // 4. Pare-feu (si firewalld tourne) : ports de Sunshine. L'API web (47990) reste locale.
    if (run(QStringLiteral("firewall-cmd"), {QStringLiteral("--state")}, nullptr, 10000) == 0) {
        QStringList args{QStringLiteral("--permanent")};
        for (const char *p : {"47984/tcp", "47989/tcp", "48010/tcp", "47998/udp", "47999/udp", "48000/udp", "48002/udp", "48010/udp"})
            args << QStringLiteral("--add-port=%1").arg(QString::fromLatin1(p));
        run(QStringLiteral("firewall-cmd"), args, log, 30000);
        run(QStringLiteral("firewall-cmd"), {QStringLiteral("--reload")}, log, 30000);
    }

    // 5. Identifiants aleatoires de l'API locale (jamais affiches ; seul l'agent s'en sert)
    if (cfg.streamUser.isEmpty() || cfg.streamPassword.isEmpty()) {
        cfg.streamUser = QStringLiteral("ardenlink");
        cfg.streamPassword = randomHex(24);
    }
    if (run(QStringLiteral("runuser"), {QStringLiteral("-l"), desktopUser, QStringLiteral("-c"),
            QStringLiteral("sunshine --creds %1 %2").arg(cfg.streamUser, cfg.streamPassword)}, log, 60000) != 0) {
        if (log) *log += QStringLiteral("Enregistrement des identifiants Sunshine impossible.\n");
        return false;
    }

    // 6. Pas d'icone Sunshine dans la barre des taches (ARDENLINK est la seule appli visible), capture KMS
    run(QStringLiteral("runuser"), {QStringLiteral("-l"), desktopUser, QStringLiteral("-c"),
        QStringLiteral("mkdir -p ~/.config/sunshine && touch ~/.config/sunshine/sunshine.conf && "
                       "(grep -q '^system_tray' ~/.config/sunshine/sunshine.conf || "
                       "echo 'system_tray = disabled' >> ~/.config/sunshine/sunshine.conf) && "
                       // capture KMS (droit cap_sys_admin pose plus haut) : la capture « wayland »
                       // ne fonctionne pas sous KDE (KWin n'offre pas wlr-screencopy)
                       "(grep -q '^capture' ~/.config/sunshine/sunshine.conf || "
                       "echo 'capture = kms' >> ~/.config/sunshine/sunshine.conf)")}, log, 30000);

    // 7. Service utilisateur : demarre avec la session graphique
    const QString machine = desktopUser + QStringLiteral("@");
    run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("-M"), machine, QStringLiteral("enable"),
                                      QString::fromLatin1(kSunshineUnit)}, log, 60000);
    run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("-M"), machine, QStringLiteral("restart"),
                                      QString::fromLatin1(kSunshineUnit)}, log, 60000);

    cfg.desktopUser = desktopUser;
    return true;
#else
    Q_UNUSED(cfg); Q_UNUSED(desktopUser);
    if (log) *log += QStringLiteral("Bientot disponible sur ce systeme.\n");
    return false;
#endif
}

} // namespace streaming

// ---------- appairage automatique ----------

PairingApprover::PairingApprover(QString user, QString password, QObject *parent)
    : QObject(parent), m_user(std::move(user)), m_password(std::move(password))
{
    m_nam.setTransferTimeout(30000);
}

QNetworkRequest PairingApprover::request(const QString &path) const
{
    QNetworkRequest req(QUrl(QStringLiteral("https://127.0.0.1:%1%2").arg(kApiPort).arg(path)));
    req.setRawHeader("Authorization", "Basic " + (m_user + QLatin1Char(':') + m_password).toUtf8().toBase64());
    // certificat auto-signe de Sunshine : connexion locale uniquement (127.0.0.1)
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    req.setSslConfiguration(ssl);
    return req;
}

void PairingApprover::approve(const QString &pin, const QString &clientName, int timeoutMs,
                              std::function<void(bool, const QString &)> done)
{
    if (m_user.isEmpty()) {
        done(false, QStringLiteral("moteur de streaming non configure sur cet hote"));
        return;
    }
    poll(pin, clientName, QDateTime::currentMSecsSinceEpoch() + timeoutMs, std::move(done));
}

void PairingApprover::closeRunningApp(std::function<void()> done)
{
    if (m_user.isEmpty()) {
        done();
        return;
    }
    QNetworkRequest req = request(QStringLiteral("/api/apps/close"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setTransferTimeout(5000);
    QNetworkReply *reply = m_nam.post(req, QByteArrayLiteral("{}"));
    connect(reply, &QNetworkReply::finished, this, [reply, done]() {
        reply->deleteLater();
        done();
    });
}

void PairingApprover::poll(const QString &pin, const QString &clientName, qint64 deadline,
                           std::function<void(bool, const QString &)> done)
{
    QNetworkReply *reply = m_nam.get(request(QStringLiteral("/api/pin")));
    connect(reply, &QNetworkReply::finished, this, [=, this]() {
        reply->deleteLater();
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        const QJsonArray pend = doc.object().value(QStringLiteral("pairings")).toArray();

        // la demande du client : celle qui porte son nom, sinon la seule en attente
        QString pairingId;
        for (const auto &v : pend)
            if (v.toObject().value(QStringLiteral("name")).toString() == clientName)
                pairingId = v.toObject().value(QStringLiteral("id")).toString();
        if (pairingId.isEmpty() && pend.size() == 1)
            pairingId = pend.first().toObject().value(QStringLiteral("id")).toString();

        if (pairingId.isEmpty()) {
            if (QDateTime::currentMSecsSinceEpoch() > deadline) {
                const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                done(false, code == 401 ? QStringLiteral("identifiants Sunshine refuses")
                                        : QStringLiteral("aucune demande d'appairage recue"));
                return;
            }
            QTimer::singleShot(700, this, [=, this] { poll(pin, clientName, deadline, done); });
            return;
        }

        QNetworkRequest req = request(QStringLiteral("/api/pin"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        const QJsonObject body{{QStringLiteral("pairing_id"), pairingId}, {QStringLiteral("pin"), pin},
                               {QStringLiteral("name"), clientName.left(128)}};
        QNetworkReply *post = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(post, &QNetworkReply::finished, this, [=]() {
            post->deleteLater();
            const bool ok = QJsonDocument::fromJson(post->readAll()).object().value(QStringLiteral("status")).toBool();
            done(ok, ok ? QStringLiteral("appaire") : QStringLiteral("PIN refuse par Sunshine"));
        });
    });
}

} // namespace ardenlink
