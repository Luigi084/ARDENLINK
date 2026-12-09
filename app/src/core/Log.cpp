// ARDENLINK - Luigi Laplace - GPLv3
#include "Log.h"

#include <QDateTime>
#include <QTextStream>
#include <cstdio>

namespace ardenlink::log {

static void write(const char *level, const QString &msg)
{
    static QTextStream err(stderr);
    // Sous systemd, journalctl horodate deja : on garde quand meme l'heure pour la console.
    err << QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")) << ' ' << level << ' ' << msg << '\n';
    err.flush();
}

void info(const QString &msg) { write("[info]", msg); }
void warn(const QString &msg) { write("[attention]", msg); }
void error(const QString &msg) { write("[erreur]", msg); }

} // namespace ardenlink::log
