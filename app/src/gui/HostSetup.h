// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QString>

namespace ardenlink {

// Hébergement de ce PC depuis l'appli, sans terminal :
// inscription sur le compte (API) puis installation du service avec élévation graphique (pkexec / UAC).
namespace host {

struct Status {
    bool supported = false;   // hébergement possible depuis l'appli sur ce système
    bool installed = false;   // ce PC est inscrit et configuré
    bool active = false;      // le service tourne
    QString deviceId;
    QString name;
    bool streaming = false;   // moteur de streaming configure
};

Status status();

// Inscrit ce PC sous le nom donné et active le service. Retourne false avec un message en cas d'échec
// (dont l'annulation de la demande de mot de passe administrateur).
bool enable(const QString &server, const QString &clientToken, const QString &name, QString *error);

// Retire ce PC du compte et arrête le service.
bool disable(const QString &server, const QString &clientToken, QString *error);

// Installe / configure le moteur de streaming (Sunshine) sur ce PC deja heberge.
bool setupStreaming(QString *error);

// « PC dédié à l'hébergement » : session ouverte automatiquement, jamais de veille, écran virtuel
// à définition dynamique. *rebootNeeded : les réglages de démarrage ont changé.
bool isDedicated();
bool setDedicated(bool on, bool *rebootNeeded, QString *error);

} // namespace host
} // namespace ardenlink
