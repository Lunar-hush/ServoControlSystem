#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "log/TestDataLogger.h"
#include "protocol/ServoProtocol.h"

#include <QByteArray>
#include <QMainWindow>
#include <QVector>

class QAction;
class QLabel;
class QMenu;
class QStackedWidget;
class QTextEdit;
class QTimer;
class QToolButton;
class CommandPage;
class ParameterPage;
class SerialConfigDialog;
class SerialLink;

/*!
 * \brief 主窗口
 *
 * 顶栏（标题 / 连接状态 / 设置通信 / 主题切换 / 时钟）
 * 横向功能导航（指令配置 / 一键测试 / 参数装订 / 数据回放）
 * 中间页面容器 + 右侧常驻实时监控面板
 * 底部状态栏
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    void setCurrentPage(int index);
    void openSerialConfig();
    QMenu *communicationMenu() const { return m_commMenu; }

    /*! 日志类型：用于按颜色区分下发/上传/普通/异常 */
    enum LogKind {
        LogInfo,    /* 普通信息（灰） */
        LogTx,      /* 上位机下发（蓝） */
        LogRx,      /* 下位机上传（绿） */
        LogError    /* 异常/失败（红） */
    };

    /*! 向右侧日志栏追加一条带时间戳的信息 */
    void logMessage(const QString &text, LogKind kind = LogInfo);

    /*! 依次抓取各页面、对话框与菜单截图（仅用于界面走查） */
    void captureShots(const QString &outputDir);

private:
    QWidget *createTopBar();
    QWidget *createNavBar();
    QWidget *createLogPanel();
    void updateClock();
    void setConnectionState(bool connected);

    /*! 开始测试：先下发 0x22 参数帧，收到应答后再发 0x01 */
    void handleStartRequest();
    void handleStopRequest();
    void handleSerialData(const QByteArray &data);
    void onAckTimeout();
    void sendStartCommand();

    QStackedWidget *m_stack = nullptr;
    QVector<QToolButton *> m_navButtons;
    QToolButton *m_commButton = nullptr;
    QMenu *m_commMenu = nullptr;
    QAction *m_disconnectAction = nullptr;
    QLabel *m_clockLabel = nullptr;
    QWidget *m_logPanel = nullptr;   /* 右侧运行日志面板（回放页隐藏） */
    QTextEdit *m_logView = nullptr;
    SerialConfigDialog *m_serialDialog = nullptr;

    CommandPage *m_commandPage = nullptr;
    ParameterPage *m_parameterPage = nullptr;
    SerialLink *m_link = nullptr;
    QTimer *m_ackTimer = nullptr;
    QByteArray m_rxBuffer;
    QByteArray m_lastConfigFrame;
    ServoProto::ConfigFrame m_lastConfig;   /* 最近一次下发的参数，供数据记录写表头 */
    TestDataLogger m_dataLogger;            /* 测试数据落盘（供曲线回放） */
    int m_lastCycleMs = 5;          /* 最近一次下发的指令周期，供曲线时间轴使用 */
    bool m_waitingAck = false;
    bool m_configRetried = false;
    bool m_configDirty = true;
};

#endif // MAINWINDOW_H
