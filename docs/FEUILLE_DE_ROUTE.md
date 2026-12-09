# Feuille de route d'ARDENLINK

## Règle de conception

Côté utilisateur, tout doit être **aussi simple que Parsec, voire plus** : un seul paquet / installeur par système
(moteurs inclus), aucun terminal, aucune page web, aucun message technique affiché. Les repères de Parsec sont gardés
(liste des PC, « Se connecter », raccourcis, barre des tâches) pour que changer d'outil ne demande aucun effort.

## Utilisateurs

ARDENLINK sert à plusieurs personnes :
- des personnes avec **leurs propres PC** et leur propre compte ;
- des personnes qui se connectent **aux PC de quelqu'un d'autre** (comme les amis / équipes de Parsec).

## Étapes

1. **Affichage du PC distant** : `ardenlink-stream` (Moonlight-qt adapté) côté client, Sunshine **inclus dans le paquet** côté hôte, bouton « Se connecter ». *(en cours)*
2. **Connexion depuis l'extérieur** : tunnel pair à pair ICE, relais TURN de secours.
3. **Installeur Windows** (moteurs inclus, mises à jour silencieuses).
4. **Invitations et partage de PC** :
   - Réglages → Compte → « Inviter quelqu'un » : lien / code limité dans le temps ; « J'ai une invitation » à la première ouverture ; inscriptions publiques fermées ;
   - PC → « Partager… » avec un compte : « voir seulement » ou « contrôle complet » ; PC affiché « partagé par … » chez l'invité ;
   - à la connexion d'un invité : fenêtre sur l'hôte « X veut se connecter : Accepter / Refuser » (ou autorisation permanente) ;
   - retrait du partage à tout moment (coupe la session).
5. Mode tuiles 5120x1440 sur les GPU limités à 4096 px (Vega), Android, macOS.
