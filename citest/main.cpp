#include <QCoreApplication>
#include <QTimer>
#include <cstdio>
#include "mdnsbrowser.h"
int main(int c, char **v)
{
    QCoreApplication a(c, v);
    MdnsBrowser b;
    const QByteArray m = v[1];
    b.setMethods(m != "native", m != "sockets");
    auto show = [&](const char *w) { printf("CHECK %s %s: %d\n", m.constData(), w, b.services().size()); for (auto &s : b.services()) printf("CHECK    kind=%d %s [%s] %s:%d\n", s.kind, qPrintable(s.instance), qPrintable(s.name), qPrintable(s.ip), s.port); fflush(stdout); };
    b.start();
    QTimer::singleShot(4000, [&] { show("4s"); });
    int rc = 1;
    QTimer::singleShot(14000, [&] { show("14s (after restart)"); rc = b.services().isEmpty(); b.stop(); });
    QTimer::singleShot(15000, [&] { a.exit(rc); });
    return a.exec();
}
