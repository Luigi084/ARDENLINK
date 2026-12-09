// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include "Hotkeys.h"

#include <QLineEdit>

namespace ardenlink {

// Champ de saisie de raccourci, comme dans Parsec :
// on clique, on appuie sur la combinaison ; Entrée efface ; Échap annule.
class HotkeyEdit : public QLineEdit {
    Q_OBJECT
public:
    explicit HotkeyEdit(QWidget *parent = nullptr);
    void setHotkey(const Hotkey &h);
    Hotkey hotkey() const { return m_value; }

signals:
    void changed(const Hotkey &h);

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    bool event(QEvent *e) override;   // intercepte Tab pour pouvoir l'utiliser dans un raccourci

private:
    void refresh();
    Hotkey m_value;
    bool m_capturing = false;
};

} // namespace ardenlink
