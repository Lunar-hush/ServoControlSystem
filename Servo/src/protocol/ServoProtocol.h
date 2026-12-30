#ifndef SERVOPROTOCOL_H
#define SERVOPROTOCOL_H

#include <QByteArray>
#include <QList>
#include <QString>

/*!
 * \brief 舵系统串口协议（上位机下发方向）
 *
 * 帧结构：帧头 2B（0xAA 0x55）→ 一级功能码 1B → 二级功能码 1B
 *         → 长度 1B（数据段字节数）→ 数据 xB → 校验 1B（累加和取低字节）
 * 小端；通道固定 6 个，顺序为通道1~通道6。
 */
namespace ServoProto {

constexpr quint8 kHead0 = 0xAA;
constexpr quint8 kHead1 = 0x55;
constexpr quint8 kFuncSystemTest = 0x02;   // 一级：系统测试（上位机下发）
constexpr quint8 kFuncTune = 0x03;         // 一级：参数装订（上位机下发 / 中位机回读）
constexpr quint8 kFuncReply = 0xF0;        // 一级：通用回应（下位机上传）
constexpr quint8 kCmdReply = 0xC0;         // 二级：通用回应

constexpr quint8 kCmdStart = 0x01;       // 开始测试
constexpr quint8 kCmdStop = 0x02;        // 停止测试
constexpr quint8 kCmdFinish = 0x0F;      // 测试结束通知（下位机→上位机）
constexpr quint8 kCmdUpload = 0x11;      // 测试数据上传（下位机→上位机）
constexpr quint8 kCmdRealtime = 0x21;    // 实时目标位置
constexpr quint8 kCmdConfig = 0x22;      // 完整参数配置
constexpr quint8 kCmdReadConfig = 0x23;  // 读取当前配置
constexpr quint8 kCmdAck = 0xA0;         // 应答（旧定义，已由 0xF0/0xC0 取代）

/* ---- 参数装订（一级码 0x03） ---- */
constexpr quint8 kTuneReadPi = 0x01;       // 读 PI 参数（data: loop）
constexpr quint8 kTuneWritePi = 0x02;      // 写 PI 参数（data: loop + kp/ki/kd 各 int32）
constexpr quint8 kTuneSetLoop = 0x03;      // 设置当前环路（data: loop）
constexpr quint8 kTuneEnable = 0x04;       // 使能
constexpr quint8 kTuneDisable = 0x05;      // 失能
constexpr quint8 kTuneRotorAlign = 0x06;   // 转子定位（相位对齐）
constexpr quint8 kTuneGetRotor = 0x07;     // 获取转子位置
constexpr quint8 kTuneReportPi = 0x81;     // 中位机上读：PI 参数回读（同写入布局）
constexpr quint8 kTuneReportRotor = 0x82;  // 中位机上读：转子位置（int32，0.01°）

constexpr int kTunePiPayloadSize = 1 + 3 * 4;   // loop + 3×int32 = 13
constexpr int kTuneRotorPayloadSize = 4;        // int32
constexpr int kTuneKpScale = 1000;              // 上位机小数 3 位

/*! 环路编号（与界面顺序一致） */
enum class Loop : quint8 {
    Position = 0,   // 位置环
    Speed = 1,      // 速度环
    Current = 2     // 电流环
};

constexpr int kChannelCount = 6;
constexpr int kChannelBytes = 17;                               // 模式 1 + P1~P8 各 2
constexpr int kConfigPayloadSize = 1 + kChannelCount * kChannelBytes;  // 103
constexpr int kRealtimePayloadSize = kChannelCount * 2;                // 12
constexpr int kUploadChannelBytes = 10;                                // 每通道 5×int16
constexpr int kUploadHeadBytes = 8;                                    // 帧头：cmdTick(u32) + fbMs(u32)
constexpr int kUploadPayloadSize = kUploadHeadBytes + kChannelCount * kUploadChannelBytes; // 68

/*! 指令模式（与协议表一致） */
enum class Mode : quint8 {
    Single = 0,   // 单点
    Step = 1,     // 阶梯
    Sine = 2,     // 正弦
    Square = 3,   // 方波
    Sweep = 4     // 扫频
};

/*! 单通道参数：模式 + 8 个已按协议量化的参数槽 */
struct ChannelParam
{
    Mode mode = Mode::Single;
    qint16 values[8] = {0, 0, 0, 0, 0, 0, 0, 0};
};

/*! 0x22 帧内容 */
struct ConfigFrame
{
    quint8 cycleMs = 5;
    ChannelParam channels[kChannelCount];
};

/*! 解析出的帧 */
struct Frame
{
    quint8 func1 = 0;
    quint8 func2 = 0;
    QByteArray payload;
};

/*! 组帧（自动计算长度与校验） */
QByteArray buildFrame(quint8 func2, const QByteArray &payload);

/*! 按指定一级/二级功能码组帧 */
QByteArray buildFrameEx(quint8 func1, quint8 func2, const QByteArray &payload);

/*! 0x22 完整参数配置帧 */
QByteArray buildConfig(const ConfigFrame &config);

/*! 0x01 开始测试帧 */
QByteArray buildStart();

/*! 0x02 停止测试帧 */
QByteArray buildStop();

/*! 0x21 实时目标位置帧（6 通道，0.01°） */
QByteArray buildRealtime(const qint16 positions[kChannelCount]);

/* ---- 参数装订（0x03）组帧 ---- */
QByteArray buildTuneReadPi(quint8 loop);
QByteArray buildTuneWritePi(quint8 loop, qint32 kp, qint32 ki, qint32 kd);
QByteArray buildTuneSetLoop(quint8 loop);
QByteArray buildTuneAction(quint8 func2);   // 使能/失能/转子定位/获取转子位置

/*!
 * \brief 从接收缓冲中拆出完整帧
 *
 * 处理粘包/半包：不足一帧时保留在 buffer 中，校验失败的帧逐字节丢弃重找帧头。
 */
QList<Frame> parseStream(QByteArray *buffer);

/*! 十六进制文本（大写，空格分隔），用于日志输出 */
QString toHex(const QByteArray &data);

} // namespace ServoProto

#endif // SERVOPROTOCOL_H
