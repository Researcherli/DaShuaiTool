#include "core/upgrade_protocol.h"

#include <QRegularExpression>

namespace dsto {
namespace upgrade {

Identity parseIdentity(const QByteArray &data)
{
    if (data.contains(kRespBoot))
        return Identity::Boot;
    if (data.contains(kRespUser))
        return Identity::User;
    return Identity::Unknown;
}

DeviceVersion parseVersion(const QByteArray &data)
{
    DeviceVersion result;
    const QByteArray trimmed = data.trimmed();
    result.raw = QString::fromLatin1(trimmed);
    result.isBoot = trimmed.startsWith("00160000");

    static const QRegularExpression pattern(
        QStringLiteral("(JCID_[A-Za-z0-9]+)_Version([0-9][0-9.]*)"));
    const QRegularExpressionMatch match = pattern.match(result.raw);
    if (match.hasMatch()) {
        result.valid = true;
        result.deviceType = match.captured(1);
        result.deviceModel = result.deviceType.mid(5);
        result.version = match.captured(2);
    }
    return result;
}

FailInfo parseFail(const QByteArray &data)
{
    FailInfo info;
    const int index = data.indexOf(kRespFail);
    if (index < 0)
        return info;

    info.isFail = true;
    QByteArray tail = data.mid(index + static_cast<int>(sizeof(kRespFail)) - 1).trimmed();
    if (tail.startsWith(':'))
        tail = tail.mid(1);

    int end = 0;
    while (end < tail.size()) {
        const unsigned char ch = static_cast<unsigned char>(tail.at(end));
        if (ch <= 0x20 || ch >= 0x7F)
            break;
        ++end;
    }
    info.reason = QString::fromLatin1(tail.left(end));
    info.description = info.reason.isEmpty() ? QStringLiteral("设备返回失败")
                                             : failReasonText(info.reason);
    return info;
}

QString buildUpdateRequest(quint32 payloadSize, const QString &deviceType,
                           const QString &version)
{
    const QString sizeHex = QString::number(payloadSize, 16)
                                .toUpper()
                                .rightJustified(8, QLatin1Char('0'));
    return QStringLiteral("0x%1%2_Version%3").arg(sizeHex, deviceType, version);
}

QString identityLabel(Identity identity)
{
    switch (identity) {
    case Identity::Boot:
        return QStringLiteral("BOOT（升级模式）");
    case Identity::User:
        return QStringLiteral("APP（应用程序）");
    case Identity::Unknown:
    default:
        return QStringLiteral("未知");
    }
}

QString failReasonText(const QString &reason)
{
    QString key = reason.trimmed().toUpper();
    if (key.startsWith(QStringLiteral("FAIL:")))
        key = key.mid(5);

    if (key == QStringLiteral("METADATA"))
        return QStringLiteral("元数据读写失败");
    if (key == QStringLiteral("FLASH_ERASE"))
        return QStringLiteral("Flash 擦除失败");
    if (key == QStringLiteral("FLASH_WRITE"))
        return QStringLiteral("Flash 写入校验失败");
    if (key == QStringLiteral("BIN_INFO"))
        return QStringLiteral("固件头信息无效");
    if (key == QStringLiteral("LEN_MISMATCH"))
        return QStringLiteral("固件长度不匹配");
    if (key == QStringLiteral("RXCRC"))
        return QStringLiteral("接收数据 CRC 校验失败");
    if (key == QStringLiteral("CRC"))
        return QStringLiteral("Flash 内容 CRC 校验失败");
    if (key == QStringLiteral("STATE"))
        return QStringLiteral("升级状态异常");
    if (key == QStringLiteral("BUF_OVERFLOW"))
        return QStringLiteral("接收缓冲溢出");
    if (key == QStringLiteral("FINAL_PAYLOAD"))
        return QStringLiteral("末段固件写入失败");
    if (key == QStringLiteral("FINALIZE"))
        return QStringLiteral("升级收尾失败");
    if (key == QStringLiteral("IN_PROGRESS"))
        return QStringLiteral("设备存在未完成的升级");
    if (key == QStringLiteral("NO_APP"))
        return QStringLiteral("设备无可启动的应用程序");
    return reason;
}

} // namespace upgrade
} // namespace dsto
