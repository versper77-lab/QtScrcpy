#ifndef WIFIDEVICEDIALOG_H
#define WIFIDEVICEDIALOG_H

#include <QDialog>
#include <QTimer>

#include "adbprocess.h"
#include "mdnsbrowser.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// K2K Mirror: lists phones found on the same Wi-Fi, pairs with a six digit
// code ("wireless debugging", Android 11+) and connects adb to them.
class WifiDeviceDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WifiDeviceDialog(QWidget *parent = nullptr);

    static QString stripPort(const QString &address);

signals:
    // adb lists this serial as an authorized device
    void deviceReady(const QString &serial);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    enum Step { Idle, Pairing, WaitingForPhone, Connecting, Checking, Dropping };

    void refreshList();
    void onSelectionChanged();
    void connectPhone();
    void startConnect();
    void pairPhone();
    void onAdbFinished(bool started);
    void checkState();
    void fail(const QString &message);
    void setStep(Step step);
    void say(const QString &message);
    void updatePairAddress();
    QString findService(MdnsBrowser::Kind kind, const QString &ip) const;

    MdnsBrowser m_browser;
    qsc::AdbProcess m_adb;
    QTimer m_checkTimer; // next "adb devices" while waiting for the phone
    QTimer m_phoneTimer; // give up waiting for the phone after pairing
    Step m_step = Idle;
    int m_checks = 0;
    bool m_retried = false;
    QString m_target;     // ip:port being connected
    QString m_pairTarget; // ip:port being paired
    QString m_autoPairAddress;
    QString m_failure;
    QString m_adbMessage; // what adb said last, shown below a failure

    QListWidget *m_list = nullptr;
    QLabel *m_empty = nullptr;
    QLineEdit *m_address = nullptr;
    QPushButton *m_connectBtn = nullptr;
    QLineEdit *m_pairAddress = nullptr;
    QLineEdit *m_code = nullptr;
    QPushButton *m_pairBtn = nullptr;
    QLabel *m_status = nullptr;
};

#endif // WIFIDEVICEDIALOG_H
