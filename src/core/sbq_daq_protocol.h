#pragma once

#include <QtGlobal>
#include <cstring>

namespace dsto::sbq {

// 与固件 firmware/Common/protocol.h 一一对应（CH372/CH375 USB3 EP3）
constexpr quint16 kUsbVid = 0x1A86;
constexpr quint16 kUsbPid = 0x5537;
constexpr quint8 kEpData = 3;

constexpr quint32 kCommandMagic = 0x31435153UL; // 'S','Q','C','1'
constexpr quint16 kCmdStart = 1;
constexpr quint16 kCmdStop = 2;
constexpr int kCommandBytes = 16;

constexpr quint32 kBlockMagic = 0x31514253UL; // 'S','B','Q','1'
constexpr int kBlockBytes = 1020;
constexpr int kBlockHeaderBytes = 32;
constexpr int kBlockPayloadBytes = kBlockBytes - kBlockHeaderBytes; // 988
constexpr int kBlockPairs = kBlockPayloadBytes / 4;                 // 247

constexpr quint32 kFlagBegin = 1U << 0;
constexpr quint32 kFlagEnd = 1U << 1;
constexpr quint32 kFlagDropped = 1U << 2;

#pragma pack(push, 1)
struct CommandPacket
{
    quint32 magic;
    quint16 command;
    quint16 rateKHz;
    quint16 durationS;
    quint16 reserved;
    quint32 token;
};

struct BlockHeader
{
    quint32 magic;
    quint32 blockSeq;
    quint32 pairStartLo;
    quint32 pairStartHi;
    quint32 sampleRateHz;
    quint32 validPairs;
    quint32 flags;
    quint32 payloadSum32;
};
#pragma pack(pop)

static_assert(sizeof(CommandPacket) == kCommandBytes, "CommandPacket size mismatch");
static_assert(sizeof(BlockHeader) == kBlockHeaderBytes, "BlockHeader size mismatch");

inline double rawToVolts(quint16 raw, double vref = 3.3)
{
    return static_cast<double>(raw) * vref / 4096.0;
}

inline quint32 payloadChecksum(const quint8 *data, quint32 validPairs)
{
    const quint32 *words = reinterpret_cast<const quint32 *>(data);
    quint32 sum = 0;
    for (quint32 i = 0; i < validPairs; ++i)
        sum += words[i];
    return sum;
}

} // namespace dsto::sbq
