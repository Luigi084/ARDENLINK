// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QUrl>

class QWidget;

namespace ardenlink {

// Mises à jour automatiques, comme VLCAD et ZEBU :
// chaque version publiée sur GitHub (Luigi084/ARDENLINK) est proposée au démarrage puis toutes les 6 h.
//   Fedora  : paquet .rpm installé par « pkexec dnf install » (le service redémarre tout seul)
//   Windows : installeur ARDENLINK-*-setup.exe lancé en mode silencieux
//   Ailleurs : ouverture de la page de la version
// Adresse surchargeable par ARDENLINK_UPDATE_URL (tests).
class Updater : public QObject {
    Q_OBJECT
public:
    explicit Updater(QWidget *dialogParent = nullptr, QObject *parent = nullptr);
    static Updater *instance();       // celui de l'appli (pour le bouton des réglages)

    void startPeriodicChecks();       // 5 s après le lancement, puis toutes les 6 h
    void checkNow(bool manual);       // manual : affiche aussi « tu es à jour » / les erreurs

signals:
    void updateAvailable(const QString &version);   // pour la notification de la barre des tâches

private:
    void onRelease(const QJsonObject &rel, bool manual);
    void install(const QString &version, const QUrl &asset, const QString &assetName, qint64 size, const QUrl &page);
    void runInstaller(const QString &file, const QString &version);

    QWidget *m_parent;
    QNetworkAccessManager m_nam;
    QTimer m_timer;
    bool m_busy = false;
};

} // namespace ardenlink
