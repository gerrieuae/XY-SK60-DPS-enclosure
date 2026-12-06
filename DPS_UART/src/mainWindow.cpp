#include "mainWindow.h"

#include <cmath>

#include <QComboBox>
#include <QDateTime>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTime>
#include <QVBoxLayout>

namespace {

enum class RegKind { Numeric, Bool, LockBool, Mode, Protect };

struct RegisterInfo
{
    const char *name;
    quint16 address;
    int decimals;
    const char *unit;
    bool writable;
    RegKind kind;
};

// Mirrors control/CLAUDE.md §6's register table exactly (same addresses/scaling/R-W as the
// ESP32 firmware's psuModbus.h).
const RegisterInfo kRegisters[] = {
    {"V-SET",   0x0000, 2, "V",  true,  RegKind::Numeric},
    {"I-SET",   0x0001, 3, "A",  true,  RegKind::Numeric},
    {"VOUT",    0x0002, 2, "V",  false, RegKind::Numeric},
    {"IOUT",    0x0003, 3, "A",  false, RegKind::Numeric},
    {"POWER",   0x0004, 2, "W",  false, RegKind::Numeric},
    {"UIN",     0x0005, 2, "V",  false, RegKind::Numeric},
    {"T_IN",    0x000D, 1, "°C", false, RegKind::Numeric},
    {"T_EX",    0x000E, 1, "°C", false, RegKind::Numeric},
    {"LOCK",    0x000F, 0, "",   true,  RegKind::LockBool},
    {"PROTECT", 0x0010, 0, "",   true,  RegKind::Protect},
    {"CVCC",    0x0011, 0, "",   false, RegKind::Mode},
    {"ONOFF",   0x0012, 0, "",   true,  RegKind::Bool},
};

const int kRegisterCount = static_cast<int>(sizeof(kRegisters) / sizeof(kRegisters[0]));

const char *kProtectNames[] = {
    "Normal", "OVP", "OCP", "OPP", "LVP", "OAH", "OHP", "OTP", "OEP", "OWH", "ICP", "ETP"
};
const int kProtectNameCount = static_cast<int>(sizeof(kProtectNames) / sizeof(kProtectNames[0]));

QString decodeScaled(const RegisterInfo &info, quint16 rawValue)
{
    switch (info.kind)
    {
        case RegKind::Numeric:
        {
            double scaled = static_cast<double>(rawValue) / std::pow(10.0, info.decimals);
            return QString::number(scaled, 'f', info.decimals) + QStringLiteral(" ") + QString::fromUtf8(info.unit);
        }
        case RegKind::Bool:
            return (rawValue != 0U) ? QStringLiteral("ON") : QStringLiteral("OFF");
        case RegKind::LockBool:
            return (rawValue != 0U) ? QStringLiteral("LOCKED") : QStringLiteral("UNLOCKED");
        case RegKind::Mode:
            return (rawValue != 0U) ? QStringLiteral("CC") : QStringLiteral("CV");
        case RegKind::Protect:
        {
            int code = static_cast<int>(rawValue);
            if ((code >= 0) && (code < kProtectNameCount))
            {
                return QStringLiteral("%1 (%2)").arg(code).arg(QString::fromLatin1(kProtectNames[code]));
            }
            return QStringLiteral("%1 (unknown)").arg(code);
        }
    }
    return QString();
}

QString hexDump(const QByteArray &frame)
{
    QStringList bytes;
    for (int i = 0; i < frame.size(); ++i)
    {
        bytes << QStringLiteral("%1").arg(static_cast<quint8>(frame.at(i)), 2, 16, QChar('0')).toUpper();
    }
    return bytes.join(QStringLiteral(" "));
}

QString statusStyle(const QString &color)
{
    return QStringLiteral("font-weight: bold; color: %1;").arg(color);
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent)
    , m_pendingRow(-1)
{
    buildUi();
    refreshPorts();
    setConnectedUiState(false);

    connect(&m_modbus, &ModbusMaster::frameLogged, this, &MainWindow::onFrameLogged);
    connect(&m_modbus, &ModbusMaster::readFinished, this, &MainWindow::onReadFinished);
    connect(&m_modbus, &ModbusMaster::writeFinished, this, &MainWindow::onWriteFinished);
    connect(&m_modbus, &ModbusMaster::transactionFailed, this, &MainWindow::onTransactionFailed);
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("DPS_UART - XY-SK60 Modbus Debugger"));

    auto *portRow = new QHBoxLayout();
    m_portCombo = new QComboBox();
    m_refreshPortsButton = new QPushButton(QStringLiteral("Refresh"));
    portRow->addWidget(new QLabel(QStringLiteral("Port:")));
    portRow->addWidget(m_portCombo, 1);
    portRow->addWidget(m_refreshPortsButton);
    connect(m_refreshPortsButton, &QPushButton::clicked, this, &MainWindow::onRefreshPortsClicked);

    auto *connectRow = new QHBoxLayout();
    m_baudCombo = new QComboBox();
    for (int baud : {9600, 19200, 38400, 57600, 115200})
    {
        m_baudCombo->addItem(QString::number(baud), baud);
    }
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_slaveAddrSpin = new QSpinBox();
    m_slaveAddrSpin->setRange(1, 247);
    m_slaveAddrSpin->setValue(1);
    m_connectButton = new QPushButton(QStringLiteral("Connect"));
    m_statusLabel = new QLabel(QStringLiteral("Disconnected"));
    m_statusLabel->setStyleSheet(statusStyle(QStringLiteral("gray")));
    connectRow->addWidget(new QLabel(QStringLiteral("Baud:")));
    connectRow->addWidget(m_baudCombo);
    connectRow->addWidget(new QLabel(QStringLiteral("Slave:")));
    connectRow->addWidget(m_slaveAddrSpin);
    connectRow->addWidget(m_connectButton);
    connectRow->addWidget(m_statusLabel, 1);
    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::onConnectClicked);

    m_pollAllButton = new QPushButton(QStringLiteral("Poll All Registers"));
    connect(m_pollAllButton, &QPushButton::clicked, this, &MainWindow::onPollAllClicked);

    m_registerTable = new QTableWidget(kRegisterCount, 7);
    m_registerTable->setHorizontalHeaderLabels(
        {QStringLiteral("Register"), QStringLiteral("Addr"), QStringLiteral("Raw"),
         QStringLiteral("Scaled"), QStringLiteral(""), QStringLiteral("Write Value"), QStringLiteral("")});
    m_registerTable->verticalHeader()->setVisible(false);
    m_registerTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_registerTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_registerTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);

    m_rawItems.resize(kRegisterCount);
    m_scaledItems.resize(kRegisterCount);
    m_writeSpins.resize(kRegisterCount);

    for (int row = 0; row < kRegisterCount; ++row)
    {
        const RegisterInfo &info = kRegisters[row];

        auto *nameItem = new QTableWidgetItem(QString::fromLatin1(info.name));
        auto *addrItem = new QTableWidgetItem(QStringLiteral("0x%1").arg(info.address, 4, 16, QChar('0')).toUpper());
        auto *rawItem = new QTableWidgetItem(QStringLiteral("--"));
        auto *scaledItem = new QTableWidgetItem(QStringLiteral("--"));
        m_registerTable->setItem(row, 0, nameItem);
        m_registerTable->setItem(row, 1, addrItem);
        m_registerTable->setItem(row, 2, rawItem);
        m_registerTable->setItem(row, 3, scaledItem);
        m_rawItems[row] = rawItem;
        m_scaledItems[row] = scaledItem;

        auto *readButton = new QPushButton(QStringLiteral("Read"));
        connect(readButton, &QPushButton::clicked, this, [this, row]() { onRowReadClicked(row); });
        m_registerTable->setCellWidget(row, 4, readButton);

        auto *writeSpin = new QSpinBox();
        writeSpin->setRange(0, 65535);
        writeSpin->setEnabled(info.writable);
        m_registerTable->setCellWidget(row, 5, writeSpin);
        m_writeSpins[row] = writeSpin;

        auto *writeButton = new QPushButton(QStringLiteral("Write"));
        writeButton->setEnabled(info.writable);
        connect(writeButton, &QPushButton::clicked, this, [this, row]() { onRowWriteClicked(row); });
        m_registerTable->setCellWidget(row, 6, writeButton);
    }

    auto *logGroup = new QGroupBox(QStringLiteral("Raw Frame Log"));
    auto *logLayout = new QVBoxLayout(logGroup);
    m_hexLog = new QPlainTextEdit();
    m_hexLog->setReadOnly(true);
    m_hexLog->setMaximumBlockCount(2000);
    m_hexLog->setStyleSheet(QStringLiteral("font-family: monospace;"));
    m_clearLogButton = new QPushButton(QStringLiteral("Clear Log"));
    connect(m_clearLogButton, &QPushButton::clicked, m_hexLog, &QPlainTextEdit::clear);
    logLayout->addWidget(m_hexLog);
    logLayout->addWidget(m_clearLogButton);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->addLayout(portRow);
    rootLayout->addLayout(connectRow);
    rootLayout->addWidget(m_pollAllButton);
    rootLayout->addWidget(m_registerTable, 2);
    rootLayout->addWidget(logGroup, 1);

    resize(900, 700);
}

void MainWindow::refreshPorts()
{
    m_portCombo->clear();
    const auto ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports)
    {
        m_portCombo->addItem(
            QStringLiteral("%1 - %2").arg(info.portName(), info.description()), info.portName());
    }
    if (ports.isEmpty())
    {
        m_portCombo->addItem(QStringLiteral("(no serial ports found)"));
    }
}

void MainWindow::onRefreshPortsClicked()
{
    refreshPorts();
}

void MainWindow::setConnectedUiState(bool connected)
{
    m_connectButton->setText(connected ? QStringLiteral("Disconnect") : QStringLiteral("Connect"));
    m_portCombo->setEnabled(!connected);
    m_refreshPortsButton->setEnabled(!connected);
    m_baudCombo->setEnabled(!connected);
    m_slaveAddrSpin->setEnabled(!connected);
    m_pollAllButton->setEnabled(connected);
    m_registerTable->setEnabled(connected);
}

void MainWindow::setBusyUiState(bool busy)
{
    m_pollAllButton->setEnabled(!busy);
    m_registerTable->setEnabled(!busy);
}

void MainWindow::setStatus(const QString &text, const QString &color)
{
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(statusStyle(color));
}

void MainWindow::onConnectClicked()
{
    if (m_modbus.isOpen())
    {
        m_modbus.closePort();
        setConnectedUiState(false);
        setStatus(QStringLiteral("Disconnected"), QStringLiteral("gray"));
        return;
    }

    const QString portName = m_portCombo->currentData().toString();
    if (portName.isEmpty())
    {
        setStatus(QStringLiteral("No port selected"), QStringLiteral("red"));
        return;
    }
    const qint32 baud = m_baudCombo->currentData().toInt();

    if (m_modbus.openPort(portName, baud))
    {
        setConnectedUiState(true);
        setStatus(QStringLiteral("Connected to %1 @ %2").arg(portName).arg(baud), QStringLiteral("green"));
    }
    else
    {
        setStatus(QStringLiteral("Failed to open %1").arg(portName), QStringLiteral("red"));
    }
}

void MainWindow::applyRegisterValue(int row, quint16 rawValue)
{
    if ((row < 0) || (row >= kRegisterCount))
    {
        return;
    }
    m_rawItems[row]->setText(QString::number(rawValue));
    m_scaledItems[row]->setText(decodeScaled(kRegisters[row], rawValue));
}

void MainWindow::onPollAllClicked()
{
    const quint16 startAddr = kRegisters[0].address;
    const quint16 endAddr = kRegisters[kRegisterCount - 1].address;
    const quint16 count = static_cast<quint16>(endAddr - startAddr + 1);

    m_pendingRow = -1;
    if (m_modbus.readHoldingRegisters(static_cast<quint8>(m_slaveAddrSpin->value()), startAddr, count))
    {
        setBusyUiState(true);
        setStatus(QStringLiteral("Polling all registers..."), QStringLiteral("orange"));
    }
}

void MainWindow::onRowReadClicked(int row)
{
    m_pendingRow = row;
    if (m_modbus.readHoldingRegisters(static_cast<quint8>(m_slaveAddrSpin->value()),
                                       kRegisters[row].address, 1))
    {
        setBusyUiState(true);
        setStatus(QStringLiteral("Reading %1...").arg(QString::fromLatin1(kRegisters[row].name)),
                   QStringLiteral("orange"));
    }
}

void MainWindow::onRowWriteClicked(int row)
{
    m_pendingRow = row;
    const quint16 value = static_cast<quint16>(m_writeSpins[row]->value());
    if (m_modbus.writeSingleRegister(static_cast<quint8>(m_slaveAddrSpin->value()),
                                      kRegisters[row].address, value))
    {
        setBusyUiState(true);
        setStatus(QStringLiteral("Writing %1...").arg(QString::fromLatin1(kRegisters[row].name)),
                   QStringLiteral("orange"));
    }
}

void MainWindow::onFrameLogged(const QString &direction, const QByteArray &frame)
{
    const QString timestamp = QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    m_hexLog->appendPlainText(
        QStringLiteral("[%1] %2: %3").arg(timestamp, direction, hexDump(frame)));
}

void MainWindow::onReadFinished(quint16 startAddr, QVector<quint16> values)
{
    setBusyUiState(true);
    setConnectedUiState(true);

    if (m_pendingRow >= 0)
    {
        if (!values.isEmpty())
        {
            applyRegisterValue(m_pendingRow, values.first());
        }
    }
    else
    {
        for (int row = 0; row < kRegisterCount; ++row)
        {
            int offset = static_cast<int>(kRegisters[row].address) - static_cast<int>(startAddr);
            if ((offset >= 0) && (offset < values.size()))
            {
                applyRegisterValue(row, values.at(offset));
            }
        }
    }

    m_pendingRow = -1;
    setStatus(QStringLiteral("Read OK"), QStringLiteral("green"));
}

void MainWindow::onWriteFinished(quint16 regAddr, quint16 value)
{
    setBusyUiState(true);
    setConnectedUiState(true);

    for (int row = 0; row < kRegisterCount; ++row)
    {
        if (kRegisters[row].address == regAddr)
        {
            applyRegisterValue(row, value);
            break;
        }
    }

    m_pendingRow = -1;
    setStatus(QStringLiteral("Write OK"), QStringLiteral("green"));
}

void MainWindow::onTransactionFailed(const QString &reason)
{
    setBusyUiState(true);
    setConnectedUiState(true);

    m_pendingRow = -1;
    setStatus(reason, QStringLiteral("red"));
}
