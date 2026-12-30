#include "MainWindow.h"

#include "dialogs/SerialConfigDialog.h"
#include "pages/AutoTestPage.h"
#include "pages/CommandPage.h"
#include "pages/ParameterPage.h"
#include "pages/ReplayPage.h"
#include "protocol/ServoProtocol.h"
#include "serial/SerialLink.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QStackedWidget>
#include <QStyle>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

const char *kNavTitles[] = {
    "指令配置",
    "一键测试",
    "参数装订",
    "数据回放"
};

/*! 将单色图标（SVG 或 PNG）渲染为指定颜色的位图（自动适配高 DPI） */
QPixmap tintedPixmap(const QString &path, const QColor &color, const QSize &size)
{
    const qreal dpr = qApp->devicePixelRatio();
    const QSize pixelSize(qRound(size.width() * dpr), qRound(size.height() * dpr));

    QPixmap source;
    if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)) {
        source = QPixmap(pixelSize);
        source.fill(Qt::transparent);
        QPainter svgPainter(&source);
        QSvgRenderer renderer(path);
        renderer.render(&svgPainter, QRectF(QPointF(0, 0), QSizeF(pixelSize)));
        svgPainter.end();
    } else {
        source = QPixmap(path).scaled(pixelSize, Qt::KeepAspectRatio,
                                      Qt::SmoothTransformation);
    }

    QPixmap tinted(pixelSize);
    tinted.fill(Qt::transparent);
    {
        QPainter painter(&tinted);
        painter.drawPixmap((pixelSize.width() - source.width()) / 2,
                           (pixelSize.height() - source.height()) / 2, source);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(tinted.rect(), color);
    }
    tinted.setDevicePixelRatio(dpr);
    return tinted;
}

/*! 导航页签图标：统一着色（未选中灰蓝 / 选中亮蓝） */
QIcon makeNavIcon(const QString &path)
{
    const QSize size(14, 14);
    QIcon icon;
    icon.addPixmap(tintedPixmap(path, QColor(QStringLiteral("#8E99AD")), size),
                   QIcon::Normal, QIcon::Off);
    icon.addPixmap(tintedPixmap(path, QColor(QStringLiteral("#4EA8FF")), size),
                   QIcon::Normal, QIcon::On);
    return icon;
}

/*! 两位大写十六进制，不带 0x */
QString hex2(int value)
{
    return QStringLiteral("%1").arg(value, 2, 16, QLatin1Char('0')).toUpper();
}

/*! 帧名：按一级/二级功能码返回中文名称，供日志使用 */
QString frameName(int f1, int f2)
{
    if (f1 == 0x02) {
        switch (f2) {
        case 0x01: return QStringLiteral("开始测试");
        case 0x02: return QStringLiteral("停止测试");
        case 0x0F: return QStringLiteral("测试结束通知");
        case 0x11: return QStringLiteral("测试数据");
        case 0x21: return QStringLiteral("实时目标");
        case 0x22: return QStringLiteral("参数配置");
        case 0x23: return QStringLiteral("读取配置");
        default: break;
        }
    } else if (f1 == 0xF0 && f2 == 0xC0) {
        return QStringLiteral("应答");
    }
    return QStringLiteral("未知帧");
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("舵机测试系统"));
    resize(1920, 1080);
    setMinimumSize(1440, 900);

    /* ---------------- 页面容器 ---------------- */
    m_stack = new QStackedWidget(this);
    m_commandPage = new CommandPage(this);
    m_stack->addWidget(m_commandPage);
    m_stack->addWidget(new AutoTestPage(this));
    m_parameterPage = new ParameterPage(this);
    m_stack->addWidget(m_parameterPage);
    m_stack->addWidget(new ReplayPage(this));

    /* ---------------- 串口链路与参数下发 ---------------- */
    m_link = new SerialLink(this);
    connect(m_link, &SerialLink::dataReceived, this, &MainWindow::handleSerialData);
    connect(m_link, &SerialLink::linkError, this, [this](const QString &text) {
        logMessage(QStringLiteral("串口异常：%1").arg(text));
    });

    m_ackTimer = new QTimer(this);
    m_ackTimer->setSingleShot(true);
    connect(m_ackTimer, &QTimer::timeout, this, &MainWindow::onAckTimeout);

    connect(m_commandPage, &CommandPage::startRequested, this, &MainWindow::handleStartRequest);
    connect(m_commandPage, &CommandPage::stopRequested, this, &MainWindow::handleStopRequest);

    /* 参数装订：界面组好的帧直接下发 */
    connect(m_parameterPage, &ParameterPage::tuneRequested, this,
            [this](const QByteArray &frame) {
        if (!m_link || !m_link->isOpen()) {
            logMessage(QStringLiteral("串口未连接，装订命令未发送"), LogError);
            return;
        }
        if (m_link->send(frame) != frame.size()) {
            logMessage(QStringLiteral("装订命令发送失败"), LogError);
            return;
        }
        logMessage(QStringLiteral("→ 参数装订 03/%1")
                       .arg(QStringLiteral("%1").arg(static_cast<quint8>(frame.at(3)),
                                                     2, 16, QLatin1Char('0')).toUpper()),
                   LogTx);
    });
    connect(m_commandPage, &CommandPage::parametersChanged, this, [this]() {
        m_configDirty = true;
    });

    /* ---------------- 中央布局 ---------------- */
    auto *body = new QWidget(this);
    auto *bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    bodyLayout->addWidget(m_stack, 1);
    bodyLayout->addWidget(createLogPanel());

    /* ---------------- 顶栏、导航与底栏 ---------------- */
    auto *root = new QWidget(this);
    root->setObjectName("appRoot");
    root->setAttribute(Qt::WA_StyledBackground, true);
    auto *rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    rootLayout->addWidget(createTopBar());
    rootLayout->addWidget(createNavBar());
    rootLayout->addWidget(body, 1);
    setCentralWidget(root);

    /* ---------------- 通信菜单 ---------------- */
    m_commMenu = new QMenu(this);
    auto *serialAction = m_commMenu->addAction(QStringLiteral("设置串口"));
    m_disconnectAction = m_commMenu->addAction(QStringLiteral("断开连接"));
    m_disconnectAction->setEnabled(false);
    connect(serialAction, &QAction::triggered, this, &MainWindow::openSerialConfig);
    connect(m_disconnectAction, &QAction::triggered, this, [this]() {
        setConnectionState(false);
    });

    m_commButton->setMenu(m_commMenu);
    m_commButton->setPopupMode(QToolButton::InstantPopup);

    /* ---------------- 时钟 ---------------- */
    updateClock();
    auto *clockTimer = new QTimer(this);
    connect(clockTimer, &QTimer::timeout, this, &MainWindow::updateClock);
    clockTimer->start(1000);

    setCurrentPage(0);
}

QWidget *MainWindow::createTopBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName("topBar");
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setFixedHeight(48);

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 0, 22, 0);
    layout->setSpacing(14);

    // 通信设置（与左侧导航页签左边缘对齐）

    // 设置通信
    m_commButton = new QToolButton(bar);
    m_commButton->setObjectName("commButton");
    m_commButton->setText(QStringLiteral("通信设置 ▾"));
    m_commButton->setCursor(Qt::PointingHandCursor);
    m_commButton->setPopupMode(QToolButton::InstantPopup);
    m_commButton->setMinimumHeight(28);
    layout->addWidget(m_commButton);

    layout->addStretch();

    // 主题切换
    auto *themeButton = new QToolButton(bar);
    themeButton->setObjectName("themeButton");
    themeButton->setText(QStringLiteral("浅色模式"));
    themeButton->setCursor(Qt::PointingHandCursor);
    themeButton->setMinimumHeight(28);
    layout->addWidget(themeButton);

    // 时钟
    m_clockLabel = new QLabel(bar);
    m_clockLabel->setObjectName("clockLabel");
    m_clockLabel->setMinimumWidth(120);
    m_clockLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(m_clockLabel);

    return bar;
}

QWidget *MainWindow::createNavBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName("navBar");
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setFixedHeight(44);

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 0, 16, 0);
    layout->setSpacing(0);

    const char *iconPaths[] = {
        ":/icons/nav_command.png",
        ":/icons/nav_test.svg",
        ":/icons/nav_param.svg",
        ":/icons/nav_replay.svg"
    };

    for (int i = 0; i < 4; ++i) {
        auto *button = new QToolButton(bar);
        button->setObjectName("navTab");
        button->setText(QString::fromUtf8(kNavTitles[i]));
        button->setIcon(makeNavIcon(QString::fromLatin1(iconPaths[i])));
        button->setIconSize(QSize(14, 14));
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setCheckable(true);
        button->setAutoExclusive(true);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        button->setCursor(Qt::PointingHandCursor);
        connect(button, &QToolButton::clicked, this, [this, i]() { setCurrentPage(i); });
        layout->addWidget(button);
        m_navButtons.append(button);
    }

    layout->addStretch();

    return bar;
}

QWidget *MainWindow::createLogPanel()
{
    auto *panel = new QWidget(this);
    panel->setFixedWidth(300);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(8, 10, 10, 10);
    layout->setSpacing(6);

    auto *title = new QLabel(QStringLiteral("运行日志"), panel);
    title->setProperty("role", "headline");

    m_logView = new QTextEdit(panel);
    m_logView->setReadOnly(true);
    m_logView->setObjectName("logView");
    /* 只保留最近 2000 行：长时间运行日志无限累积会拖慢渲染、涨内存 */
    m_logView->document()->setMaximumBlockCount(2000);

    layout->addWidget(title);
    layout->addWidget(m_logView, 1);

    logMessage(QStringLiteral("系统启动"));
    logMessage(QStringLiteral("等待通信连接..."));

    m_logPanel = panel;
    return panel;
}

void MainWindow::logMessage(const QString &text, LogKind kind)
{
    if (!m_logView)
        return;

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));

    /* 按方向/类型上色，避免整屏同一颜色看不出重点 */
    QString color;
    switch (kind) {
    case LogTx:
        color = QStringLiteral("#4EA8FF");   /* 下发：蓝 */
        break;
    case LogRx:
        color = QStringLiteral("#37D67A");   /* 上传：绿 */
        break;
    case LogError:
        color = QStringLiteral("#FF5252");   /* 异常：红 */
        break;
    default:
        color = QStringLiteral("#9AA7BA");   /* 普通：灰 */
        break;
    }

    m_logView->append(QStringLiteral("<span style=\"color:%1;\">[%2] %3</span>")
                          .arg(color, stamp, text.toHtmlEscaped()));
}

void MainWindow::updateClock()
{
    if (!m_clockLabel)
        return;
    m_clockLabel->setText(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd  HH:mm:ss")));
}

void MainWindow::setCurrentPage(int index)
{
    if (!m_stack || index < 0 || index >= m_stack->count())
        return;

    m_stack->setCurrentIndex(index);
    if (index < m_navButtons.size())
        m_navButtons.at(index)->setChecked(true);

    /* 数据回放页不需要运行日志：隐藏右侧面板，让曲线区占满宽度 */
    if (m_logPanel)
        m_logPanel->setVisible(index != 3);
}

void MainWindow::setConnectionState(bool connected)
{
    if (!connected && m_link && m_link->isOpen())
        m_link->close();

    // 未连接时禁用「断开连接」菜单项
    if (m_disconnectAction)
        m_disconnectAction->setEnabled(connected);

    if (!connected) {
        /* 断线清理：避免残留的等待/记录/按钮禁用状态 */
        if (m_ackTimer)
            m_ackTimer->stop();
        m_waitingAck = false;
        m_configRetried = false;
        m_configDirty = true;
        m_rxBuffer.clear();

        if (m_dataLogger.isActive()) {
            const qint64 samples = m_dataLogger.sampleCount();
            const QString path = m_dataLogger.currentPath();
            m_dataLogger.finish();
            logMessage(QStringLiteral("断线，数据已保存：%1（%2 点）").arg(path).arg(samples),
                       LogError);
        }

        if (m_commandPage) {
            m_commandPage->endRun();
            m_commandPage->setStartEnabled(true);
        }
    }

    logMessage(connected ? QStringLiteral("串口通信已连接")
                         : QStringLiteral("串口通信已断开"));
}

void MainWindow::openSerialConfig()
{
    if (!m_serialDialog)
        m_serialDialog = new SerialConfigDialog(this);

    if (m_serialDialog->exec() != QDialog::Accepted)
        return;

    const SerialSettings settings = m_serialDialog->settings();
    QString error;
    if (!m_link->open(settings, &error)) {
        logMessage(QStringLiteral("串口打开失败（%1）：%2").arg(settings.portName, error));
        setConnectionState(false);
        return;
    }

    setConnectionState(true);
    logMessage(QStringLiteral("已绑定串口 %1，波特率 %2，数据位 %3")
                   .arg(settings.portName)
                   .arg(settings.baudRate)
                   .arg(settings.dataBits));
}

void MainWindow::handleStartRequest()
{
    if (!m_link || !m_link->isOpen()) {
        logMessage(QStringLiteral("串口未连接，无法下发参数（请先在“通信设置”里选择串口）"));
        return;
    }

    /* 开始下发，先禁用“开始测试”按钮，防止重复点击 */
    if (m_commandPage)
        m_commandPage->setStartEnabled(false);

    const ServoProto::ConfigFrame config = m_commandPage->configFrame();
    const QByteArray frame = ServoProto::buildConfig(config);
    logMessage(QStringLiteral("→ 参数配置 02/22（%1 字节，周期 %2ms）")
                   .arg(frame.size())
                   .arg(config.cycleMs),
               LogTx);

    if (m_link->send(frame) != frame.size()) {
        logMessage(QStringLiteral("参数帧发送失败"), LogError);
        if (m_commandPage)
            m_commandPage->setStartEnabled(true);
        return;
    }

    m_configDirty = false;
    m_lastConfigFrame = frame;
    m_configRetried = false;
    m_lastCycleMs = config.cycleMs;
    m_lastConfig = config;                      /* 留给数据记录写表头 */
    m_waitingAck = true;
    logMessage(QStringLiteral("等待应答..."));
    m_ackTimer->start(1000);
}

void MainWindow::onAckTimeout()
{
    if (!m_waitingAck)
        return;

    // 未收到应答先重发一次参数帧，仍无应答则中止，不再擅自下发开始命令
    if (!m_configRetried && !m_lastConfigFrame.isEmpty()) {
        m_configRetried = true;
        if (m_link && m_link->send(m_lastConfigFrame) == m_lastConfigFrame.size()) {
            logMessage(QStringLiteral("未收到应答，重发一次参数帧并继续等待（1000ms）..."));
            m_ackTimer->start(1000);
            return;
        }
    }

    m_waitingAck = false;
    logMessage(QStringLiteral("未收到参数应答，已中止（未发送开始命令）"), LogError);

    /* 未启动成功，恢复“开始测试”可点击 */
    if (m_commandPage)
        m_commandPage->setStartEnabled(true);
}

void MainWindow::sendStartCommand()
{
    const QByteArray frame = ServoProto::buildStart();
    if (!m_link || m_link->send(frame) != frame.size()) {
        logMessage(QStringLiteral("开始测试帧发送失败"), LogError);
        if (m_commandPage)
            m_commandPage->setStartEnabled(true);
        return;
    }

    logMessage(QStringLiteral("→ 开始测试 02/01"), LogTx);

    /* 开始把测试数据写入 CSV（供曲线回放） */
    QString dataPath;
    QString dataError;
    if (m_dataLogger.begin(m_lastCycleMs, m_lastConfig, &dataPath, &dataError))
        logMessage(QStringLiteral("数据记录：%1").arg(dataPath));
    else
        logMessage(QStringLiteral("数据记录失败：%1").arg(dataError), LogError);

    /* 开始新一次测试：清空曲线数据并启动刷新（收到首帧后开始画） */
    if (m_commandPage)
        m_commandPage->beginRun(m_lastCycleMs);
}

void MainWindow::handleStopRequest()
{
    m_waitingAck = false;
    if (m_ackTimer)
        m_ackTimer->stop();

    if (!m_link || !m_link->isOpen()) {
        logMessage(QStringLiteral("串口未连接"));
        return;
    }

    const QByteArray frame = ServoProto::buildStop();
    if (m_link->send(frame) != frame.size()) {
        logMessage(QStringLiteral("停止测试帧发送失败"), LogError);
        return;
    }

    logMessage(QStringLiteral("→ 停止测试 02/02"), LogTx);

    if (m_commandPage) {
        m_commandPage->endRun();
        m_commandPage->setStartEnabled(true);
    }

    /* 停止时把数据文件收尾 */
    if (m_dataLogger.isActive()) {
        const qint64 samples = m_dataLogger.sampleCount();
        const QString path = m_dataLogger.currentPath();
        m_dataLogger.finish();
        logMessage(QStringLiteral("数据已保存：%1（%2 点）").arg(path).arg(samples));
    }
}

void MainWindow::handleSerialData(const QByteArray &data)
{
    m_rxBuffer.append(data);

    const QList<ServoProto::Frame> frames = ServoProto::parseStream(&m_rxBuffer);
    for (const ServoProto::Frame &frame : frames) {
        // 测试数据上传帧：按指令周期高频到达，不写日志（否则日志会被刷爆）
        if (frame.func1 == ServoProto::kFuncSystemTest
            && frame.func2 == ServoProto::kCmdUpload) {
            if (m_commandPage)
                m_commandPage->appendUploadFrame(frame.payload);

            /* 同步写入 CSV（数据日志）：跳过 6 字节时间戳头 */
            if (m_dataLogger.isActive()
                && frame.payload.size() >= ServoProto::kUploadPayloadSize) {
                qint16 vals[ServoProto::kChannelCount][5];
                const uchar *base = reinterpret_cast<const uchar *>(frame.payload.constData())
                                    + ServoProto::kUploadHeadBytes;
                for (int ch = 0; ch < ServoProto::kChannelCount; ++ch) {
                    const uchar *p = base + ch * ServoProto::kUploadChannelBytes;
                    for (int k = 0; k < 5; ++k) {
                        vals[ch][k] = qint16(quint16(p[k * 2])
                                             | (quint16(p[k * 2 + 1]) << 8));
                    }
                }
                m_dataLogger.appendFrame(vals);
            }
            continue;
        }

        // 参数装订回读：PI 参数（0x03/0x81）
        if (frame.func1 == ServoProto::kFuncTune
            && frame.func2 == ServoProto::kTuneReportPi
            && frame.payload.size() >= ServoProto::kTunePiPayloadSize) {
            const uchar *p = reinterpret_cast<const uchar *>(frame.payload.constData());
            const auto i32 = [](const uchar *q) {
                return qint32(quint32(q[0]) | (quint32(q[1]) << 8)
                              | (quint32(q[2]) << 16) | (quint32(q[3]) << 24));
            };
            const int loop = p[0];
            if (m_parameterPage)
                m_parameterPage->applyPiParam(loop, i32(p + 1), i32(p + 5), i32(p + 9));
            logMessage(QStringLiteral("← PI 参数回读 环路%1 KP=%2 KI=%3 KD=%4")
                           .arg(loop).arg(i32(p + 1)).arg(i32(p + 5)).arg(i32(p + 9)),
                       LogRx);
            continue;
        }

        // 参数装订回读：转子位置（0x03/0x82）
        if (frame.func1 == ServoProto::kFuncTune
            && frame.func2 == ServoProto::kTuneReportRotor
            && frame.payload.size() >= ServoProto::kTuneRotorPayloadSize) {
            const uchar *p = reinterpret_cast<const uchar *>(frame.payload.constData());
            const qint32 pos = qint32(quint32(p[0]) | (quint32(p[1]) << 8)
                                      | (quint32(p[2]) << 16) | (quint32(p[3]) << 24));
            if (m_parameterPage)
                m_parameterPage->applyRotorPos(pos);
            logMessage(QStringLiteral("← 转子位置 %1°").arg(pos / 100.0, 0, 'f', 2), LogRx);
            continue;
        }

        // 测试结束通知：0x02/0x0F，数据段 [原因]（0 正常完成 / 1 被停止）
        if (frame.func1 == ServoProto::kFuncSystemTest
            && frame.func2 == ServoProto::kCmdFinish) {
            const int reason = frame.payload.isEmpty()
                                   ? -1
                                   : static_cast<int>(static_cast<quint8>(frame.payload.at(0)));
            logMessage(reason == 0
                           ? QStringLiteral("测试完成（下位机运行结束）")
                           : QStringLiteral("测试已停止（下发 0x02）"),
                       LogRx);
            if (m_commandPage) {
                m_commandPage->endRun();
                m_commandPage->setStartEnabled(true);
            }

            /* 收尾数据文件 */
            if (m_dataLogger.isActive()) {
                const qint64 samples = m_dataLogger.sampleCount();
                const QString path = m_dataLogger.currentPath();
                m_dataLogger.finish();
                logMessage(QStringLiteral("数据已保存：%1（%2 点）").arg(path).arg(samples));
            }
            continue;
        }

        // 通用回应帧：0xF0/0xC0 + [下发的一级码][下发的二级码][结果码]
        if (frame.func1 == ServoProto::kFuncReply
            && frame.func2 == ServoProto::kCmdReply
            && frame.payload.size() >= 3) {
            const int downFunc1 = static_cast<quint8>(frame.payload.at(0));
            const int downFunc2 = static_cast<quint8>(frame.payload.at(1));
            const int result = static_cast<quint8>(frame.payload.at(2));

            logMessage(QStringLiteral("← 应答 %1/%2 结果%3")
                           .arg(hex2(downFunc1), hex2(downFunc2))
                           .arg(result),
                       LogRx);

            if (m_waitingAck && downFunc1 == ServoProto::kFuncSystemTest
                && downFunc2 == ServoProto::kCmdConfig) {
                m_waitingAck = false;
                m_ackTimer->stop();
                if (result == 0) {
                    logMessage(QStringLiteral("参数下发成功"), LogRx);
                    sendStartCommand();
                } else {
                    logMessage(QStringLiteral("参数下发失败，结果码 %1").arg(result), LogError);
                    if (m_commandPage)
                        m_commandPage->setStartEnabled(true);
                }
            }
            continue;
        }

        // 其余帧：只记帧名和功能码
        logMessage(QStringLiteral("← %1 %2/%3")
                       .arg(frameName(frame.func1, frame.func2),
                            hex2(frame.func1), hex2(frame.func2)),
                   LogRx);
    }
}
void MainWindow::captureShots(const QString &outputDir)
{
    QDir().mkpath(outputDir);

    for (int i = 0; i < 4; ++i) {
        setCurrentPage(i);
        QApplication::processEvents();
        QThread::msleep(150);
        QApplication::processEvents();
        grab().save(QStringLiteral("%1/page_%2.png").arg(outputDir).arg(i + 1));
    }
    setCurrentPage(0);
    QApplication::processEvents();

    // 缩小窗口验证布局不重叠（1610x940 接近最小尺寸）
    {
        const QSize original = size();
        resize(1512, 900);
        QApplication::processEvents();
        QThread::msleep(180);
        QApplication::processEvents();
        grab().save(outputDir + QStringLiteral("/page_1_small.png"));
        resize(original);
        QApplication::processEvents();
        QThread::msleep(120);
    }

    // 指令配置页的 Tab2 联动效果
    if (auto *commandPage = m_stack->widget(0)) {
        if (auto *tabs = commandPage->findChild<QTabWidget *>()) {
            tabs->setCurrentIndex(1);
            QApplication::processEvents();
            QThread::msleep(120);
            QApplication::processEvents();
            grab().save(outputDir + QStringLiteral("/page_1_tab2.png"));
            tabs->setCurrentIndex(0);
            QApplication::processEvents();
        }
    }

    // 模拟串口连接：验证日志栏与菜单状态变化
    setConnectionState(true);
    QApplication::processEvents();
    QThread::msleep(150);
    QApplication::processEvents();
    grab().save(outputDir + QStringLiteral("/page_1_connected.png"));
    setConnectionState(false);
    QApplication::processEvents();

    // 串口配置对话框
    auto *dialog = new SerialConfigDialog(this);
    dialog->show();
    QApplication::processEvents();
    QThread::msleep(120);
    QApplication::processEvents();
    dialog->grab().save(outputDir + QStringLiteral("/dialog_serial.png"));
    dialog->close();

    // 通信下拉菜单
    m_commMenu->popup(mapToGlobal(QPoint(width() - 420, 60)));
    QApplication::processEvents();
    QThread::msleep(120);
    QApplication::processEvents();
    m_commMenu->grab().save(outputDir + QStringLiteral("/menu_comm.png"));
    m_commMenu->close();
}
