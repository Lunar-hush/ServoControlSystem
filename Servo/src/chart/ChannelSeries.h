#ifndef CHANNELSERIES_H
#define CHANNELSERIES_H

#include <QVector>

/*!
 * \brief 单通道曲线数据（5 条曲线，环形缓冲）
 *
 * 采样按“序号”索引：时间(ms) = 序号 × 指令周期。
 * 缓冲容量固定，写满后覆盖最旧数据，内存不随时间增长。
 */
class ChannelSeries
{
public:
    /* 与协议 0x02/0x11 上传帧的单通道布局一致 */
    enum Value {
        Setpoint = 0,      // 生成指令值
        Feedback = 1,      // 舵机反馈值
        Voltage = 2,       // 电压
        Current = 3,       // 电流
        Temperature = 4    // 温度
    };
    static constexpr int kValueCount = 5;

    explicit ChannelSeries(int capacity = 60000);

    void clear();

    /*! 追加一个样本（cmdTick：该帧指令拍号；fbMs：反馈的毫秒时刻） */
    void append(const qint16 values[kValueCount], quint32 cmdTick, quint32 fbMs);

    bool isEmpty() const { return m_written == 0; }
    qint64 written() const { return m_written; }
    int capacity() const { return m_capacity; }

    /*! 最旧仍有效的序号（缓冲区满后为 written - capacity） */
    qint64 oldest() const;

    /*! 取指定序号样本，有效则写入 out 并返回 true */
    bool sampleAt(qint64 tick, qint16 out[kValueCount]) const;

    /*! 取指定序号的指令拍号（无效返回 0） */
    quint32 cmdTickAt(qint64 tick) const;

    /*! 取指定序号的反馈毫秒时刻（无效返回 0） */
    quint32 fbMsAt(qint64 tick) const;

    /*! 最新指令拍号（无数据返回 0） */
    quint32 latestCmdTick() const;

    /*! 取序号区间 [t0, t1] 内某条曲线的极值（像素列聚合用） */
    bool rangeMinMax(qint64 t0, qint64 t1, int valueIndex,
                     qint16 *outMin, qint16 *outMax) const;

private:
    int m_capacity;
    QVector<qint16> m_data;    // m_capacity * kValueCount，环形
    QVector<quint32> m_cmdTick; // 每样本的指令拍号（时间戳对齐用）
    QVector<quint32> m_fbMs;    // 每样本的反馈毫秒时刻
    qint64 m_written = 0;      // 累计写入样本数（等价于下一个写入序号）
};

#endif // CHANNELSERIES_H
