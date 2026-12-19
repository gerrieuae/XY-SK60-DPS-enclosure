#include "modbusMaster.h"

#include <QSerialPort>

namespace {
constexpr int kTimeoutMs = 300;
constexpr quint16 kMaxReadCount = 125;

quint16 modbusCrc16(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (int i = 0; i < data.size(); ++i)
    {
        crc ^= static_cast<quint8>(data.at(i));
        for (int bit = 0; bit < 8; ++bit)
        {
            if ((crc & 0x0001U) != 0U)
            {
                crc = static_cast<quint16>((crc >> 1) ^ 0xA001U);
            }
            else
            {
                crc = static_cast<quint16>(crc >> 1);
            }
        }
    }
    return crc;
}

QByteArray appendCrc(QByteArray frame)
{
    quint16 crc = modbusCrc16(frame);
    frame.append(static_cast<char>(crc & 0xFFU));
    frame.append(static_cast<char>((crc >> 8) & 0xFFU));
    return frame;
}
} // namespace

ModbusMaster::ModbusMaster(QObject *parent)
    : QObject(parent)
    , m_serialPort(new QSerialPort(this))
    , m_busy(false)
    , m_pendingKind(PendingKind::None)
    , m_pendingSlaveAddr(0)
    , m_pendingStartAddr(0)
    , m_pendingValue(0)
    , m_expectedResponseLen(0)
{
    m_timeoutTimer.setSingleShot(true);
    connect(&m_timeoutTimer, &QTimer::timeout, this, &ModbusMaster::onTimeout);
    connect(m_serialPort, &QSerialPort::readyRead, this, &ModbusMaster::onReadyRead);
}

bool ModbusMaster::openPort(const QString &portName, qint32 baudRate)
{
    closePort();

    m_serialPort->setPortName(portName);
    m_serialPort->setBaudRate(baudRate);
    m_serialPort->setDataBits(QSerialPort::Data8);
    m_serialPort->setParity(QSerialPort::NoParity);
    m_serialPort->setStopBits(QSerialPort::OneStop);
    m_serialPort->setFlowControl(QSerialPort::NoFlowControl);

    if (!m_serialPort->open(QIODevice::ReadWrite))
    {
        return false;
    }

    // Known gotcha for this device family: leaving DTR/RTS asserted on port-open has been
    // reported to silence the module's replies entirely (observed with raw pyserial against a
    // sibling SK150 unit). Explicitly deassert both right after opening.
    m_serialPort->setDataTerminalReady(false);
    m_serialPort->setRequestToSend(false);
    return true;
}

bool ModbusMaster::setBaudRate(qint32 baudRate)
{
    if (!isOpen())
    {
        return false;
    }
    return m_serialPort->setBaudRate(baudRate);
}

void ModbusMaster::closePort()
{
    if (m_serialPort->isOpen())
    {
        m_serialPort->close();
    }
    m_timeoutTimer.stop();
    finishTransaction();
}

bool ModbusMaster::isOpen() const
{
    return m_serialPort->isOpen();
}

bool ModbusMaster::isBusy() const
{
    return m_busy;
}

bool ModbusMaster::readHoldingRegisters(quint8 slaveAddr, quint16 startAddr, quint16 count)
{
    if (!isOpen() || m_busy || (count == 0U) || (count > kMaxReadCount))
    {
        return false;
    }

    QByteArray frame;
    frame.append(static_cast<char>(slaveAddr));
    frame.append(static_cast<char>(0x03));
    frame.append(static_cast<char>((startAddr >> 8) & 0xFFU));
    frame.append(static_cast<char>(startAddr & 0xFFU));
    frame.append(static_cast<char>((count >> 8) & 0xFFU));
    frame.append(static_cast<char>(count & 0xFFU));

    m_pendingKind = PendingKind::Read;
    m_pendingSlaveAddr = slaveAddr;
    m_pendingStartAddr = startAddr;
    m_pendingValue = count;
    m_expectedResponseLen = 5 + static_cast<int>(count) * 2;

    sendFrame(appendCrc(frame));
    return true;
}

bool ModbusMaster::writeSingleRegister(quint8 slaveAddr, quint16 regAddr, quint16 value)
{
    if (!isOpen() || m_busy)
    {
        return false;
    }

    QByteArray frame;
    frame.append(static_cast<char>(slaveAddr));
    frame.append(static_cast<char>(0x06));
    frame.append(static_cast<char>((regAddr >> 8) & 0xFFU));
    frame.append(static_cast<char>(regAddr & 0xFFU));
    frame.append(static_cast<char>((value >> 8) & 0xFFU));
    frame.append(static_cast<char>(value & 0xFFU));

    m_pendingKind = PendingKind::Write;
    m_pendingSlaveAddr = slaveAddr;
    m_pendingStartAddr = regAddr;
    m_pendingValue = value;
    m_expectedResponseLen = 8;

    sendFrame(appendCrc(frame));
    return true;
}

bool ModbusMaster::sendRawFrame(quint8 slaveAddr, quint16 startAddr, quint16 expectedRegCount,
                                 const QByteArray &rawFrame)
{
    if (!isOpen() || m_busy)
    {
        return false;
    }

    m_pendingKind = PendingKind::Read;
    m_pendingSlaveAddr = slaveAddr;
    m_pendingStartAddr = startAddr;
    m_pendingValue = expectedRegCount;
    m_expectedResponseLen = 5 + static_cast<int>(expectedRegCount) * 2;

    sendFrame(rawFrame);
    return true;
}

void ModbusMaster::sendFrame(const QByteArray &frame)
{
    m_rxBuffer.clear();
    m_busy = true;
    m_serialPort->write(frame);
    emit frameLogged(QStringLiteral("TX"), frame);
    m_timeoutTimer.start(kTimeoutMs);
}

void ModbusMaster::onReadyRead()
{
    m_rxBuffer.append(m_serialPort->readAll());

    if (m_rxBuffer.size() < 2)
    {
        return;
    }

    const quint8 respAddr = static_cast<quint8>(m_rxBuffer.at(0));
    const quint8 respFunc = static_cast<quint8>(m_rxBuffer.at(1));

    /* Exception response: function code with the high bit set, always 5 bytes total. */
    if ((respFunc & 0x80U) != 0U)
    {
        if (m_rxBuffer.size() < 5)
        {
            return;
        }
        m_timeoutTimer.stop();

        const QByteArray frame = m_rxBuffer.left(5);
        emit frameLogged(QStringLiteral("RX"), frame);

        const quint16 crc = modbusCrc16(frame.left(3));
        const bool crcOk = (static_cast<quint8>(crc & 0xFFU) == static_cast<quint8>(frame.at(3))) &&
                           (static_cast<quint8>((crc >> 8) & 0xFFU) == static_cast<quint8>(frame.at(4)));
        const quint8 excCode = static_cast<quint8>(frame.at(2));

        finishTransaction();
        emit transactionFailed(
            crcOk ? QStringLiteral("Modbus exception 0x%1 from slave %2")
                        .arg(excCode, 2, 16, QChar('0')).arg(respAddr)
                  : QStringLiteral("Exception response CRC mismatch"));
        return;
    }

    if (m_rxBuffer.size() < m_expectedResponseLen)
    {
        return;
    }

    const QByteArray frame = m_rxBuffer.left(m_expectedResponseLen);
    m_timeoutTimer.stop();
    emit frameLogged(QStringLiteral("RX"), frame);

    const QByteArray payload = frame.left(frame.size() - 2);
    const quint16 crc = modbusCrc16(payload);
    const bool crcOk =
        (static_cast<quint8>(crc & 0xFFU) == static_cast<quint8>(frame.at(frame.size() - 2))) &&
        (static_cast<quint8>((crc >> 8) & 0xFFU) == static_cast<quint8>(frame.at(frame.size() - 1)));

    const quint8 expectedFunc = (m_pendingKind == PendingKind::Read) ? 0x03U : 0x06U;

    if (!crcOk || (respAddr != m_pendingSlaveAddr) || (respFunc != expectedFunc))
    {
        finishTransaction();
        emit transactionFailed(QStringLiteral("Malformed or unexpected response"));
        return;
    }

    if (m_pendingKind == PendingKind::Read)
    {
        const quint8 byteCount = static_cast<quint8>(frame.at(2));
        QVector<quint16> values;
        for (int i = 0; i < byteCount / 2; ++i)
        {
            const quint16 hi = static_cast<quint8>(frame.at(3 + (i * 2)));
            const quint16 lo = static_cast<quint8>(frame.at(4 + (i * 2)));
            values.append(static_cast<quint16>((hi << 8) | lo));
        }
        const quint16 startAddr = m_pendingStartAddr;
        finishTransaction();
        emit readFinished(startAddr, values);
    }
    else
    {
        const quint16 regAddr = m_pendingStartAddr;
        const quint16 value = m_pendingValue;
        finishTransaction();
        emit writeFinished(regAddr, value);
    }
}

void ModbusMaster::onTimeout()
{
    if (!m_rxBuffer.isEmpty())
    {
        emit frameLogged(QStringLiteral("RX (timeout, partial)"), m_rxBuffer);
    }
    finishTransaction();
    emit transactionFailed(QStringLiteral("Timeout - no response"));
}

void ModbusMaster::finishTransaction()
{
    m_busy = false;
    m_pendingKind = PendingKind::None;
    m_rxBuffer.clear();
}
