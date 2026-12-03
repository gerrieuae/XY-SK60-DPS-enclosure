#include "mainWindow.h"

#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr int kReconnectIntervalMs = 5000;
constexpr const char *kDefaultHost = "xy-sk60.local";

QString statusStyle(const QString &color)
{
    return QStringLiteral("font-weight: bold; color: %1;").arg(color);
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent)
    , m_outputOn(false)
    , m_locked(false)
{
    buildUi();

    connect(&m_webSocket, &QWebSocket::connected, this, &MainWindow::onConnected);
    connect(&m_webSocket, &QWebSocket::disconnected, this, &MainWindow::onDisconnected);
    connect(&m_webSocket, &QWebSocket::textMessageReceived,
            this, &MainWindow::onTextMessageReceived);

    connect(&m_reconnectTimer, &QTimer::timeout, this, &MainWindow::attemptConnect);
    m_reconnectTimer.start(kReconnectIntervalMs);

    attemptConnect();
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("XY-SK60 DPS Control"));

    auto *deviceRow = new QHBoxLayout();
    m_hostEdit = new QLineEdit(QString::fromLatin1(kDefaultHost));
    deviceRow->addWidget(new QLabel(QStringLiteral("Device:")));
    deviceRow->addWidget(m_hostEdit, 1);

    auto *connectRow = new QHBoxLayout();
    m_connectButton = new QPushButton(QStringLiteral("Connect"));
    m_connectionStatusLabel = new QLabel(QStringLiteral("Connecting..."));
    m_connectionStatusLabel->setStyleSheet(statusStyle(QStringLiteral("orange")));
    connectRow->addWidget(m_connectButton);
    connectRow->addWidget(m_connectionStatusLabel, 1);
    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::onConnectClicked);

    auto *outputGroup = new QGroupBox(QStringLiteral("Output"));
    auto *outputLayout = new QGridLayout(outputGroup);
    m_vOutValue = new QLabel(QStringLiteral("-- V"));
    m_iOutValue = new QLabel(QStringLiteral("-- A"));
    outputLayout->addWidget(new QLabel(QStringLiteral("Voltage:")), 0, 0);
    outputLayout->addWidget(m_vOutValue, 0, 1);
    outputLayout->addWidget(new QLabel(QStringLiteral("Current:")), 1, 0);
    outputLayout->addWidget(m_iOutValue, 1, 1);

    auto *setGroup = new QGroupBox(QStringLiteral("Set Points"));
    auto *setLayout = new QGridLayout(setGroup);
    m_vSetSpin = new QDoubleSpinBox();
    m_vSetSpin->setRange(0.0, 36.0);
    m_vSetSpin->setDecimals(2);
    m_vSetSpin->setSingleStep(0.1);
    m_vSetApplyButton = new QPushButton(QStringLiteral("Set"));
    m_iSetSpin = new QDoubleSpinBox();
    m_iSetSpin->setRange(0.0, 5.0);
    m_iSetSpin->setDecimals(3);
    m_iSetSpin->setSingleStep(0.01);
    m_iSetApplyButton = new QPushButton(QStringLiteral("Set"));
    setLayout->addWidget(new QLabel(QStringLiteral("V-SET:")), 0, 0);
    setLayout->addWidget(m_vSetSpin, 0, 1);
    setLayout->addWidget(m_vSetApplyButton, 0, 2);
    setLayout->addWidget(new QLabel(QStringLiteral("I-SET:")), 1, 0);
    setLayout->addWidget(m_iSetSpin, 1, 1);
    setLayout->addWidget(m_iSetApplyButton, 1, 2);
    connect(m_vSetApplyButton, &QPushButton::clicked, this, &MainWindow::onVSetApplyClicked);
    connect(m_iSetApplyButton, &QPushButton::clicked, this, &MainWindow::onISetApplyClicked);

    auto *onOffGroup = new QGroupBox(QStringLiteral("Output Control"));
    auto *onOffLayout = new QGridLayout(onOffGroup);
    m_outputToggleButton = new QPushButton(QStringLiteral("OFF"));
    m_outputToggleButton->setCheckable(false);
    m_powerValue = new QLabel(QStringLiteral("-- W"));
    m_lockToggleButton = new QPushButton(QStringLiteral("UNLOCKED"));
    onOffLayout->addWidget(m_outputToggleButton, 0, 0);
    onOffLayout->addWidget(new QLabel(QStringLiteral("Power:")), 0, 1);
    onOffLayout->addWidget(m_powerValue, 0, 2);
    onOffLayout->addWidget(new QLabel(QStringLiteral("Panel:")), 1, 0);
    onOffLayout->addWidget(m_lockToggleButton, 1, 1, 1, 2);
    connect(m_outputToggleButton, &QPushButton::clicked,
            this, &MainWindow::onOutputToggleClicked);
    connect(m_lockToggleButton, &QPushButton::clicked,
            this, &MainWindow::onLockToggleClicked);

    auto *tempGroup = new QGroupBox(QStringLiteral("Temperatures"));
    auto *tempLayout = new QGridLayout(tempGroup);
    m_tInValue = new QLabel(QStringLiteral("-- °C"));
    m_tExValue = new QLabel(QStringLiteral("no probe"));
    tempLayout->addWidget(new QLabel(QStringLiteral("Internal:")), 0, 0);
    tempLayout->addWidget(m_tInValue, 0, 1);
    tempLayout->addWidget(new QLabel(QStringLiteral("Probe:")), 1, 0);
    tempLayout->addWidget(m_tExValue, 1, 1);

    auto *inputGroup = new QGroupBox(QStringLiteral("Input / Mode"));
    auto *inputLayout = new QGridLayout(inputGroup);
    m_uInValue = new QLabel(QStringLiteral("-- V"));
    m_cvccValue = new QLabel(QStringLiteral("--"));
    inputLayout->addWidget(new QLabel(QStringLiteral("Input Voltage:")), 0, 0);
    inputLayout->addWidget(m_uInValue, 0, 1);
    inputLayout->addWidget(new QLabel(QStringLiteral("Mode:")), 1, 0);
    inputLayout->addWidget(m_cvccValue, 1, 1);

    m_protectValue = new QLabel();
    m_protectValue->setStyleSheet(statusStyle(QStringLiteral("red")));
    m_protectValue->hide();

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->addLayout(deviceRow);
    rootLayout->addLayout(connectRow);
    rootLayout->addWidget(outputGroup);
    rootLayout->addWidget(setGroup);
    rootLayout->addWidget(onOffGroup);
    rootLayout->addWidget(tempGroup);
    rootLayout->addWidget(inputGroup);
    rootLayout->addWidget(m_protectValue);
    rootLayout->addStretch(1);
}

void MainWindow::attemptConnect()
{
    if (m_webSocket.state() != QAbstractSocket::UnconnectedState)
    {
        return;
    }

    const QUrl url(QStringLiteral("ws://%1/ws").arg(m_hostEdit->text()));
    m_webSocket.open(url);
}

void MainWindow::onConnectClicked()
{
    if (m_webSocket.state() != QAbstractSocket::UnconnectedState)
    {
        m_webSocket.close();
    }
    attemptConnect();
}

void MainWindow::onConnected()
{
    setConnectionStatus(QStringLiteral("Connected to %1").arg(m_hostEdit->text()),
                         statusStyle(QStringLiteral("green")));
}

void MainWindow::onDisconnected()
{
    setConnectionStatus(QStringLiteral("Disconnected - retrying..."),
                         statusStyle(QStringLiteral("red")));
}

void MainWindow::setConnectionStatus(const QString &text, const QString &styleSheet)
{
    m_connectionStatusLabel->setText(text);
    m_connectionStatusLabel->setStyleSheet(styleSheet);
}

void MainWindow::onTextMessageReceived(const QString &message)
{
    const QJsonDocument doc = QJsonDocument::fromJson(message.toUtf8());
    if (!doc.isObject())
    {
        return;
    }
    applyTelemetry(doc.object());
}

void MainWindow::applyTelemetry(const QJsonObject &telemetry)
{
    const bool linkOk = telemetry.value(QStringLiteral("linkOk")).toBool();

    m_vOutValue->setText(QStringLiteral("%1 V").arg(telemetry.value(QStringLiteral("vout")).toDouble(), 0, 'f', 2));
    m_iOutValue->setText(QStringLiteral("%1 A").arg(telemetry.value(QStringLiteral("iout")).toDouble(), 0, 'f', 3));
    m_powerValue->setText(QStringLiteral("%1 W").arg(telemetry.value(QStringLiteral("power")).toDouble(), 0, 'f', 2));
    m_uInValue->setText(QStringLiteral("%1 V").arg(telemetry.value(QStringLiteral("uin")).toDouble(), 0, 'f', 2));
    m_tInValue->setText(QStringLiteral("%1 °C").arg(telemetry.value(QStringLiteral("tin")).toDouble(), 0, 'f', 1));

    const QJsonValue tex = telemetry.value(QStringLiteral("tex"));
    m_tExValue->setText(tex.isNull() ? QStringLiteral("no probe")
                                      : QStringLiteral("%1 °C").arg(tex.toDouble(), 0, 'f', 1));

    m_cvccValue->setText(telemetry.value(QStringLiteral("cvcc")).toString());

    m_outputOn = telemetry.value(QStringLiteral("onoff")).toBool();
    m_outputToggleButton->setText(m_outputOn ? QStringLiteral("ON") : QStringLiteral("OFF"));
    m_outputToggleButton->setStyleSheet(
        m_outputOn ? QStringLiteral("background-color: #3ecf8e;")
                   : QStringLiteral("background-color: #3a3f46; color: white;"));

    m_locked = telemetry.value(QStringLiteral("locked")).toBool();
    m_lockToggleButton->setText(m_locked ? QStringLiteral("LOCKED") : QStringLiteral("UNLOCKED"));
    m_lockToggleButton->setStyleSheet(
        m_locked ? QStringLiteral("background-color: #3ecf8e;")
                 : QStringLiteral("background-color: #3a3f46; color: white;"));

    const int protectCode = telemetry.value(QStringLiteral("protect")).toInt();
    if (protectCode != 0)
    {
        m_protectValue->setText(QStringLiteral("PROTECTION TRIPPED: code %1").arg(protectCode));
        m_protectValue->show();
    }
    else
    {
        m_protectValue->hide();
    }

    if (!linkOk)
    {
        setConnectionStatus(QStringLiteral("Connected - PSU link down"),
                             statusStyle(QStringLiteral("orange")));
    }
    else if (m_webSocket.state() == QAbstractSocket::ConnectedState)
    {
        setConnectionStatus(QStringLiteral("Connected to %1").arg(m_hostEdit->text()),
                             statusStyle(QStringLiteral("green")));
    }
}

void MainWindow::sendCommand(const QString &cmd, double value)
{
    QJsonObject obj;
    obj[QStringLiteral("cmd")] = cmd;
    obj[QStringLiteral("value")] = value;
    m_webSocket.sendTextMessage(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
}

void MainWindow::sendBoolCommand(const QString &cmd, bool value)
{
    QJsonObject obj;
    obj[QStringLiteral("cmd")] = cmd;
    obj[QStringLiteral("value")] = value;
    m_webSocket.sendTextMessage(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
}

void MainWindow::onVSetApplyClicked()
{
    sendCommand(QStringLiteral("setVSet"), m_vSetSpin->value());
}

void MainWindow::onISetApplyClicked()
{
    sendCommand(QStringLiteral("setISet"), m_iSetSpin->value());
}

void MainWindow::onOutputToggleClicked()
{
    sendBoolCommand(QStringLiteral("setOutput"), !m_outputOn);
}

void MainWindow::onLockToggleClicked()
{
    sendBoolCommand(QStringLiteral("setLock"), !m_locked);
}
