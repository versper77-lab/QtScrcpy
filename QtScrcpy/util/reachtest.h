#ifndef REACHTEST_H
#define REACHTEST_H

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

class QTcpSocket;

// K2K Mirror: opens TCP connections to a phone from this program, to tell a
// closed port, a blocked network and a blocked adb.exe apart.
class ReachTest : public QObject
{
    Q_OBJECT
public:
    enum Result { NoAnswer, Refused, Open };

    explicit ReachTest(QObject *parent = nullptr);

    void start(const QString &ip, const QList<quint16> &ports);
    void stop();
    Result result(quint16 port) const;
    // e.g. "36331 closed, 38237 open"
    QString summary() const;

signals:
    void finished();

private:
    struct Probe
    {
        quint16 port = 0;
        Result result = NoAnswer;
        QTcpSocket *socket = nullptr;
    };

    void finishProbe(QTcpSocket *socket, Result result);

    QList<Probe> m_probes;
    QTimer m_timeout;
};

#endif // REACHTEST_H
