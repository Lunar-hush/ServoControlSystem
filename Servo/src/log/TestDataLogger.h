#ifndef TESTDATALOGGER_H
#define TESTDATALOGGER_H

#include "protocol/ServoProtocol.h"

#include <QByteArray>
#include <QFile>
#include <QString>

/*!
 * \brief 测试数据落盘（供曲线回放使用）
 *
 * 目录：<程序目录>/DataFile/yyyy-MM-dd/
 * 文件：串口1_SystemTest(TestMode_5ms_Sin_10.00°_1.00Hz)HH-mm-ss.csv
 * 内容：一行一个采样点（6 通道 × 5 条曲线），首部带参数注释行
 *
 * 为避免 1kHz 采样时频繁写盘，数据先在内存累积，攒到 8KB 再一次性写入。
 */
class TestDataLogger
{
public:
    TestDataLogger();

    /*! 开始记录：建目录、建文件、写表头；失败返回 false 并给出原因 */
    bool begin(int cycleMs, const ServoProto::ConfigFrame &config,
               QString *pathOut = nullptr, QString *errorText = nullptr);

    /*! 追加一个采样点（values[ch][0..4] = 指令/反馈/电压/电流/温度，原始 0.01 单位） */
    void appendFrame(const qint16 values[ServoProto::kChannelCount][5]);

    /*! 结束后落盘并关闭 */
    void finish();

    bool isActive() const { return m_file.isOpen(); }
    QString currentPath() const { return m_path; }
    qint64 sampleCount() const { return m_index; }

private:
    void flushBuffer();
    void writeHeader();
    bool openPart(int part, QString *errorText);

    QFile m_file;
    QByteArray m_buffer;
    QString m_path;
    QString m_dayDir;                    /* <程序目录>/DataFile/yyyy-MM-dd */
    QString m_baseName;                  /* 不含分卷号与扩展名 */
    ServoProto::ConfigFrame m_config;    /* 分卷时重建表头用 */
    int m_cycleMs = 5;
    qint64 m_index = 0;
    int m_part = 1;                      /* 分卷序号（单卷上限 200MB） */
};

#endif // TESTDATALOGGER_H
