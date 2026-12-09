// ARDENLINK - Luigi Laplace - GPLv3
#include "Hotkeys.h"

#include <QKeySequence>
#include <QSettings>

namespace ardenlink {

static constexpr auto kCtrl = Qt::ControlModifier;
static constexpr auto kAlt = Qt::AltModifier;
static constexpr auto kShift = Qt::ShiftModifier;

static Hotkey hk(Qt::KeyboardModifiers m, int key) { return Hotkey{m, key, 0}; }

QString Hotkey::text() const
{
    if (isEmpty())
        return {};
    QString s;
    if (mods & Qt::ControlModifier) s += QStringLiteral("Ctrl+");
    if (mods & Qt::AltModifier) s += QStringLiteral("Alt+");
    if (mods & Qt::ShiftModifier) s += QStringLiteral("Shift+");
    if (mods & Qt::MetaModifier) s += QStringLiteral("Meta+");
    QString k = QKeySequence(key).toString(QKeySequence::NativeText);
    if (key >= Qt::Key_A && key <= Qt::Key_Z)
        k = k.toUpper();
    else if (k.size() == 1)
        k = k.toLower();          // "À" -> "à", comme sur le clavier
    // touches dont le nom Qt est en anglais
    if (key == Qt::Key_End) k = QStringLiteral("Fin");
    else if (key == Qt::Key_Delete) k = QStringLiteral("Suppr");
    else if (key == Qt::Key_Home) k = QStringLiteral("Origine");
    else if (key == Qt::Key_Insert) k = QStringLiteral("Inser");
    return s + k;
}

bool Hotkey::sameAs(const Hotkey &o) const
{
    if (isEmpty() || o.isEmpty() || mods != o.mods)
        return false;
    if (scanCode && o.scanCode)
        return scanCode == o.scanCode;
    return key == o.key;
}

bool Hotkey::matches(Qt::KeyboardModifiers m, int k, quint32 sc) const
{
    if (isEmpty())
        return false;
    const auto relevant = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier;
    if ((m & relevant) != (mods & relevant))
        return false;
    if (scanCode && sc)
        return scanCode == sc;
    return key == k;
}

Hotkeys::Hotkeys()
{
    auto add = [this](const char *id, const QString &label, const QString &help, Hotkey def) {
        m_actions.append({QString::fromLatin1(id), label, help, def, def});
    };
    add("disconnect", QStringLiteral("Quitter la session"),
        QStringLiteral("Termine la connexion en cours et sort du plein écran."), hk(kCtrl | kAlt, Qt::Key_Agrave));
    add("menu", QStringLiteral("Menu"),
        QStringLiteral("Ouvre le menu superposé pendant une connexion."), hk(kCtrl | kShift, Qt::Key_Comma));
    add("switch_display", QStringLiteral("Changer d'écran"),
        QStringLiteral("Passe à l'écran suivant du PC distant."), hk(kCtrl | kShift, Qt::Key_D));
    add("send_cad", QStringLiteral("Envoyer Ctrl+Alt+Suppr"),
        QStringLiteral("Envoie Ctrl+Alt+Suppr au PC distant."), hk(kCtrl | kAlt, Qt::Key_End));
    add("window_mode", QStringLiteral("Plein écran / fenêtre"),
        QStringLiteral("Bascule entre plein écran et fenêtre."), hk(kCtrl | kShift, Qt::Key_Z));
    add("immersive", QStringLiteral("Mode immersif"),
        QStringLiteral("Envoie aussi Alt+Tab, la touche Windows, etc. au PC distant."), hk(kCtrl | kShift, Qt::Key_I));
    add("detach_mouse", QStringLiteral("Libérer la souris"),
        QStringLiteral("Libère le curseur ; il est recapturé au prochain clic."), hk(kCtrl | kAlt, Qt::Key_W));
    add("ignore", QStringLiteral("Raccourci ignoré"),
        QStringLiteral("Combinaison jamais transmise au PC distant (ex. push-to-talk Discord)."), Hotkey{});
}

const HotkeyAction *Hotkeys::find(const QString &id) const
{
    for (const auto &a : m_actions)
        if (a.id == id)
            return &a;
    return nullptr;
}

void Hotkeys::load()
{
    QSettings s;
    s.beginGroup(QStringLiteral("hotkeys"));
    for (auto &a : m_actions) {
        if (!s.contains(a.id + QStringLiteral("/key")))
            continue;
        a.value.key = s.value(a.id + QStringLiteral("/key")).toInt();
        a.value.mods = Qt::KeyboardModifiers(s.value(a.id + QStringLiteral("/mods")).toInt());
        a.value.scanCode = s.value(a.id + QStringLiteral("/scan")).toUInt();
    }
    s.endGroup();
}

void Hotkeys::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("hotkeys"));
    for (const auto &a : m_actions) {
        s.setValue(a.id + QStringLiteral("/key"), a.value.key);
        s.setValue(a.id + QStringLiteral("/mods"), int(a.value.mods.toInt()));
        s.setValue(a.id + QStringLiteral("/scan"), a.value.scanCode);
    }
    s.endGroup();
}

void Hotkeys::resetDefaults()
{
    for (auto &a : m_actions)
        a.value = a.defaultValue;
}

QStringList Hotkeys::conflicts() const
{
    QStringList out;
    for (int i = 0; i < m_actions.size(); ++i)
        for (int j = i + 1; j < m_actions.size(); ++j)
            if (m_actions[i].value.sameAs(m_actions[j].value)) {
                if (!out.contains(m_actions[i].id)) out << m_actions[i].id;
                if (!out.contains(m_actions[j].id)) out << m_actions[j].id;
            }
    return out;
}

} // namespace ardenlink
