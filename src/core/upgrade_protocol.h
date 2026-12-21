#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

namespace dsto {
namespace upgrade {

constexpr int kReplyTimeoutMs = 2000;
constexpr int kEnterBootReplyTimeoutMs = 500;
constexpr int kChunkAckTimeoutMs = 4000;
constexpr int kReconnectTimeoutMs = 20000;
constexpr int kReconnectPollMs = 500;
constexpr int kChunkSize = 2048;
constexpr int kHeaderSize = 256;

inline constexpr char kCmdIdentity[] = "JC_identity";
inline constexpr char kCmdVersion[] = "JC_version";
inline constexpr char kCmdReset[] = "JC_reset";
inline constexpr char kRespBoot[] = "JC_boot";
inline constexpr char kRespUser[] = "JC_User";
inline constexpr char kRespUpdate[] = "update_jcxx";
inline constexpr char kRespAck[] = "ack_jcxx";
inline constexpr char kRespFail[] = "fail_jcxx";

enum class Identity {
    Unknown = 0,
    Boot,
    User
};

struct DeviceVersion
{
    bool valid = false;
    bool isBoot = false;
    QString raw;
    QString deviceType;  ///< 如 "JCID_H417"
    QString deviceModel; ///< 如 "H417"
    QString version;     ///< 如 "1.00"
};

struct FailInfo
{
    bool isFail = false;
    QString reason;      ///< 如 "FAIL:CRC"
    QString description; ///< 中文说明
};

Identity parseIdentity(const QByteArray &data);
DeviceVersion parseVersion(const QByteArray &data);
FailInfo parseFail(const QByteArray &data);

/// 构造升级请求：0x<8 位大写十六进制 payload 大小><设备类型>_Version<当前版本>。
QString buildUpdateRequest(quint32 payloadSize, const QString &deviceType,
                           const QString &version);

QString identityLabel(Identity identity);
QString failReasonText(const QString &reason);

} // namespace upgrade
} // namespace dsto
