// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QString>

namespace ardenlink::console {

QString prompt(const QString &question);          // saisie visible
QString promptHidden(const QString &question);    // saisie masquee (mot de passe)
void print(const QString &text);
void setOutputFile(const QString &path);   // sortie dans un fichier (commandes lancees par l'appli sous Windows)

} // namespace ardenlink::console
