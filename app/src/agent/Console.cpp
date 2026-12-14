// ARDENLINK - Luigi Laplace - GPLv3
#include "Console.h"

#include <QFile>
#include <QTextStream>
#include <cstdio>

#ifdef Q_OS_WIN
#  include <windows.h>
#else
#  include <termios.h>
#  include <unistd.h>
#endif

namespace ardenlink::console {

static QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}

static QTextStream &in()
{
    static QTextStream s(stdin);
    return s;
}

static QString g_outFile;

void setOutputFile(const QString &path)
{
    g_outFile = path;
}

void print(const QString &text)
{
    if (!g_outFile.isEmpty()) {
        // commande lancee par l'appli en administrateur (Windows) : pas de console a lire, un fichier
        QFile f(g_outFile);
        if (f.open(QIODevice::Append | QIODevice::Text))
            f.write(text.toUtf8() + '\n');
        return;
    }
    out() << text << '\n';
    out().flush();
}

QString prompt(const QString &question)
{
    out() << question;
    out().flush();
    return in().readLine().trimmed();
}

QString promptHidden(const QString &question)
{
    out() << question;
    out().flush();
#ifdef Q_OS_WIN
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    GetConsoleMode(h, &mode);
    SetConsoleMode(h, mode & ~ENABLE_ECHO_INPUT);
    const QString s = in().readLine();
    SetConsoleMode(h, mode);
#else
    termios old{};
    const bool tty = tcgetattr(STDIN_FILENO, &old) == 0;
    if (tty) {
        termios t = old;
        t.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        tcsetattr(STDIN_FILENO, TCSANOW, &t);
    }
    const QString s = in().readLine();
    if (tty)
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
#endif
    out() << '\n';
    out().flush();
    return s;
}

} // namespace ardenlink::console
