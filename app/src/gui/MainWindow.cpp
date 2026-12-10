// ARDENLINK - Luigi Laplace - GPLv3
#include "MainWindow.h"
#include "SettingsDialog.h"
#include "Theme.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QSystemTrayIcon>
#include <QSysInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace ardenlink {

MainWindow::MainWindow(ClientConfig cfg, QString cfgPath, QWidget *parent)
    : QMainWindow(parent), m_cfg(std::move(cfg)), m_cfgPath(std::move(cfgPath))
{
    setWindowTitle(QStringLiteral("ARDENLINK"));
    resize(880, 620);

    // --- en-tête : logo, état, réglages ---
    auto *logo = new QLabel;
    logo->setPixmap(theme::logo(34));
    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("muted"));
    auto *settings = new QToolButton;
    settings->setText(QStringLiteral("Réglages"));
    settings->setAutoRaise(true);
    connect(settings, &QToolButton::clicked, this, &MainWindow::openSettings);

    auto *header = new QHBoxLayout;
    header->addWidget(logo);
    header->addStretch();
    header->addWidget(m_status);
    header->addSpacing(12);
    header->addWidget(settings);

    // --- bandeau : héberger ce PC ---
    m_banner = new QFrame;
    m_banner->setObjectName(QStringLiteral("card"));
    m_banner->setStyleSheet(QStringLiteral("QFrame#card { border-color: #3f4380; background: #24263a; }"));
    {
        auto *bh = new QHBoxLayout(m_banner);
        bh->setContentsMargins(16, 12, 16, 12);
        auto *txt = new QLabel(QStringLiteral("<b>Ce PC n'est pas encore hébergé.</b><br>"
                                              "<span style='color:#8B90A0'>Active l'hébergement pour t'y connecter "
                                              "depuis tes autres appareils. Il restera joignable dès le démarrage, "
                                              "même sans session ouverte.</span>"));
        txt->setWordWrap(true);
        auto *btn = new QPushButton(QStringLiteral("Héberger ce PC"));
        btn->setObjectName(QStringLiteral("primary"));
        connect(btn, &QPushButton::clicked, this, &MainWindow::enableHosting);
        bh->addWidget(txt, 1);
        bh->addWidget(btn);
    }
    m_banner->hide();

    auto *title = new QLabel(QStringLiteral("Mes PC"));
    title->setObjectName(QStringLiteral("title"));

    // --- liste des PC ---
    auto *listWidget = new QWidget;
    m_list = new QVBoxLayout(listWidget);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(10);
    m_empty = new QLabel(QStringLiteral("Aucun PC sur ce compte pour l'instant.\n"
                                        "Inscris un PC avec : sudo /usr/local/bin/ardenlinkd enroll"));
    m_empty->setObjectName(QStringLiteral("muted"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_list->addWidget(m_empty);
    m_list->addStretch();

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(listWidget);

    auto *central = new QWidget;
    auto *lay = new QVBoxLayout(central);
    lay->setContentsMargins(24, 18, 24, 18);
    lay->setSpacing(14);
    lay->addLayout(header);
    lay->addWidget(m_banner);
    lay->addWidget(title);
    lay->addWidget(scroll, 1);
    setCentralWidget(central);

    refreshHostBanner();
    startSession();
}

void MainWindow::refreshHostBanner()
{
    m_host = host::status();
    m_banner->setVisible(m_host.supported && !m_host.installed);
    rebuildList();
    emit hostStatusChanged();
}

void MainWindow::enableHosting()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Héberger ce PC"),
        QStringLiteral("Nom de ce PC sur ton compte :"), QLineEdit::Normal, QSysInfo::machineHostName(), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    setCursor(Qt::WaitCursor);
    QString err;
    const bool done = host::enable(m_cfg.server, m_cfg.clientToken, name, &err);
    unsetCursor();
    if (!done)
        QMessageBox::warning(this, QStringLiteral("Héberger ce PC"), err);
    refreshHostBanner();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    // Comme Parsec : fermer la fenêtre réduit l'appli dans la barre (elle reste joignable).
    if (m_allowClose || !QSystemTrayIcon::isSystemTrayAvailable()) {
        e->accept();
        return;
    }
    e->ignore();
    hide();
    if (!m_trayHintShown) {
        m_trayHintShown = true;
        emit hiddenToTray();
    }
}

void MainWindow::setStatus(const QString &text, bool ok)
{
    m_status->setText(QStringLiteral("<span style='color:%1'>●</span> %2")
                          .arg(ok ? theme::kOnline.name() : theme::kMuted.name(), text.toHtmlEscaped()));
}

void MainWindow::startSession()
{
    m_api = std::make_unique<Api>(m_cfg.server);
    m_api->setToken(m_cfg.clientToken);
    m_sig = std::make_unique<Signaling>(m_api->wsUrl(), m_cfg.clientToken);
    setStatus(QStringLiteral("Connexion au serveur…"), false);

    connect(m_sig.get(), &Signaling::ready, this, [this](const QJsonObject &hello) {
        setStatus(m_cfg.email, true);
        setDevices(hello.value(QStringLiteral("devices")).toArray());
    });
    connect(m_sig.get(), &Signaling::disconnected, this, [this](const QString &) {
        setStatus(QStringLiteral("Hors ligne, reconnexion…"), false);
    });
    connect(m_sig.get(), &Signaling::fatal, this, [this](const QString &) {
        QMessageBox::warning(this, QStringLiteral("ARDENLINK"),
                             QStringLiteral("La session a expiré ou a été fermée. Reconnecte-toi."));
        logout();
    });
    connect(m_sig.get(), &Signaling::message, this, &MainWindow::onMessage);
    m_sig->start();
}

void MainWindow::onMessage(const QJsonObject &msg)
{
    const QString type = msg.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("devices")) {
        setDevices(msg.value(QStringLiteral("devices")).toArray());
    } else if (type == QLatin1String("device")) {
        upsertDevice(msg.value(QStringLiteral("device")).toObject());
    } else if (type == QLatin1String("device_removed")) {
        removeDevice(msg.value(QStringLiteral("id")).toString());
    } else if (type == QLatin1String("connect_pending")) {
        // l'hôte a reçu la demande ; on attend sa réponse (signal host_offer)
    } else if (type == QLatin1String("signal")) {
        const QString session = msg.value(QStringLiteral("session")).toString();
        const QJsonObject p = msg.value(QStringLiteral("payload")).toObject();
        const QString kind = p.value(QStringLiteral("kind")).toString();
        if (kind == QLatin1String("host_offer") && m_pending.contains(session)) {
            const QString devId = m_pending.take(session);
            const QString name = m_devices.value(devId).value(QStringLiteral("name")).toString();
            auto *c = new Connector(m_sig.get(), m_api.get(), msg.value(QStringLiteral("from")).toString(), session, name, p, this);
            m_connectors.insert(session, c);
            connect(c, &Connector::status, this, [this](const QString &t) {
                if (m_progress)
                    m_progress->setLabelText(t);
            });
            connect(c, &Connector::finished, this, [this, c, session](bool ok, const QString &message) {
                m_connectors.remove(session);
                c->deleteLater();
                if (m_progress) {
                    m_progress->hide();
                    m_progress->deleteLater();
                    m_progress = nullptr;
                }
                if (!ok)
                    QMessageBox::warning(this, QStringLiteral("ARDENLINK"), message);
            });
            c->start();
        } else if (Connector *c = m_connectors.value(session)) {
            c->onSignal(p);
        }
    } else if (type == QLatin1String("error")) {
        const QString code = msg.value(QStringLiteral("code")).toString();
        if (code == QLatin1String("offline") || code == QLatin1String("not_found")) {
            if (m_progress) {
                m_progress->hide();
                m_progress->deleteLater();
                m_progress = nullptr;
            }
            QMessageBox::warning(this, QStringLiteral("ARDENLINK"), msg.value(QStringLiteral("message")).toString());
        }
    }
}

void MainWindow::setDevices(const QJsonArray &devices)
{
    m_devices.clear();
    for (const auto &d : devices) {
        const QJsonObject o = d.toObject();
        m_devices.insert(o.value(QStringLiteral("id")).toString(), o);
    }
    rebuildList();
}

void MainWindow::upsertDevice(const QJsonObject &dev)
{
    m_devices.insert(dev.value(QStringLiteral("id")).toString(), dev);
    rebuildList();
}

void MainWindow::removeDevice(const QString &id)
{
    m_devices.remove(id);
    rebuildList();
}

void MainWindow::rebuildList()
{
    // vide la liste (sauf le message "aucun PC" et l'espace final)
    while (m_list->count() > 2) {
        QLayoutItem *it = m_list->takeAt(1);
        if (it->widget())
            it->widget()->deleteLater();
        delete it;
    }
    // en ligne d'abord, puis par nom
    QList<QJsonObject> devs = m_devices.values();
    std::sort(devs.begin(), devs.end(), [](const QJsonObject &a, const QJsonObject &b) {
        const bool oa = a.value(QStringLiteral("online")).toBool(), ob = b.value(QStringLiteral("online")).toBool();
        if (oa != ob)
            return oa;
        return a.value(QStringLiteral("name")).toString().localeAwareCompare(b.value(QStringLiteral("name")).toString()) < 0;
    });
    m_empty->setVisible(devs.isEmpty());
    int pos = 1;
    for (const auto &d : devs)
        m_list->insertWidget(pos++, makeCard(d));
}

// "2x Vega 10 XL/XT [Radeon RX Vega 56/64]" -> "2x Radeon RX Vega 56/64" (nom commercial entre crochets)
static QString shortGpu(const QString &gpu)
{
    QStringList out;
    for (QString part : gpu.split(QStringLiteral(" + "))) {
        QString prefix;
        static const QRegularExpression count(QStringLiteral("^(\\d+x )"));
        const auto m = count.match(part);
        if (m.hasMatch()) {
            prefix = m.captured(1);
            part.remove(0, prefix.size());
        }
        const int a = part.lastIndexOf(QLatin1Char('[')), b = part.lastIndexOf(QLatin1Char(']'));
        if (a >= 0 && b > a)
            part = part.mid(a + 1, b - a - 1);
        out << prefix + part.trimmed();
    }
    return out.join(QStringLiteral(" + "));
}

static QString encodersText(const QJsonObject &info)
{
    QStringList codecs;
    const QJsonObject enc = info.value(QStringLiteral("encoders")).toObject();
    for (auto it = enc.begin(); it != enc.end(); ++it)
        for (const auto &c : it.value().toArray())
            if (!codecs.contains(c.toString().toUpper()))
                codecs << c.toString().toUpper();
    return codecs.join(QStringLiteral(" · "));
}

QFrame *MainWindow::makeCard(const QJsonObject &dev)
{
    const QString id = dev.value(QStringLiteral("id")).toString();
    const bool online = dev.value(QStringLiteral("online")).toBool();
    const QJsonObject info = dev.value(QStringLiteral("info")).toObject();

    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    auto *h = new QHBoxLayout(card);
    h->setContentsMargins(16, 14, 16, 14);
    h->setSpacing(14);

    auto *dot = new QLabel(QStringLiteral("●"));
    dot->setStyleSheet(QStringLiteral("color:%1; font-size:16pt;").arg(online ? theme::kOnline.name() : QStringLiteral("#4b4f5c")));

    const bool thisPc = (id == m_host.deviceId);
    auto *name = new QLabel(dev.value(QStringLiteral("name")).toString() +
                            (thisPc ? QStringLiteral("  <span style='color:#8B90A0; font-weight:400'>(ce PC)</span>") : QString()));
    name->setStyleSheet(QStringLiteral("font-size:12.5pt; font-weight:600;"));

    QString sub = dev.value(QStringLiteral("os")).toString();
    const QString gpu = shortGpu(dev.value(QStringLiteral("gpu")).toString());
    if (!gpu.isEmpty())
        sub += QStringLiteral("  ·  ") + gpu;
    auto *details = new QLabel(sub);
    details->setObjectName(QStringLiteral("muted"));
    details->setWordWrap(true);

    QString state;
    if (online) {
        const QString enc = encodersText(info);
        state = enc.isEmpty() ? QStringLiteral("En ligne") : QStringLiteral("En ligne  ·  encodage %1").arg(enc);
    } else {
        const qint64 seen = dev.value(QStringLiteral("last_seen")).toInteger();
        state = seen ? QStringLiteral("Hors ligne depuis le %1")
                           .arg(QDateTime::fromSecsSinceEpoch(seen).toString(QStringLiteral("dd/MM/yyyy à HH:mm")))
                     : QStringLiteral("Jamais connecté");
    }
    auto *stateLbl = new QLabel(state);
    stateLbl->setStyleSheet(QStringLiteral("color:%1;").arg(online ? theme::kCyan.name() : theme::kMuted.name()));

    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    texts->addWidget(name);
    texts->addWidget(details);
    texts->addWidget(stateLbl);

    auto *connectBtn = new QPushButton(QStringLiteral("Se connecter"));
    connectBtn->setObjectName(QStringLiteral("primary"));
    connectBtn->setEnabled(online && !thisPc);
    if (thisPc)
        connectBtn->setToolTip(QStringLiteral("C'est le PC sur lequel tu es."));
    connect(connectBtn, &QPushButton::clicked, this, [this, id] { connectTo(id); });

    auto *more = new QToolButton;
    more->setText(QStringLiteral("⋯"));
    more->setAutoRaise(true);
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    menu->addAction(QStringLiteral("Renommer…"), this, [this, id] { renameDevice(id); });
    menu->addAction(QStringLiteral("Retirer du compte…"), this, [this, id] { deleteDevice(id); });
    more->setMenu(menu);

    h->addWidget(dot, 0, Qt::AlignTop);
    h->addLayout(texts, 1);
    h->addWidget(connectBtn, 0, Qt::AlignVCenter);
    h->addWidget(more, 0, Qt::AlignVCenter);
    return card;
}

void MainWindow::connectTo(const QString &deviceId)
{
    if (!m_sig->isReady() || m_progress)
        return;
    const QString name = m_devices.value(deviceId).value(QStringLiteral("name")).toString();
    m_progress = new QProgressDialog(QStringLiteral("Connexion à %1…").arg(name), QStringLiteral("Annuler"), 0, 0, this);
    m_progress->setWindowTitle(QStringLiteral("ARDENLINK"));
    m_progress->setMinimumDuration(0);
    m_progress->setMinimumWidth(420);
    connect(m_progress, &QProgressDialog::canceled, this, [this] {
        for (Connector *c : std::as_const(m_connectors))
            c->deleteLater();
        m_connectors.clear();
        m_pending.clear();
        if (m_progress) {
            m_progress->deleteLater();
            m_progress = nullptr;
        }
    });
    m_progress->show();
    // la réponse connect_pending porte l'identifiant de session ; on l'associe au PC via "ref"
    static int ref = 0;
    const int r = ++ref;
    auto conn = std::make_shared<QMetaObject::Connection>();
    *conn = connect(m_sig.get(), &Signaling::message, this, [this, deviceId, r, conn](const QJsonObject &msg) {
        if (msg.value(QStringLiteral("ref")).toInt() != r)
            return;
        if (msg.value(QStringLiteral("type")).toString() == QLatin1String("connect_pending"))
            m_pending.insert(msg.value(QStringLiteral("session")).toString(), deviceId);
        disconnect(*conn);
    });
    m_sig->send({{QStringLiteral("type"), QStringLiteral("connect")},
                 {QStringLiteral("device_id"), deviceId},
                 {QStringLiteral("ref"), r}});
}

void MainWindow::renameDevice(const QString &deviceId)
{
    const QString current = m_devices.value(deviceId).value(QStringLiteral("name")).toString();
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Renommer"), QStringLiteral("Nouveau nom :"),
                                               QLineEdit::Normal, current, &ok).trimmed();
    if (!ok || name.isEmpty() || name == current)
        return;
    m_api->patch(QStringLiteral("/devices/") + deviceId, {{QStringLiteral("name"), name}}, [this](const ApiResult &r) {
        if (!r.ok())
            QMessageBox::warning(this, QStringLiteral("ARDENLINK"), r.error);
    });
}

void MainWindow::deleteDevice(const QString &deviceId)
{
    const QString name = m_devices.value(deviceId).value(QStringLiteral("name")).toString();
    if (QMessageBox::question(this, QStringLiteral("Retirer du compte"),
            QStringLiteral("Retirer « %1 » du compte ?\n\nSon agent sera déconnecté et il faudra le réinscrire "
                           "pour s'y connecter à nouveau.").arg(name)) != QMessageBox::Yes)
        return;
    m_api->del(QStringLiteral("/devices/") + deviceId, [this](const ApiResult &r) {
        if (!r.ok())
            QMessageBox::warning(this, QStringLiteral("ARDENLINK"), r.error);
    });
}

void MainWindow::openSettings()
{
    SettingsDialog dlg(m_cfg.email, m_cfg.server, m_cfg.clientToken, this);
    connect(&dlg, &SettingsDialog::logoutRequested, this, &MainWindow::logout);
    dlg.exec();
    refreshHostBanner();
}

void MainWindow::logout()
{
    if (m_sig)
        m_sig->stop();
    if (m_api && !m_cfg.clientToken.isEmpty())
        m_api->postSync(QStringLiteral("/logout"), {});   // révoque le jeton côté serveur
    m_cfg.clientToken.clear();
    m_cfg.save(m_cfgPath);
    emit loggedOut();
}

} // namespace ardenlink
