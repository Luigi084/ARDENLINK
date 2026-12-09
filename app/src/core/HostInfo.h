// ARDENLINK - Luigi Laplace - GPLv3
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace ardenlink {

// Capacites d'un PC hote, publiees au serveur (message host_info) et affichees au client.
struct HostInfo {
    QString hostname;
    QString os;                  // ex. "Fedora Linux 45 (KDE Plasma Desktop Edition)"
    QStringList gpus;            // ex. "Advanced Micro Devices, Inc. [AMD/ATI] Vega 10 XL/XT [Radeon RX Vega 56/64]"
    QJsonObject encoders;        // par peripherique : {"renderD128": ["h264","hevc"], ...}
    QStringList addresses;       // adresses joignables : IPv4 du LAN + IPv6 publiques
    bool streamingEngine = false;// moteur de streaming present et a l'ecoute

    QJsonObject toJson() const;
    QString gpuSummary() const;  // resume court pour l'inscription ("2x Radeon RX Vega 56/64")

    static HostInfo detect();
    void refreshDynamic();       // re-detecte seulement adresses et moteur (rapide, sans vainfo)
};

} // namespace ardenlink
