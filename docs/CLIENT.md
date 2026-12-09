# Client ARDENLINK — cahier des charges

## Raccourcis (configurables, façon Parsec)

Réglages → Raccourcis. Clic dans le champ, appui sur la combinaison ; Entrée efface.
Valeurs par défaut = réglages Parsec de Luigi.

| Action | Défaut | Effet |
|--------|--------|-------|
| `disconnect` | Ctrl+Alt+à | quitte la session (et le plein écran) |
| `menu` | Ctrl+Shift+, | ouvre l'overlay (stats, écran, qualité) |
| `switch_display` | Ctrl+Shift+D | passe à l'écran distant suivant |
| `send_cad` | Ctrl+Alt+Fin | envoie Ctrl+Alt+Suppr à l'hôte |
| `window_mode` | Ctrl+Shift+Z | bascule plein écran / fenêtré |
| `immersive` | Ctrl+Shift+I | mode immersif : Alt+Tab, touche Windows, etc. envoyés à l'hôte |
| `detach_mouse` | Ctrl+Alt+W | libère le curseur (recapturé au prochain clic) |
| `ignore` | (aucun) | combinaison jamais transmise à l'hôte (ex. push-to-talk) |

Règles :
- Interception **côté client, avant toute transmission** : une combinaison reconnue n'est jamais envoyée à l'hôte.
- Stockage par **touche physique** (scancode USB HID) + libellé affiché ; un raccourci reste valable quelle que soit la disposition du clavier (« à » AZERTY = position « 0 » QWERTY).
- Conflit (même combinaison sur deux actions) signalé dans l'interface.
- Les raccourcis fonctionnent aussi en mode immersif (seuls eux restent interceptés).

## Autres réglages client (à reprendre de Parsec)

| Réglage | Valeurs |
|---------|---------|
| Mode fenêtre à la connexion | Plein écran / Fenêtré |
| Overlay | Oui / Non |
| Avertissements réseau et performances | Oui / Non |
| Rendu | Vulkan / OpenGL / Direct3D 11 (Windows) / Metal (macOS) |
| Décodeur | Matériel auto / logiciel |
| Résolution demandée | Celle du client / personnalisée (jusqu'au 5120x1440) |
| Images/s | 60 / 120 / 144 / personnalisé |
| Codec préféré | Auto / AV1 / HEVC / H.264 |
| Débit max | Auto / valeur en Mbit/s |
