#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QWidget>
#include <QWebSocket>
#include <QTimer>

class QLabel;
class QLineEdit;
class QPushButton;
class QDoubleSpinBox;
class QJsonObject;

// Desktop test client for the XY-SK60 control bridge's /ws WebSocket endpoint (see
// control/CLAUDE.md §7 for the JSON schema). Same protocol as control/data/app.js - this exists
// to view/exercise that protocol from the desktop without a browser, and to double as a test
// client for the setVSet/setISet/setOutput command handling once it lands on the firmware side.
class MainWindow : public QWidget
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onConnectClicked();
    void onConnected();
    void onDisconnected();
    void onTextMessageReceived(const QString &message);
    void onVSetApplyClicked();
    void onISetApplyClicked();
    void onOutputToggleClicked();
    void onLockToggleClicked();
    void attemptConnect();

private:
    void buildUi();
    void applyTelemetry(const QJsonObject &telemetry);
    void sendCommand(const QString &cmd, double value);
    void sendBoolCommand(const QString &cmd, bool value);
    void setConnectionStatus(const QString &text, const QString &styleSheet);

    QWebSocket m_webSocket;
    QTimer m_reconnectTimer;
    bool m_outputOn;
    bool m_locked;

    QLineEdit *m_hostEdit;
    QPushButton *m_connectButton;
    QLabel *m_connectionStatusLabel;

    QLabel *m_vOutValue;
    QLabel *m_iOutValue;

    QDoubleSpinBox *m_vSetSpin;
    QPushButton *m_vSetApplyButton;
    QDoubleSpinBox *m_iSetSpin;
    QPushButton *m_iSetApplyButton;

    QPushButton *m_outputToggleButton;
    QLabel *m_powerValue;
    QPushButton *m_lockToggleButton;

    QLabel *m_tInValue;
    QLabel *m_tExValue;

    QLabel *m_uInValue;
    QLabel *m_cvccValue;

    QLabel *m_protectValue;
};

#endif // MAIN_WINDOW_H
