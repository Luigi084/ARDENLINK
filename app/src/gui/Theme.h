// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

class QApplication;

namespace ardenlink::theme {

// Couleurs du logo ARDENLINK
inline const QColor kBlue{0x3B, 0x82, 0xF6};      // losange
inline const QColor kCyan{0x3F, 0xC8, 0xE8};      // points
inline const QColor kLink{0x63, 0x66, 0xF1};      // "LINK"
inline const QColor kBg{0x1C, 0x1D, 0x21};
inline const QColor kCard{0x26, 0x28, 0x2E};
inline const QColor kText{0xE6, 0xE8, 0xF0};
inline const QColor kMuted{0x8B, 0x90, 0xA0};
inline const QColor kOnline{0x34, 0xD3, 0x99};

void apply(QApplication &app);          // theme sombre facon Parsec
QIcon appIcon();                         // losange du logo, dessine (pas de fichier image)
QPixmap logo(int height);                // losange + "ARDENLINK"

} // namespace ardenlink::theme
