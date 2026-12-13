// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include "Hotkeys.h"

#include <QDialog>
#include <QMap>

class QCheckBox;
class QComboBox;
class QPushButton;
class QLabel;
class QSpinBox;

namespace ardenlink {

class HotkeyEdit;

// Réglages du client, organisés en onglets comme ceux de Parsec.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const QString &email, const QString &server, const QString &clientToken, QWidget *parent = nullptr);

signals:
    void logoutRequested();

private:
    QWidget *buildClientTab();
    QWidget *buildHotkeysTab();
    QWidget *buildHostTab();
    QWidget *buildAccountTab(const QString &email, const QString &server);
    void updateConflicts();
    void refreshHost();
    void saveAndClose();

    Hotkeys m_hotkeys;
    QMap<QString, HotkeyEdit *> m_edits;
    QMap<QString, QLabel *> m_conflictLabels;

    QComboBox *m_windowMode = nullptr;
    QComboBox *m_overlay = nullptr;
    QComboBox *m_warnings = nullptr;
    QComboBox *m_resolution = nullptr;
    QComboBox *m_tiles = nullptr;
    QComboBox *m_fps = nullptr;
    QComboBox *m_codec = nullptr;
    QComboBox *m_decoder = nullptr;
    QSpinBox *m_bitrate = nullptr;
    QCheckBox *m_dedicated = nullptr;
    QLabel *m_dedicatedHelp = nullptr;
    QCheckBox *m_autostart = nullptr;
    QLabel *m_hostState = nullptr;
    QPushButton *m_hostButton = nullptr;
    QLabel *m_streamState = nullptr;
    QPushButton *m_streamButton = nullptr;
    QString m_server, m_token;
};

} // namespace ardenlink
