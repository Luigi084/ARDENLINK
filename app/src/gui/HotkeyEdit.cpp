// ARDENLINK - Luigi Laplace - GPLv3
#include "HotkeyEdit.h"

#include <QKeyEvent>

namespace ardenlink {

HotkeyEdit::HotkeyEdit(QWidget *parent) : QLineEdit(parent)
{
    setReadOnly(true);
    setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setMinimumWidth(240);
    refresh();
}

void HotkeyEdit::setHotkey(const Hotkey &h)
{
    m_value = h;
    refresh();
}

void HotkeyEdit::refresh()
{
    if (m_capturing) {
        setText({});
        setPlaceholderText(QStringLiteral("Appuie sur la combinaison, ou Entrée pour effacer."));
    } else {
        setText(m_value.text());
        setPlaceholderText(QStringLiteral("Aucun. Clique pour définir."));
    }
}

void HotkeyEdit::focusInEvent(QFocusEvent *e)
{
    QLineEdit::focusInEvent(e);
    m_capturing = true;
    refresh();
}

void HotkeyEdit::focusOutEvent(QFocusEvent *e)
{
    QLineEdit::focusOutEvent(e);
    m_capturing = false;
    refresh();
}

bool HotkeyEdit::event(QEvent *e)
{
    if (e->type() == QEvent::KeyPress && m_capturing) {
        auto *ke = static_cast<QKeyEvent *>(e);
        if (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab) {
            keyPressEvent(ke);
            return true;
        }
    }
    return QLineEdit::event(e);
}

void HotkeyEdit::keyPressEvent(QKeyEvent *e)
{
    if (!m_capturing) {
        QLineEdit::keyPressEvent(e);
        return;
    }
    const int key = e->key();
    const auto mods = e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);

    // touche de modification seule : on attend la touche principale
    if (key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Shift || key == Qt::Key_Meta ||
        key == Qt::Key_AltGr || key == Qt::Key_unknown)
        return;

    if (mods == Qt::NoModifier && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
        m_value = Hotkey{};                 // Entrée seule : efface
    } else if (mods == Qt::NoModifier && key == Qt::Key_Escape) {
        // Échap seule : annule la saisie
    } else {
        // Le code physique (scancode) est mémorisé : le raccourci reste juste si la disposition change.
        m_value = Hotkey{mods, key, e->nativeScanCode()};
    }
    m_capturing = false;
    clearFocus();
    refresh();
    emit changed(m_value);
}

} // namespace ardenlink
