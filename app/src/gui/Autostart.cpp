// ARDENLINK - Luigi Laplace - GPLv3
#include "Autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>

namespace ardenlink::autostart {

#if defined(Q_OS_WIN)
static const char *kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool isEnabled()
{
    return QSettings(QString::fromLatin1(kRunKey), QSettings::NativeFormat).contains(QStringLiteral("ARDENLINK"));
}

bool setEnabled(bool on)
{
    QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    if (on)
        run.setValue(QStringLiteral("ARDENLINK"),
                     QStringLiteral("\"%1\" --tray").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
    else
        run.remove(QStringLiteral("ARDENLINK"));
    run.sync();
    return run.status() == QSettings::NoError;
}

#elif defined(Q_OS_LINUX)
static QString desktopPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/autostart/ardenlink.desktop");
}

bool isEnabled()
{
    return QFile::exists(desktopPath());
}

bool setEnabled(bool on)
{
    const QString path = desktopPath();
    if (!on)
        return !QFile::exists(path) || QFile::remove(path);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    QTextStream t(&f);
    t << "[Desktop Entry]\n"
         "Type=Application\n"
         "Name=ARDENLINK\n"
         "Comment=Acces a distance a faible latence\n"
         "Exec=\"" << QCoreApplication::applicationFilePath() << "\" --tray\n"
         "Icon=ardenlink\n"
         "Terminal=false\n"
         "X-GNOME-Autostart-enabled=true\n"
         "X-KDE-autostart-after=panel\n";
    return true;
}

#else
bool isEnabled() { return false; }
bool setEnabled(bool) { return false; }
#endif

} // namespace ardenlink::autostart
