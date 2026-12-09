// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QKeyCombination>
#include <QList>
#include <QString>

namespace ardenlink {

// Un raccourci : combinaison Qt (pour l'affichage) + code de touche physique (scancode natif),
// pour rester valable quelle que soit la disposition du clavier (ex. "à" AZERTY = "0" QWERTY).
struct Hotkey {
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    int key = 0;                  // Qt::Key, 0 = aucun raccourci
    quint32 scanCode = 0;         // code physique natif (0 = inconnu, on compare alors la touche Qt)

    bool isEmpty() const { return key == 0; }
    QString text() const;         // ex. "Ctrl+Alt+à"
    bool sameAs(const Hotkey &o) const;
    // Vrai si l'appui (modificateurs + touche + scancode) correspond a ce raccourci.
    bool matches(Qt::KeyboardModifiers m, int k, quint32 sc) const;
};

struct HotkeyAction {
    QString id;                   // identifiant stable (enregistre dans les reglages)
    QString label;                // libelle affiche
    QString help;                 // explication
    Hotkey value;
    Hotkey defaultValue;
};

// Liste des actions et leurs valeurs par defaut (= reglages Parsec de Luigi).
class Hotkeys {
public:
    Hotkeys();
    QList<HotkeyAction> &actions() { return m_actions; }
    const QList<HotkeyAction> &actions() const { return m_actions; }
    const HotkeyAction *find(const QString &id) const;

    void load();                  // depuis QSettings
    void save() const;
    void resetDefaults();
    // Ids des actions dont le raccourci est utilise par plusieurs actions.
    QStringList conflicts() const;
    // Format transmis a l'affichage (ardenlink-stream, variable ARDENLINK_HOTKEYS) :
    // "action=mods:keycodeSDL:scancodeSDL;..."
    QString toStreamSpec() const;

private:
    QList<HotkeyAction> m_actions;
};

} // namespace ardenlink
