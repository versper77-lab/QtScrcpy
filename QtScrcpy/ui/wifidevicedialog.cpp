#include "wifidevicedialog.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace
{
const int CHECK_INTERVAL_MS = 1000;
const int MAX_OFFLINE_CHECKS = 6;
const int MAX_UNAUTHORIZED_CHECKS = 60;
const int WAIT_FOR_PHONE_MS = 15000;

bool isAddress(const QString &text)
{
    static const QRegularExpression exp(QStringLiteral("^\\d{1,3}(\\.\\d{1,3}){3}:\\d{1,5}$"));
    return exp.match(text).hasMatch();
}
}

WifiDeviceDialog::WifiDeviceDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Find phones on the same Wi-Fi"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *layout = new QVBoxLayout(this);

    auto *help = new QLabel(tr("On the phone, open Settings > Developer options and turn on \"Wireless debugging\" (Android 11 or later). "
                               "It then appears below."), this);
    help->setWordWrap(true);
    layout->addWidget(help);

    m_list = new QListWidget(this);
    m_list->setMinimumHeight(110);
    layout->addWidget(m_list, 1);

    m_empty = new QLabel(this);
    m_empty->setWordWrap(true);
    layout->addWidget(m_empty);

    auto *connectRow = new QHBoxLayout();
    m_address = new QLineEdit(this);
    m_address->setPlaceholderText(tr("IP address:port, e.g. 192.168.0.10:37123"));
    m_connectBtn = new QPushButton(tr("Connect"), this);
    connectRow->addWidget(m_address, 1);
    connectRow->addWidget(m_connectBtn);
    layout->addLayout(connectRow);

    auto *pairGroup = new QGroupBox(tr("First time only: pair with a code"), this);
    auto *pairLayout = new QFormLayout(pairGroup);
    auto *pairHelp = new QLabel(tr("On the phone, tap \"Wireless debugging\" > \"Pair device with pairing code\", "
                                   "then type the 6 digits shown there. Keep that screen open."), pairGroup);
    pairHelp->setWordWrap(true);
    pairLayout->addRow(pairHelp);
    m_pairAddress = new QLineEdit(pairGroup);
    m_pairAddress->setPlaceholderText(tr("filled in automatically"));
    pairLayout->addRow(tr("Pairing address"), m_pairAddress);
    auto *codeRow = new QHBoxLayout();
    m_code = new QLineEdit(pairGroup);
    m_code->setPlaceholderText(tr("6 digits"));
    m_code->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("\\d{0,6}")), m_code));
    m_pairBtn = new QPushButton(tr("Pair and connect"), pairGroup);
    codeRow->addWidget(m_code, 1);
    codeRow->addWidget(m_pairBtn);
    pairLayout->addRow(tr("Pairing code"), codeRow);
    layout->addWidget(pairGroup);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setMinimumHeight(m_status->fontMetrics().height() * 4);
    m_status->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(m_status);

    // Enter presses the button next to the field, not the first one
    m_connectBtn->setAutoDefault(false);
    m_pairBtn->setAutoDefault(false);
    // sized by the font, which grows with the Windows display scale
    const int charWidth = fontMetrics().averageCharWidth();
    m_code->setMinimumWidth(charWidth * 14);
    m_address->setMinimumWidth(charWidth * 34);
    resize(charWidth * 72, fontMetrics().height() * 36);

    m_checkTimer.setSingleShot(true);
    m_phoneTimer.setSingleShot(true);

    connect(&m_browser, &MdnsBrowser::changed, this, &WifiDeviceDialog::refreshList);
    connect(m_list, &QListWidget::itemSelectionChanged, this, &WifiDeviceDialog::onSelectionChanged);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { connectPhone(); });
    connect(m_address, &QLineEdit::returnPressed, this, &WifiDeviceDialog::connectPhone);
    connect(m_connectBtn, &QPushButton::clicked, this, &WifiDeviceDialog::connectPhone);
    connect(m_code, &QLineEdit::returnPressed, this, &WifiDeviceDialog::pairPhone);
    connect(m_pairBtn, &QPushButton::clicked, this, &WifiDeviceDialog::pairPhone);
    connect(&m_checkTimer, &QTimer::timeout, this, [this]() {
        if (Checking == m_step) {
            m_adb.execute("", QStringList() << "devices");
        }
    });
    connect(&m_phoneTimer, &QTimer::timeout, this, [this]() {
        if (WaitingForPhone == m_step) {
            fail(tr("Paired, but the phone's connect address was not found. Type the \"IP address & Port\" shown on the "
                    "\"Wireless debugging\" screen above and press Connect."));
        }
    });
    connect(&m_adb, &qsc::AdbProcess::adbProcessResult, this, [this](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (qsc::AdbProcess::AER_SUCCESS_START == result) {
            return;
        }
        onAdbFinished(qsc::AdbProcess::AER_SUCCESS_EXEC == result || qsc::AdbProcess::AER_ERROR_EXEC == result);
    });
}

QString WifiDeviceDialog::stripPort(const QString &address)
{
    return address.section(':', 0, 0);
}

void WifiDeviceDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    m_code->clear();
    say(QString());
    m_browser.start();
    refreshList();
}

void WifiDeviceDialog::hideEvent(QHideEvent *event)
{
    QDialog::hideEvent(event);
    m_browser.stop();
    m_checkTimer.stop();
    m_phoneTimer.stop();
    if (Idle != m_step) {
        // closed in the middle: ignore whatever the running adb still reports
        setStep(Idle);
        if (m_adb.isRuning()) {
            m_adb.kill();
        }
    }
}

QString WifiDeviceDialog::findService(MdnsBrowser::Kind kind, const QString &ip) const
{
    for (const MdnsBrowser::Service &service : m_browser.services()) {
        if (kind == service.kind && ip == service.ip) {
            return service.ip + ":" + QString::number(service.port);
        }
    }
    return QString();
}

void WifiDeviceDialog::refreshList()
{
    const QListWidgetItem *current = m_list->currentItem();
    const QString selectedIp = current ? current->data(Qt::UserRole).toString() : QString();

    struct Phone
    {
        QString name;
        QString connectAddress;
        bool pairing = false;
    };
    QMap<QString, Phone> phones; // by ip
    for (const MdnsBrowser::Service &service : m_browser.services()) {
        Phone &phone = phones[service.ip];
        const QString address = service.ip + ":" + QString::number(service.port);
        if (MdnsBrowser::Pairing == service.kind) {
            phone.pairing = true;
        } else if (phone.connectAddress.isEmpty() || MdnsBrowser::Connect == service.kind) {
            phone.connectAddress = address;
        }
        if (!service.name.isEmpty()) {
            phone.name = service.name;
        } else if (phone.name.isEmpty()) {
            // "adb-SERIAL-random" -> "SERIAL"
            QString serial = service.instance;
            if (serial.startsWith("adb-")) {
                serial = serial.mid(4);
            }
            phone.name = serial.section('-', 0, 0);
        }
    }

    m_list->blockSignals(true);
    m_list->clear();
    for (auto it = phones.constBegin(); it != phones.constEnd(); ++it) {
        QString text = it->name + "   " + (it->connectAddress.isEmpty() ? it.key() : it->connectAddress);
        if (it->pairing) {
            text += "   " + tr("(showing a pairing code)");
        }
        auto *item = new QListWidgetItem(text, m_list);
        item->setData(Qt::UserRole, it.key());
        item->setData(Qt::UserRole + 1, it->connectAddress);
        if (it.key() == selectedIp) {
            m_list->setCurrentItem(item);
        }
    }
    const bool selectionKept = nullptr != m_list->currentItem();
    if (!selectionKept && 1 == m_list->count()) {
        m_list->setCurrentRow(0);
    }
    m_list->blockSignals(false);
    m_empty->setText(tr("Searching... Only phones with \"Wireless debugging\" turned on appear. If yours is on but missing, type the \"IP address & Port\" from that screen below.\nThis PC: %1 (the phone's IP should start with the same numbers; turn off guest Wi-Fi or VPN)").arg(MdnsBrowser::localAddresses().join(", ")));
    m_empty->setVisible(0 == m_list->count());

    if (m_list->currentItem()) {
        onSelectionChanged();
    } else {
        updatePairAddress();
    }

    if (WaitingForPhone == m_step) {
        const QString address = findService(MdnsBrowser::Connect, stripPort(m_pairTarget));
        if (!address.isEmpty()) {
            m_address->setText(address);
            setStep(Idle);
            connectPhone();
        }
    }
}

void WifiDeviceDialog::onSelectionChanged()
{
    const QListWidgetItem *item = m_list->currentItem();
    if (item) {
        const QString address = item->data(Qt::UserRole + 1).toString();
        // do not overwrite an address being typed for another phone
        if (!address.isEmpty() && !m_address->hasFocus()) {
            m_address->setText(address);
        }
    }
    updatePairAddress();
}

void WifiDeviceDialog::updatePairAddress()
{
    // leave an address typed by hand alone
    if (!m_pairAddress->text().isEmpty() && m_pairAddress->text() != m_autoPairAddress) {
        return;
    }
    const QListWidgetItem *item = m_list->currentItem();
    m_autoPairAddress = item ? findService(MdnsBrowser::Pairing, item->data(Qt::UserRole).toString()) : QString();
    m_pairAddress->setText(m_autoPairAddress);
}

void WifiDeviceDialog::connectPhone()
{
    if (Idle != m_step) {
        return;
    }
    m_adbMessage.clear();
    const QString address = m_address->text().trimmed();
    if (!isAddress(address)) {
        fail(tr("Choose a phone in the list, or type its address as IP:port."));
        return;
    }
    m_target = address;
    m_retried = false;
    startConnect();
}

void WifiDeviceDialog::startConnect()
{
    m_checks = 0;
    setStep(Connecting);
    say(tr("Connecting to %1...").arg(m_target));
    m_adb.execute("", QStringList() << "connect" << m_target);
}

void WifiDeviceDialog::pairPhone()
{
    if (Idle != m_step) {
        return;
    }
    m_adbMessage.clear();
    const QString address = m_pairAddress->text().trimmed();
    if (!isAddress(address)) {
        fail(tr("Open \"Pair device with pairing code\" on the phone first. If the address stays empty, type the "
                "\"IP address & Port\" shown on that screen."));
        return;
    }
    if (6 != m_code->text().size()) {
        fail(tr("Type the 6 digits shown on the phone."));
        return;
    }
    m_pairTarget = address;
    setStep(Pairing);
    say(tr("Pairing with %1...").arg(address));
    m_adb.execute("", QStringList() << "pair" << address << m_code->text());
}

void WifiDeviceDialog::onAdbFinished(bool started)
{
    if (Idle == m_step) {
        return;
    }
    if (!started) {
        fail(tr("adb could not be started."));
        return;
    }
    const QString output = m_adb.getStdOut() + "\n" + m_adb.getErrorOut();
    if (Pairing == m_step || Connecting == m_step) {
        m_adbMessage = output.trimmed();
    }

    switch (m_step) {
    case Pairing: {
        m_code->clear();
        if (!output.contains("Successfully paired")) {
            fail(tr("Pairing failed. The code changes every time, so open the pairing screen on the phone again and type the new code."));
            return;
        }
        say(tr("Paired. Connecting..."));
        m_pairAddress->clear();
        const QString address = findService(MdnsBrowser::Connect, stripPort(m_pairTarget));
        if (address.isEmpty()) {
            setStep(WaitingForPhone);
            m_phoneTimer.start(WAIT_FOR_PHONE_MS);
            return;
        }
        m_address->setText(address);
        setStep(Idle);
        connectPhone();
        return;
    }
    case Connecting:
        // "failed to authenticate" means the phone is asking its user to allow this PC
        if (output.contains("connected to " + m_target) || output.contains("failed to authenticate")) {
            setStep(Checking);
            m_checkTimer.start(0);
            return;
        }
        fail(tr("Could not connect. If this PC was never paired with this phone, use the pairing code above. "
                "Otherwise turn \"Wireless debugging\" off and on again."));
        return;
    case Checking:
        checkState();
        return;
    case Dropping:
        if (m_failure.isEmpty()) {
            startConnect();
        } else {
            fail(m_failure);
        }
        return;
    default:
        return;
    }
}

void WifiDeviceDialog::checkState()
{
    QString state;
    for (const QString &line : m_adb.getStdOut().split('\n')) {
        const QStringList parts = line.trimmed().split('\t');
        if (2 == parts.size() && parts[0].endsWith(m_target)) {
            state = parts[1];
        }
    }

    if ("device" == state) {
        const QString serial = m_target;
        setStep(Idle);
        accept();
        emit deviceReady(serial);
        return;
    }

    ++m_checks;
    const bool unauthorized = "unauthorized" == state || "authorizing" == state;
    if (unauthorized) {
        say(tr("Look at the phone and tap \"Allow\"."));
    }
    if (m_checks < (unauthorized ? MAX_UNAUTHORIZED_CHECKS : MAX_OFFLINE_CHECKS)) {
        m_checkTimer.start(CHECK_INTERVAL_MS);
        return;
    }
    // Drop the dead entry, or the next attempt only says "already connected"
    const bool retry = !unauthorized && !m_retried;
    m_retried = true;
    m_failure = retry ? QString() : unauthorized ? tr("The phone did not allow this PC. Press Connect again and tap \"Allow\" on the phone.")
                             : tr("The phone does not answer. Turn \"Wireless debugging\" off and on again, then retry.");
    setStep(Dropping);
    m_adb.execute("", QStringList() << "disconnect" << m_target);
}

void WifiDeviceDialog::fail(const QString &message)
{
    setStep(Idle);
    say(m_adbMessage.isEmpty() ? message : message + "\n(adb: " + m_adbMessage + ")");
    m_adbMessage.clear();
}

void WifiDeviceDialog::setStep(Step step)
{
    m_step = step;
    m_connectBtn->setEnabled(Idle == step);
    m_pairBtn->setEnabled(Idle == step);
    if (WaitingForPhone != step) {
        m_phoneTimer.stop();
    }
}

void WifiDeviceDialog::say(const QString &message)
{
    m_status->setText(message);
}
