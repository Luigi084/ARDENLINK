// ARDENLINK - Luigi Laplace - GPLv3
#include "StreamWindow.h"
#include "Log.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QThread>

#ifdef Q_OS_WIN
#  include <windows.h>
#  include <QSet>
#endif

namespace ardenlink {

#ifdef Q_OS_WIN
// ---------------------------------------------------------------------------------------------
// Fenêtres ouvertes, barres des tâches cachées et capture des raccourcis clavier
// ---------------------------------------------------------------------------------------------
static QList<StreamWindow *> s_windows;
static QList<HWND> s_hiddenTaskbars;
static HHOOK s_hook = nullptr;
static QSet<DWORD> s_forwarded;     // touches parties vers l'affichage (leur relâchement aussi)
static bool s_winHeld = false;      // touche Windows enfoncée (capturée, donc absente de l'état du clavier)

static HWND hwndOf(StreamWindow *w)
{
    return reinterpret_cast<HWND>(w->winId());
}

static StreamWindow *foregroundStream()
{
    const HWND fg = GetForegroundWindow();
    for (StreamWindow *w : std::as_const(s_windows))
        if (hwndOf(w) == fg)
            return w;
    return nullptr;
}

// Affichage qui a le clavier : la fenêtre enfant qui a le focus, sinon la première
static HWND displayTarget(HWND container)
{
    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (GetGUIThreadInfo(GetWindowThreadProcessId(container, nullptr), &gti) && gti.hwndFocus &&
        gti.hwndFocus != container && IsChild(container, gti.hwndFocus))
        return gti.hwndFocus;
    return FindWindowExW(container, nullptr, nullptr, nullptr);
}

static bool isModifier(DWORD vk)
{
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
        return true;
    default:
        return false;
    }
}

// Raccourcis clavier vers le PC distant : quand la fenêtre d'ARDENLINK est au premier plan, une
// touche frappée avec Ctrl, Alt ou Windows (et la touche Windows elle-même) est retirée avant que
// Windows ne la traite (raccourcis globaux, menu Démarrer…) et remise directement à l'affichage,
// qui l'envoie au PC distant. Les touches de modification seules passent normalement.
static LRESULT CALLBACK keyboardHook(int code, WPARAM wParam, LPARAM lParam)
{
    if (code != HC_ACTION)
        return CallNextHookEx(s_hook, code, wParam, lParam);
    const auto *k = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
    const bool down = !(k->flags & LLKHF_UP);
    const DWORD vk = k->vkCode;
    const bool isWin = vk == VK_LWIN || vk == VK_RWIN;

    StreamWindow *w = (k->flags & LLKHF_INJECTED) ? nullptr : foregroundStream();
    if (!w) {
        if (isWin && !down)
            s_winHeld = false;
        if (!down)
            s_forwarded.remove(vk);
        return CallNextHookEx(s_hook, code, wParam, lParam);
    }
    if (isModifier(vk))
        return CallNextHookEx(s_hook, code, wParam, lParam);

    const bool ctrl = GetAsyncKeyState(VK_CONTROL) & 0x8000;
    const bool alt = GetAsyncKeyState(VK_MENU) & 0x8000;
    if (isWin)
        s_winHeld = down;
    const bool wasForwarded = s_forwarded.contains(vk);
    // Ctrl+Alt+Suppr est réservé à Windows (et ne passe de toute façon pas par ici)
    if (ctrl && alt && vk == VK_DELETE)
        return CallNextHookEx(s_hook, code, wParam, lParam);
    if (!(isWin || ctrl || alt || s_winHeld || wasForwarded))
        return CallNextHookEx(s_hook, code, wParam, lParam);

    const HWND target = displayTarget(hwndOf(w));
    if (!target)
        return CallNextHookEx(s_hook, code, wParam, lParam);
    LPARAM lp = 1 | (LPARAM(k->scanCode & 0xFF) << 16);
    if (k->flags & LLKHF_EXTENDED)
        lp |= LPARAM(1) << 24;
    if (alt)
        lp |= LPARAM(1) << 29;
    if (!down)
        lp |= (LPARAM(1) << 30) | (LPARAM(1) << 31);
    else if (wasForwarded)
        lp |= LPARAM(1) << 30;   // répétition (touche maintenue)
    const UINT msg = alt ? (down ? WM_SYSKEYDOWN : WM_SYSKEYUP) : (down ? WM_KEYDOWN : WM_KEYUP);
    PostMessageW(target, msg, vk, lp);
    if (down)
        s_forwarded.insert(vk);
    else
        s_forwarded.remove(vk);
    return 1;
}

static QList<HWND> taskbarsOn(HMONITOR mon)
{
    QList<HWND> out;
    for (const wchar_t *cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND h = nullptr;
        while ((h = FindWindowExW(nullptr, h, cls, nullptr)) != nullptr)
            if (!mon || MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) == mon)
                out << h;
    }
    return out;
}
#endif

// ---------------------------------------------------------------------------------------------

bool StreamWindow::supported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

void StreamWindow::restoreTaskbars()
{
#ifdef Q_OS_WIN
    for (HWND h : taskbarsOn(nullptr))
        if (!IsWindowVisible(h))
            ShowWindow(h, SW_SHOWNA);
#endif
}

StreamWindow::StreamWindow(const QString &title, QScreen *screen)
    : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("background:#000;"));
    setWindowTitle(title);
    if (screen) {
        setScreen(screen);
        setGeometry(screen->geometry());
    }
    // la barre des tâches de cet écran est cachée tant que la fenêtre est ouverte (Windows la remet
    // parfois, par exemple quand on clique sur l'autre écran) : vérifiée régulièrement
    m_taskbarTimer.setInterval(500);
    connect(&m_taskbarTimer, &QTimer::timeout, this, &StreamWindow::hideTaskbar);
#ifdef Q_OS_WIN
    winId();   // fenêtre native créée maintenant
    const HWND h = hwndOf(this);
    // les affichages (fenêtres enfants) ne sont pas repeints par Qt
    SetWindowLongPtrW(h, GWL_STYLE, GetWindowLongPtrW(h, GWL_STYLE) | WS_CLIPCHILDREN);
    s_windows << this;
    if (!s_hook)
        s_hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardHook, GetModuleHandleW(nullptr), 0);
#endif
}

StreamWindow::~StreamWindow()
{
#ifdef Q_OS_WIN
    s_windows.removeAll(this);
    if (s_windows.isEmpty()) {
        if (s_hook)
            UnhookWindowsHookEx(s_hook);
        s_hook = nullptr;
        s_forwarded.clear();
        s_winHeld = false;
        for (HWND t : std::as_const(s_hiddenTaskbars))
            if (IsWindow(t))
                ShowWindow(t, SW_SHOWNA);
        s_hiddenTaskbars.clear();
    }
#endif
}

QSize StreamWindow::pixelSize() const
{
    return size() * devicePixelRatioF();
}

void StreamWindow::adopt(QObject *o)
{
    if (o)
        o->setParent(this);
}

bool StreamWindow::start(const QString &program, const QList<QStringList> &args, QList<QProcessEnvironment> envs,
                         const QList<QRect> &places)
{
    show();
    hideTaskbar();
    m_taskbarTimer.start();
    for (int i = 0; i < args.size(); ++i) {
        const QRect r = places.value(i);
        QProcessEnvironment env = envs.value(i);
        env.insert(QStringLiteral("ARDENLINK_PARENT"), QString::number(quintptr(winId())));
        env.insert(QStringLiteral("ARDENLINK_WINDOW"),
                   QStringLiteral("%1,%2,%3,%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()));
        auto *p = new QProcess(this);
        p->setProcessChannelMode(QProcess::ForwardedChannels);
        p->setProcessEnvironment(env);
        connect(p, &QProcess::finished, this, [this] { stopAll(); });
        connect(p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart)
                stopAll();
        });
        m_procs << p;
        p->start(program, args.at(i));
        if (!p->waitForStarted(10000))
            return false;
        if (i + 1 < args.size())
            QThread::msleep(1500);   // la 1re moitié ouvre sa session avant la 2e
    }
    raise();
    activateWindow();
    return true;
}

void StreamWindow::hideTaskbar()
{
#ifdef Q_OS_WIN
    const HMONITOR mon = MonitorFromWindow(hwndOf(this), MONITOR_DEFAULTTONEAREST);
    for (HWND t : taskbarsOn(mon)) {
        if (IsWindowVisible(t))
            ShowWindow(t, SW_HIDE);
        if (!s_hiddenTaskbars.contains(t))
            s_hiddenTaskbars << t;
    }
#endif
}

void StreamWindow::focusDisplay()
{
#ifdef Q_OS_WIN
    // fenêtre activée (barre des tâches, Alt+Tab) : le clavier va à l'affichage, pas à la fenêtre vide
    const HWND h = hwndOf(this);
    if (GetForegroundWindow() != h)
        return;
    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (GetGUIThreadInfo(GetWindowThreadProcessId(h, nullptr), &gti) && gti.hwndFocus && IsChild(h, gti.hwndFocus))
        return;
    if (HWND child = FindWindowExW(h, nullptr, nullptr, nullptr))
        SetFocus(child);
#endif
}

bool StreamWindow::event(QEvent *e)
{
    if (e->type() == QEvent::WindowActivate)
        QTimer::singleShot(0, this, &StreamWindow::focusDisplay);
    return QWidget::event(e);
}

void StreamWindow::closeEvent(QCloseEvent *e)
{
    // fermée par Windows (fin de session) : les affichages sont arrêtés avec elle
    if (!m_closing) {
        e->ignore();
        stopAll();
        return;
    }
    QWidget::closeEvent(e);
}

void StreamWindow::stopAll()
{
    bool running = false;
    for (QProcess *p : std::as_const(m_procs)) {
        if (p->state() != QProcess::NotRunning) {
            p->terminate();
            running = true;
        }
    }
    if (!running) {
        m_closing = true;
        m_taskbarTimer.stop();
        close();   // WA_DeleteOnClose : barre des tâches remise dans le destructeur
        return;
    }
    QTimer::singleShot(3000, this, [this] {
        for (QProcess *p : std::as_const(m_procs))
            if (p->state() != QProcess::NotRunning)
                p->kill();
    });
}

} // namespace ardenlink
