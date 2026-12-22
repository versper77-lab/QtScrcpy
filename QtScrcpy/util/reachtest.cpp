#include "reachtest.h"

#include <QHostAddress>
#include <QNetworkProxy>
#include <QStringList>
#include <QTcpSocket>

namespace
{
// Windows itself retries a refused connection for about two seconds
const int TIMEOUT_MS = 5000;
}

ReachTest::ReachTest(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(TIMEOUT_MS);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        stop();
        emit finished();
    });
}

void ReachTest::start(const QString &ip, const QList<quint16> &ports)
{
    stop();
    m_probes.clear();
    m_timeout.start();
    for (quint16 port : ports) {
        auto *socket = new QTcpSocket(this);
        Probe probe;
        probe.port = port;
        probe.socket = socket;
        m_probes << probe;
        socket->setProxy(QNetworkProxy::NoProxy);
        connect(socket, &QTcpSocket::stateChanged, this, [this, socket](QAbstractSocket::SocketState state) {
            if (QAbstractSocket::ConnectedState == state) {
                finishProbe(socket, Open);
            } else if (QAbstractSocket::UnconnectedState == state) {
                finishProbe(socket, QAbstractSocket::ConnectionRefusedError == socket->error() ? Refused : NoAnswer);
            }
        }, Qt::QueuedConnection);
        socket->connectToHost(QHostAddress(ip), port);
    }
}

void ReachTest::stop()
{
    m_timeout.stop();
    for (Probe &probe : m_probes) {
        if (probe.socket) {
            QTcpSocket *socket = probe.socket;
            probe.socket = nullptr;
            socket->abort();
            socket->deleteLater();
        }
    }
}

void ReachTest::finishProbe(QTcpSocket *socket, Result result)
{
    bool found = false;
    bool pending = false;
    for (Probe &probe : m_probes) {
        if (socket == probe.socket) {
            found = true;
            probe.result = result;
            probe.socket = nullptr;
        }
        pending = pending || probe.socket;
    }
    if (!found) {
        return; // stopped meanwhile
    }
    socket->abort();
    socket->deleteLater();
    if (!pending) {
        m_timeout.stop();
        emit finished();
    }
}

ReachTest::Result ReachTest::result(quint16 port) const
{
    for (const Probe &probe : m_probes) {
        if (probe.port == port) {
            return probe.result;
        }
    }
    return NoAnswer;
}

QString ReachTest::summary() const
{
    QStringList parts;
    for (const Probe &probe : m_probes) {
        const QString state = Open == probe.result ? tr("open") : Refused == probe.result ? tr("closed") : tr("no answer");
        parts << QString::number(probe.port) + " " + state;
    }
    return parts.join(", ");
}
