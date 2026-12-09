# ARDENLINK — appli (C++20 / Qt6)

| Cible | Rôle |
|-------|------|
| `ardenlink_core` | cœur commun : configuration, API, WebSocket (présence + signalisation), détection matérielle |
| `ardenlinkd` | agent hôte, en service : garde le PC en ligne sur le compte, publie ses capacités, répond aux demandes de connexion |
| `ardenlink` | interface : connexion au compte, liste des PC en temps réel, **hébergement de ce PC sans terminal**, réglages (raccourcis façon Parsec), icône dans la barre des tâches |

Qt 6.4 minimum.

## Fedora : compiler soi-même (développement)

Pour simplement installer ARDENLINK, prends le paquet `.rpm` des [versions publiées](https://github.com/Luigi084/ARDENLINK/releases). Paquet local : `cmake -S app -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build && (cd build && cpack -G RPM)`.

```
sudo dnf install -y git cmake ninja-build gcc-c++ qt6-qtbase-devel qt6-qtwebsockets-devel libva-utils pciutils
git clone https://github.com/Luigi084/ARDENLINK.git ~/ARDENLINK
# encodage materiel H.264/HEVC en VAAPI (le Mesa de Fedora le desactive pour des raisons de brevets)
sudo dnf install -y https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-$(rpm -E %fedora).noarch.rpm
sudo dnf upgrade --refresh -y
sudo dnf install -y mesa-va-drivers-freeworld
cmake -S ~/ARDENLINK/app -B ~/ARDENLINK/build -G Ninja
cmake --build ~/ARDENLINK/build
sudo cmake --install ~/ARDENLINK/build
```

Ensuite, **tout se fait depuis l'appli `ARDENLINK`** (menu des applications) :
connexion au compte, puis **Héberger ce PC** : l'appli inscrit le PC, installe et démarre le service
(le mot de passe administrateur est demandé dans une fenêtre, via polkit).
L'appli se lance à l'ouverture de session, réduite dans la barre des tâches.

Les paquets d'installation (RPM, installeur Windows) remplaceront ces commandes de compilation.

### En ligne de commande (facultatif)

Inscrire le PC sur ton compte, puis démarrer le service :

```
sudo /usr/local/bin/ardenlinkd enroll --name "Supercalculateur"
sudo systemctl daemon-reload
sudo systemctl enable --now ardenlinkd
journalctl -u ardenlinkd -f
```

Le chemin complet est nécessaire avec `sudo` : sous Fedora, `sudo` ne cherche pas dans `/usr/local/bin`.

## Commandes de l'agent

| Commande | Rôle |
|----------|------|
| `ardenlinkd enroll [--name NOM] [--server URL]` | inscrit ce PC sur le compte (demande e-mail et mot de passe) |
| `ardenlinkd run` | fait tourner l'agent (utilisé par le service) |
| `ardenlinkd status` | état de l'inscription et du serveur |
| `ardenlinkd info` | capacités détectées : GPU, encodeurs (vainfo), adresses |
| `ardenlinkd install` / `uninstall` | utilisés par l'appli (via pkexec) : écrit la config et active le service / l'inverse |

Configuration : `/etc/ardenlink/agent.json` (Linux, droits 600), `%ProgramData%\ARDENLINK\agent.json` (Windows).
Le mot de passe n'est jamais enregistré : il sert une fois à obtenir le jeton propre au PC.

## Encodeurs détectés (référence)

| GPU | Encodage VAAPI (Mesa freeworld) | Remarque |
|-----|------|----------|
| Radeon RX Vega 56/64 (Vega 10) | H.264, HEVC Main | max. 4096x2176 → 5120x1440 en mode tuiles |
