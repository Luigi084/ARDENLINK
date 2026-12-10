// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include "Api.h"
#include "Config.h"
#include "HostInfo.h"
#include "Signaling.h"
#include "Streaming.h"

namespace tunnel { class Peer; }

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <memory>

namespace ardenlink {

// Agent hote : garde le PC en ligne sur le compte, publie ses capacites,
// et repond aux demandes de connexion des clients.
class Agent : public QObject {
    Q_OBJECT
public:
    explicit Agent(AgentConfig cfg, QObject *parent = nullptr);
    void start();
    void stop();

signals:
    void finished(int exitCode);

private:
    void publishInfo();
    void onMessage(const QJsonObject &msg);
    void onConnectRequest(const QJsonObject &msg);
    void onSignal(const QJsonObject &msg);
    void onTunnelSignal(const QString &from, const QString &session, const QJsonObject &msg);
    void refreshPublicAddress();

    AgentConfig m_cfg;
    std::unique_ptr<Api> m_api;
    std::unique_ptr<Signaling> m_sig;
    HostInfo m_info;
    QTimer m_refresh;
    QTimer m_publicTimer;
    struct TunnelSlot {
        QPointer<tunnel::Peer> peer;
        QList<QJsonObject> pending;
    };
    QHash<QString, TunnelSlot> m_tunnels;   // par session
    QString m_publicV4;   // adresse IPv4 publique (connexion depuis l'exterieur)
    std::unique_ptr<PairingApprover> m_pairing2;      // 2e moteur (mode tuiles)
    std::unique_ptr<PairingApprover> m_pairing;       // re-detection periodique (adresses IP qui changent, moteur lance/arrete)
};

} // namespace ardenlink
