# ardenlink-stream

Affichage du PC distant d'ARDENLINK : [Moonlight-qt](https://github.com/moonlight-stream/moonlight-qt) (GPLv3),
compilé à une version précise (`MOONLIGHT_COMMIT` dans `build.sh`) avec les modifications de `patches/` :

- **raccourcis ARDENLINK** transmis par l'appli (variable `ARDENLINK_HOTKEYS`, format
  `action=mods:keycodeSDL:scancodeSDL;…`, mods `c`/`a`/`s`/`g`) : `disconnect`, `window_mode`, `detach_mouse`, `menu`,
  `immersive`, `send_cad` (Ctrl+Alt+Suppr), `ignore`. Interceptés avant tout envoi à l'hôte, jamais transmis ;
- réglages et appairages séparés de Moonlight (`ARDENLINK/ardenlink-stream`) ;
- titre de fenêtre « <PC> - ARDENLINK ».

L'appli ARDENLINK le lance (`list`, `pair --pin`, `stream … Desktop`) : l'utilisateur ne le voit jamais seul.

Compilation : `stream/build.sh /tmp/stream` (Qt 6 Quick/Svg, SDL2, SDL2_ttf, FFmpeg, libva, Opus, OpenSSL).
