# Architecture d'ARDENLINK

## Composants

### 1. Serveur (`server/`)
- **API HTTP** : connexion, liste des PC, inscription d'un PC, identifiants TURN temporaires.
- **WebSocket** : présence en temps réel et relais des messages de signalisation entre appareils **du même compte**.
- **coturn** : STUN (découverte de l'adresse publique) et TURN (relais quand le pair à pair échoue). Identifiants temporaires par HMAC (`use-auth-secret`), valables 12 h.
- Déploiement de référence : VM Ubuntu Server, API exposée par Cloudflare Tunnel (aucun port web ouvert), coturn en direct sur 3478 + plage de relais UDP.

### 2. Appli (`app/`, C++20 / Qt6)
- **`libardenlink`** : cœur commun (client API, WebSocket, configuration, découverte réseau).
- **`ardenlinkd`** : agent hôte, en service système (systemd / service Windows). Il s'inscrit sur le compte, signale sa présence, publie ses capacités (GPU, encodeurs, résolutions) et répond aux demandes de connexion.
- **`ardenlink`** : interface. Connexion au compte, liste des PC en temps réel, connexion, réglages d'hébergement.

## Jetons

| Jeton | Préfixe | Obtenu par | Sert à |
|-------|---------|-----------|--------|
| client | `alc_` | `POST /login` | lister / gérer les PC, se connecter |
| hôte   | `alh_` | `POST /devices` (avec un jeton client) | WebSocket de l'agent d'un PC |

Les jetons sont stockés hachés (SHA-256) côté serveur. Retirer un PC du compte révoque son jeton et coupe sa session.

## Protocole WebSocket (`/api/v1/ws`)

Premier message obligatoire : `{"type":"auth","token":"..."}`. Jamais de jeton dans l'URL.

| Sens | Message | Rôle |
|------|---------|------|
| S→C | `hello` | identifiant de session, liste des PC (client) |
| S→C | `device` / `device_removed` | changement d'état d'un PC |
| H→S | `host_info` | capacités publiées par l'hôte |
| C→S | `connect {device_id, params}` | demande de connexion |
| S→H | `connect_request {session, from, params}` | transmise à l'hôte |
| S→C | `connect_pending {session, to}` | identifiant de l'hôte joint |
| ↔   | `signal {to, session, payload}` | offre / réponse / candidats ICE, relayés tels quels |
| S→* | `ping` (toutes les 25 s) | maintien de la connexion |

## Établissement d'une session (cible)

1. Le client envoie `connect` ; l'hôte reçoit `connect_request`.
2. Les deux récupèrent les serveurs STUN/TURN (`GET /ice`) et rassemblent leurs candidats : LAN, IPv6 publique, IPv4 publique (STUN), relais (TURN).
3. Échange des candidats par `signal`, tests de connectivité ICE, choix du meilleur chemin : LAN > IPv6 direct > IPv4 direct (perçage de NAT) > relais TURN.
4. Le flux (vidéo, audio, entrées) passe dans ce chemin, chiffré de bout en bout.

## Vidéo

- Encodage matériel : VAAPI (Linux), AMF / NVENC / QuickSync (Windows), VideoToolbox (macOS).
- Codecs : HEVC par défaut, AV1 si l'hôte et le client le permettent, H.264 en secours.
- **5120x1440** : les encodeurs H.264 sont limités à 4096 px de large ; les GPU plus anciens (ex. Vega, max. 4096x2176 en HEVC) passent en **mode tuiles** : écran découpé en deux moitiés 2560x1440 encodées en parallèle (une par GPU si deux GPU), recollées par le client.
