#include "log/TestDataLogger.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>

namespace {

/*! 指令模式中文名，用于文件名与表头 */
QString modeName(ServoProto::Mode mode)
{
    switch (mode) {
    case ServoProto::Mode::Single: return QStringLiteral("Step");   // 单点（阶跃到位）
    case ServoProto::Mode::Step:   return QStringLiteral("Stair");  // 阶梯
    case ServoProto::Mode::Sine:   return QStringLiteral("Sin");
    case ServoProto::Mode::Square: return QStringLiteral("Square");
    case ServoProto::Mode::Sweep:  return QStringLiteral("Sweep");
    }
    return QStringLiteral("Unknown");
}

/*
    文件名里的指令配置描述：时间_指令配置.csv
    例：Sin_10.00deg_1.00Hz、Step_2.00deg_500ms、Single_30.00deg、Multi
    6 通道模式不一致时统一用 Multi
*/
QString modeDescriptor(const ServoProto::ConfigFrame &config)
{
    const ServoProto::Mode first = config.channels[0].mode;
    for (int ch = 1; ch < ServoProto::kChannelCount; ++ch) {
        if (config.channels[ch].mode != first)
            return QStringLiteral("Multi");
    }

    const ServoProto::ChannelParam &p = config.channels[0];

    switch (first) {
    case ServoProto::Mode::Single:
        return QStringLiteral("Single_%1deg")
            .arg(double(p.values[0]) / 100.0, 0, 'f', 2);
    case ServoProto::Mode::Step:
        return QStringLiteral("Step_%1deg_%2ms")
            .arg(double(p.values[0]) / 100.0, 0, 'f', 2)
            .arg(p.values[1]);
    case ServoProto::Mode::Sine:
        return QStringLiteral("Sin_%1deg_%2Hz")
            .arg(double(p.values[0]) / 100.0, 0, 'f', 2)
            .arg(double(p.values[1]) / 100.0, 0, 'f', 2);
    case ServoProto::Mode::Square:
        return QStringLiteral("Square_%1deg_%2Hz")
            .arg(double(p.values[0]) / 100.0, 0, 'f', 2)
            .arg(double(p.values[1]) / 100.0, 0, 'f', 2);
    case ServoProto::Mode::Sweep:
        return QStringLiteral("Sweep_%1-%2Hz")
            .arg(double(p.values[0]) / 100.0, 0, 'f', 2)
            .arg(double(p.values[1]) / 100.0, 0, 'f', 2);
    }
    return QStringLiteral("Multi");
}

} // namespace

TestDataLogger::TestDataLogger() = default;

bool TestDataLogger::begin(int cycleMs, const ServoProto::ConfigFrame &config,
                           QString *pathOut, QString *errorText)
{
    finish();                                  /* 上一轮若未关闭先收尾 */

    m_cycleMs = cycleMs > 0 ? cycleMs : 5;
    m_index = 0;
    m_part = 1;
    m_config = config;

    const QDateTime now = QDateTime::currentDateTime();
    m_dayDir = QCoreApplication::applicationDirPath()
               + QStringLiteral("/DataFile/")
               + now.toString(QStringLiteral("yyyy-MM-dd"));

    if (!QDir().mkpath(m_dayDir)) {
        if (errorText)
            *errorText = QStringLiteral("无法创建目录：%1").arg(m_dayDir);
        return false;
    }

    /* 文件名：时间_指令配置（参考：223318_Sin_10.00deg_1.00Hz.csv） */
    m_baseName = QStringLiteral("%1_%2")
                     .arg(now.toString(QStringLiteral("HHmmss")),
                          modeDescriptor(config));

    if (!openPart(1, errorText))
        return false;

    if (pathOut)
        *pathOut = m_path;
    return true;
}

/*! 打开第 part 卷（1 为未分卷，>1 追加 -pN 后缀）并写表头 */
bool TestDataLogger::openPart(int part, QString *errorText)
{
    const QString fileName = (part <= 1)
                                 ? m_baseName + QStringLiteral(".csv")
                                 : QStringLiteral("%1-p%2.csv").arg(m_baseName).arg(part);

    m_path = m_dayDir + QLatin1Char('/') + fileName;
    m_file.setFileName(m_path);

    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorText)
            *errorText = QStringLiteral("无法创建文件：%1").arg(m_path);
        return false;
    }

    writeHeader();
    return true;
}

void TestDataLogger::writeHeader()
{
    const QDateTime now = QDateTime::currentDateTime();

    m_buffer.append(QStringLiteral("# 舵系统测试数据\r\n").toUtf8());
    m_buffer.append(QStringLiteral("# 日期,%1\r\n").arg(now.toString(QStringLiteral("yyyy-MM-dd"))).toUtf8());
    m_buffer.append(QStringLiteral("# 开始时间,%1\r\n").arg(now.toString(QStringLiteral("HH:mm:ss"))).toUtf8());
    m_buffer.append(QStringLiteral("# 指令周期(ms),%1\r\n").arg(m_cycleMs).toUtf8());
    if (m_part > 1)
        m_buffer.append(QStringLiteral("# 分卷,第%1卷\r\n").arg(m_part).toUtf8());

    for (int ch = 0; ch < ServoProto::kChannelCount; ++ch) {
        const ServoProto::ChannelParam &p = m_config.channels[ch];
        m_buffer.append(QStringLiteral("# 通道%1,模式=%2,P1=%3,P2=%4,P3=%5,P4=%6,P5=%7,P6=%8\r\n")
                            .arg(ch + 1)
                            .arg(modeName(p.mode))
                            .arg(p.values[0])
                            .arg(p.values[1])
                            .arg(p.values[2])
                            .arg(p.values[3])
                            .arg(p.values[4])
                            .arg(p.values[5])
                            .toUtf8());
    }

    m_buffer.append(QStringLiteral("Time(ms)").toUtf8());
    for (int ch = 0; ch < ServoProto::kChannelCount; ++ch) {
        const QString prefix = QStringLiteral(",CH%1_").arg(ch + 1);
        m_buffer.append((prefix + QStringLiteral("Setpoint")).toUtf8());
        m_buffer.append((prefix + QStringLiteral("Feedback")).toUtf8());
        m_buffer.append((prefix + QStringLiteral("Voltage")).toUtf8());
        m_buffer.append((prefix + QStringLiteral("Current")).toUtf8());
        m_buffer.append((prefix + QStringLiteral("Temp")).toUtf8());
    }
    m_buffer.append("\r\n");
}

void TestDataLogger::appendFrame(const qint16 values[ServoProto::kChannelCount][5])
{
    if (!m_file.isOpen())
        return;

    /* 单卷超过 200MB 自动分卷：长时间单点测试不会生成超大文件 */
    constexpr qint64 kMaxPartBytes = 200LL * 1024 * 1024;
    if (m_file.size() + m_buffer.size() > kMaxPartBytes) {
        flushBuffer();
        m_file.close();
        ++m_part;
        if (!openPart(m_part, nullptr))
            return;                            /* 新卷打不开就停止记录 */
    }

    m_buffer.append(QByteArray::number(m_index * m_cycleMs));

    for (int ch = 0; ch < ServoProto::kChannelCount; ++ch) {
        for (int k = 0; k < 5; ++k) {
            /* 指令/反馈/电压/电流 是 0.01 单位；温度是 0.1℃ */
            const double scale = (k == 4) ? 10.0 : 100.0;
            m_buffer.append(',');
            m_buffer.append(QByteArray::number(double(values[ch][k]) / scale, 'f', 2));
        }
    }
    m_buffer.append("\r\n");
    ++m_index;

    if (m_buffer.size() >= 8192)
        flushBuffer();
}

void TestDataLogger::flushBuffer()
{
    if (m_file.isOpen() && !m_buffer.isEmpty()) {
        m_file.write(m_buffer);
        m_buffer.clear();
    }
}

void TestDataLogger::finish()
{
    if (!m_file.isOpen()) {
        m_buffer.clear();
        return;
    }

    flushBuffer();
    m_file.close();
}
