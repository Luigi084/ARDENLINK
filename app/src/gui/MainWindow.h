// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include "Api.h"
#include "Config.h"
#include "Connector.h"
#include "HostSetup.h"
#include "Signaling.h"

#include <QHash>
#include <QJsonObject>
#include <QMainWindow>
#include <memory>

class QLabel;
class QVBoxLayout;
class QFrame;
class QProgressDialog;

namespace ardenlink {

// Fenêtre principale : liste des PC du compte, à jour en temps réel, et connexion.
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(ClientConfig cfg, QString cfgPath, QWidget *parent = nullptr);
    void setAllowClose(bool allow) { m_allowClose = allow; }
    void openSettings();
    void refreshHostBanner();
    bool isThisPcHosted() const { return m_host.installed; }

signals:
    void loggedOut();
    void hostStatusChanged();
    void hiddenToTray();          // première réduction : l'icône de la barre affiche un message

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void startSession();
    void onMessage(const QJsonObject &msg);
    void setDevices(const QJsonArray &devices);
    void upsertDevice(const QJsonObject &dev);
    void removeDevice(const QString &id);
    void rebuildList();
    QFrame *makeCard(const QJsonObject &dev);
    void connectTo(const QString &deviceId);
    void renameDevice(const QString &deviceId);
    void deleteDevice(const QString &deviceId);
    void enableHosting();
    void logout();
    void setStatus(const QString &text, bool ok);

    ClientConfig m_cfg;
    QString m_cfgPath;
    std::unique_ptr<Api> m_api;
    std::unique_ptr<Signaling> m_sig;

    QHash<QString, QJsonObject> m_devices;   // id -> PC
    QHash<QString, QString> m_pending;       // session -> id du PC (connexions en cours)
    QHash<QString, Connector *> m_connectors; // session -> connexion en cours
    QProgressDialog *m_progress = nullptr;
    QVBoxLayout *m_list = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_empty = nullptr;
    QFrame *m_banner = nullptr;
    host::Status m_host;
    bool m_allowClose = false;
    bool m_trayHintShown = false;
};

} // namespace ardenlink
