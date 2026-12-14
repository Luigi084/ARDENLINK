// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include "Config.h"

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <functional>

namespace ardenlink {

// Moteur de streaming cote hote : Sunshine, installe et pilote par l'agent.
namespace streaming {

// Installation et configuration completes (root) : paquet Sunshine (depot COPR LizardByte), capture KMS,
// groupe input, pare-feu, identifiants aleatoires de l'API locale, service utilisateur active.
// desktopUser : l'utilisateur de la session graphique (fourni par pkexec : PKEXEC_UID).
// Retourne false avec un message ; renseigne cfg.desktopUser / streamUser / streamPassword.
bool setup(AgentConfig &cfg, const QString &desktopUser, QString *log);

// Nom de l'utilisateur qui a lance pkexec (variable PKEXEC_UID), vide sinon.
QString pkexecUser();

// Mode tuiles : 2e moteur (Sunshine) qui filme la moitie droite de l'ecran, ports decales.
constexpr int kTileBasePort = 49989;   // le 1er moteur utilise 47989
constexpr int kApiPort = 47990;
constexpr int kTileApiPort = 49990;
bool tilesInstalled(const QString &desktopUser);

// Lance une commande dans la session graphique de desktopUser (Wayland), retourne son code de sortie.
int runInSession(const QString &desktopUser, const QStringList &command, QString *log, int timeoutMs = 60000);

// Oublie la session en tuiles precedente (fichier ardenlink-session de la session graphique).
void clearTileSession(const QString &desktopUser);

// Script d'adaptation de l'ecran (installe avec ARDENLINK)
QString modeScript();

} // namespace streaming

// Appairage automatique : valide aupres de Sunshine le PIN envoye par le client ARDENLINK
// (via le serveur de comptes), des que la demande d'appairage du client apparait.
class PairingApprover : public QObject {
    Q_OBJECT
public:
    PairingApprover(QString user, QString password, int apiPort = streaming::kApiPort, QObject *parent = nullptr);

    // Essaie pendant timeoutMs ; rappel (ok, message) a la fin.
    void approve(const QString &pin, const QString &clientName, int timeoutMs,
                 std::function<void(bool, const QString &)> done);

    // Ferme la session restee ouverte (« Bureau ») : la connexion suivante la relance,
    // ce qui reexecute les commandes de preparation (definition de l'ecran adaptee au client).
    void closeRunningApp(std::function<void()> done);

private:
    void poll(const QString &pin, const QString &clientName, qint64 deadline,
              std::function<void(bool, const QString &)> done);
    QNetworkRequest request(const QString &path) const;
    void withLogin(std::function<void(bool)> next);   // Windows (Apollo) : ouvre la session de l'API locale
#ifdef Q_OS_WIN
    void grantClient(const QString &clientName, std::function<void(bool)> done);
#endif

    QString m_user, m_password;
    int m_apiPort;
    QNetworkAccessManager m_nam;
};

} // namespace ardenlink
