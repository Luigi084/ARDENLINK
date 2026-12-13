// ARDENLINK - Luigi Laplace - GPLv3
#include "SettingsDialog.h"
#include "Autostart.h"
#include "HostSetup.h"
#include "HotkeyEdit.h"
#include "Updater.h"
#include "Version.h"

#include <QCheckBox>
#include <QComboBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QSysInfo>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QStyle>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace ardenlink {

// Lit/écrit un réglage de type liste déroulante (valeur stockée = donnée de l'élément).
static QComboBox *combo(const QString &key, const QList<QPair<QString, QString>> &items, const QString &def)
{
    auto *c = new QComboBox;
    for (const auto &[label, value] : items)
        c->addItem(label, value);
    const QString cur = QSettings().value(key, def).toString();
    const int i = c->findData(cur);
    c->setCurrentIndex(i >= 0 ? i : 0);
    c->setProperty("settingKey", key);
    return c;
}

static void store(QComboBox *c)
{
    QSettings().setValue(c->property("settingKey").toString(), c->currentData());
}

static QLabel *helpLabel(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("muted"));
    l->setWordWrap(true);
    return l;
}

SettingsDialog::SettingsDialog(const QString &email, const QString &server, const QString &clientToken, QWidget *parent)
    : QDialog(parent), m_server(server), m_token(clientToken)
{
    setWindowTitle(QStringLiteral("Réglages ARDENLINK"));
    resize(760, 620);
    m_hotkeys.load();

    auto *tabs = new QTabWidget;
    tabs->addTab(buildClientTab(), QStringLiteral("Client"));
    tabs->addTab(buildHotkeysTab(), QStringLiteral("Raccourcis"));
    tabs->addTab(buildHostTab(), QStringLiteral("Hôte"));
    tabs->addTab(buildAccountTab(email, server), QStringLiteral("Compte"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Enregistrer"));
    buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("primary"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::saveAndClose);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(tabs);
    lay->addWidget(buttons);
    updateConflicts();
}

QWidget *SettingsDialog::buildClientTab()
{
    auto *w = new QWidget;
    auto *f = new QFormLayout(w);
    f->setLabelAlignment(Qt::AlignLeft);
    f->setRowWrapPolicy(QFormLayout::WrapLongRows);
    f->setVerticalSpacing(14);

    m_windowMode = combo(QStringLiteral("client/window_mode"),
        {{QStringLiteral("Plein écran"), QStringLiteral("fullscreen")}, {QStringLiteral("Fenêtré"), QStringLiteral("windowed")}},
        QStringLiteral("fullscreen"));
    m_overlay = combo(QStringLiteral("client/overlay"),
        {{QStringLiteral("Non"), QStringLiteral("off")}, {QStringLiteral("Oui"), QStringLiteral("on")}}, QStringLiteral("off"));
    m_warnings = combo(QStringLiteral("client/warnings"),
        {{QStringLiteral("Oui"), QStringLiteral("on")}, {QStringLiteral("Non"), QStringLiteral("off")}}, QStringLiteral("on"));
    m_resolution = combo(QStringLiteral("client/resolution"),
        {{QStringLiteral("Celle de cet écran"), QStringLiteral("native")},
         {QStringLiteral("5120 x 1440"), QStringLiteral("5120x1440")},
         {QStringLiteral("3840 x 2160"), QStringLiteral("3840x2160")},
         {QStringLiteral("3440 x 1440"), QStringLiteral("3440x1440")},
         {QStringLiteral("2560 x 1440"), QStringLiteral("2560x1440")},
         {QStringLiteral("1920 x 1080"), QStringLiteral("1920x1080")}},
        QStringLiteral("native"));
    m_tiles = combo(QStringLiteral("client/tiles"),
        {{QStringLiteral("Oui"), QStringLiteral("on")}, {QStringLiteral("Non (définition réduite)"), QStringLiteral("off")}},
        QStringLiteral("on"));
    m_fps = combo(QStringLiteral("client/fps"),
        {{QStringLiteral("60"), QStringLiteral("60")}, {QStringLiteral("120"), QStringLiteral("120")},
         {QStringLiteral("144"), QStringLiteral("144")}, {QStringLiteral("30"), QStringLiteral("30")}},
        QStringLiteral("60"));
    m_codec = combo(QStringLiteral("client/codec"),
        {{QStringLiteral("Automatique"), QStringLiteral("auto")}, {QStringLiteral("AV1"), QStringLiteral("av1")},
         {QStringLiteral("HEVC (H.265)"), QStringLiteral("hevc")}, {QStringLiteral("H.264"), QStringLiteral("h264")}},
        QStringLiteral("auto"));
    m_decoder = combo(QStringLiteral("client/decoder"),
        {{QStringLiteral("Matériel (automatique)"), QStringLiteral("hw")}, {QStringLiteral("Logiciel"), QStringLiteral("sw")}},
        QStringLiteral("hw"));
    m_bitrate = new QSpinBox;
    m_bitrate->setRange(0, 500);
    m_bitrate->setSuffix(QStringLiteral(" Mbit/s"));
    m_bitrate->setSpecialValueText(QStringLiteral("Automatique"));
    m_bitrate->setValue(QSettings().value(QStringLiteral("client/bitrate"), 0).toInt());

    f->addRow(QStringLiteral("Mode à la connexion"), m_windowMode);
    f->addRow(QStringLiteral("Menu superposé visible"), m_overlay);
    f->addRow(QStringLiteral("Avertissements réseau et performances"), m_warnings);
    f->addRow(QStringLiteral("Résolution demandée"), m_resolution);
    f->addRow(QStringLiteral("Mode tuiles (écrans très larges)"), m_tiles);
    f->addRow(QStringLiteral("Images par seconde"), m_fps);
    f->addRow(QStringLiteral("Codec préféré"), m_codec);
    f->addRow(QStringLiteral("Décodeur"), m_decoder);
    f->addRow(QStringLiteral("Débit maximal"), m_bitrate);
    f->addRow(helpLabel(QStringLiteral("Au-delà de 4096 pixels de large (ex. 5120 x 1440), les GPU qui ne savent pas "
                                       "encoder une image aussi large (ex. Vega 64) passent en mode tuiles : l'écran "
                                       "de l'hôte est découpé en deux moitiés, encodées chacune par un moteur et "
                                       "affichées côte à côte. Sans le mode tuiles, la définition est réduite "
                                       "(5120 x 1440 → 3840 x 1080).")));
    return w;
}

QWidget *SettingsDialog::buildHotkeysTab()
{
    auto *inner = new QWidget;
    auto *g = new QGridLayout(inner);
    g->setColumnStretch(0, 1);
    g->setVerticalSpacing(6);
    int row = 0;
    for (const auto &a : m_hotkeys.actions()) {
        auto *title = new QLabel(a.label);
        title->setStyleSheet(QStringLiteral("font-weight:600;"));
        auto *edit = new HotkeyEdit;
        edit->setHotkey(a.value);
        auto *conflict = new QLabel(QStringLiteral("Déjà utilisé par une autre action"));
        conflict->setObjectName(QStringLiteral("error"));
        conflict->hide();
        m_edits[a.id] = edit;
        m_conflictLabels[a.id] = conflict;

        const QString id = a.id;
        connect(edit, &HotkeyEdit::changed, this, [this, id](const Hotkey &h) {
            for (auto &x : m_hotkeys.actions())
                if (x.id == id)
                    x.value = h;
            updateConflicts();
        });

        g->addWidget(title, row, 0);
        g->addWidget(edit, row, 1, 2, 1, Qt::AlignVCenter);
        g->addWidget(helpLabel(a.help), row + 1, 0);
        g->addWidget(conflict, row + 2, 1);
        g->setRowMinimumHeight(row + 2, 10);
        row += 3;
    }

    auto *reset = new QPushButton(QStringLiteral("Valeurs par défaut"));
    connect(reset, &QPushButton::clicked, this, [this] {
        m_hotkeys.resetDefaults();
        for (const auto &a : m_hotkeys.actions())
            m_edits[a.id]->setHotkey(a.value);
        updateConflicts();
    });
    g->addWidget(reset, row, 1, Qt::AlignRight);
    g->setRowStretch(row + 1, 1);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(inner);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->addWidget(helpLabel(QStringLiteral("Clique dans un champ puis appuie sur la combinaison. Entrée efface, Échap annule. "
                                          "Pendant une connexion, ces combinaisons ne sont jamais transmises au PC distant.")));
    v->addWidget(scroll);
    return w;
}

QWidget *SettingsDialog::buildHostTab()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setSpacing(12);
    auto *t = new QLabel(QStringLiteral("Héberger ce PC"));
    t->setObjectName(QStringLiteral("title"));
    v->addWidget(t);
    v->addWidget(helpLabel(QStringLiteral(
        "Un PC hébergé apparaît sur ton compte et accepte tes connexions. Le service ARDENLINK démarre avec "
        "le PC, même sans session ouverte. Le mot de passe administrateur est demandé une seule fois.")));

    m_hostState = new QLabel;
    m_hostButton = new QPushButton;
    auto *row = new QHBoxLayout;
    row->addWidget(m_hostState, 1);
    row->addWidget(m_hostButton);
    v->addLayout(row);

    connect(m_hostButton, &QPushButton::clicked, this, [this] {
        const host::Status s = host::status();
        QString err;
        bool done = false;
        setCursor(Qt::WaitCursor);
        if (s.installed) {
            if (QMessageBox::question(this, QStringLiteral("Arrêter l'hébergement"),
                    QStringLiteral("Retirer « %1 » du compte et arrêter le service sur ce PC ?").arg(s.name)) != QMessageBox::Yes) {
                unsetCursor();
                return;
            }
            done = host::disable(m_server, m_token, &err);
        } else {
            bool ok = false;
            const QString name = QInputDialog::getText(this, QStringLiteral("Héberger ce PC"),
                QStringLiteral("Nom de ce PC sur ton compte :"), QLineEdit::Normal, QSysInfo::machineHostName(), &ok).trimmed();
            if (!ok || name.isEmpty()) {
                unsetCursor();
                return;
            }
            done = host::enable(m_server, m_token, name, &err);
        }
        unsetCursor();
        if (!done)
            QMessageBox::warning(this, QStringLiteral("Hébergement"), err);
        refreshHost();
    });

    m_streamState = new QLabel;
    m_streamButton = new QPushButton(QStringLiteral("Installer le moteur de streaming"));
    auto *row2 = new QHBoxLayout;
    row2->addWidget(m_streamState, 1);
    row2->addWidget(m_streamButton);
    v->addLayout(row2);
    connect(m_streamButton, &QPushButton::clicked, this, [this] {
        setCursor(Qt::WaitCursor);
        m_streamButton->setEnabled(false);
        m_streamButton->setText(QStringLiteral("Installation… (quelques minutes)"));
        QString err;
        const bool ok = host::setupStreaming(&err);
        unsetCursor();
        if (!ok)
            QMessageBox::warning(this, QStringLiteral("Moteur de streaming"), err);
        refreshHost();
    });

    // PC dédié à l'hébergement
    m_dedicated = new QCheckBox(QStringLiteral("PC dédié à l'hébergement"));
    m_dedicated->setChecked(host::isDedicated());
    v->addSpacing(6);
    v->addWidget(m_dedicated);
    auto *dedHelp = m_dedicatedHelp = helpLabel(QStringLiteral(
        "Pour un PC qui sert surtout à être piloté à distance, même sans écran branché : session ouverte "
        "automatiquement au démarrage, jamais de veille ni d'écran éteint, et un écran virtuel qui prend la "
        "définition de l'appareil qui se connecte (jusqu'au 5120 x 1440). Un redémarrage est nécessaire."));
    v->addWidget(dedHelp);
    connect(m_dedicated, &QCheckBox::clicked, this, [this](bool on) {
        setCursor(Qt::WaitCursor);
        m_dedicated->setEnabled(false);
        bool reboot = false;
        QString msg;
        const bool ok = host::setDedicated(on, &reboot, &msg);
        unsetCursor();
        m_dedicated->setEnabled(true);
        m_dedicated->setChecked(host::isDedicated());
        if (!ok) {
            QMessageBox::warning(this, QStringLiteral("PC dédié"), msg);
            return;
        }
        if (reboot) {
            const auto r = QMessageBox::question(this, QStringLiteral("PC dédié"),
                QStringLiteral("Réglages appliqués%1.\n\nRedémarrer maintenant pour activer l'écran virtuel ?")
                    .arg(msg.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(msg)));
            if (r == QMessageBox::Yes)
                QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
        } else if (!msg.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("PC dédié"), msg);
        }
    });

    v->addSpacing(18);
    auto *t2 = new QLabel(QStringLiteral("Démarrage"));
    t2->setObjectName(QStringLiteral("title"));
    v->addWidget(t2);
    m_autostart = new QCheckBox(QStringLiteral("Lancer ARDENLINK à l'ouverture de session, réduit dans la barre des tâches"));
    m_autostart->setChecked(autostart::isEnabled());
    v->addWidget(m_autostart);
    v->addStretch();

    refreshHost();
    return w;
}

void SettingsDialog::refreshHost()
{
    const host::Status s = host::status();
    if (!s.supported) {
        m_hostState->setText(QStringLiteral("L'hébergement depuis l'appli arrive bientôt sur ce système."));
        m_hostButton->setEnabled(false);
        m_hostButton->setText(QStringLiteral("Héberger ce PC"));
    } else if (s.installed) {
        m_hostState->setText(QStringLiteral("<span style='color:%1'>●</span> Hébergé sous le nom <b>%2</b>%3")
            .arg(s.active ? QStringLiteral("#34D399") : QStringLiteral("#f87171"), s.name.toHtmlEscaped(),
                 s.active ? QString() : QStringLiteral(" — service arrêté")));
        m_hostButton->setText(QStringLiteral("Arrêter l'hébergement"));
        m_hostButton->setObjectName(QString());
        m_hostButton->setEnabled(true);
    } else {
        m_hostState->setText(QStringLiteral("<span style='color:#8B90A0'>●</span> Ce PC n'est pas hébergé."));
        m_hostButton->setText(QStringLiteral("Héberger ce PC"));
        m_hostButton->setObjectName(QStringLiteral("primary"));
        m_hostButton->setEnabled(true);
    }
    m_hostButton->style()->unpolish(m_hostButton);
    m_hostButton->style()->polish(m_hostButton);

    const bool showStream = s.supported && s.installed;
    m_streamState->setVisible(showStream);
    // toujours proposé : réinstalle / met à jour le moteur (ex. mode tuiles ajouté par une nouvelle version)
    m_streamButton->setVisible(showStream);
    m_streamButton->setEnabled(true);
    m_streamButton->setText(s.streaming ? QStringLiteral("Mettre à jour le moteur")
                                        : QStringLiteral("Installer le moteur de streaming"));
    m_streamState->setText(s.streaming
        ? QStringLiteral("<span style='color:#34D399'>●</span> Moteur de streaming prêt")
        : QStringLiteral("<span style='color:#f87171'>●</span> Moteur de streaming non installé : nécessaire pour qu'on puisse afficher ce PC à distance."));
    m_streamState->setWordWrap(true);
#ifdef Q_OS_LINUX
    m_dedicated->setVisible(showStream);
    m_dedicatedHelp->setVisible(showStream);
#else
    m_dedicated->setVisible(false);
    m_dedicatedHelp->setVisible(false);
#endif
}

QWidget *SettingsDialog::buildAccountTab(const QString &email, const QString &server)
{
    auto *w = new QWidget;
    auto *f = new QFormLayout(w);
    f->setVerticalSpacing(14);
    f->addRow(QStringLiteral("Compte"), new QLabel(email));
    f->addRow(QStringLiteral("Serveur"), new QLabel(server));
    f->addRow(QStringLiteral("Version"), new QLabel(QString::fromUtf8(kVersion)));
    auto *check = new QPushButton(QStringLiteral("Rechercher les mises à jour"));
    connect(check, &QPushButton::clicked, this, [] {
        if (Updater::instance())
            Updater::instance()->checkNow(true);
    });
    f->addRow(QString(), check);
    auto *logout = new QPushButton(QStringLiteral("Se déconnecter"));
    connect(logout, &QPushButton::clicked, this, [this] {
        emit logoutRequested();
        reject();
    });
    f->addRow(QString(), logout);
    return w;
}

void SettingsDialog::updateConflicts()
{
    const QStringList c = m_hotkeys.conflicts();
    for (auto it = m_conflictLabels.begin(); it != m_conflictLabels.end(); ++it)
        it.value()->setVisible(c.contains(it.key()));
}

void SettingsDialog::saveAndClose()
{
    for (auto *c : {m_windowMode, m_overlay, m_warnings, m_resolution, m_tiles, m_fps, m_codec, m_decoder})
        store(c);
    QSettings().setValue(QStringLiteral("client/bitrate"), m_bitrate->value());
    if (m_autostart->isChecked() != autostart::isEnabled())
        autostart::setEnabled(m_autostart->isChecked());
    m_hotkeys.save();
    accept();
}

} // namespace ardenlink
