#ifndef MDNSBROWSER_H
#define MDNSBROWSER_H

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

class QUdpSocket;
class WinDnsSd;

// K2K Mirror: finds phones on the local network that offer adb over Wi-Fi.
// Android announces these with mDNS: "wireless debugging" (_adb-tls-connect),
// its pairing screen (_adb-tls-pairing) and classic "adb tcpip" (_adb).
// This does not depend on the mDNS support of the adb server, which needs
// Bonjour on Windows.
class MdnsBrowser : public QObject
{
    Q_OBJECT
public:
    enum Kind { Connect, Pairing, Legacy };
    struct Service
    {
        Kind kind = Connect;
        QString instance; // e.g. "adb-R3CN30ABCDE-x1Y2z3"
        QString name;     // friendly name if the phone sends one
        QString ip;
        quint16 port = 0;
    };

    explicit MdnsBrowser(QObject *parent = nullptr);

    void start();
    void stop();
    QList<Service> services() const;
    // Ports recently announced for this phone, most likely first. A new pairing
    // screen means a new port, and an old answer can linger for a while.
    QList<quint16> recentPorts(Kind kind, const QString &ip) const;
    // IPv4 addresses of this PC on the networks being searched
    static QStringList localAddresses();

    // Parses one DNS message; public so it can be checked without a network.
    void handlePacket(const QByteArray &packet, const QHostAddress &sender);

    // Which of the two ways to search are used; both by default.
    void setMethods(bool sockets, bool native);

signals:
    void changed();

private:
    struct Record
    {
        Service service;
        QString host;
        qint64 lastSeen = 0;
        qint64 lastDirect = 0; // last answer from the phone itself, not from Windows' cache
    };
    struct Port
    {
        Kind kind;
        QString ip;
        quint16 port;
        qint64 lastSeen;
    };

    void openSockets();
    void closeSockets();
    void query();
    void readFrom(QUdpSocket *socket);
    void merge(const Service &found);
    void notePort(const Service &service, bool preferred);

    bool m_useSockets = true;
    bool m_useNative = true;
    QTimer m_timer;
    QUdpSocket *m_shared = nullptr;   // port 5353, hears multicast announcements
    QList<QUdpSocket *> m_perNetwork; // one per network card, gets unicast answers
    QString m_networks;
    WinDnsSd *m_native = nullptr; // Windows' own mDNS client, see windnssd.h
    QMap<QString, Record> m_records; // full service name -> record
    QList<Port> m_ports;
};

#endif // MDNSBROWSER_H
