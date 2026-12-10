// Essai du tunnel : client et hote dans le meme processus, faux moteur sur 127.0.0.2.
#include "Tunnel.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QNetworkDatagram>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <cstdio>

int main(int argc, char **argv)
{
    qputenv("ARDENLINK_TUNNEL_TARGET", "127.0.0.2");
    QCoreApplication app(argc, argv);

    // faux moteur : echo TCP sur 47989, echo UDP sur 47998
    QTcpServer engineTcp;
    if (!engineTcp.listen(QHostAddress(QStringLiteral("127.0.0.2")), 47989)) { std::puts("ECHEC ecoute moteur TCP"); return 1; }
    QObject::connect(&engineTcp, &QTcpServer::newConnection, [&] {
        while (auto *s = engineTcp.nextPendingConnection())
            QObject::connect(s, &QTcpSocket::readyRead, s, [s] { s->write(s->readAll()); });
    });
    QUdpSocket engineUdp;
    engineUdp.bind(QHostAddress(QStringLiteral("127.0.0.2")), 47998);
    QObject::connect(&engineUdp, &QUdpSocket::readyRead, [&] {
        while (engineUdp.hasPendingDatagrams()) {
            QHostAddress a; quint16 p;
            QByteArray d(qsizetype(engineUdp.pendingDatagramSize()), 0);
            engineUdp.readDatagram(d.data(), d.size(), &a, &p);
            engineUdp.writeDatagram(d, a, p);
        }
    });

    tunnel::Peer client(tunnel::Peer::Role::Client, {});
    tunnel::Peer host(tunnel::Peer::Role::Host, {});
    QObject::connect(&client, &tunnel::Peer::localSignal, &host, &tunnel::Peer::applyRemote);
    QObject::connect(&host, &tunnel::Peer::localSignal, &client, &tunnel::Peer::applyRemote);
    QString err;
    if (!client.start(&err)) { std::printf("ECHEC start : %s\n", qPrintable(err)); return 1; }

    QObject::connect(&client, &tunnel::Peer::connected, [&] {
        std::printf("tunnel connecte (%s)\n", qPrintable(client.route()));
        QTimer::singleShot(300, [&] {
            // --- TCP : 32 Mo aller-retour
            auto *s = new QTcpSocket;
            const QByteArray chunk(64 * 1024, 'x');
            const qint64 total = 32ll * 1024 * 1024;
            auto *got = new qint64(0);
            auto *t = new QElapsedTimer;
            QObject::connect(s, &QTcpSocket::connected, [=] {
                t->start();
                for (qint64 n = 0; n < total; n += chunk.size()) s->write(chunk);
            });
            QObject::connect(s, &QTcpSocket::readyRead, [=, &engineUdp] {
                *got += s->readAll().size();
                if (*got >= total) {
                    std::printf("TCP : %lld octets en %lld ms (%.0f Mbit/s aller+retour)\n", (long long)*got, (long long)t->elapsed(),
                                (2.0 * total * 8 / 1e6) / (t->elapsed() / 1000.0));
                    s->close();
                    // --- UDP : 20000 paquets de 1200 octets
                    auto *u = new QUdpSocket;
                    u->bind(QHostAddress::LocalHost, 0);
                    auto *recv = new int(0);
                    QObject::connect(u, &QUdpSocket::readyRead, [=] {
                        while (u->hasPendingDatagrams()) { u->receiveDatagram(); ++*recv; }
                    });
                    auto *ut = new QElapsedTimer; ut->start();
                    auto *sent = new int(0);
                    auto *pump = new QTimer; pump->setInterval(1);
                    QObject::connect(pump, &QTimer::timeout, [=] {
                        const QByteArray p(1200, 'v');
                        for (int i = 0; i < qEnvironmentVariableIntValue("PKT_PER_MS") && *sent < 20000; ++i, ++*sent)
                            u->writeDatagram(p, QHostAddress::LocalHost, 47998);
                        if (*sent >= 20000) {
                            pump->stop();
                            QTimer::singleShot(1500, [=] {
                                std::printf("UDP : %d/%d paquets revenus, envoi en %lld ms (%.0f Mbit/s)\n", *recv, *sent,
                                            (long long)ut->elapsed() - 1500, (*sent * 1200.0 * 8 / 1e6) / ((ut->elapsed() - 1500) / 1000.0));
                                QCoreApplication::exit(0);
                            });
                        }
                    });
                    pump->start();
                }
            });
            s->connectToHost(QHostAddress::LocalHost, 47989);
        });
    });
    QObject::connect(&client, &tunnel::Peer::failed, [](const QString &w) { std::printf("ECHEC tunnel : %s\n", qPrintable(w)); QCoreApplication::exit(2); });
    QTimer::singleShot(60000, [] { std::puts("ECHEC delai"); QCoreApplication::exit(3); });
    return app.exec();
}
