// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;

namespace ardenlink {

// Connexion au compte ARDENLINK. En cas de succès : jeton client, e-mail et serveur disponibles.
class LoginDialog : public QDialog {
    Q_OBJECT
public:
    LoginDialog(const QString &server, const QString &email, QWidget *parent = nullptr);

    QString token() const { return m_token; }
    QString email() const;
    QString server() const;

private:
    void tryLogin();

    QLineEdit *m_email = nullptr;
    QLineEdit *m_password = nullptr;
    QLineEdit *m_server = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_ok = nullptr;
    QString m_token;
};

} // namespace ardenlink
