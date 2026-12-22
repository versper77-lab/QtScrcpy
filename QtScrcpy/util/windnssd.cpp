#include "windnssd.h"

// winsock2 must come before windows.h
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windns.h>

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QOperatingSystemVersion>

#include <string>

namespace
{
// A browse only reports changes, so it is renewed to keep phones listed while
// they are there and to drop them soon after they are gone.
const int RESTART_MS = 6000;

// Windows calls back on its own threads, possibly after a search was
// cancelled, so callbacks find their object through this table.
QMutex g_mutex;
QHash<quintptr, WinDnsSd *> g_live;
quintptr g_nextId = 1;

bool sameName(const wchar_t *a, const wchar_t *b)
{
    return a && b && 0 == _wcsicmp(a, b);
}

VOID WINAPI onBrowse(DWORD status, PVOID context, PDNS_RECORD records)
{
    QList<MdnsBrowser::Service> services;
    if (ERROR_SUCCESS == status) {
        for (PDNS_RECORDW srv = reinterpret_cast<PDNS_RECORDW>(records); srv; srv = srv->pNext) {
            if (DNS_TYPE_SRV != srv->wType || 0 == srv->dwTtl) {
                continue;
            }
            MdnsBrowser::Service service;
            service.instance = QString::fromWCharArray(srv->pName);
            service.port = srv->Data.SRV.wPort;
            for (PDNS_RECORDW other = reinterpret_cast<PDNS_RECORDW>(records); other; other = other->pNext) {
                if (DNS_TYPE_A == other->wType && sameName(other->pName, srv->Data.SRV.pNameTarget)) {
                    const quint32 ip = ntohl(other->Data.A.IpAddress);
                    service.ip = QHostAddress(ip).toString();
                } else if (DNS_TYPE_TEXT == other->wType && sameName(other->pName, srv->pName)) {
                    for (DWORD i = 0; i < other->Data.TXT.dwStringCount; ++i) {
                        const QString text = QString::fromWCharArray(other->Data.TXT.pStringArray[i]);
                        if (text.startsWith(QLatin1String("name="))) {
                            service.name = text.mid(5);
                        }
                    }
                }
            }
            services << service;
        }
    }
    if (records) {
        DnsRecordListFree(records, DnsFreeRecordList);
    }

    QMutexLocker locker(&g_mutex);
    WinDnsSd *owner = g_live.value(reinterpret_cast<quintptr>(context));
    if (!owner) {
        return;
    }
    for (const MdnsBrowser::Service &service : services) {
        QMetaObject::invokeMethod(owner, [owner, service]() { emit owner->found(service); }, Qt::QueuedConnection);
    }
}
}

struct WinDnsSd::Browse
{
    std::wstring name;
    DNS_SERVICE_BROWSE_REQUEST request;
    DNS_SERVICE_CANCEL cancel;
};

WinDnsSd::WinDnsSd(QObject *parent) : QObject(parent)
{
    {
        QMutexLocker locker(&g_mutex);
        m_id = g_nextId++;
        g_live.insert(m_id, this);
    }
    m_restart.setInterval(RESTART_MS);
    connect(&m_restart, &QTimer::timeout, this, [this]() {
        cancelAll();
        browseAll();
    });
}

WinDnsSd::~WinDnsSd()
{
    {
        QMutexLocker locker(&g_mutex);
        g_live.remove(m_id);
    }
    cancelAll();
}

bool WinDnsSd::isSupported()
{
    return QOperatingSystemVersion::current() >= QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 17763);
}

void WinDnsSd::start(const QStringList &serviceTypes)
{
    m_types = serviceTypes;
    browseAll();
    m_restart.start();
}

void WinDnsSd::browseAll()
{
    for (const QString &type : m_types) {
        auto *browse = new Browse;
        browse->name = type.toStdWString();
        ZeroMemory(&browse->request, sizeof(browse->request));
        ZeroMemory(&browse->cancel, sizeof(browse->cancel));
        browse->request.Version = DNS_QUERY_REQUEST_VERSION1;
        browse->request.InterfaceIndex = 0; // all networks
        browse->request.QueryName = browse->name.c_str();
        browse->request.pBrowseCallback = onBrowse;
        browse->request.pQueryContext = reinterpret_cast<PVOID>(m_id);
        if (DNS_REQUEST_PENDING != DnsServiceBrowse(&browse->request, &browse->cancel)) {
            delete browse;
            continue;
        }
        m_browses << browse;
    }
}

void WinDnsSd::cancelAll()
{
    for (Browse *browse : m_browses) {
        DnsServiceBrowseCancel(&browse->cancel);
        delete browse;
    }
    m_browses.clear();
}
