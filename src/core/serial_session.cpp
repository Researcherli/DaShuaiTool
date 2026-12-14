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
    port->setBaudRate(config.baudRate);
    port->setDataBits(toDataBits(config.dataBits));
    port->setStopBits(toStopBits(config.stopBits));
    port->setParity(toParity(config.parity));
    port->setFlowControl(toFlowControl(config.flowControl));

    if (!port->open(QIODevice::ReadWrite)) {
        emit errorOccurred(QStringLiteral("打开 %1 失败：%2")
                               .arg(config.portName, port->errorString()));
        port->deleteLater();
        return false;
    }

    port->setDataTerminalReady(config.dtr);
    port->setRequestToSend(config.rts);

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

    const qint64 written = m_port->write(data);
    if (written < 0) {
        emit errorOccurred(m_port->errorString());
        return;
    }

    emit dataSent(data);
}

} // namespace dsto
