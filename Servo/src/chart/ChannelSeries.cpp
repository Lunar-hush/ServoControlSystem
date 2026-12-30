#include "chart/ChannelSeries.h"

#include <cstring>

ChannelSeries::ChannelSeries(int capacity)
    : m_capacity(capacity > 0 ? capacity : 1)
{
    m_data.resize(m_capacity * kValueCount);
    std::memset(m_data.data(), 0, size_t(m_data.size()) * sizeof(qint16));
    m_cmdTick.resize(m_capacity);
    m_fbMs.resize(m_capacity);
}

void ChannelSeries::clear()
{
    m_written = 0;
}

void ChannelSeries::append(const qint16 values[kValueCount], quint32 cmdTick, quint32 fbMs)
{
    const int slot = int(m_written % m_capacity);
    qint16 *dst = m_data.data() + slot * kValueCount;
    for (int i = 0; i < kValueCount; ++i)
        dst[i] = values[i];
    m_cmdTick[slot] = cmdTick;
    m_fbMs[slot] = fbMs;
    ++m_written;
}

qint64 ChannelSeries::oldest() const
{
    const qint64 cap = m_capacity;
    return m_written > cap ? (m_written - cap) : 0;
}

bool ChannelSeries::sampleAt(qint64 tick, qint16 out[kValueCount]) const
{
    if (tick < oldest() || tick >= m_written)
        return false;

    const int slot = int(tick % m_capacity);
    const qint16 *src = m_data.constData() + slot * kValueCount;
    for (int i = 0; i < kValueCount; ++i)
        out[i] = src[i];
    return true;
}

quint32 ChannelSeries::cmdTickAt(qint64 tick) const
{
    if (tick < oldest() || tick >= m_written)
        return 0;
    return m_cmdTick.at(int(tick % m_capacity));
}

quint32 ChannelSeries::fbMsAt(qint64 tick) const
{
    if (tick < oldest() || tick >= m_written)
        return 0;
    return m_fbMs.at(int(tick % m_capacity));
}

quint32 ChannelSeries::latestCmdTick() const
{
    if (m_written == 0)
        return 0;
    return m_cmdTick.at(int((m_written - 1) % m_capacity));
}

bool ChannelSeries::rangeMinMax(qint64 t0, qint64 t1, int valueIndex,
                                qint16 *outMin, qint16 *outMax) const
{
    if (!outMin || !outMax || valueIndex < 0 || valueIndex >= kValueCount)
        return false;
    if (m_written == 0)
        return false;

    /* 夹到有效范围内 */
    if (t0 < oldest())
        t0 = oldest();
    if (t1 > m_written - 1)
        t1 = m_written - 1;
    if (t1 < t0)
        return false;

    /* 区间太宽时按步长抽样，保证单列计算量有上限 */
    const qint64 span = t1 - t0;
    const qint64 step = span > 8192 ? (span / 8192 + 1) : 1;

    /* 用裸指针遍历（带环形绕回）：避免每点一次的边界检查，长时间/大窗口下开销减半以上 */
    const qint16 *data = m_data.constData() + valueIndex;
    qint16 lo = 32767;
    qint16 hi = -32768;

    int slot = int(t0 % m_capacity);
    const int cap = m_capacity;

    for (qint64 t = t0; t <= t1; t += step)
    {
        const qint16 v = data[(qint64)slot * kValueCount];
        if (v < lo) lo = v;
        if (v > hi) hi = v;

        slot += int(step % cap);
        if (slot >= cap) slot -= cap;
    }

    *outMin = lo;
    *outMax = hi;
    return lo <= hi;
}
