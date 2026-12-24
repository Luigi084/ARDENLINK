// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QList>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QWidget>

class QScreen;

namespace ardenlink {

// Fenêtre d'ARDENLINK qui accueille l'affichage du PC distant (Windows) : une seule fenêtre sur le
// PC client, même en mode tuiles (les deux moitiés y sont des fenêtres enfants côte à côte).
//  - Elle n'est pas « toujours au-dessus » : une fenêtre du PC client peut passer par-dessus sans
//    casser l'autre moitié.
//  - La barre des tâches de l'écran qu'elle couvre reste cachée tant qu'elle est ouverte, même
//    quand on travaille sur l'autre écran du PC client.
//  - Quand elle est au premier plan, les raccourcis clavier (Ctrl / Alt / Windows + touche) partent
//    vers le PC distant au lieu d'être pris par Windows ou par les raccourcis du PC client.
// Elle se ferme quand l'affichage se termine (raccourci pour quitter, coupure).
class StreamWindow : public QWidget {
    Q_OBJECT
public:
    StreamWindow(const QString &title, QScreen *screen);
    ~StreamWindow() override;

    static bool supported();          // Windows
    static void restoreTaskbars();    // sécurité au démarrage de l'appli (fermeture brutale)

    // Lance les affichages (un par moitié) ; chacun reçoit sa place dans la fenêtre en pixels réels.
    bool start(const QString &program, const QList<QStringList> &args, QList<QProcessEnvironment> envs,
               const QList<QRect> &places);
    void adopt(QObject *o);           // le tunnel vit aussi longtemps que l'affichage
    QSize pixelSize() const;          // taille de la fenêtre en pixels réels

protected:
    bool event(QEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    void stopAll();
    void focusDisplay();
    void hideTaskbar();

    QList<QProcess *> m_procs;
    QTimer m_taskbarTimer;
    bool m_closing = false;
};

} // namespace ardenlink
