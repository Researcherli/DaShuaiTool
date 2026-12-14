#include "serial_session.h"

#include <QSerialPort>
#include <QTimer>

namespace dsto {
namespace {

QSerialPort::DataBits toDataBits(int bits)
{
    switch (bits) {
    case 5:
        return QSerialPort::Data5;
    case 6:
        return QSerialPort::Data6;
    case 7:
        return QSerialPort::Data7;
    default:
        return QSerialPort::Data8;
    }
}

QSerialPort::StopBits toStopBits(int bits)
{
    switch (bits) {
    case 2:
        return QSerialPort::TwoStop;
    case 3:
        return QSerialPort::OneAndHalfStop;
    default:
        return QSerialPort::OneStop;
    }
}

QSerialPort::Parity toParity(int parity)
{
    switch (parity) {
    case 1:
        return QSerialPort::EvenParity;
    case 2:
        return QSerialPort::OddParity;
    case 3:
        return QSerialPort::MarkParity;
    case 4:
        return QSerialPort::SpaceParity;
    default:
        return QSerialPort::NoParity;
    }
}

QSerialPort::FlowControl toFlowControl(int flow)
{
    switch (flow) {
    case 1:
        return QSerialPort::HardwareControl;
    case 2:
        return QSerialPort::SoftwareControl;
    default:
        return QSerialPort::NoFlowControl;
    }
}

} // namespace

SerialSession::SerialSession(QObject *parent)
    : QObject(parent)
{
}

SerialSession::~SerialSession()
{
    close();
}

bool SerialSession::open(const Config &config)
{
    close();

    if (config.portName.isEmpty()) {
        emit errorOccurred(QStringLiteral("请先选择串口"));
        return false;
    }

    auto *port = new QSerialPort(this);
    port->setPortName(config.portName);
    // 参数设置有失败可能（例如驱动不支持 1.5 停止位），必须逐个检查，
    // 否则用户看到“已连接”但实际波特率/校验和界面对不上。
    const bool configured = port->setBaudRate(config.baudRate)
                            && port->setDataBits(toDataBits(config.dataBits))
                            && port->setStopBits(toStopBits(config.stopBits))
                            && port->setParity(toParity(config.parity))
                            && port->setFlowControl(toFlowControl(config.flowControl));
    if (!configured) {
        emit errorOccurred(QStringLiteral("串口参数不被驱动支持：%1").arg(port->errorString()));
        port->deleteLater();
        return false;
    }

    if (!port->open(QIODevice::ReadWrite)) {
        emit errorOccurred(QStringLiteral("打开 %1 失败：%2")
                               .arg(config.portName, port->errorString()));
        port->deleteLater();
        return false;
    }

    if (!port->setDataTerminalReady(config.dtr))
        emit errorOccurred(QStringLiteral("设置 DTR 失败：%1").arg(port->errorString()));
    if (!port->setRequestToSend(config.rts))
        emit errorOccurred(QStringLiteral("设置 RTS 失败：%1").arg(port->errorString()));

    connect(port, &QSerialPort::readyRead, this, [this, port]() {
        const QByteArray data = port->readAll();
        if (!data.isEmpty())
            emit dataReceived(data);
    });

    connect(port, &QSerialPort::errorOccurred, this, [this, port](QSerialPort::SerialPortError error) {
        if (error == QSerialPort::NoError)
            return;

        const QString message = port->errorString();
        emit errorOccurred(message);

        if (error == QSerialPort::ResourceError || error == QSerialPort::DeviceNotFoundError
            || error == QSerialPort::PermissionError) {
            // 掉线或占用：延迟关闭，避免在信号回调里释放自身
            QTimer::singleShot(0, this, [this]() { close(); });
        }
    });

    m_port = port;
    emit opened();
    return true;
}

void SerialSession::close()
{
    if (!m_port)
        return;

    auto *port = m_port;
    m_port = nullptr;

    const bool wasOpen = port->isOpen();
    if (wasOpen)
        port->close();
    port->deleteLater();

    if (wasOpen)
        emit closed();
}

bool SerialSession::isOpen() const
{
    return m_port && m_port->isOpen();
}

QString SerialSession::errorString() const
{
    return m_port ? m_port->errorString() : QString();
}

void SerialSession::write(const QByteArray &data)
{
    if (!m_port || !m_port->isOpen()) {
        emit errorOccurred(QStringLiteral("串口未打开，无法发送"));
        return;
    }
    if (data.isEmpty())
        return;

    const qint64 written = m_port->write(data);
    if (written != data.size()) {
        emit errorOccurred(m_port->errorString());
        return;
    }

    emit dataSent(data);
}

bool SerialSession::setDtr(bool on)
{
    if (!m_port || !m_port->isOpen())
        return false;
    if (!m_port->setDataTerminalReady(on)) {
        emit errorOccurred(QStringLiteral("设置 DTR 失败：%1").arg(m_port->errorString()));
        return false;
    }
    return true;
}

bool SerialSession::setRts(bool on)
{
    if (!m_port || !m_port->isOpen())
        return false;
    if (!m_port->setRequestToSend(on)) {
        emit errorOccurred(QStringLiteral("设置 RTS 失败：%1").arg(m_port->errorString()));
        return false;
    }
    return true;
}

} // namespace dsto
