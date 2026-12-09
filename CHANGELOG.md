# Historique des versions d'ARDENLINK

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
