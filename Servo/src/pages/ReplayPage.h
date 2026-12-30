#ifndef REPLAYPAGE_H
#define REPLAYPAGE_H

#include <QVector>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QTimer;
class ReplayChart;

/*!
 * \brief 数据回放页
 *
 * 顶部：数据文件选择 + 通道 1~6 显示开关
 * 中部：回放曲线 + 右侧判读操作（生成报告）
 * 底部：播放/停止、进度条、时间、缩放轴向
 *
 * 数据来源：测试过程中由 TestDataLogger 生成的 CSV
 */
class ReplayPage : public QWidget
{
    Q_OBJECT
public:
    explicit ReplayPage(QWidget *parent = nullptr);

private:
    QWidget *buildToolBar();
    QWidget *buildPlotArea();
    QWidget *buildSidePanel();
    QWidget *buildPlaybackBar();

    void browseFile();
    bool loadFile(const QString &path);
    void clearData();

    void togglePlay();
    void stopPlayback();
    void advancePlayback();
    void applySliderPosition(int value);
    void applyPosition();
    void updateTimeLabel();

    QLineEdit *m_filePath = nullptr;
    ReplayChart *m_chart = nullptr;
    QCheckBox *m_channelBoxes[6] = {};
    QSlider *m_slider = nullptr;
    QLabel *m_timeLabel = nullptr;
    QLabel *m_playCaption = nullptr;
    QPushButton *m_playBtn = nullptr;
    QTimer *m_playTimer = nullptr;

    double m_totalMs = 0.0;       /* 数据总时长 */
    double m_windowSpan = 1000.0; /* 当前窗口跨度 */
    double m_positionMs = 0.0;    /* 窗口右端对应的时刻 */
};

#endif // REPLAYPAGE_H
