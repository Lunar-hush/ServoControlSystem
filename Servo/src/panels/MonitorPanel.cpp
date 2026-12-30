#include "panels/MonitorPanel.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace {

/*! 未被点亮的故障指示灯 */
QLabel *makeLed(QWidget *parent)
{
    auto *led = new QLabel(parent);
    led->setFixedSize(10, 10);
    led->setStyleSheet(QStringLiteral(
        "background-color:#4A5568; border-radius:5px;"
        "border:1px solid rgba(255,255,255,0.12);"));
    return led;
}

QLabel *makeKey(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("role", "monitorKey");
    return label;
}

QLabel *makeValue(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("role", "monitorVal");
    return label;
}

} // namespace

MonitorPanel::MonitorPanel(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(690);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    layout->addWidget(buildDevicePanel(QStringLiteral("设备1"), QStringLiteral("28V")));
    layout->addWidget(buildDevicePanel(QStringLiteral("设备2"), QStringLiteral("270V")));
}

QWidget *MonitorPanel::buildDevicePanel(const QString &title, const QString &powerType)
{
    auto *panel = new QFrame(this);
    panel->setObjectName("devicePanel");

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(6);

    /* ---------------- 标题 ---------------- */
    auto *titleLabel = new QLabel(title, panel);
    titleLabel->setObjectName("deviceTitle");
    layout->addWidget(titleLabel);

    /* ---------------- 数据监控 + 故障标志 ---------------- */
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(7);
    grid->setVerticalSpacing(5);

    auto *dataTitle = new QLabel(QStringLiteral("数据监控："), panel);
    dataTitle->setProperty("role", "monitorGroup");
    grid->addWidget(dataTitle, 0, 0);

    auto *faultTitle = new QLabel(QStringLiteral("故障标志："), panel);
    faultTitle->setProperty("role", "monitorGroup");
    grid->addWidget(faultTitle, 0, 2, 1, 2);

    const QList<QPair<QString, QString>> dataRows = {
        {QStringLiteral("工作状态："), QStringLiteral("未知")},
        {QStringLiteral("指令字反馈："), QStringLiteral("待测")},
        {QStringLiteral("强制解锁："), QStringLiteral("待测")},
        {QStringLiteral("闸门状态："), QStringLiteral("待测")},
        {QStringLiteral("VBUS（V）："), QStringLiteral("待测")},
        {QStringLiteral("28 V："), QStringLiteral("待测")},
        {QStringLiteral("IPM温度（°C）："), QStringLiteral("待测")},
        {QStringLiteral("位置反馈(mm)："), QStringLiteral("待测")},
        {QStringLiteral("转速："), QStringLiteral("待测")},
        {QStringLiteral("Iq(A)："), QStringLiteral("待测")},
    };

    int row = 1;
    for (const auto &item : dataRows) {
        grid->addWidget(makeKey(item.first, panel), row, 0);
        grid->addWidget(makeValue(item.second, panel), row, 1);
        ++row;
    }

    const QStringList faults = {
        QStringLiteral("28V电源"), QStringLiteral("270V电源"), QStringLiteral("通道1"),
        QStringLiteral("通道2"), QStringLiteral("通道3"), QStringLiteral("过温"),
        QStringLiteral("过流"), QStringLiteral("电位计"), QStringLiteral("反馈超限"),
        QStringLiteral("停转"),
    };

    row = 1;
    for (const auto &fault : faults) {
        grid->addWidget(makeKey(fault, panel), row, 2);
        grid->addWidget(makeLed(panel), row, 3, Qt::AlignLeft | Qt::AlignVCenter);
        ++row;
    }

    grid->setColumnStretch(1, 1);
    grid->setColumnMinimumWidth(2, 62);
    layout->addLayout(grid);

    /* ---------------- 综控反馈 ---------------- */
    auto *feedbackFrame = new QFrame(panel);
    feedbackFrame->setObjectName("feedbackFrame");

    auto *feedbackLayout = new QVBoxLayout(feedbackFrame);
    feedbackLayout->setContentsMargins(8, 6, 8, 6);
    feedbackLayout->setSpacing(5);

    auto *feedbackTitle = new QLabel(QStringLiteral("综控反馈"), feedbackFrame);
    feedbackTitle->setProperty("role", "monitorGroup");
    feedbackLayout->addWidget(feedbackTitle);

    auto *feedbackGrid = new QGridLayout;
    feedbackGrid->setHorizontalSpacing(7);
    feedbackGrid->setVerticalSpacing(4);

    feedbackGrid->addWidget(makeKey(QStringLiteral("电源类型"), feedbackFrame), 0, 0);
    feedbackGrid->addWidget(makeValue(powerType, feedbackFrame), 0, 1);
    feedbackGrid->addWidget(makeKey(QStringLiteral("28V继电器"), feedbackFrame), 0, 2);
    feedbackGrid->addWidget(makeLed(feedbackFrame), 0, 3, Qt::AlignLeft | Qt::AlignVCenter);

    feedbackGrid->addWidget(makeKey(QStringLiteral("电源状态"), feedbackFrame), 1, 0);
    feedbackGrid->addWidget(makeLed(feedbackFrame), 1, 1, Qt::AlignLeft | Qt::AlignVCenter);
    feedbackGrid->addWidget(makeKey(QStringLiteral("270V继电器"), feedbackFrame), 1, 2);
    feedbackGrid->addWidget(makeLed(feedbackFrame), 1, 3, Qt::AlignLeft | Qt::AlignVCenter);

    feedbackGrid->addWidget(makeKey(QStringLiteral("电源电压"), feedbackFrame), 2, 0);
    feedbackGrid->addWidget(makeValue(QStringLiteral("待测"), feedbackFrame), 2, 1);
    feedbackGrid->addWidget(makeKey(QStringLiteral("位移故障"), feedbackFrame), 2, 2);
    feedbackGrid->addWidget(makeLed(feedbackFrame), 2, 3, Qt::AlignLeft | Qt::AlignVCenter);

    feedbackGrid->addWidget(makeKey(QStringLiteral("电源电流"), feedbackFrame), 3, 0);
    feedbackGrid->addWidget(makeValue(QStringLiteral("待测"), feedbackFrame), 3, 1);
    feedbackGrid->addWidget(makeKey(QStringLiteral("机构故障"), feedbackFrame), 3, 2);
    feedbackGrid->addWidget(makeLed(feedbackFrame), 3, 3, Qt::AlignLeft | Qt::AlignVCenter);

    feedbackGrid->setColumnStretch(1, 1);
    feedbackLayout->addLayout(feedbackGrid);

    layout->addWidget(feedbackFrame);
    layout->addStretch();

    /* ---------------- 版本号 ---------------- */
    auto *versionRow = new QHBoxLayout;
    versionRow->setSpacing(4);
    versionRow->addWidget(makeKey(QStringLiteral("伺服控制软件版本号："), panel));
    versionRow->addWidget(makeValue(QStringLiteral("待测"), panel));
    versionRow->addStretch();
    layout->addLayout(versionRow);

    return panel;
}
