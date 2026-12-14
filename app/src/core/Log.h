// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QString>

namespace ardenlink::log {

// Journal sur la sortie d'erreur, horodate. Sous systemd, il part dans journalctl.
void info(const QString &msg);
void warn(const QString &msg);
void error(const QString &msg);

// Journal dans un fichier plutot que sur la sortie d'erreur (service Windows)
void setFile(const QString &path);

} // namespace ardenlink::log
