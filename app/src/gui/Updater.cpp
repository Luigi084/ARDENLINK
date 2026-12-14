// ARDENLINK - Luigi Laplace - GPLv3
#include "Updater.h"
#include "Version.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMessageBox>
#include <QNetworkReply>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVersionNumber>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace ardenlink {

static constexpr int kPeriodMs = 6 * 3600 * 1000;

static QUrl releaseUrl()
{
    const QString env = qEnvironmentVariable("ARDENLINK_UPDATE_URL");
    return QUrl(env.isEmpty() ? QStringLiteral("https://api.github.com/repos/Luigi084/ARDENLINK/releases/latest") : env);
}

static QVersionNumber parseVersion(QString tag)
{
    if (tag.startsWith(QLatin1Char('v')) || tag.startsWith(QLatin1Char('V')))
        tag.remove(0, 1);
    return QVersionNumber::fromString(tag);
}

// Nom du paquet attendu pour ce système.
static bool assetMatches(const QString &name)
{
#if defined(Q_OS_WIN)
    return name.endsWith(QLatin1String("-setup.exe"), Qt::CaseInsensitive);
#elif defined(Q_OS_LINUX)
    // RPM pour les systèmes qui ont dnf (Fedora et dérivés)
    return name.endsWith(QLatin1String(".x86_64.rpm")) &&
           !QStandardPaths::findExecutable(QStringLiteral("dnf")).isEmpty();
#else
    Q_UNUSED(name);
    return false;
#endif
}

static Updater *s_instance = nullptr;

Updater *Updater::instance() { return s_instance; }

Updater::Updater(QWidget *dialogParent, QObject *parent)
    : QObject(parent), m_parent(dialogParent)
{
    s_instance = this;
    m_nam.setTransferTimeout(30000);
    m_timer.setInterval(kPeriodMs);
    connect(&m_timer, &QTimer::timeout, this, [this] { checkNow(false); });
}

void Updater::startPeriodicChecks()
{
    QTimer::singleShot(5000, this, [this] { checkNow(false); });
    m_timer.start();
}

void Updater::checkNow(bool manual)
{
    if (m_busy)
        return;
    m_busy = true;
    QNetworkRequest req(releaseUrl());
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ARDENLINK/%1").arg(QString::fromUtf8(kVersion)));
    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, manual] {
        reply->deleteLater();
        m_busy = false;
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() != QNetworkReply::NoError || !doc.isObject()) {
            if (manual)
                QMessageBox::warning(m_parent, QStringLiteral("Mises à jour"),
                                     QStringLiteral("Impossible de vérifier les mises à jour : %1").arg(reply->errorString()));
            return;
        }
        onRelease(doc.object(), manual);
    });
}

void Updater::onRelease(const QJsonObject &rel, bool manual)
{
    if (rel.value(QStringLiteral("draft")).toBool() || rel.value(QStringLiteral("prerelease")).toBool())
        return;
    const QString tag = rel.value(QStringLiteral("tag_name")).toString();
    const QVersionNumber latest = parseVersion(tag);
    const QVersionNumber current = QVersionNumber::fromString(QString::fromUtf8(kVersion));
    if (latest.isNull() || QVersionNumber::compare(latest, current) <= 0) {
        if (manual)
            QMessageBox::information(m_parent, QStringLiteral("Mises à jour"),
                                     QStringLiteral("ARDENLINK %1 est à jour.").arg(current.toString()));
        return;
    }
    const QString version = latest.toString();
    QSettings st;
    if (!manual && st.value(QStringLiteral("updates/skipped")).toString() == version)
        return;

    QUrl asset;
    QString assetName;
    qint64 size = 0;
    for (const auto &a : rel.value(QStringLiteral("assets")).toArray()) {
        const QJsonObject o = a.toObject();
        if (assetMatches(o.value(QStringLiteral("name")).toString())) {
            asset = QUrl(o.value(QStringLiteral("browser_download_url")).toString());
            assetName = o.value(QStringLiteral("name")).toString();
            size = o.value(QStringLiteral("size")).toInteger();
            break;
        }
    }
    const QUrl page(rel.value(QStringLiteral("html_url")).toString());
    emit updateAvailable(version);

    QString notes = rel.value(QStringLiteral("body")).toString().trimmed();
    if (notes.size() > 900)
        notes = notes.left(900) + QStringLiteral("…");

    QMessageBox box(m_parent);
    box.setWindowTitle(QStringLiteral("Mise à jour d'ARDENLINK"));
    box.setIcon(QMessageBox::Information);
    box.setText(QStringLiteral("<b>ARDENLINK %1 est disponible</b> (tu as la %2).").arg(version, current.toString()));
    QString info;
    if (!notes.isEmpty())
        info = QStringLiteral("<b>Nouveautés :</b><br>%1<br><br>").arg(notes.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    info += asset.isValid()
        ? QStringLiteral("L'installation demande le mot de passe administrateur, puis ARDENLINK redémarre.")
        : QStringLiteral("La page de la version va s'ouvrir pour la télécharger.");
    box.setTextFormat(Qt::RichText);
    box.setInformativeText(info);
    auto *update = box.addButton(QStringLiteral("Mettre à jour"), QMessageBox::AcceptRole);
    update->setObjectName(QStringLiteral("primary"));
    box.addButton(QStringLiteral("Plus tard"), QMessageBox::RejectRole);
    auto *skip = box.addButton(QStringLiteral("Ignorer cette version"), QMessageBox::DestructiveRole);
    box.setDefaultButton(update);
    box.exec();

    if (box.clickedButton() == skip) {
        st.setValue(QStringLiteral("updates/skipped"), version);
        return;
    }
    if (box.clickedButton() != update)
        return;
    install(version, asset, assetName, size, page);
}

void Updater::install(const QString &version, const QUrl &asset, const QString &assetName, qint64 size, const QUrl &page)
{
    if (!asset.isValid()) {
        QDesktopServices::openUrl(page);
        return;
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/updates");
    QDir().mkpath(dir);
    const QString file = dir + QLatin1Char('/') + QFileInfo(assetName).fileName();

    auto *progress = new QProgressDialog(QStringLiteral("Téléchargement d'ARDENLINK %1…").arg(version),
                                         QStringLiteral("Annuler"), 0, 100, m_parent);
    progress->setWindowTitle(QStringLiteral("Mise à jour d'ARDENLINK"));
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setValue(0);

    QNetworkRequest req(asset);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(0);   // gros fichier : pas de délai global
    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::downloadProgress, progress, [progress](qint64 got, qint64 total) {
        if (total > 0)
            progress->setValue(int(got * 100 / total));
    });
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, progress, file, size, version] {
        reply->deleteLater();
        progress->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            if (reply->error() != QNetworkReply::OperationCanceledError)
                QMessageBox::warning(m_parent, QStringLiteral("Mise à jour"),
                                     QStringLiteral("Téléchargement impossible : %1").arg(reply->errorString()));
            return;
        }
        const QByteArray data = reply->readAll();
        if (size > 0 && data.size() != size) {
            QMessageBox::warning(m_parent, QStringLiteral("Mise à jour"),
                                 QStringLiteral("Fichier téléchargé incomplet, réessaie plus tard."));
            return;
        }
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
            QMessageBox::warning(m_parent, QStringLiteral("Mise à jour"),
                                 QStringLiteral("Écriture impossible de %1").arg(file));
            return;
        }
        f.close();
        runInstaller(file, version);
    });
}

void Updater::runInstaller(const QString &file, const QString &version)
{
#if defined(Q_OS_LINUX)
    // ARDENLINK seul par rpm (paquet non signé, téléchargé en HTTPS depuis GitHub). S'il réclame une
    // version plus récente de Qt, le système entier est mis à jour d'abord : une mise à jour partielle
    // de Qt casse KWin, lié à la version exacte de Qt. Le script du paquet redémarre le service s'il tourne.
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    const QString q = QLatin1Char('\'') + QString(file).replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QLatin1Char('\'');
    p.start(QStringLiteral("pkexec"), {QStringLiteral("sh"), QStringLiteral("-c"),
            QStringLiteral("rpm -U --replacepkgs --nosignature %1 || { dnf upgrade -y --refresh && dnf install -y %1; }").arg(q)});
    QApplication::setOverrideCursor(Qt::WaitCursor);
    p.waitForFinished(15 * 60 * 1000);
    QApplication::restoreOverrideCursor();
    const QString out = QString::fromUtf8(p.readAll());
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        const bool refused = p.exitCode() == 126 || p.exitCode() == 127;
        QMessageBox msg(QMessageBox::Warning, QStringLiteral("Mise à jour"),
                        refused ? QStringLiteral("Autorisation administrateur annulée ou refusée.")
                                : QStringLiteral("L'installation de la version %1 a échoué.").arg(version),
                        QMessageBox::Ok, m_parent);
        if (!refused)
            msg.setDetailedText(out.right(4000));
        msg.exec();
        return;
    }
    QFile::remove(file);
    // relance la nouvelle version une fois celle-ci fermée (sinon l'instance unique l'arrêterait)
    QProcess::startDetached(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("sleep 2; exec /usr/bin/ardenlink")});
    qApp->quit();
#elif defined(Q_OS_WIN)
    // installeur Inno Setup : silencieux, il ferme ARDENLINK, met à jour et le relance.
    // Il demande les droits administrateur : lancement par ShellExecute (fenêtre UAC), pas CreateProcess.
    const std::wstring exe = QDir::toNativeSeparators(file).toStdWString();
    const auto rc = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe.c_str(),
        L"/SILENT /SUPPRESSMSGBOXES /NORESTART /RELAUNCH", nullptr, SW_SHOWNORMAL));
    if (rc <= 32) {
        QMessageBox::warning(m_parent, QStringLiteral("Mise à jour"),
                             QStringLiteral("Impossible de lancer l'installeur de la version %1.").arg(version));
        return;
    }
    qApp->quit();
#else
    Q_UNUSED(file); Q_UNUSED(version);
#endif
}

} // namespace ardenlink
