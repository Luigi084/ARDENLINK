// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QJsonObject>
#include <QSize>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>

namespace ardenlink {

class Signaling;

// Enchaîne une connexion à un PC, une fois sa réponse (host_offer) reçue :
//   1. choix de l'adresse (réseau local d'abord) ;
//   2. appairage automatique si besoin (PIN échangé par le serveur, validé par l'agent de l'hôte) ;
//   3. lancement de l'affichage (ardenlink-stream) avec les réglages et les raccourcis de l'utilisateur.
class Connector : public QObject {
    Q_OBJECT
public:
    Connector(Signaling *sig, QString hostConn, QString session, QString hostName, QJsonObject offer,
              QObject *parent = nullptr);
    ~Connector() override;

    void start();
    QString session() const { return m_session; }
    void onSignal(const QJsonObject &payload);     // pair_result de l'agent

    static QString streamBinary();
    static QString chooseAddress(const QStringList &addresses, const QString &publicV4 = {});

signals:
    void status(const QString &text);
    void finished(bool ok, const QString &message);

private:
    struct Target { QString address; int instance; };   // 1 = moteur principal, 2 = moitie droite (tuiles)
    void checkPaired();
    void pair();
    void nextTarget();
    void requestLayout();
    void launch();
    void launchTiles();
    QStringList streamArgs(const QString &address, const QString &resolution, bool windowed) const;
    QString clientResolution() const;
    void fail(const QString &message);
    QProcess *runStream(const QStringList &args, int timeoutMs);

    QPointer<Signaling> m_sig;
    QString m_hostConn, m_session, m_hostName, m_address, m_pin;
    QJsonObject m_offer;
    QList<Target> m_targets;
    int m_targetIndex = 0;
    bool m_tiles = false;
    QSize m_tileScreen;            // definition de l'ecran du client en mode tuiles
    QPointer<QProcess> m_proc;
    QTimer m_timeout;
    bool m_done = false;
};

} // namespace ardenlink
