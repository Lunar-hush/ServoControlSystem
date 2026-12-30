#ifndef COMMANDPAGE_H
#define COMMANDPAGE_H

#include "chart/ChannelSeries.h"
#include "protocol/ServoProtocol.h"

#include <QVector>
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTimer;

/*!
 * \brief 指令配置页
 *
 * 顶部：开始测试 / 停止测试
 * 左侧：时序参数（指令周期）、Tab1(通道1~4) / Tab2(通道5~6) 参数组
 * 右侧：曲线区与 Tab 联动
 *
 * 参数变更通过 parametersChanged 通知外部置脏；开始/停止通过信号交给主窗口下发协议帧。
 */
class CommandPage : public QWidget
{
    Q_OBJECT
public:
    explicit CommandPage(QWidget *parent = nullptr);

    /*! 采集当前界面参数，量化成协议要求的 6 通道配置帧 */
    ServoProto::ConfigFrame configFrame() const;

    /*! 开始测试：设置指令周期并启动刷新，等收到首帧数据时再清空旧曲线 */
    void beginRun(int cycleMs);

    /*! 停止测试：停止刷新 */
    void endRun();

    /*! 收到 0x02/0x11 上传帧（6 通道 × 5 个 int16），追加到曲线数据 */
    void appendUploadFrame(const QByteArray &payload);

    /*! 运行中禁用“开始测试”，停止后恢复可用 */
    void setStartEnabled(bool enabled);

signals:
    void startRequested();
    void stopRequested();
    void parametersChanged();

private:
    /*! 单通道界面控件集合（按模式取用，未用到的保持默认） */
    struct ChannelControls
    {
        QComboBox *mode = nullptr;
        QDoubleSpinBox *singlePos = nullptr;
        QDoubleSpinBox *singleTime = nullptr;
        QDoubleSpinBox *stepValue = nullptr;
        QDoubleSpinBox *stepDwell = nullptr;
        QDoubleSpinBox *stepMax = nullptr;
        QDoubleSpinBox *waveAmplitude = nullptr;
        QDoubleSpinBox *waveFreq = nullptr;
        QDoubleSpinBox *waveCycle = nullptr;
        QDoubleSpinBox *waveOffset = nullptr;
        QDoubleSpinBox *sweepStart = nullptr;
        QDoubleSpinBox *sweepMax = nullptr;
        QDoubleSpinBox *sweepStep = nullptr;
        QDoubleSpinBox *sweepAmp = nullptr;
        QDoubleSpinBox *sweepOffset = nullptr;
        QDoubleSpinBox *sweepCycle = nullptr;
    };

    QWidget *buildToolbar();
    QWidget *buildControlPanel();
    QWidget *buildMotorGroup(int motorIndex, QWidget *parent);
    QWidget *buildMotorTab(int firstMotor, int motorCount);
    QWidget *buildCurveTable(int firstMotor, int motorCount);

    /*! 刷新定时器回调：让每个曲线框跟随最新数据并重绘 */
    void updateCurves();

    /*! 右键右键：图例显隐/颜色由各曲线框自理 */

    /*! 应用“曲线数量”：参数组、Tab、曲线框三处同步收缩 */
    void applyChannelCount(int count);

    /*! 双击通道：放大到整块绘图区（再次双击还原） */
    void toggleChannelMaximize(int channel);

    QStackedWidget *m_curveStack = nullptr;
    QSpinBox *m_cycleSpin = nullptr;
    QComboBox *m_channelCombo = nullptr;
    QTabWidget *m_tabs = nullptr;
    QWidget *m_channelGroups[ServoProto::kChannelCount] = {};
    int m_channelCount = 1;         /* 当前使用的通道数（1~6，由“曲线数量”决定） */
    QPushButton *m_startBtn = nullptr;
    QPushButton *m_stopBtn = nullptr;
    ChannelControls m_channels[ServoProto::kChannelCount];

    ChannelSeries m_series[ServoProto::kChannelCount];  // 每通道 5 条曲线的环形缓冲
    QVector<QWidget *> m_curveBoxes;                    // CurveBox 指针（cpp 内转型使用）
    QTimer *m_refreshTimer = nullptr;
    int m_cycleMs = 5;
    bool m_awaitingFirst = true;   // 等待本次测试的首帧数据，到达时清空旧缓存
    int m_maximizedChannel = -1;   // 当前被放大到整块的通道（-1 表示均分显示）
};

#endif // COMMANDPAGE_H
