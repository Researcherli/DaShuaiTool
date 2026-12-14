#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QSerialPort;

namespace dsto {

/// 串口会话：封装 QSerialPort 的打开、关闭与收发，页面只关心字节流。
class SerialSession : public QObject
{
    Q_OBJECT

public:
    struct Config {
        QString portName;
        int baudRate = 115200;
        int dataBits = 8;    // 5 / 6 / 7 / 8
        int stopBits = 1;    // 1 / 2 / 3(1.5)
        int parity = 0;      // 0 None, 1 Even, 2 Odd, 3 Mark, 4 Space
        int flowControl = 0; // 0 None, 1 Hardware, 2 Software
        bool dtr = true;
        bool rts = true;
    };

    explicit SerialSession(QObject *parent = nullptr);
    ~SerialSession() override;

    bool open(const Config &config);
    void close();
    bool isOpen() const;
    QString errorString() const;
    void write(const QByteArray &data);

    /// 运行时切换控制线，失败返回 false 并给出 errorOccurred
    bool setDtr(bool on);
    bool setRts(bool on);

signals:
    void opened();
    void closed();
    void dataReceived(const QByteArray &data);
    void dataSent(const QByteArray &data);
    void errorOccurred(const QString &message);

private:
    QSerialPort *m_port = nullptr;
};

} // namespace dsto
