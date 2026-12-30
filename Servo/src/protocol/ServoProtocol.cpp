#include "protocol/ServoProtocol.h"

namespace ServoProto {

QByteArray buildFrame(quint8 func2, const QByteArray &payload)
{
    return buildFrameEx(kFuncSystemTest, func2, payload);
}

QByteArray buildFrameEx(quint8 func1, quint8 func2, const QByteArray &payload)
{
    QByteArray frame;
    frame.reserve(payload.size() + 6);
    frame.append(char(kHead0));
    frame.append(char(kHead1));
    frame.append(char(func1));
    frame.append(char(func2));
    frame.append(char(static_cast<quint8>(payload.size())));
    frame.append(payload);

    quint8 sum = 0;
    for (const char c : frame)
        sum = static_cast<quint8>(sum + static_cast<quint8>(c));
    frame.append(char(sum));
    return frame;
}

QByteArray buildConfig(const ConfigFrame &config)
{
    QByteArray payload;
    payload.reserve(kConfigPayloadSize);
    payload.append(char(config.cycleMs));

    for (int ch = 0; ch < kChannelCount; ++ch) {
        payload.append(char(static_cast<quint8>(config.channels[ch].mode)));
        for (int i = 0; i < 8; ++i) {
            const quint16 raw = static_cast<quint16>(config.channels[ch].values[i]);
            payload.append(char(raw & 0xFF));
            payload.append(char((raw >> 8) & 0xFF));
        }
    }

    return buildFrame(kCmdConfig, payload);
}

QByteArray buildStart()
{
    return buildFrame(kCmdStart, QByteArray());
}

QByteArray buildStop()
{
    return buildFrame(kCmdStop, QByteArray());
}

QByteArray buildRealtime(const qint16 positions[kChannelCount])
{
    QByteArray payload;
    payload.reserve(kRealtimePayloadSize);
    for (int ch = 0; ch < kChannelCount; ++ch) {
        const quint16 raw = static_cast<quint16>(positions[ch]);
        payload.append(char(raw & 0xFF));
        payload.append(char((raw >> 8) & 0xFF));
    }
    return buildFrame(kCmdRealtime, payload);
}

/* ---------------------------- 参数装订（0x03） ---------------------------- */

static void appendI32(QByteArray *payload, qint32 value)
{
    const quint32 raw = static_cast<quint32>(value);
    payload->append(char(raw & 0xFF));
    payload->append(char((raw >> 8) & 0xFF));
    payload->append(char((raw >> 16) & 0xFF));
    payload->append(char((raw >> 24) & 0xFF));
}

QByteArray buildTuneReadPi(quint8 loop)
{
    QByteArray payload;
    payload.append(char(loop));
    return buildFrameEx(kFuncTune, kTuneReadPi, payload);
}

QByteArray buildTuneWritePi(quint8 loop, qint32 kp, qint32 ki, qint32 kd)
{
    QByteArray payload;
    payload.reserve(kTunePiPayloadSize);
    payload.append(char(loop));
    appendI32(&payload, kp);
    appendI32(&payload, ki);
    appendI32(&payload, kd);
    return buildFrameEx(kFuncTune, kTuneWritePi, payload);
}

QByteArray buildTuneSetLoop(quint8 loop)
{
    QByteArray payload;
    payload.append(char(loop));
    return buildFrameEx(kFuncTune, kTuneSetLoop, payload);
}

QByteArray buildTuneAction(quint8 func2)
{
    return buildFrameEx(kFuncTune, func2, QByteArray());
}

QList<Frame> parseStream(QByteArray *buffer)
{
    QList<Frame> frames;
    if (!buffer)
        return frames;

    /* 异常数据堆积保护：线上噪声可能让缓冲一直涨，超过 4KB 就只保留尾部 */
    if (buffer->size() > 4096)
        buffer->remove(0, buffer->size() - 4096);

    while (buffer->size() >= 6) {
        // 对齐帧头
        int head = -1;
        for (int i = 0; i + 1 < buffer->size(); ++i) {
            if (static_cast<quint8>(buffer->at(i)) == kHead0
                && static_cast<quint8>(buffer->at(i + 1)) == kHead1) {
                head = i;
                break;
            }
        }
        if (head < 0) {
            buffer->clear();
            break;
        }
        if (head > 0)
            buffer->remove(0, head);

        if (buffer->size() < 5)
            break;

        const int payloadSize = static_cast<quint8>(buffer->at(4));
        const int totalSize = 5 + payloadSize + 1;
        if (buffer->size() < totalSize)
            break;

        quint8 sum = 0;
        for (int i = 0; i < 5 + payloadSize; ++i)
            sum = static_cast<quint8>(sum + static_cast<quint8>(buffer->at(i)));

        if (sum != static_cast<quint8>(buffer->at(5 + payloadSize))) {
            buffer->remove(0, 1);   // 校验失败：丢弃一个字节重新对齐
            continue;
        }

        Frame frame;
        frame.func1 = static_cast<quint8>(buffer->at(2));
        frame.func2 = static_cast<quint8>(buffer->at(3));
        frame.payload = buffer->mid(5, payloadSize);
        frames.append(frame);
        buffer->remove(0, totalSize);
    }

    return frames;
}

QString toHex(const QByteArray &data)
{
    QString text;
    text.reserve(data.size() * 3);
    for (int i = 0; i < data.size(); ++i) {
        if (i > 0)
            text.append(QLatin1Char(' '));
        text.append(QStringLiteral("%1").arg(static_cast<quint8>(data.at(i)), 2, 16,
                                            QLatin1Char('0')).toUpper());
    }
    return text;
}

} // namespace ServoProto
