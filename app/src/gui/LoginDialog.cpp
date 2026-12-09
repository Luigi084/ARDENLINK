// ARDENLINK - Luigi Laplace - GPLv3
#include "LoginDialog.h"
#include "Api.h"
#include "Theme.h"

#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSysInfo>
#include <QToolButton>
#include <QVBoxLayout>

namespace ardenlink {

LoginDialog::LoginDialog(const QString &server, const QString &email, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("ARDENLINK — Connexion"));
    setMinimumWidth(440);

    auto *logo = new QLabel;
    logo->setPixmap(theme::logo(46));
    logo->setAlignment(Qt::AlignCenter);

    m_email = new QLineEdit(email);
    m_email->setPlaceholderText(QStringLiteral("adresse e-mail"));
    m_password = new QLineEdit;
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(QStringLiteral("mot de passe"));
    m_server = new QLineEdit(server);
    m_server->setVisible(false);

    auto *advanced = new QToolButton;
    advanced->setText(QStringLiteral("Serveur…"));
    advanced->setAutoRaise(true);
    connect(advanced, &QToolButton::clicked, this, [this] { m_server->setVisible(!m_server->isVisible()); });

    m_error = new QLabel;
    m_error->setObjectName(QStringLiteral("error"));
    m_error->setWordWrap(true);
    m_error->hide();

    m_ok = new QPushButton(QStringLiteral("Se connecter"));
    m_ok->setObjectName(QStringLiteral("primary"));
    m_ok->setDefault(true);
    connect(m_ok, &QPushButton::clicked, this, &LoginDialog::tryLogin);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("E-mail"), m_email);
    form->addRow(QStringLiteral("Mot de passe"), m_password);
    form->addRow(advanced, m_server);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(28, 24, 28, 24);
    lay->setSpacing(14);
    lay->addWidget(logo);
    lay->addSpacing(8);
    lay->addLayout(form);
    lay->addWidget(m_error);
    lay->addWidget(m_ok);

    (email.isEmpty() ? m_email : m_password)->setFocus();
}

QString LoginDialog::email() const { return m_email->text().trimmed(); }
QString LoginDialog::server() const { return m_server->text().trimmed(); }

void LoginDialog::tryLogin()
{
    if (email().isEmpty() || m_password->text().isEmpty()) {
        m_error->setText(QStringLiteral("Renseigne l'e-mail et le mot de passe."));
        m_error->show();
        return;
    }
    m_ok->setEnabled(false);
    m_ok->setText(QStringLiteral("Connexion…"));
    m_error->hide();

    Api api(server());
    const auto r = api.login(email(), m_password->text(),
                             QStringLiteral("appli sur %1").arg(QSysInfo::machineHostName()));
    m_password->clear();
    m_ok->setEnabled(true);
    m_ok->setText(QStringLiteral("Se connecter"));
    if (!r.ok()) {
        m_error->setText(r.status == 401 ? QStringLiteral("E-mail ou mot de passe incorrect.") : r.error);
        m_error->show();
        m_password->setFocus();
        return;
    }
    m_token = api.token();
    accept();
}

} // namespace ardenlink
