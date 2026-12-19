#ifndef MODBUS_MASTER_H
#define MODBUS_MASTER_H

#include <QByteArray>
#include <QObject>
#include <QTimer>
#include <QVector>

class QSerialPort;

// Minimal Modbus-RTU master over a QSerialPort, implementing only what the XY-SK60 speaks:
// function 0x03 (read holding registers) and 0x06 (write single register) - same protocol
// subset as control/src/modbusRtuMaster.cpp on the ESP32. One transaction in flight at a time;
// this is a comms-verification debug tool, not a high-throughput driver, so every TX/RX frame is
// emitted as raw hex via frameLogged() regardless of success, so a framing/CRC/wiring problem is
// visible directly rather than just failing silently.
class ModbusMaster : public QObject
{
    Q_OBJECT

public:
    explicit ModbusMaster(QObject *parent = nullptr);

    bool openPort(const QString &portName, qint32 baudRate);
    void closePort();
    bool isOpen() const;
    bool isBusy() const;

    // Changes the baud rate of an already-open port in place (no close/reopen), so a baud scan
    // can retry at each rate without losing the open file handle. Returns false if not open.
    bool setBaudRate(qint32 baudRate);

    // Starts a 0x03 transaction; count must be in [1, 125]. Returns false (nothing sent) if the
    // port isn't open, a transaction is already in flight, or count is out of range.
    bool readHoldingRegisters(quint8 slaveAddr, quint16 startAddr, quint16 count);

    // Starts a 0x06 transaction. Returns false (nothing sent) if the port isn't open or a
    // transaction is already in flight.
    bool writeSingleRegister(quint8 slaveAddr, quint16 regAddr, quint16 value);

    // Writes rawFrame verbatim (already including its own CRC) instead of building one from
    // scratch, then arms the normal response-matching/timeout machinery as if it were a 0x03
    // read for slaveAddr/startAddr/expectedRegCount. Used by the "Send Test Frame" button to rule
    // out a bug in our own frame-building/CRC code, by replaying a fixed, independently-known-
    // correct byte sequence (the Modbus spec's own canonical example) rather than one we
    // construct ourselves. Returns false (nothing sent) if the port isn't open or a transaction
    // is already in flight.
    bool sendRawFrame(quint8 slaveAddr, quint16 startAddr, quint16 expectedRegCount, const QByteArray &rawFrame);

signals:
    // direction is "TX" or "RX" (or "RX (timeout, partial)" for a timed-out partial response).
    void frameLogged(const QString &direction, const QByteArray &frame);
    void readFinished(quint16 startAddr, QVector<quint16> values);
    void writeFinished(quint16 regAddr, quint16 value);
    void transactionFailed(const QString &reason);

private slots:
    void onReadyRead();
    void onTimeout();

private:
    enum class PendingKind { None, Read, Write };

    void sendFrame(const QByteArray &frame);
    void finishTransaction();

    QSerialPort *m_serialPort;
    QTimer m_timeoutTimer;

    bool m_busy;
    PendingKind m_pendingKind;
    quint8 m_pendingSlaveAddr;
    quint16 m_pendingStartAddr;
    quint16 m_pendingValue;
    int m_expectedResponseLen;
    QByteArray m_rxBuffer;
};

#endif // MODBUS_MASTER_H
