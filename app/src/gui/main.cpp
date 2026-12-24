// ARDENLINK - Luigi Laplace - GPLv3
//
// ardenlink : interface ARDENLINK (compte, liste des PC, hébergement, réglages).
//   ardenlink          ouvre la fenêtre
//   ardenlink --tray   démarre réduit dans la barre (utilisé au lancement automatique)
//
// Une seule instance par utilisateur : relancer l'appli ramène la fenêtre existante.

#include "Autostart.h"
#include "Config.h"
#include "HostSetup.h"
#include "LoginDialog.h"
#include "MainWindow.h"
#include "StreamWindow.h"
#include "Theme.h"
#include "Updater.h"
#include "Version.h"

#include <QAction>
#include <cstdio>
#include <QApplication>
#include <QLibraryInfo>
#include <QLocalServer>
#include <QTranslator>
#include <QLocalSocket>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QSettings>
#include <QSystemTrayIcon>

using namespace ardenlink;

namespace {

QString instanceName()
{
    return QStringLiteral("ardenlink-%1").arg(qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME")));
}

class App : public QObject {
public:
    explicit App(bool startHidden) : m_startHidden(startHidden) {}

    bool start()
    {
        // instance unique
        m_server.setSocketOptions(QLocalServer::UserAccessOption);
        QLocalServer::removeServer(instanceName());
        m_server.listen(instanceName());
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *s = m_server.nextPendingConnection()) {
                s->deleteLater();
                showWindow();
            }
        });

        // premier lancement : démarrage automatique activé par défaut (désactivable dans les réglages)
        QSettings st;
        if (!st.value(QStringLiteral("app/autostart_initialized")).toBool()) {
            autostart::setEnabled(true);
            st.setValue(QStringLiteral("app/autostart_initialized"), true);
        }

        setupTray();
        m_updater = new Updater(nullptr, this);
        connect(m_updater, &Updater::updateAvailable, this, [this](const QString &v) {
            if (m_tray)
                m_tray->showMessage(QStringLiteral("ARDENLINK"), QStringLiteral("Mise à jour %1 disponible.").arg(v));
        });
        m_updater->startPeriodicChecks();
        return openSession(!m_startHidden);
    }

private:
    void setupTray()
    {
        if (!QSystemTrayIcon::isSystemTrayAvailable())
            return;
        m_tray = new QSystemTrayIcon(theme::appIcon(), this);
        m_tray->setToolTip(QStringLiteral("ARDENLINK"));
        auto *menu = new QMenu;
        menu->addAction(QStringLiteral("Ouvrir ARDENLINK"), this, [this] { showWindow(); });
        m_hostAction = menu->addAction(QString());
        m_hostAction->setEnabled(false);
        menu->addAction(QStringLiteral("Réglages…"), this, [this] {
            showWindow();
            if (m_window)
                m_window->openSettings();
        });
        menu->addSeparator();
        menu->addAction(QStringLiteral("Quitter"), qApp, [this] {
            if (m_window)
                m_window->setAllowClose(true);
            qApp->quit();
        });
        m_tray->setContextMenu(menu);
        connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
            if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) {
                if (m_window && m_window->isVisible() && m_window->isActiveWindow())
                    m_window->close();      // réduit dans la barre
                else
                    showWindow();
            }
        });
        updateHostAction();
        m_tray->show();
    }

    void updateHostAction()
    {
        if (!m_hostAction)
            return;
        const host::Status s = host::status();
        m_hostAction->setText(s.installed ? QStringLiteral("Ce PC est hébergé (%1)").arg(s.name)
                                          : QStringLiteral("Ce PC n'est pas hébergé"));
    }

    // Ouvre la fenêtre principale (après connexion si nécessaire). visible = false : reste dans la barre.
    bool openSession(bool visible)
    {
        const QString cfgPath = ClientConfig::defaultPath();
        QString err;
        ClientConfig cfg = ClientConfig::load(cfgPath, &err);
        if (cfg.clientToken.isEmpty()) {
            if (!visible && m_tray) {
                // démarrage automatique sans session : on attend un clic sur l'icône
                m_needsLogin = true;
                m_tray->showMessage(QStringLiteral("ARDENLINK"), QStringLiteral("Clique sur l'icône pour te connecter."));
                return true;
            }
            LoginDialog login(cfg.server, cfg.email);
            if (login.exec() != QDialog::Accepted)
                return m_tray != nullptr;     // reste dans la barre si elle existe
            cfg.server = login.server();
            cfg.email = login.email();
            cfg.clientToken = login.token();
            if (!cfg.save(cfgPath, &err))
                QMessageBox::warning(nullptr, QStringLiteral("ARDENLINK"), err);
        }
        m_needsLogin = false;
        m_window = new MainWindow(cfg, cfgPath);
        m_window->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_window, &MainWindow::hostStatusChanged, this, [this] { updateHostAction(); });
        connect(m_window, &MainWindow::hiddenToTray, this, [this] {
            if (m_tray)
                m_tray->showMessage(QStringLiteral("ARDENLINK"),
                                    QStringLiteral("ARDENLINK reste actif ici. Clic droit sur l'icône pour quitter."));
        });
        connect(m_window, &MainWindow::loggedOut, this, [this] {
            m_window->setAllowClose(true);
            m_window->close();
            openSession(true);
        }, Qt::QueuedConnection);
        if (visible)
            showWindow();
        return true;
    }

    void showWindow()
    {
        if (!m_window) {
            if (m_needsLogin || !m_tray)
                openSession(true);
            return;
        }
        m_window->show();
        m_window->setWindowState((m_window->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
        m_window->raise();
        m_window->activateWindow();
    }

    bool m_startHidden;
    bool m_needsLogin = false;
    QLocalServer m_server;
    QSystemTrayIcon *m_tray = nullptr;
    QAction *m_hostAction = nullptr;
    Updater *m_updater = nullptr;
    QPointer<MainWindow> m_window;
};

} // namespace

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--version") == 0) {
            printf("ardenlink %s\n", kVersion);
            return 0;
        }
    }

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("ARDENLINK"));
    QApplication::setApplicationName(QStringLiteral("ARDENLINK"));
    QApplication::setApplicationVersion(QString::fromUtf8(kVersion));
    QApplication::setDesktopFileName(QStringLiteral("ardenlink"));
    QApplication::setWindowIcon(theme::appIcon());
    theme::apply(app);

    // boutons standard de Qt (OK, Annuler, Oui, Non…) en français
    QTranslator qtFr;
    if (qtFr.load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&qtFr);

    const bool startHidden = app.arguments().contains(QStringLiteral("--tray"));

    // Déjà lancée ? On lui demande d'afficher sa fenêtre et on s'arrête.
    {
        QLocalSocket probe;
        probe.connectToServer(instanceName());
        if (probe.waitForConnected(300)) {
            if (!startHidden)
                probe.write("show");
            probe.waitForBytesWritten(300);
            return 0;
        }
    }
    // fermeture brutale pendant un affichage : la barre des tâches cachée est remise
    StreamWindow::restoreTaskbars();

    // L'appli vit dans la barre : fermer la fenêtre ne la quitte pas (sauf s'il n'y a pas de barre).
    QApplication::setQuitOnLastWindowClosed(!QSystemTrayIcon::isSystemTrayAvailable());

    App a(startHidden);
    if (!a.start())
        return 0;
    return app.exec();
}
