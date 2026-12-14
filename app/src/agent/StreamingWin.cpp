// ARDENLINK - Luigi Laplace - GPLv3
//
// Moteur de streaming sous Windows : Apollo (ClassicOldSong/Apollo, GPLv3), version de Sunshine qui
// crée à chaque connexion un écran virtuel (pilote SudoVDA) à la définition et à la fréquence du client.
// Installé et configuré par l'agent (administrateur) : identifiants aléatoires jamais affichés,
// icône de notification désactivée, interface web limitée à ce PC, service démarré avec Windows.
#include "Streaming.h"
#include "Log.h"

#ifdef Q_OS_WIN

#include <QCryptographicHash>
#include <algorithm>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRandomGenerator>
#include <QSysInfo>
#include <QThread>
#include <QTimer>

namespace ardenlink::streaming {

// Version d'Apollo fournie avec ARDENLINK (fichier vérifié par son empreinte SHA-256)
static constexpr const char *kApolloVersion = "0.4.6";
static constexpr const char *kApolloUrl = "https://github.com/ClassicOldSong/Apollo/releases/download/v0.4.6/Apollo-0.4.6.exe";
static constexpr const char *kApolloSha256 = "42b2aefaacb3474511517a56b96ee9f0517f30ac38b5dd2fda9fd5b478f5021a";
static constexpr const char *kApolloService = "ApolloService";

static QString apolloDir()
{
    QString pf = qEnvironmentVariable("ProgramW6432");
    if (pf.isEmpty())
        pf = qEnvironmentVariable("ProgramFiles", QStringLiteral("C:\\Program Files"));
    return QDir::fromNativeSeparators(pf) + QStringLiteral("/Apollo");
}

static int run(const QString &program, const QStringList &args, QString *log, int timeoutMs = 120000,
               const QString &workDir = QString())
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    if (!workDir.isEmpty())
        p.setWorkingDirectory(workDir);
    p.start(program, args);
    if (!p.waitForStarted(10000)) {
        if (log) *log += QStringLiteral("[%1 introuvable]\n").arg(program);
        return -1;
    }
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        if (log) *log += QStringLiteral("[%1 : delai depasse]\n").arg(QFileInfo(program).fileName());
        return -1;
    }
    const QString out = QString::fromLocal8Bit(p.readAll()).trimmed();
    if (log && !out.isEmpty())
        *log += out.right(1500) + QLatin1Char('\n');
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

static QString sc()
{
    return QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"))) +
           QStringLiteral("/System32/sc.exe");
}

static QString randomToken(int n)
{
    static const char alphabet[] = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    QString s;
    for (int i = 0; i < n; ++i)
        s += QLatin1Char(alphabet[QRandomGenerator::system()->bounded(int(sizeof(alphabet) - 1))]);
    return s;
}

// Téléchargement synchrone (l'agent est lancé en ligne de commande par l'appli pour l'installation)
static bool download(const QString &url, const QString &dest, QString *log)
{
    QNetworkAccessManager nam;
    nam.setTransferTimeout(120000);
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = nam.get(req);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        if (log) *log += QStringLiteral("Telechargement du moteur impossible : %1\n").arg(reply->errorString());
        return false;
    }
    const QByteArray data = reply->readAll();
    const QByteArray sum = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
    if (sum != QByteArray(kApolloSha256)) {
        if (log) *log += QStringLiteral("Moteur telecharge altere (empreinte %1) : installation annulee.\n").arg(QString::fromLatin1(sum));
        return false;
    }
    QFile f(dest);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        if (log) *log += QStringLiteral("Ecriture impossible de %1\n").arg(QDir::toNativeSeparators(dest));
        return false;
    }
    return true;
}

// Remplace (ou ajoute) des lignes « cle = valeur » du fichier de configuration d'Apollo
static bool setConfig(const QString &path, const QList<QPair<QString, QString>> &values, QString *log)
{
    QStringList lines;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text))
        lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
    f.close();
    for (const auto &kv : values) {
        lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const QString &l) {
                        return l.section(QLatin1Char('='), 0, 0).trimmed() == kv.first;
                    }), lines.end());
        lines << QStringLiteral("%1 = %2").arg(kv.first, kv.second);
    }
    lines.removeAll(QString());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (log) *log += QStringLiteral("Ecriture impossible de %1\n").arg(QDir::toNativeSeparators(path));
        return false;
    }
    f.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    return true;
}

bool setup(AgentConfig &cfg, const QString &desktopUser, QString *log)
{
    const QString dir = apolloDir();
    const QString exe = dir + QStringLiteral("/sunshine.exe");
    const QString marker = dir + QStringLiteral("/ardenlink-moteur.txt");

    // 1. Moteur : installé (ou mis à jour) en silence. L'installeur d'Apollo installe aussi le pilote
    //    d'écran virtuel (SudoVDA), la manette virtuelle, les règles du pare-feu et le service.
    QFile mk(marker);
    const bool current = QFileInfo::exists(exe) && mk.open(QIODevice::ReadOnly) &&
                         QString::fromUtf8(mk.readAll()).trimmed() == QLatin1String(kApolloVersion);
    mk.close();
    if (!current) {
        log::info(QStringLiteral("Installation du moteur de streaming ARDENLINK (Apollo %1)...").arg(QLatin1String(kApolloVersion)));
        const QString setupExe = QDir::tempPath() + QStringLiteral("/ardenlink-moteur-%1.exe").arg(randomToken(8));
        if (!download(QString::fromLatin1(kApolloUrl), setupExe, log))
            return false;
        run(sc(), {QStringLiteral("stop"), QString::fromLatin1(kApolloService)}, nullptr, 30000);
        const int rc = run(QDir::toNativeSeparators(setupExe), {QStringLiteral("/S")}, log, 900000);
        QFile::remove(setupExe);
        if (rc != 0 || !QFileInfo::exists(exe)) {
            if (log) *log += QStringLiteral("Installation du moteur echouee (code %1).\n").arg(rc);
            return false;
        }
        QFile m(marker);
        if (m.open(QIODevice::WriteOnly | QIODevice::Truncate))
            m.write(QByteArray(kApolloVersion) + '\n');
    }

    // 2. Arrêt du moteur le temps de le configurer
    run(sc(), {QStringLiteral("stop"), QString::fromLatin1(kApolloService)}, nullptr, 30000);
    QThread::msleep(2000);

    // 3. Identifiants aléatoires de l'API locale (jamais affichés)
    const QString user = QStringLiteral("ardenlink-") + randomToken(6);
    const QString pass = randomToken(32);
    if (run(QDir::toNativeSeparators(exe), {QStringLiteral("--creds"), user, pass}, nullptr, 60000, dir) != 0) {
        if (log) *log += QStringLiteral("Identifiants du moteur non enregistres.\n");
        return false;
    }

    // 4. Réglages : pas d'icône de notification (seul ARDENLINK est visible), interface web
    //    accessible depuis ce PC seulement, nom du PC
    QDir().mkpath(dir + QStringLiteral("/config"));
    if (!setConfig(dir + QStringLiteral("/config/sunshine.conf"),
                   {{QStringLiteral("system_tray"), QStringLiteral("disabled")},
                    {QStringLiteral("origin_web_ui_allowed"), QStringLiteral("pc")},
                    {QStringLiteral("sunshine_name"), cfg.name.isEmpty() ? QSysInfo::machineHostName() : cfg.name}},
                   log))
        return false;

    // 5. Raccourcis d'Apollo retirés du menu Démarrer et du bureau
    const QString programData = QDir::fromNativeSeparators(qEnvironmentVariable("ProgramData", QStringLiteral("C:\\ProgramData")));
    QDir(programData + QStringLiteral("/Microsoft/Windows/Start Menu/Programs/Apollo")).removeRecursively();
    QFile::remove(programData + QStringLiteral("/Microsoft/Windows/Start Menu/Programs/Apollo.lnk"));
    QFile::remove(QDir::fromNativeSeparators(qEnvironmentVariable("PUBLIC", QStringLiteral("C:\\Users\\Public"))) +
                  QStringLiteral("/Desktop/Apollo.lnk"));

    // 6. Service démarré avec Windows
    run(sc(), {QStringLiteral("config"), QString::fromLatin1(kApolloService), QStringLiteral("start="), QStringLiteral("auto")}, log, 30000);
    if (run(sc(), {QStringLiteral("start"), QString::fromLatin1(kApolloService)}, log, 30000) != 0) {
        // déjà démarré : code 1056, sans gravité
        QString q;
        run(sc(), {QStringLiteral("query"), QString::fromLatin1(kApolloService)}, &q, 30000);
        if (!q.contains(QLatin1String("RUNNING")) && !q.contains(QLatin1String("START_PENDING"))) {
            if (log) *log += QStringLiteral("Le service du moteur ne demarre pas.\n");
            return false;
        }
    }

    cfg.streamUser = user;
    cfg.streamPassword = pass;
    cfg.desktopUser = desktopUser;
    return true;
}

QString pkexecUser()
{
    return qEnvironmentVariable("USERNAME");
}

bool tilesInstalled(const QString &)
{
    return false;   // Windows : l'écran virtuel suit le client, un seul flux
}

int runInSession(const QString &, const QStringList &, QString *log, int)
{
    if (log) *log += QStringLiteral("Non disponible sous Windows.\n");
    return -1;
}

void clearTileSession(const QString &) {}

QString modeScript()
{
    return {};
}

} // namespace ardenlink::streaming

#endif // Q_OS_WIN
