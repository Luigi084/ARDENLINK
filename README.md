# ARDENLINK

**Par Luigi Laplace.**

Accès à distance à faible latence entre tes PC, comme Parsec, mais aussi **sous Linux**, et sans limite à 3440x1440 : jusqu'au **5120x1440**.

- **Une seule appli**, hôte et client à la fois : ton PC est visible sur ton compte et accepte les connexions, et depuis n'importe quel autre appareil tu vois tous tes PC dans une fenêtre, tu choisis, tu te connectes.
- **Un compte**, une liste de PC avec leur état en ligne en temps réel.
- **Aucun VPN à installer ni à configurer** : la connexion pair à pair traverse les box toutes seules, avec un relais de secours si ce n'est pas possible.
- **Service en arrière-plan** : un PC hôte est joignable dès le démarrage, même sans session ouverte.
- **Windows, Linux (Fedora KDE en priorité), macOS, Android.**

> État : en développement. Compte, liste des PC en temps réel, hébergement en un clic, mises à jour automatiques et **affichage du PC distant en réseau local** (appairage automatique, tes raccourcis) fonctionnent sous Linux. Prochaines étapes : connexion depuis l'extérieur, installeur Windows, invitations et partage de PC.

## Aperçu

| ![Liste des PC](docs/images/liste-des-pc.png) |
|:--:|
| **Tous tes PC sur une fenêtre**, à jour en temps réel : en ligne ou non, système, GPU, encodeurs disponibles. Un clic pour se connecter. |

| ![Raccourcis](docs/images/raccourcis.png) | ![Héberger ce PC](docs/images/hote.png) |
|:--:|:--:|
| **Raccourcis configurables** comme dans Parsec, enregistrés par touche physique (valables quelle que soit la disposition du clavier). | **Héberger ce PC en un clic**, sans terminal ; lancement automatique, réduit dans la barre des tâches. |

## Installer

**Fedora** : télécharge le paquet `.rpm` de la [dernière version](https://github.com/Luigi084/ARDENLINK/releases/latest) et ouvre-le (Discover), ou :

```
sudo dnf install ./ardenlink-*.x86_64.rpm
```

Les mises à jour sont ensuite proposées par l'appli elle-même.

Pour **afficher** un PC depuis Fedora, le décodage H.264 / HEVC demande la version complète de FFmpeg (RPM Fusion) :
`sudo dnf swap -y ffmpeg-free ffmpeg --allowerasing` (ou `sudo dnf install -y libavcodec-freeworld`).

**Windows** : télécharge `ARDENLINK-…-setup.exe` de la [dernière version](https://github.com/Luigi084/ARDENLINK/releases/latest) et lance-le. L'appli se met ensuite à jour toute seule.

**macOS, Android** : à venir.

## Organisation du dépôt

| Dossier   | Contenu |
|-----------|---------|
| `server/` | Serveur de comptes, présence et mise en relation (Python / FastAPI), à héberger soi-même avec coturn |
| `app/`    | Appli ARDENLINK en C++20 / Qt6 : `libardenlink` (cœur), `ardenlinkd` (agent hôte), `ardenlink` (interface) |
| `docs/`   | Architecture, protocole, installation |

## Architecture en bref

```
        ┌──────────────── serveur ARDENLINK (auto-hébergé) ────────────────┐
        │  API + WebSocket (comptes, PC, présence, mise en relation)       │
        │  coturn (STUN / TURN : découverte d'adresse et relais de secours) │
        └──────────────────────────────────────────────────────────────────┘
                 ▲ signalisation uniquement                ▲
                 │                                          │
   ┌─────────────┴───────────┐   flux vidéo/audio/entrées   ┌┴────────────────────────┐
   │ PC hôte                 │◄────── pair à pair ─────────►│ Client                  │
   │ ardenlinkd (service)    │   (ou via relais TURN)       │ ardenlink (interface)   │
   │ capture + encodage GPU  │                              │ décodage + affichage    │
   └─────────────────────────┘                              └─────────────────────────┘
```

Le serveur ne voit jamais passer le flux vidéo : il met les appareils d'un même compte en relation, rien de plus. Détails dans [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

## Licence

GPLv3, voir [`LICENSE`](LICENSE). ARDENLINK s'appuie sur des briques open source du streaming de jeu (Sunshine, Moonlight), elles aussi sous GPLv3.
