// ARDENLINK - Luigi Laplace - GPLv3
#include "Tunnel.h"

#include "Log.h"

#include <rtc/rtc.hpp>

#include <QCoreApplication>
#include <QTcpServer>
#include <QTimer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QUrl>

#include <variant>

namespace tunnel {

namespace {
constexpr int kBases[] = {47989, 49989};
constexpr int kTcpOffsets[] = {-5, 0, 21};
constexpr int kUdpOffsets[] = {9, 10, 11, 13, 21};
constexpr size_t kChunk = 16 * 1024;                 // taille des messages TCP dans le tunnel
constexpr size_t kUdpBufferLimit = 4 * 1024 * 1024;  // au-dela, les paquets UDP sont abandonnes (latence)

QByteArray toBytes(const rtc::binary &b)
{
    return QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(b.size()));
}

void sendBytes(const std::shared_ptr<rtc::DataChannel> &dc, const QByteArray &data)
{
    for (qsizetype off = 0; off < data.size(); off += qsizetype(kChunk)) {
        const qsizetype n = qMin<qsizetype>(qsizetype(kChunk), data.size() - off);
        dc->send(reinterpret_cast<const std::byte *>(data.constData() + off), size_t(n));
    }
}

// « turn:hote:port?transport=tcp » -> IceServer (le nom d'utilisateur TURN contient « : »,
// il ne peut pas etre passe dans l'URL)
std::optional<rtc::IceServer> iceServer(const QString &url, const QString &user, const QString &pass)
{
    const int colon = url.indexOf(QLatin1Char(':'));
    if (colon < 0)
        return std::nullopt;
    const QString scheme = url.left(colon).toLower();
    QString rest = url.mid(colon + 1);
    QString transport;
    if (const int q = rest.indexOf(QLatin1Char('?')); q >= 0) {
        const QString query = rest.mid(q + 1);
        rest = rest.left(q);
        for (const QString &kv : query.split(QLatin1Char('&')))
            if (kv.startsWith(QLatin1String("transport=")))
                transport = kv.mid(10).toLower();
    }
    QString host = rest;
    quint16 port = scheme == QLatin1String("turns") ? 5349 : 3478;
    if (const int c = rest.lastIndexOf(QLatin1Char(':')); c > 0 && !rest.endsWith(QLatin1Char(']'))) {
        host = rest.left(c);
        port = quint16(rest.mid(c + 1).toUInt());
    }
    if (scheme == QLatin1String("stun"))
        return rtc::IceServer(host.toStdString(), port);
    if (scheme == QLatin1String("turn") || scheme == QLatin1String("turns")) {
        const auto relay = scheme == QLatin1String("turns") ? rtc::IceServer::RelayType::TurnTls
                           : transport == QLatin1String("tcp") ? rtc::IceServer::RelayType::TurnTcp
                                                               : rtc::IceServer::RelayType::TurnUdp;
        return rtc::IceServer(host.toStdString(), port, user.toStdString(), pass.toStdString(), relay);
    }
    return std::nullopt;
}
}  // namespace

QList<quint16> tcpPorts()
{
    QList<quint16> p;
    for (int b : kBases)
        for (int o : kTcpOffsets)
            p << quint16(b + o);
    return p;
}

QList<quint16> udpPorts()
{
    QList<quint16> p;
    for (int b : kBases)
        for (int o : kUdpOffsets)
            p << quint16(b + o);
    return p;
}

// Adresse des moteurs cote hote (127.0.0.1 ; modifiable pour les essais)
static QHostAddress targetAddress()
{
    static const QHostAddress a(qEnvironmentVariableIsSet("ARDENLINK_TUNNEL_TARGET")
                                    ? qEnvironmentVariable("ARDENLINK_TUNNEL_TARGET")
                                    : QStringLiteral("127.0.0.1"));
    return a;
}

bool allowedPort(bool tcp, quint16 port)
{
    return (tcp ? tcpPorts() : udpPorts()).contains(port);
}

struct Peer::TcpLink {
    quint64 id = 0;
    quint16 port = 0;
    QPointer<QTcpSocket> sock;
    std::shared_ptr<rtc::DataChannel> dc;
    bool dcOpen = false;
    bool sockReady = false;
    QByteArray toDc;     // donnees du socket en attente de l'ouverture du canal
    QByteArray toSock;   // donnees du canal en attente de la connexion du socket
};

struct Peer::UdpLink {
    quint16 port = 0;
    QPointer<QUdpSocket> sock;
    std::shared_ptr<rtc::DataChannel> dc;
    bool dcOpen = false;
    QHostAddress peerAddr;   // client : l'affichage local ; hote : le moteur
    quint16 peerPort = 0;
};

// Execute fn dans le thread de l'objet (les rappels de libdatachannel arrivent sur ses propres threads).
template <typename F>
static void post(const QPointer<Peer> &self, F &&fn)
{
    QMetaObject::invokeMethod(QCoreApplication::instance(), [self, fn = std::forward<F>(fn)]() mutable {
        if (self)
            fn();
    }, Qt::QueuedConnection);
}

Peer::Peer(Role role, const QJsonArray &iceServers, QObject *parent) : QObject(parent), m_role(role)
{
    static bool logInit = false;
    if (!logInit) {
        rtc::InitLogger(rtc::LogLevel::Warning);
        logInit = true;
    }
    setupPeerConnection(iceServers);
}

Peer::~Peer()
{
    if (m_pc) {
        m_pc->resetCallbacks();
        for (auto &l : m_tcp)
            if (l->dc)
                l->dc->resetCallbacks();
        for (auto &l : m_udp)
            if (l->dc)
                l->dc->resetCallbacks();
        m_pc->close();
    }
}

void Peer::setupPeerConnection(const QJsonArray &iceServers)
{
    rtc::Configuration cfg;
    for (const auto &v : iceServers) {
        const QJsonObject s = v.toObject();
        QStringList urls;
        if (s.value(QStringLiteral("urls")).isArray()) {
            for (const auto &u : s.value(QStringLiteral("urls")).toArray())
                urls << u.toString();
        } else {
            urls << s.value(QStringLiteral("urls")).toString();
        }
        for (const QString &u : urls) {
            if (auto srv = iceServer(u, s.value(QStringLiteral("username")).toString(),
                                     s.value(QStringLiteral("credential")).toString()))
                cfg.iceServers.push_back(*srv);
        }
    }
    // STUN public de secours pour decouvrir l'adresse exterieure si le serveur n'en fournit pas
    if (cfg.iceServers.empty())
        cfg.iceServers.emplace_back("stun.l.google.com", uint16_t(19302));
    cfg.maxMessageSize = 256 * 1024;

    m_pc = std::make_shared<rtc::PeerConnection>(cfg);
    const QPointer<Peer> self(this);

    m_pc->onLocalDescription([self](rtc::Description d) {
        const QJsonObject msg{{QStringLiteral("t"), QStringLiteral("sdp")},
                              {QStringLiteral("type"), QString::fromStdString(d.typeString())},
                              {QStringLiteral("sdp"), QString::fromStdString(std::string(d))}};
        post(self, [self, msg] { emit self->localSignal(msg); });
    });
    m_pc->onLocalCandidate([self](rtc::Candidate c) {
        const QJsonObject msg{{QStringLiteral("t"), QStringLiteral("cand")},
                              {QStringLiteral("candidate"), QString::fromStdString(std::string(c))},
                              {QStringLiteral("mid"), QString::fromStdString(c.mid())}};
        post(self, [self, msg] { emit self->localSignal(msg); });
    });
    m_pc->onStateChange([self](rtc::PeerConnection::State st) {
        const int s = int(st);
        post(self, [self, s] { self->onState(s); });
    });
    if (m_role == Role::Host) {
        m_pc->onDataChannel([self](std::shared_ptr<rtc::DataChannel> dc) {
            post(self, [self, dc] { self->onRemoteChannel(dc); });
        });
    }
}

void Peer::onState(int state)
{
    using S = rtc::PeerConnection::State;
    const auto st = S(state);
    if (st == S::Connected && !m_connected) {
        m_connected = true;
        rtc::Candidate local, remote;
        m_route = QStringLiteral("direct");
        if (m_pc->getSelectedCandidatePair(&local, &remote)
            && (local.type() == rtc::Candidate::Type::Relayed || remote.type() == rtc::Candidate::Type::Relayed))
            m_route = QStringLiteral("relais");
        ardenlink::log::info(QStringLiteral("Tunnel etabli (%1)").arg(m_route));
        emit connected();
    } else if ((st == S::Failed || st == S::Closed || st == S::Disconnected) && !m_failed) {
        m_failed = true;
        const QString why = st == S::Failed ? QStringLiteral("aucun chemin réseau trouvé")
                          : st == S::Disconnected ? QStringLiteral("liaison perdue")
                                                  : QStringLiteral("tunnel fermé");
        ardenlink::log::warn(QStringLiteral("Tunnel : %1").arg(why));
        emit failed(why);
    }
}

void Peer::applyRemote(const QJsonObject &msg)
{
    const QString t = msg.value(QStringLiteral("t")).toString();
    try {
        if (t == QLatin1String("sdp")) {
            m_pc->setRemoteDescription(rtc::Description(msg.value(QStringLiteral("sdp")).toString().toStdString(),
                                                        msg.value(QStringLiteral("type")).toString().toStdString()));
            m_haveRemoteDescription = true;
            for (const QJsonObject &c : std::as_const(m_pendingCandidates))
                applyRemote(c);
            m_pendingCandidates.clear();
        } else if (t == QLatin1String("cand")) {
            if (!m_haveRemoteDescription) {
                m_pendingCandidates << msg;
                return;
            }
            m_pc->addRemoteCandidate(rtc::Candidate(msg.value(QStringLiteral("candidate")).toString().toStdString(),
                                                    msg.value(QStringLiteral("mid")).toString().toStdString()));
        }
    } catch (const std::exception &e) {
        ardenlink::log::warn(QStringLiteral("Tunnel : message de negociation invalide (%1)").arg(QString::fromUtf8(e.what())));
    }
}

// ---------------------------------------------------------------- client

bool Peer::start(QString *error)
{
    if (m_role != Role::Client)
        return false;
    const QPointer<Peer> self(this);

    for (quint16 port : tcpPorts()) {
        auto *srv = new QTcpServer(this);
        if (!srv->listen(QHostAddress::LocalHost, port)) {
            if (error)
                *error = QStringLiteral("port local %1 déjà utilisé").arg(port);
            return false;
        }
        connect(srv, &QTcpServer::newConnection, this, [this, port] { onTcpAccept(port); });
        m_tcpServers << srv;
    }
    for (quint16 port : udpPorts()) {
        auto link = std::make_shared<UdpLink>();
        link->port = port;
        link->sock = new QUdpSocket(this);
        if (!link->sock->bind(QHostAddress::LocalHost, port)) {
            if (error)
                *error = QStringLiteral("port local %1 déjà utilisé").arg(port);
            return false;
        }
        connect(link->sock, &QUdpSocket::readyRead, this, [this, port] { onUdpDatagrams(port); });
        rtc::DataChannelInit init;
        init.reliability.unordered = true;
        init.reliability.maxRetransmits = 0u;
        link->dc = m_pc->createDataChannel("u" + std::to_string(port), init);
        std::weak_ptr<UdpLink> weak = link;
        link->dc->onOpen([self, weak] {
            post(self, [weak] {
                if (auto l = weak.lock())
                    l->dcOpen = true;
            });
        });
        link->dc->onMessage([self, weak](rtc::binary b) {
            const QByteArray data = toBytes(b);
            post(self, [weak, data] {
                auto l = weak.lock();
                if (l && l->sock && l->peerPort != 0)
                    l->sock->writeDatagram(data, l->peerAddr, l->peerPort);
            });
        }, nullptr);
        m_udp.insert(port, link);
    }
    return true;
}

void Peer::onUdpDatagrams(quint16 port)
{
    auto link = m_udp.value(port);
    if (!link || !link->sock)
        return;
    while (link->sock->hasPendingDatagrams()) {
        QHostAddress from;
        quint16 fromPort = 0;
        QByteArray data(qsizetype(link->sock->pendingDatagramSize()), Qt::Uninitialized);
        const qint64 n = link->sock->readDatagram(data.data(), data.size(), &from, &fromPort);
        if (n < 0)
            continue;
        data.truncate(n);
        link->peerAddr = from;   // l'affichage local : les reponses du moteur lui reviennent
        link->peerPort = fromPort;
        if (link->dcOpen && link->dc->bufferedAmount() < kUdpBufferLimit)
            link->dc->send(reinterpret_cast<const std::byte *>(data.constData()), size_t(data.size()));
    }
}

void Peer::onTcpAccept(quint16 port)
{
    auto *srv = qobject_cast<QTcpServer *>(sender());
    if (!srv)
        return;
    while (QTcpSocket *sock = srv->nextPendingConnection()) {
        auto link = std::make_shared<TcpLink>();
        link->id = m_nextTcp++;
        link->port = port;
        link->sock = sock;
        link->sockReady = true;
        link->dc = m_pc->createDataChannel("t" + std::to_string(port) + "/" + std::to_string(link->id));
        m_tcp.insert(link->id, link);
        bindTcp(link);
    }
}

// ---------------------------------------------------------------- hote

void Peer::onRemoteChannel(std::shared_ptr<rtc::DataChannel> dc)
{
    const QString label = QString::fromStdString(dc->label());
    if (label.size() < 2) {
        dc->close();
        return;
    }
    const bool tcp = label.startsWith(QLatin1Char('t'));
    const quint16 port = quint16(label.mid(1).section(QLatin1Char('/'), 0, 0).toUInt());
    if ((!tcp && !label.startsWith(QLatin1Char('u'))) || !allowedPort(tcp, port)) {
        ardenlink::log::warn(QStringLiteral("Tunnel : canal refuse (%1)").arg(label));
        dc->close();
        return;
    }
    if (tcp)
        attachTcpHost(dc, port);
    else
        attachUdpHost(dc, port);
}

void Peer::attachTcpHost(std::shared_ptr<rtc::DataChannel> dc, quint16 port)
{
    auto link = std::make_shared<TcpLink>();
    link->id = m_nextTcp++;
    link->port = port;
    link->dc = dc;
    link->dcOpen = dc->isOpen();
    auto *sock = new QTcpSocket(this);
    link->sock = sock;
    m_tcp.insert(link->id, link);
    std::weak_ptr<TcpLink> weak = link;
    connect(sock, &QTcpSocket::connected, this, [weak] {
        if (auto l = weak.lock()) {
            l->sockReady = true;
            if (!l->toSock.isEmpty() && l->sock) {
                l->sock->write(l->toSock);
                l->toSock.clear();
            }
        }
    });
    bindTcp(link);
    sock->connectToHost(targetAddress(), port);
}

void Peer::attachUdpHost(std::shared_ptr<rtc::DataChannel> dc, quint16 port)
{
    auto link = std::make_shared<UdpLink>();
    link->port = port;
    link->dc = dc;
    link->dcOpen = true;
    link->peerAddr = targetAddress();
    link->peerPort = port;
    link->sock = new QUdpSocket(this);
    link->sock->bind(targetAddress().isLoopback() ? targetAddress() : QHostAddress(QHostAddress::LocalHost), 0);
    std::weak_ptr<UdpLink> weak = link;
    connect(link->sock, &QUdpSocket::readyRead, this, [weak] {
        auto l = weak.lock();
        if (!l || !l->sock)
            return;
        while (l->sock->hasPendingDatagrams()) {
            QByteArray data(qsizetype(l->sock->pendingDatagramSize()), Qt::Uninitialized);
            const qint64 n = l->sock->readDatagram(data.data(), data.size());
            if (n < 0)
                continue;
            if (l->dc->isOpen() && l->dc->bufferedAmount() < kUdpBufferLimit)
                l->dc->send(reinterpret_cast<const std::byte *>(data.constData()), size_t(n));
        }
    });
    const QPointer<Peer> self(this);
    dc->onMessage([self, weak](rtc::binary b) {
        const QByteArray data = toBytes(b);
        post(self, [weak, data] {
            auto l = weak.lock();
            if (l && l->sock)
                l->sock->writeDatagram(data, l->peerAddr, l->peerPort);
        });
    }, nullptr);
    if (auto old = m_udp.value(port))
        if (old->sock)
            old->sock->deleteLater();
    m_udp.insert(port, link);
}

// ---------------------------------------------------------------- TCP : commun

void Peer::bindTcp(const std::shared_ptr<TcpLink> &link)
{
    const QPointer<Peer> self(this);
    std::weak_ptr<TcpLink> weak = link;
    const quint64 id = link->id;

    link->dc->onOpen([self, weak] {
        post(self, [weak] {
            auto l = weak.lock();
            if (!l)
                return;
            l->dcOpen = true;
            if (!l->toDc.isEmpty()) {
                sendBytes(l->dc, l->toDc);
                l->toDc.clear();
            }
        });
    });
    link->dc->onMessage([self, weak](rtc::binary b) {
        const QByteArray data = toBytes(b);
        post(self, [weak, data] {
            auto l = weak.lock();
            if (!l || !l->sock)
                return;
            if (l->sockReady)
                l->sock->write(data);
            else
                l->toSock += data;
        });
    }, nullptr);
    link->dc->onClosed([self, id] { post(self, [self, id] { self->closeTcp(id); }); });

    connect(link->sock, &QTcpSocket::readyRead, this, [weak] {
        auto l = weak.lock();
        if (!l || !l->sock)
            return;
        const QByteArray data = l->sock->readAll();
        if (l->dcOpen)
            sendBytes(l->dc, data);
        else
            l->toDc += data;
    });
    connect(link->sock, &QTcpSocket::disconnected, this, [this, weak, id] {
        // laisser partir ce qui reste dans le canal avant de le fermer
        auto l = weak.lock();
        if (l && l->dc && l->dcOpen && l->dc->bufferedAmount() > 0)
            QTimer::singleShot(2000, this, [this, id] { closeTcp(id); });
        else
            closeTcp(id);
    });
    connect(link->sock, &QTcpSocket::errorOccurred, this, [this, id](QAbstractSocket::SocketError) { closeTcp(id); });
}

void Peer::closeTcp(quint64 id)
{
    auto link = m_tcp.take(id);
    if (!link)
        return;
    if (link->dc) {
        link->dc->resetCallbacks();
        link->dc->close();
    }
    if (link->sock) {
        link->sock->disconnect(this);
        link->sock->close();
        link->sock->deleteLater();
    }
}

}  // namespace tunnel
