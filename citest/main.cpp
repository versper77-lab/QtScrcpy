#include <QtWidgets>
#include <cstdio>
#include "wifidevicedialog.h"
int main(int c,char**v){QApplication a(c,v);WifiDeviceDialog d;auto E=d.findChildren<QLineEdit*>();auto B=d.findChildren<QPushButton*>();auto li=d.findChild<QListWidget*>();QLabel*S=nullptr;for(auto l:d.findChildren<QLabel*>())if(l->minimumHeight()>30)S=l;
QStringList codes=QString(v[1]).split(',');QString last;
QTranslator tr;tr.load(QString::fromLocal8Bit(qgetenv("QM")));a.installTranslator(&tr);auto st=[&]{QString t=S->text().simplified();if(t!=last){last=t;printf("CHECK  ui: %s\n",qPrintable(t));fflush(stdout);}};
bool ready=false;QObject::connect(&d,&WifiDeviceDialog::deviceReady,[&](const QString&s){ready=true;st();printf("CHECK  READY %s\n",qPrintable(s));fflush(stdout);QTimer::singleShot(1500,&a,&QApplication::quit);});
QTimer t;QObject::connect(&t,&QTimer::timeout,[&]{st();if(!ready&&B[1]->isEnabled()&&!codes.isEmpty()&&!E[1]->text().isEmpty()){if(qEnvironmentVariableIsSet("ADDR"))E[1]->setText(QString::fromLocal8Bit(qgetenv("ADDR")));printf("CHECK  pair addr=%s code=%s\n",qPrintable(E[1]->text()),qPrintable(codes[0]));E[2]->setText(codes.takeFirst());B[1]->click();st();}});
QTimer::singleShot(4000,[&]{t.start(50);});QTimer::singleShot(45000,&a,[&]{printf("CHECK  TIMEOUT list=%d\n",li->count());a.exit(1);});d.show();int r=a.exec();return r;}
