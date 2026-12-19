#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QVector>
#include <QWidget>

#include "modbusMaster.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTableWidgetItem;

// Low-level Modbus-RTU debugger: talks directly over a USB-FTDI serial port to the XY-SK60 (no
// ESP32 in the loop), to verify the wiring/protocol itself before trusting the firmware's own
// Modbus master. Exposes every register from control/CLAUDE.md §6 individually (read/write one
// at a time) plus a "Poll All" block read, and logs every raw TX/RX frame in hex.
class MainWindow : public QWidget
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onRefreshPortsClicked();
    void onConnectClicked();
    void onPollAllClicked();
    void onSendTestFrameClicked();
    void onRowReadClicked(int row);
    void onRowWriteClicked(int row);
    void onFrameLogged(const QString &direction, const QByteArray &frame);
    void onReadFinished(quint16 startAddr, QVector<quint16> values);
    void onWriteFinished(quint16 regAddr, quint16 value);
    void onTransactionFailed(const QString &reason);

private:
    void buildUi();
    void refreshPorts();
    void setConnectedUiState(bool connected);
    void setBusyUiState(bool busy);
    void applyRegisterValue(int row, quint16 rawValue);
    void setStatus(const QString &text, const QString &color);
    void appendLogMessage(const QString &text);
    void startBaudScan(const QString &portName);
    void tryNextScanBaud();

    ModbusMaster m_modbus;

    QComboBox *m_portCombo;
    QPushButton *m_refreshPortsButton;

    QComboBox *m_baudCombo;
    QSpinBox *m_slaveAddrSpin;
    QPushButton *m_connectButton;
    QCheckBox *m_scanBaudCheck;
    QLabel *m_statusLabel;

    QPushButton *m_pollAllButton;
    QPushButton *m_sendTestFrameButton;
    QTableWidget *m_registerTable;

    QPlainTextEdit *m_hexLog;
    QPushButton *m_clearLogButton;

    QVector<QTableWidgetItem *> m_rawItems;
    QVector<QTableWidgetItem *> m_scaledItems;
    QVector<QSpinBox *> m_writeSpins;

    // Which row a read/write-in-flight transaction belongs to, so the response handlers know
    // which row to update; -1 for a Poll All block read (handled by address instead), -2 while
    // a baud-rate scan's probe read is in flight (handled separately, see m_scanning), -3 while
    // the fixed "Send Test Frame" raw byte sequence is in flight (nothing to apply to the table).
    int m_pendingRow;

    bool m_scanning;
    QVector<qint32> m_scanQueue;
    qint32 m_scanCurrentBaud;
    QVector<quint8> m_scanAddrQueue;
    quint8 m_scanCurrentAddr;
};

#endif // MAIN_WINDOW_H
