#ifndef WINDNSSD_H
#define WINDNSSD_H

#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include "mdnsbrowser.h"

// Searches with the mDNS client built into Windows 10 1809 and later. Its
// answers arrive at a Windows service that the firewall already allows, so
// phones are found even when this program itself is blocked.
class WinDnsSd : public QObject
{
    Q_OBJECT
public:
    explicit WinDnsSd(QObject *parent = nullptr);
    ~WinDnsSd() override;

    static bool isSupported();
    void start(const QStringList &serviceTypes);

signals:
    // instance holds the full name, including the service type
    void found(const MdnsBrowser::Service &service);

private:
    struct Browse;

    void browseAll();
    void cancelAll();

    quintptr m_id;
    QStringList m_types;
    QTimer m_restart;
    QList<Browse *> m_browses;
};

#endif // WINDNSSD_H
