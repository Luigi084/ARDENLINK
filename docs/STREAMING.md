# Moteur de streaming d'ARDENLINK

## Choix (décembre 2026)

- **Hôte** : [Sunshine](https://github.com/LizardByte/Sunshine) (GPLv3), installé et piloté par l'agent `ardenlinkd`
  (aujourd'hui depuis le COPR de LizardByte ; à terme compilé et inclus dans le paquet ARDENLINK).
  L'utilisateur ne voit jamais sa page web ni ses identifiants.
- **Client** : `ardenlink-stream`, version modifiée de [Moonlight-qt](https://github.com/moonlight-stream/moonlight-qt) (GPLv3)
  sans son interface, lancée par l'appli ARDENLINK au clic sur « Se connecter ».

## Côté hôte (fait, 0.3.0)

`ardenlinkd install` / `setup-streaming` (root, via pkexec) :
1. paquet `Sunshine` (COPR `lizardbyte/beta`) ;
2. `setcap cap_sys_admin+p` sur le binaire (capture KMS) ;
3. utilisateur de la session ajouté au groupe `input` ;
4. ports Sunshine ouverts dans firewalld (l'API web 47990 reste locale) ;
5. identifiants aléatoires de l'API locale (`sunshine --creds`), gardés dans `/etc/ardenlink/agent.json` ;
6. service utilisateur `app-dev.lizardbyte.app.Sunshine` activé dans la session graphique.

## Appairage automatique (fait, 0.3.0)

1. Le client tire un PIN à 4 chiffres et envoie `signal {kind: pair_request, pin, client_name}` à l'hôte.
2. Le client lance `ardenlink-stream pair <adresse> --pin <PIN>`.
3. L'agent interroge `GET /api/pin` de Sunshine, trouve la demande, envoie `POST /api/pin {pairing_id, pin, name}`.
4. L'agent répond `signal {kind: pair_result, ok}`.

Les PC d'un même compte se font ainsi confiance sans aucune saisie.

## Côté client (fait, 0.4.0 ; réseau local)

`ardenlink-stream` = Moonlight-qt + modifications ARDENLINK :
- raccourcis ARDENLINK (Ctrl+Alt+à pour quitter, etc.) à la place des Ctrl+Alt+Maj+lettre codés en dur
  (`app/streaming/input/input.cpp`, `keyboard.cpp`) ;
- nom de fenêtre / icône ARDENLINK ;
- connexion depuis l'appli : `app/src/gui/Connector.cpp` (choix de l'adresse, `list` pour savoir si déjà appairé,
  sinon `pair --pin` + `pair_request` à l'agent, puis `stream` avec les réglages et `ARDENLINK_HOTKEYS`) ;
- plus tard : mode tuiles (5120x1440 sur les GPU limités à 4096 px), tunnel pair à pair.

Lancement par l'appli :
`ardenlink-stream stream <adresse> Desktop --resolution 5120x1440 --fps 60 --video-codec HEVC --display-mode fullscreen`

## Connexion

1. Réseau local : adresse LAN de l'hôte (même sous-réseau).
2. IPv6 publique de l'hôte.
3. Tunnel pair à pair ICE (candidats STUN) puis relais TURN (`turn.hpm-reprogrammation.com`).
