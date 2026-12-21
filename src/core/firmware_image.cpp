#include "core/firmware_image.h"

#include <QFile>
#include <QFileInfo>

namespace dsto {
namespace {

quint16 readBe16(const QByteArray &data, int offset)
{
    return static_cast<quint16>((static_cast<quint8>(data.at(offset)) << 8)
                                | static_cast<quint8>(data.at(offset + 1)));
}

quint32 readBe32(const QByteArray &data, int offset)
{
    return (static_cast<quint32>(static_cast<quint8>(data.at(offset))) << 24)
           | (static_cast<quint32>(static_cast<quint8>(data.at(offset + 1))) << 16)
           | (static_cast<quint32>(static_cast<quint8>(data.at(offset + 2))) << 8)
           | static_cast<quint32>(static_cast<quint8>(data.at(offset + 3)));
}

QString decodeField(const QByteArray &data, int offset, int length)
{
    QByteArray raw = data.mid(offset, length);
    for (int i = 0; i < raw.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(raw.at(i));
        if (ch == 0x00 || ch == 0xFF) {
            raw.truncate(i);
            break;
        }
    }
    return QString::fromLatin1(raw).trimmed();
}

} // namespace

quint16 crc16Modbus(const QByteArray &data, quint16 initial)
{
    quint16 crc = initial;
    for (const char byte : data) {
        crc ^= static_cast<quint8>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x0001U)
                crc = static_cast<quint16>((crc >> 1) ^ 0xA001U);
            else
                crc = static_cast<quint16>(crc >> 1);
        }
    }
    return crc;
}

QString formatByteSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}

QString formatHex16(quint16 value, bool prefix)
{
    const QString text = QStringLiteral("%1").arg(value, 4, 16, QLatin1Char('0')).toUpper();
    return prefix ? QStringLiteral("0x%1").arg(text) : text;
}

QByteArray FirmwareImage::transferData() const
{
    if (!valid || payloadSize == 0 || fileSize < static_cast<qint64>(payloadSize) + 256)
        return QByteArray();
    return fileData.left(static_cast<int>(payloadSize) + 256);
}

FirmwareImage FirmwareImage::parseFile(const QString &path)
{
    FirmwareImage image;
    image.filePath = path;
    image.fileName = QFileInfo(path).fileName();
    image.fileSize = QFileInfo(path).size();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        image.error = QStringLiteral("无法打开文件：%1").arg(image.fileName);
        return image;
    }
    image.fileData = file.readAll();
    file.close();
    image.fileSize = image.fileData.size();

    if (image.fileSize < 256) {
        image.error = QStringLiteral("文件太小，不是 JCID 固件包（%1 字节）").arg(image.fileSize);
        return image;
    }

    image.logo = decodeField(image.fileData, 0, 32);
    if (image.logo != QStringLiteral("JCID")) {
        image.error = QStringLiteral("包头标识不是 JCID（读到 \"%1\"）").arg(image.logo);
        return image;
    }

    image.deviceType = decodeField(image.fileData, 32, 32);
    if (!image.deviceType.startsWith(QStringLiteral("JCID_"))) {
        image.error = QStringLiteral("包头设备类型非法：\"%1\"").arg(image.deviceType);
        return image;
    }
    image.deviceModel = image.deviceType.mid(5);

    const QString versionField = decodeField(image.fileData, 64, 32);
    const int versionIndex = versionField.indexOf(QStringLiteral("_Version"));
    if (versionIndex >= 0)
        image.version = versionField.mid(versionIndex + 8);
    if (image.version.isEmpty())
        image.version = QStringLiteral("-");

    image.payloadSize = readBe32(image.fileData, 96);
    image.declaredCrc = readBe16(image.fileData, 100);
    if (image.payloadSize == 0
        || static_cast<qint64>(image.payloadSize) + 256 > image.fileSize) {
        image.error = QStringLiteral("包头声明的长度与文件不符（声明 %1，文件 %2）")
                          .arg(image.payloadSize)
                          .arg(image.fileSize);
        return image;
    }

    const QByteArray payload = image.fileData.mid(256, static_cast<int>(image.payloadSize));
    image.computedCrc = crc16Modbus(payload);
    if (image.computedCrc != image.declaredCrc) {
        image.error = QStringLiteral("固件包 CRC 校验失败（包内 %1，实算 %2）")
                          .arg(formatHex16(image.declaredCrc, false),
                               formatHex16(image.computedCrc, false));
        return image;
    }

    if (image.fileData.mid(128, 4) == QByteArrayLiteral("H417")) {
        image.dualVersion = readBe16(image.fileData, 132);
        if (image.dualVersion != 1) {
            image.error = QStringLiteral("固件包双核扩展版本不支持（%1）").arg(image.dualVersion);
            return image;
        }
        image.v3fOffset = readBe32(image.fileData, 136);
        image.v3fSize = readBe32(image.fileData, 140);
        image.v3fCrc = readBe16(image.fileData, 144);
        image.v5fOffset = readBe32(image.fileData, 148);
        image.v5fSize = readBe32(image.fileData, 152);
        image.v5fCrc = readBe16(image.fileData, 156);

        if (image.v3fOffset != 0 || image.v3fSize == 0 || image.v5fSize == 0
            || image.v5fOffset != image.v3fSize
            || static_cast<quint64>(image.v3fSize) + image.v5fSize != image.payloadSize) {
            image.error = QStringLiteral("固件包双核扩展信息无效：V3F/V5F 分区与总长度不一致");
            return image;
        }
        if ((image.v3fSize % 2048) != 0 || (image.v5fSize % 2048) != 0) {
            image.error = QStringLiteral("固件包双核扩展信息无效：子镜像未按 2048 字节对齐");
            return image;
        }

        const quint16 v3fComputed = crc16Modbus(
            payload.mid(static_cast<int>(image.v3fOffset), static_cast<int>(image.v3fSize)));
        if (v3fComputed != image.v3fCrc) {
            image.error = QStringLiteral("固件包 V3F 子镜像 CRC 校验失败（包内 %1，实算 %2）")
                              .arg(formatHex16(image.v3fCrc, false),
                                   formatHex16(v3fComputed, false));
            return image;
        }
        const quint16 v5fComputed = crc16Modbus(
            payload.mid(static_cast<int>(image.v5fOffset), static_cast<int>(image.v5fSize)));
        if (v5fComputed != image.v5fCrc) {
            image.error = QStringLiteral("固件包 V5F 子镜像 CRC 校验失败（包内 %1，实算 %2）")
                              .arg(formatHex16(image.v5fCrc, false),
                                   formatHex16(v5fComputed, false));
            return image;
        }
        image.dualCore = true;
    }

    image.valid = true;
    return image;
}

} // namespace dsto
