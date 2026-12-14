// ARDENLINK - Luigi Laplace - GPLv3
#include "Log.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QTextStream>
#include <cstdio>

namespace ardenlink::log {

static QString g_file;
static QMutex g_mutex;

void setFile(const QString &path)
{
    QMutexLocker lock(&g_mutex);
    g_file = path;
    // journal limite : l'ancien est garde une fois (.1) au-dela de 5 Mo
    if (QFileInfo(path).size() > 5 * 1024 * 1024) {
        QFile::remove(path + QStringLiteral(".1"));
        QFile::rename(path, path + QStringLiteral(".1"));
    }
}

static void write(const char *level, const QString &msg)
{
    QMutexLocker lock(&g_mutex);
    const QString line = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")) + QLatin1Char(' ') +
                         QLatin1String(level) + QLatin1Char(' ') + msg;
    if (!g_file.isEmpty()) {
        // service Windows : pas de console, journal dans un fichier
        QFile f(g_file);
        if (f.open(QIODevice::Append | QIODevice::Text))
            f.write(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd ")).toUtf8() + line.toUtf8() + '\n');
        return;
    }
    static QTextStream err(stderr);
    // Sous systemd, journalctl horodate deja : on garde quand meme l'heure pour la console.
    err << line << '\n';
    err.flush();
}

void info(const QString &msg) { write("[info]", msg); }
void warn(const QString &msg) { write("[attention]", msg); }
void error(const QString &msg) { write("[erreur]", msg); }

} // namespace ardenlink::log
