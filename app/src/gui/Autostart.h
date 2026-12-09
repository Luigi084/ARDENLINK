// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

namespace ardenlink::autostart {

// Lancement automatique de l'appli à l'ouverture de session, réduite dans la barre (option --tray).
//   Linux   : ~/.config/autostart/ardenlink.desktop
//   Windows : HKCU\Software\Microsoft\Windows\CurrentVersion\Run
bool isEnabled();
bool setEnabled(bool on);

} // namespace ardenlink::autostart
