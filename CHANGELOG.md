# Historique des versions d'ARDENLINK

## 0.13.0 — 24 décembre 2026
- Client Windows, plein écran : l'affichage s'ouvre dans **une seule fenêtre d'ARDENLINK**, même en mode tuiles (les deux moitiés y sont des fenêtres enfants côte à côte). Elle n'est plus « toujours au-dessus » : une fenêtre du PC client peut passer par-dessus sans casser l'autre moitié.
- La barre des tâches de l'écran couvert reste cachée pendant l'affichage, même quand on travaille sur l'autre écran du PC client (remise à la fermeture, et au démarrage de l'appli après une fermeture brutale).
- Raccourcis clavier vers le PC distant : quand la fenêtre d'ARDENLINK est au premier plan, Ctrl / Alt / Windows + touche (ex. Ctrl+Alt+T) et la touche Windows partent vers le PC distant au lieu d'être pris par le PC client. Alt+F4 aussi. Ctrl+Alt+Suppr reste réservé à Windows.

## 0.12.0 — 14 décembre 2026
- **Hébergement sous Windows** (premier essai) : « Héberger ce PC » depuis l'appli, avec une seule demande d'autorisation administrateur (UAC).
  - Agent ARDENLINK en service Windows (compte système, démarre avec le PC, redémarre s'il s'arrête), journal dans `C:\ProgramData\ARDENLINK\agent.log`. Configuration lisible seulement par le système et les administrateurs.
  - Moteur : Apollo 0.4.6 (version de Sunshine, GPLv3), téléchargé et vérifié par son empreinte SHA-256, installé en silence. Écran virtuel créé à chaque connexion à la définition et à la fréquence du client (pilote SudoVDA). Identifiants aléatoires, icône de notification désactivée, interface web limitée à ce PC, raccourcis retirés.
  - Appairage automatique : le client reçoit clavier, souris, manette et presse-papiers, et l'écran virtuel à chaque connexion.
  - Encodeurs déduits de la carte graphique (AV1 pour Radeon RX 7000 / 9000, GeForce RTX 40 / 50, Intel Arc).
- Client : au-delà de 4096 pixels de large, l'AV1 est imposé si l'hôte le sait encoder (codec en automatique).
- L'installeur Windows arrête puis relance le service de l'agent pendant les mises à jour, et le retire à la désinstallation.

## 0.11.0 — 14 décembre 2026
- Mode tuiles : retour à un seul écran de 5120 x 1440 (bureau d'un seul tenant, fenêtres en plein écran sur toute la largeur). Sur un hôte à deux cartes graphiques, la moitié droite est encodée par la 2e carte (moteur rev. 4 : `ARDENLINK_ENCODE_DEVICE`, conversion faite par la carte de capture directement dans les images de la carte d'encodage).
- Écran virtuel : 5120 x 1440 à 120 Hz.
- La 0.10.0 (un écran par carte) est abandonnée : le bureau était coupé en deux écrans.

## 0.10.0 — 14 décembre 2026
- Mode tuiles sur deux cartes graphiques : un écran virtuel par carte, côte à côte. Chaque moitié est filmée et encodée par sa propre carte (moteur 1 sur le 1er écran, moteur 2 sur le 2e), ce qui permet le 5120 x 1440 à 120 Hz sur un hôte à deux Vega. Avec une seule carte, l'ancien découpage d'un écran en deux zones reste utilisé.
- « PC dédié à l'hébergement » : ajoute un 2e écran virtuel sur une sortie libre de la 2e carte graphique, s'il y en a une.

## 0.9.2 — 14 décembre 2026
- Mises à jour : le paquet non signé est accepté par rpm 6 (`--nosignature`, fichier téléchargé en HTTPS depuis GitHub). Si la nouvelle version demande un Qt plus récent, le système entier est mis à jour avant (au lieu de ne monter que Qt, ce qui cassait KWin).

## 0.9.1 — 14 décembre 2026
- Écran virtuel : les modes à 120 Hz (1280 x 800, 1920 x 1080, 2560 x 1440) passent dans une 2e extension CTA, et l'extension DisplayID ne garde que le 5120 x 1440 à 60 Hz. Description validée sur le Supercalculateur (KWin démarre, modes à 120 Hz disponibles). Le 5120 x 1440 à 120 Hz est retiré.
- Mises à jour d'ARDENLINK (et du moteur) par `rpm` seul : elles n'entraînent plus de mise à jour partielle du système (une mise à jour à moitié faite de Qt / KDE empêchait la session de démarrer). dnf n'est utilisé que si une nouvelle dépendance manque.

## 0.9.0 — 14 décembre 2026
- **120 Hz** : l'écran virtuel de l'hôte propose aussi 1280 x 800, 1920 x 1080, 2560 x 1440 et 5120 x 1440 à 120 Hz, et prend la fréquence demandée par le client (Réglages → Client → Images par seconde), en plus de sa définition. Mode tuiles compris.
- Hôte : la nouvelle description de l'écran virtuel est installée automatiquement à la mise à jour (prise en compte au prochain redémarrage).
- Choix de la définition : quand aucune ne tient dans l'écran du client, la plus proche (et non la plus grande) est prise.

## 0.8.0 — 13 décembre 2026
- **PC dédié à l'hébergement** (Réglages → Hôte, Linux) : en une case, ce PC ouvre sa session tout seul au démarrage (Plasma Login Manager, SDDM ou GDM), ne se met jamais en veille, n'éteint ni ne verrouille l'écran, et reçoit un écran virtuel (1280 x 720 à 5120 x 1440) sur une sortie vidéo libre, qui prend la définition de l'appareil qui se connecte. Plus aucune commande à taper pour préparer un hôte sans écran. Décocher annule tout (redémarrage proposé).
- Description de l'écran virtuel fournie avec ARDENLINK (`/usr/share/ardenlink/ardenlink-virtuel.bin`, générateur `deploy/linux/make_edid.py`).

## 0.7.0 — 10 décembre 2026
- **Connexion depuis l'extérieur sans redirection de ports (étage 2)** : hors du réseau local, ARDENLINK ouvre un tunnel chiffré (WebRTC) vers l'hôte, négocié par le serveur ARDENLINK, en direct quand c'est possible, sinon par le relais TURN du serveur. L'affichage passe par ce tunnel : rien à ouvrir sur la box de l'hôte, plusieurs hôtes possibles derrière la même box. Si le tunnel échoue, l'adresse publique (redirections) reste essayée.
- Agent hôte : n'accepte dans le tunnel que les ports des moteurs de streaming.

## 0.6.7 — 9 décembre 2026
- Mode tuiles : glisser une fenêtre ou une sélection d'une moitié à l'autre suit exactement la souris, sans second curseur ni saut au relâchement. Pendant le glisser, la fenêtre de départ envoie la position réelle du curseur, même hors de sa moitié, et le moteur ARDENLINK (révision 3) l'accepte sur tout le bureau. Le curseur de Windows reste caché.
- Hôte : souris virtuelle du moteur sans accélération sous KDE.

## 0.6.6 — 9 décembre 2026
- Mode tuiles : déplacer une fenêtre ou faire une sélection d'une moitié à l'autre ne bute plus au milieu de l'écran (bouton enfoncé hors de la moitié de départ : déplacement relatif transmis à l'hôte).
- Mode tuiles : la moitié gauche ne se branche plus par erreur sur le 2e moteur (« An app is already running » sur la moitié droite) ; les moteurs sont toujours désignés avec leur port.
- Hôte : les deux moteurs sont remis à zéro juste avant l'ouverture des deux moitiés.

## 0.6.5 — 9 décembre 2026
- Mode tuiles : l'agent pilote l'écran de l'hôte en prenant directement l'identité de l'utilisateur (« Failed to start transient service unit » corrigé).
- Mode tuiles : les deux moitiés passent au-dessus de la barre des tâches de Windows.

## 0.6.4 — 9 décembre 2026
- **Connexion depuis l'extérieur (étage 1)** : l'hôte annonce son adresse IPv4 publique ; hors du réseau local, le client s'y connecte. Il faut rediriger les ports des moteurs sur la box de l'hôte (voir docs/CONNEXION_EXTERIEURE.md).

## 0.6.3 — 9 décembre 2026
- Mode tuiles : la souris passe proprement d'une moitié à l'autre. Seule la fenêtre sous le curseur envoie sa position (la fenêtre quittée renvoyait une position collée à son bord : allers-retours et curseur bloqué à la jonction).
- Moteur (révision 2) : le curseur est dessiné au bon endroit dans la moitié droite (il était invisible à droite et dupliqué quand on revenait à gauche).
- Hôte : « Mettre à jour le moteur » installe aussi les nouvelles compilations du moteur ARDENLINK.

## 0.6.2 — 9 décembre 2026
- Mode tuiles : l'écran de l'hôte est piloté depuis la session de l'utilisateur (systemd-run --user), avec tout son environnement graphique (« aucun écran » corrigé).
- Hôte : l'état du moteur de streaming est relu à chaque demande de connexion (plus de « moteur pas prêt » juste après le démarrage du PC).

## 0.6.1 — 9 décembre 2026
- Mode tuiles : l'agent hôte peut maintenant lire la configuration du 2e moteur et piloter l'écran de la session (le service était isolé du dossier personnel et de /run/user, le mode tuiles n'était jamais proposé).
- Réglages → Hôte : bouton « Mettre à jour le moteur » toujours disponible.

## 0.6.0 — 9 décembre 2026
- **Mode tuiles** : un écran 5120 x 1440 (ou plus large que l'encodeur de l'hôte) est affiché en vraie définition. L'hôte passe son écran en 5120 x 1440, deux moteurs de streaming en filment chacun une moitié (2560 x 1440, sous la limite de 4096 pixels des Vega 64), et le client affiche les deux moitiés côte à côte, sans bord. Une seule souris passe d'une moitié à l'autre, le son sort une fois, le raccourci pour quitter ferme les deux.
- Hôte : moteur de streaming ARDENLINK (Sunshine recompilé avec la zone de capture), installé et configuré par « Installer le moteur de streaming » ; 2e moteur (ports 49984-50010) et son appairage automatique.
- Hôte : script d'adaptation de l'écran installé avec ARDENLINK (`/usr/libexec/ardenlink/ardenlink-mode`).
- Client : Réglages → Client → « Mode tuiles » (Oui par défaut ; Non = définition réduite).

## 0.5.2 — 9 décembre 2026
- Hôte : chaque connexion ouvre une nouvelle session (la session restée ouverte est fermée), pour que l'écran de l'hôte reprenne la définition du client qui se connecte.

## 0.5.1 — 9 décembre 2026
- Raccourci pour quitter (Ctrl+Alt+à) corrigé sous Windows avec un clavier AZERTY : les touches de la rangée des chiffres sont reconnues selon la disposition du clavier.
- Écran 5120 x 1440 et hôte sans encodeur AV1 (ex. Vega 64) : la résolution est réduite automatiquement en gardant les proportions (3840 x 1080) au lieu d'afficher « Aucune vidéo reçue ».
- Hôte Linux : capture d'écran KMS imposée (la capture Wayland ne fonctionne pas sous KDE).

## 0.5.0 — 9 décembre 2026
- **ARDENLINK pour Windows** : installeur en français (ARDENLINK-0.5.0-setup.exe), affichage du PC distant inclus, lancement automatique réduit dans la barre des tâches, mises à jour automatiques.
- L'icône de Sunshine n'apparaît plus dans la barre des tâches de l'hôte : ARDENLINK est la seule appli visible.

## 0.4.0 — 9 décembre 2026
- **Affichage du PC distant** : « Se connecter » ouvre le bureau du PC en plein écran (réseau local pour l'instant).
- Première connexion : appairage automatique en une seconde, sans code à saisir ; ensuite connexion directe.
- Tes raccourcis ARDENLINK pendant la session : Ctrl+Alt+à pour quitter, Ctrl+Alt+Fin pour envoyer Ctrl+Alt+Suppr, etc. Ils ne sont jamais transmis au PC distant.
- Réglages du client appliqués : résolution (jusqu'au 5120x1440), images par seconde, codec, décodeur, plein écran ou fenêtre, débit, statistiques.
- Le service de l'hôte utilise toujours celui du paquet (corrige un hôte resté hors ligne après le passage au paquet).

## 0.3.0 — 9 décembre 2026
- Moteur de streaming côté hôte : Réglages → Hôte → « Installer le moteur de streaming » installe et configure Sunshine tout seul (dépôt officiel LizardByte, capture d'écran directe, pare-feu, identifiants aléatoires). Fait automatiquement quand on héberge un nouveau PC.
- Appairage automatique : le PIN est échangé par le serveur de comptes et validé par l'agent, sans rien saisir.
- Prochaine version : affichage du PC distant dans ARDENLINK (bouton « Se connecter »).

## 0.2.0 — 9 décembre 2026
- Interface ARDENLINK : connexion au compte, liste de tes PC mise à jour en direct (en ligne / hors ligne, OS, GPU, encodeurs), renommer ou retirer un PC.
- Héberger ce PC en un clic, sans terminal : inscription et service installés par l'appli (mot de passe administrateur demandé dans une fenêtre).
- Démarrage avec la session, réduit dans la barre des tâches ; fermer la fenêtre la réduit ; une seule instance.
- Réglages façon Parsec : Client, Raccourcis (tes raccourcis Parsec par défaut), Hôte, Compte.
- Mises à jour automatiques : chaque version publiée est proposée au démarrage puis toutes les 6 heures.
- Paquet RPM pour Fedora.

## 0.1.0 — 9 décembre 2026
- Serveur de comptes, présence en temps réel, mise en relation, relais TURN.
- Agent hôte ardenlinkd : inscription, présence, détection GPU / encodeurs VAAPI, reconnexion automatique.
