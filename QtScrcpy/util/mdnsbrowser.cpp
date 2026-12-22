#include "mdnsbrowser.h"

#include <QDateTime>
#include <QNetworkInterface>
#include <QStringList>
#include <QUdpSocket>

#ifdef Q_OS_WIN32
#include "windnssd.h"
#endif

namespace
{
const quint16 MDNS_PORT = 5353;
const int QUERY_INTERVAL_MS = 2000;
const qint64 EXPIRE_MS = 20000;
const qint64 PORT_MEMORY_MS = 60000;

const quint16 TYPE_A = 1;
const quint16 TYPE_PTR = 12;
const quint16 TYPE_TXT = 16;
const quint16 TYPE_SRV = 33;

const char *const SERVICE_TYPES[] = { "_adb-tls-connect._tcp.local", "_adb-tls-pairing._tcp.local", "_adb._tcp.local" };

QHostAddress mdnsGroup()
{
    return QHostAddress(QStringLiteral("224.0.0.251"));
}

quint16 u16(const QByteArray &data, int pos)
{
    return static_cast<quint16>((static_cast<quint8>(data[pos]) << 8) | static_cast<quint8>(data[pos + 1]));
}

void putU16(QByteArray &data, quint16 value)
{
    data.append(static_cast<char>(value >> 8));
    data.append(static_cast<char>(value & 0xff));
}

void putQuestion(QByteArray &data, const QString &name, quint16 type)
{
    for (const QByteArray &label : name.toUtf8().split('.')) {
        data.append(static_cast<char>(label.size()));
        data.append(label);
    }
    data.append('\0');
    putU16(data, type);
    putU16(data, 1); // class IN
}

// Reads a possibly compressed name and moves pos behind it.
bool readName(const QByteArray &data, int &pos, QString &name)
{
    QStringList labels;
    int cur = pos;
    bool jumped = false;
    for (int guard = 0; guard < 128; ++guard) {
        if (cur >= data.size()) {
            return false;
        }
        const int len = static_cast<quint8>(data[cur]);
        if (0xc0 == (len & 0xc0)) {
            if (cur + 1 >= data.size()) {
                return false;
            }
            const int target = u16(data, cur) & 0x3fff;
            if (!jumped) {
                pos = cur + 2;
            }
            jumped = true;
            cur = target;
            continue;
        }
        if (len > 63 || cur + 1 + len > data.size()) {
            return false;
        }
        ++cur;
        if (0 == len) {
            if (!jumped) {
                pos = cur;
            }
            name = labels.join('.');
            return true;
        }
        labels << QString::fromUtf8(data.mid(cur, len));
        cur += len;
    }
    return false;
}

// Index into SERVICE_TYPES, or -1 if the name is not an instance of one of them.
int kindOf(const QString &fullName)
{
    for (int i = 0; i < 3; ++i) {
        if (fullName.endsWith(QLatin1Char('.') + QLatin1String(SERVICE_TYPES[i]), Qt::CaseInsensitive)) {
            return i;
        }
    }
    return -1;
}

QList<QNetworkInterface> usableNetworks()
{
    QList<QNetworkInterface> result;
    for (const QNetworkInterface &network : QNetworkInterface::allInterfaces()) {
        const QNetworkInterface::InterfaceFlags flags = network.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning) || !(flags & QNetworkInterface::CanMulticast)
            || (flags & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : network.addressEntries()) {
            if (QAbstractSocket::IPv4Protocol == entry.ip().protocol()) {
                result << network;
                break;
            }
        }
    }
    return result;
}

QString describe(const QList<QNetworkInterface> &networks)
{
    QStringList parts;
    for (const QNetworkInterface &network : networks) {
        parts << network.name();
        for (const QNetworkAddressEntry &entry : network.addressEntries()) {
            parts << entry.ip().toString();
        }
    }
    return parts.join('|');
}
}

MdnsBrowser::MdnsBrowser(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(QUERY_INTERVAL_MS);
    connect(&m_timer, &QTimer::timeout, this, &MdnsBrowser::query);
}

void MdnsBrowser::start()
{
    if (m_timer.isActive()) {
        return;
    }
    m_records.clear();
    m_ports.clear();
    openSockets();
#ifdef Q_OS_WIN32
    if (m_useNative && WinDnsSd::isSupported()) {
        m_native = new WinDnsSd(this);
        connect(m_native, &WinDnsSd::found, this, &MdnsBrowser::merge);
        m_native->start(QStringList() << SERVICE_TYPES[0] << SERVICE_TYPES[1] << SERVICE_TYPES[2]);
    }
#endif
    m_timer.start();
    query();
}

void MdnsBrowser::stop()
{
    m_timer.stop();
    closeSockets();
#ifdef Q_OS_WIN32
    delete m_native;
    m_native = nullptr;
#endif
}

void MdnsBrowser::setMethods(bool sockets, bool native)
{
    m_useSockets = sockets;
    m_useNative = native;
}

void MdnsBrowser::merge(const Service &found)
{
    const int kind = kindOf(found.instance);
    if (kind < 0 || !found.port || found.ip.isEmpty()) {
        return;
    }
    Record &record = m_records[found.instance];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Service service = found;
    service.kind = static_cast<Kind>(kind);
    service.instance = found.instance.left(found.instance.size() - static_cast<int>(qstrlen(SERVICE_TYPES[kind])) - 1);
    if (service.name.isEmpty()) {
        service.name = record.service.name;
    }
    if (record.service.port && now - record.lastDirect < EXPIRE_MS) {
        // Windows may repeat an old answer from its cache; trust the phone
        notePort(service, false);
        return;
    }
    notePort(service, true);
    const bool dirty = service.port != record.service.port || service.ip != record.service.ip || service.name != record.service.name;
    record.service = service;
    record.lastSeen = now;
    if (dirty) {
        emit changed();
    }
}

QList<MdnsBrowser::Service> MdnsBrowser::services() const
{
    QList<Service> result;
    for (const Record &record : m_records) {
        if (record.service.port && !record.service.ip.isEmpty()) {
            result << record.service;
        }
    }
    return result;
}

void MdnsBrowser::notePort(const Service &service, bool preferred)
{
    if (!service.port || service.ip.isEmpty()) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    int known = -1;
    for (int i = m_ports.size() - 1; i >= 0; --i) {
        const Port &port = m_ports[i];
        if (port.kind == service.kind && port.ip == service.ip && port.port == service.port) {
            known = i;
        } else if (now - port.lastSeen > PORT_MEMORY_MS) {
            m_ports.removeAt(i);
            known = known > i ? known - 1 : known;
        }
    }
    if (known >= 0) {
        m_ports[known].lastSeen = now;
        if (preferred) {
            m_ports.move(known, 0);
        }
        return;
    }
    m_ports.insert(preferred ? 0 : m_ports.size(), Port { service.kind, service.ip, service.port, now });
}

QList<quint16> MdnsBrowser::recentPorts(Kind kind, const QString &ip) const
{
    QList<quint16> result;
    for (const Port &port : m_ports) {
        if (port.kind == kind && port.ip == ip) {
            result << port.port;
        }
    }
    return result;
}

QStringList MdnsBrowser::localAddresses()
{
    QStringList result;
    for (const QNetworkInterface &network : usableNetworks()) {
        for (const QNetworkAddressEntry &entry : network.addressEntries()) {
            if (QAbstractSocket::IPv4Protocol == entry.ip().protocol()) {
                result << entry.ip().toString();
            }
        }
    }
    return result;
}

void MdnsBrowser::openSockets()
{
    const QList<QNetworkInterface> networks = usableNetworks();
    m_networks = describe(networks);
    if (!m_useSockets) {
        return;
    }

    m_shared = new QUdpSocket(this);
    if (m_shared->bind(QHostAddress(QHostAddress::AnyIPv4), MDNS_PORT, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        for (const QNetworkInterface &network : networks) {
            m_shared->joinMulticastGroup(mdnsGroup(), network);
        }
        connect(m_shared, &QUdpSocket::readyRead, this, [this]() { readFrom(m_shared); });
    } else {
        // the per-network sockets below still work
        m_shared->deleteLater();
        m_shared = nullptr;
    }

    for (const QNetworkInterface &network : networks) {
        for (const QNetworkAddressEntry &entry : network.addressEntries()) {
            if (QAbstractSocket::IPv4Protocol != entry.ip().protocol()) {
                continue;
            }
            auto *socket = new QUdpSocket(this);
            if (!socket->bind(entry.ip(), 0)) {
                socket->deleteLater();
                continue;
            }
            socket->setMulticastInterface(network);
            socket->setSocketOption(QAbstractSocket::MulticastTtlOption, 255);
            connect(socket, &QUdpSocket::readyRead, this, [this, socket]() { readFrom(socket); });
            m_perNetwork << socket;
        }
    }
}

void MdnsBrowser::closeSockets()
{
    if (m_shared) {
        m_shared->close();
        m_shared->deleteLater();
        m_shared = nullptr;
    }
    for (QUdpSocket *socket : m_perNetwork) {
        socket->close();
        socket->deleteLater();
    }
    m_perNetwork.clear();
}

void MdnsBrowser::query()
{
    // Wi-Fi may have been switched while the window is open
    const QList<QNetworkInterface> networks = usableNetworks();
    if (describe(networks) != m_networks) {
        closeSockets();
        openSockets();
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool removed = false;
    QStringList unresolved;
    for (auto it = m_records.begin(); it != m_records.end();) {
        if (now - it->lastSeen > EXPIRE_MS) {
            it = m_records.erase(it);
            removed = true;
            continue;
        }
        if (!it->service.port) {
            unresolved << it.key();
        }
        ++it;
    }

    QByteArray packet;
    putU16(packet, 0); // id
    putU16(packet, 0); // flags: standard query
    putU16(packet, static_cast<quint16>(3 + unresolved.size()));
    putU16(packet, 0);
    putU16(packet, 0);
    putU16(packet, 0);
    for (const char *type : SERVICE_TYPES) {
        putQuestion(packet, QLatin1String(type), TYPE_PTR);
    }
    for (const QString &name : unresolved) {
        putQuestion(packet, name, TYPE_SRV);
    }

    for (QUdpSocket *socket : m_perNetwork) {
        socket->writeDatagram(packet, mdnsGroup(), MDNS_PORT);
    }
    if (m_shared) {
        for (const QNetworkInterface &network : networks) {
            m_shared->setMulticastInterface(network);
            m_shared->writeDatagram(packet, mdnsGroup(), MDNS_PORT);
        }
    }

    if (removed) {
        emit changed();
    }
}

void MdnsBrowser::readFrom(QUdpSocket *socket)
{
    while (socket->hasPendingDatagrams()) {
        QByteArray packet(static_cast<int>(qMax<qint64>(0, socket->pendingDatagramSize())), '\0');
        QHostAddress sender;
        const qint64 size = socket->readDatagram(packet.data(), packet.size(), &sender);
        if (size < 0) {
            break;
        }
        packet.truncate(static_cast<int>(size));
        handlePacket(packet, sender);
    }
}

void MdnsBrowser::handlePacket(const QByteArray &packet, const QHostAddress &sender)
{
    if (packet.size() < 12 || !(static_cast<quint8>(packet[2]) & 0x80)) {
        return; // too short, or a question
    }
    int pos = 12;
    QString name;
    for (int i = u16(packet, 4); i > 0; --i) {
        if (!readName(packet, pos, name)) {
            return;
        }
        pos += 4;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QMap<QString, QStringList> addresses; // host -> IPv4 addresses
    QStringList touched;
    bool dirty = false;

    const int count = u16(packet, 6) + u16(packet, 8) + u16(packet, 10);
    for (int i = 0; i < count; ++i) {
        if (!readName(packet, pos, name) || pos + 10 > packet.size()) {
            break;
        }
        const quint16 type = u16(packet, pos);
        const bool goodbye = 0 == u16(packet, pos + 4) && 0 == u16(packet, pos + 6);
        const int length = u16(packet, pos + 8);
        const int data = pos + 10;
        if (data + length > packet.size()) {
            break;
        }
        pos = data + length;

        QString instance = name;
        if (TYPE_PTR == type) {
            int p = data;
            if (!readName(packet, p, instance)) {
                continue;
            }
        } else if (TYPE_A == type) {
            if (4 == length && !goodbye) {
                const quint32 ip = (static_cast<quint32>(u16(packet, data)) << 16) | u16(packet, data + 2);
                addresses[name.toLower()] << QHostAddress(ip).toString();
            }
            continue;
        } else if (TYPE_SRV != type && TYPE_TXT != type) {
            continue;
        }

        const int kind = kindOf(instance);
        if (kind < 0) {
            continue;
        }
        if (goodbye) {
            dirty = m_records.remove(instance) > 0 || dirty;
            touched.removeAll(instance);
            continue;
        }
        Record &record = m_records[instance];
        record.lastSeen = now;
        record.service.kind = static_cast<Kind>(kind);
        record.service.instance = instance.left(instance.size() - static_cast<int>(qstrlen(SERVICE_TYPES[kind])) - 1);
        if (!touched.contains(instance)) {
            touched << instance;
        }
        if (TYPE_SRV == type && length > 6) {
            const quint16 port = u16(packet, data + 4);
            int p = data + 6;
            QString host;
            if (readName(packet, p, host)) {
                record.host = host.toLower();
                dirty = dirty || port != record.service.port;
                record.service.port = port;
            }
        } else if (TYPE_TXT == type) {
            int p = data;
            while (p < data + length) {
                const int len = static_cast<quint8>(packet[p]);
                const QByteArray item = packet.mid(p + 1, qMin(len, data + length - p - 1));
                if (item.startsWith("name=")) {
                    const QString friendly = QString::fromUtf8(item.mid(5));
                    dirty = dirty || friendly != record.service.name;
                    record.service.name = friendly;
                }
                p += 1 + len;
            }
        }
    }

    bool isIPv4 = false;
    const quint32 senderIPv4 = sender.toIPv4Address(&isIPv4);
    const QString senderIp = isIPv4 ? QHostAddress(senderIPv4).toString() : QString();
    for (const QString &instance : touched) {
        Record &record = m_records[instance];
        const QStringList known = addresses.value(record.host);
        // The phone answers for itself, so its own address is the one we can reach
        QString ip = senderIp;
        if (!known.isEmpty() && !known.contains(senderIp)) {
            ip = known.first();
        }
        if (!ip.isEmpty() && ip != record.service.ip) {
            record.service.ip = ip;
            dirty = true;
        }
        record.lastDirect = now;
        notePort(record.service, true);
    }
    if (dirty) {
        emit changed();
    }
}
