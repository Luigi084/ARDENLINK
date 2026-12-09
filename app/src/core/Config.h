// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QJsonObject>
#include <QString>

namespace ardenlink {

// Configuration de l'agent hote (service systeme).
//   Linux   : /etc/ardenlink/agent.json   (droits 600)
//   Windows : %ProgramData%\ARDENLINK\agent.json
//   Surcharge possible : variable d'environnement ARDENLINK_AGENT_CONFIG
struct AgentConfig {
    QString server;       // ex. https://link.hpm-reprogrammation.com
    QString deviceId;
    QString hostToken;    // jeton propre a ce PC (prefixe alh_)
    QString name;
    // Moteur de streaming (Sunshine), configure automatiquement par « install » / « setup-streaming »
    QString desktopUser;      // utilisateur de la session graphique (Sunshine tourne dans sa session)
    QString streamUser;       // identifiants de l'API locale de Sunshine (aleatoires)
    QString streamPassword;

    bool isEnrolled() const { return !deviceId.isEmpty() && !hostToken.isEmpty(); }

    static QString defaultPath();
    static AgentConfig load(const QString &path, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;

    // Fichier public a cote de la config (sans le jeton, lisible par tous) : permet a l'appli
    // de l'utilisateur de savoir si ce PC est heberge et sous quel identifiant.
    static QString publicPath(const QString &configPath);
    bool savePublic(const QString &configPath, QString *error = nullptr) const;
    static AgentConfig loadPublic(const QString &configPath);
};

// Configuration du client (session de l'utilisateur).
//   Linux   : ~/.config/ardenlink/client.json
//   Windows : %APPDATA%\ARDENLINK\client.json
struct ClientConfig {
    QString server;
    QString email;
    QString clientToken;  // prefixe alc_

    static QString defaultPath();
    static ClientConfig load(const QString &path, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
};

// Ecriture atomique d'un JSON, lisible uniquement par son proprietaire.
bool writePrivateJson(const QString &path, const QJsonObject &obj, QString *error);
QJsonObject readJson(const QString &path, QString *error);

} // namespace ardenlink
