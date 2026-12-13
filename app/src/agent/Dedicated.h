// ARDENLINK - Luigi Laplace - GPLv3
//
// « PC dédié à l'hébergement » (Linux) : tout ce qu'il faut pour un hôte sans écran, toujours joignable.
//  - ouverture de session automatique (Plasma Login Manager, SDDM ou GDM) ;
//  - jamais de veille, ni d'écran éteint ni de verrouillage ;
//  - écran virtuel (EDID ARDENLINK, définitions 1280x720 à 5120x1440) sur une sortie libre de la carte
//    graphique, que l'écran de l'hôte prend à la définition du client à chaque connexion.
// Les réglages de démarrage (noyau) changent : un redémarrage est nécessaire.
#pragma once

#include <QString>

namespace ardenlink::dedicated {

// Fichier témoin, et nom de la sortie de l'écran virtuel (lu par ardenlink-mode)
constexpr const char *kFlagFile = "/etc/ardenlink/dedie";
constexpr const char *kVirtualOutputFile = "/etc/ardenlink/ecran-virtuel";

bool isEnabled();

// Retourne false en cas d'échec ; *rebootNeeded vaut true si les réglages de démarrage ont changé.
bool enable(const QString &desktopUser, QString *log, bool *rebootNeeded);
bool disable(const QString &desktopUser, QString *log, bool *rebootNeeded);

}  // namespace ardenlink::dedicated
