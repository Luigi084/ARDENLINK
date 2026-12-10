// ARDENLINK - Luigi Laplace - GPLv3
//
// Tunnel pair a pair (WebRTC, libdatachannel) entre un client et un hote, negocie par le serveur
// de signalisation ARDENLINK : connexion directe quand les deux reseaux le permettent, sinon
// relayee par le serveur TURN (coturn). Aucune redirection de ports n'est necessaire.
//
// Le tunnel transporte le trafic des moteurs de streaming (Sunshine) :
//  - cote client, ARDENLINK ecoute en local (127.0.0.1) sur les ports des moteurs, et l'affichage
//    (ardenlink-stream) s'y connecte comme a un hote du reseau local ;
//  - chaque connexion TCP passe par un canal fiable « t<port>/<n> », chaque port UDP par un canal
//    non fiable et non ordonne « u<port> » (images, son, commandes : la perte vaut mieux que le retard) ;
//  - cote hote, l'agent remet ce trafic aux moteurs sur 127.0.0.1, et seulement sur leurs ports.
#pragma once

#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>

#include <memory>

namespace rtc {
class PeerConnection;
class DataChannel;
}  // namespace rtc

class QTcpServer;
class QTcpSocket;
class QUdpSocket;

namespace tunnel {

// Ports transportes : 1er moteur (base 47989) et 2e moteur du mode tuiles (base 49989)
QList<quint16> tcpPorts();
QList<quint16> udpPorts();
bool allowedPort(bool tcp, quint16 port);

class Peer : public QObject {
    Q_OBJECT
public:
    enum class Role { Client, Host };

    // iceServers : reponse de /api/v1/ice (« ice_servers »)
    Peer(Role role, const QJsonArray &iceServers, QObject *parent = nullptr);
    ~Peer() override;

    // Client : ouvre les ecoutes locales et lance la negociation. Retourne false si un port local
    // est deja pris (ex. un moteur de streaming tourne sur ce PC).
    bool start(QString *error = nullptr);

    // Message de negociation recu de l'autre cote (contenu de « tunnel » dans un signal)
    void applyRemote(const QJsonObject &msg);

    bool isConnected() const { return m_connected; }
    QString route() const { return m_route; }   // « direct » ou « relais »
    QString localAddress() const { return QStringLiteral("127.0.0.1"); }

signals:
    void localSignal(const QJsonObject &msg);   // a transmettre a l'autre cote
    void connected();
    void failed(const QString &why);

private:
    struct TcpLink;
    struct UdpLink;

    void setupPeerConnection(const QJsonArray &iceServers);
    void onState(int state);
    // client
    void onTcpAccept(quint16 port);
    void onUdpDatagrams(quint16 port);
    // hote
    void onRemoteChannel(std::shared_ptr<rtc::DataChannel> dc);
    void attachTcpHost(std::shared_ptr<rtc::DataChannel> dc, quint16 port);
    void attachUdpHost(std::shared_ptr<rtc::DataChannel> dc, quint16 port);
    // commun
    void bindTcp(const std::shared_ptr<TcpLink> &link);
    void closeTcp(quint64 id);

    Role m_role;
    std::shared_ptr<rtc::PeerConnection> m_pc;
    bool m_connected = false;
    bool m_failed = false;
    QString m_route;
    QList<QJsonObject> m_pendingCandidates;   // candidats recus avant la description distante
    bool m_haveRemoteDescription = false;

    QList<QTcpServer *> m_tcpServers;                 // client
    QHash<quint64, std::shared_ptr<TcpLink>> m_tcp;   // connexions TCP en cours
    quint64 m_nextTcp = 1;
    QHash<quint16, std::shared_ptr<UdpLink>> m_udp;   // par port
};

}  // namespace tunnel
