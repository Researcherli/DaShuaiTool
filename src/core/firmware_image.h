#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

namespace dsto {

/// JCID 固件包（256 B BIN_INFO + payload），兼容旧单核包与 H417 双核扩展。
struct FirmwareImage
{
    bool valid = false;
    QString error;

    QString filePath;
    QString fileName;
    qint64 fileSize = 0;

    QString logo;
    QString deviceType;  ///< 如 "JCID_H417"
    QString deviceModel; ///< 去掉 "JCID_" 前缀，如 "H417"
    QString version;     ///< "_Version" 之后的版本串，缺省为 "-"

    quint32 payloadSize = 0;
    quint16 declaredCrc = 0;
    quint16 computedCrc = 0;

    /// H417 双核扩展（BIN_INFO 偏移 128..159）；旧单核包为 false。
    bool dualCore = false;
    quint16 dualVersion = 0;
    quint32 v3fOffset = 0;
    quint32 v3fSize = 0;
    quint16 v3fCrc = 0;
    quint32 v5fOffset = 0;
    quint32 v5fSize = 0;
    quint16 v5fCrc = 0;

    QByteArray fileData;

    /// 256 B 包头 + payload 的待发送数据，与设备升级协议分块发送范围一致。
    QByteArray transferData() const;

    static FirmwareImage parseFile(const QString &path);
};

/// code18 使用的 CRC16-Modbus：初值 0xFFFF，多项式 0xA001。
quint16 crc16Modbus(const QByteArray &data, quint16 initial = 0xFFFF);

QString formatByteSize(qint64 bytes);
QString formatHex16(quint16 value, bool prefix = true);

} // namespace dsto
