#ifndef WIFIDEVICEDIALOG_H
#define WIFIDEVICEDIALOG_H

#include <QDialog>
#include <QTimer>

#include "adbprocess.h"
#include "mdnsbrowser.h"
#include "reachtest.h"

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
    enum Step { Idle, Pairing, ProbingPairing, StoppingPairServer, WaitingForPhone, Connecting, Checking, Dropping, Restarting, ProbingConnect };

    void refreshList();
    void onSelectionChanged();
    void connectPhone();
    void startConnect();
    void startPairing();
    void stopPairServer(qsc::AdbProcess &adb);
    void onPairingDone();
    void probePairing();
    void onProbed();
    QString explainUnreachable(quint16 connectPort) const;
    void connectFailed();
    QStringList candidates(MdnsBrowser::Kind kind, const QString &address) const;
    void pairPhone();
    void onAdbFinished(bool started);
    void checkState();
    void fail(const QString &message);
    void setStep(Step step);
    void say(const QString &message);
    void updatePairAddress();
    QString findService(MdnsBrowser::Kind kind, const QString &ip) const;

    MdnsBrowser m_browser;
    ReachTest m_reach;
    qsc::AdbProcess m_adb;
    qsc::AdbProcess m_cleanup; // stops our pairing server if the window is closed meanwhile
    QTimer m_checkTimer; // next "adb devices" while waiting for the phone
    QTimer m_phoneTimer; // give up waiting for the phone after pairing
    Step m_step = Idle;
    int m_checks = 0;
    bool m_retried = false;
    bool m_justPaired = false;    // paired in this window, so a refused connect is not a missing pairing
    bool m_connectFailed = false; // checking whether the phone is there although "connect" failed
    QStringList m_targets;        // other addresses to try after m_target
    QStringList m_pairTargets;
    QString m_pairCode;
    QString m_pairOutput;
    QString m_pairFailure; // why the pairing screen was not reached
    QList<quint16> m_pairTried;
    quint16 m_connectPort = 0;
    int m_pairRetries = 0;
    QString m_targetInstance;     // name under which newer adb servers list a phone they found by themselves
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
