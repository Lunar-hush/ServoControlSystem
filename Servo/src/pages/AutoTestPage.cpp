#include "pages/AutoTestPage.h"

#include "widgets/CommonWidgets.h"

#include <QLabel>
#include <QVBoxLayout>

AutoTestPage::AutoTestPage(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(14);

    layout->addWidget(createPageHeader(
        QStringLiteral("一键测试"),
        QStringLiteral("自动执行位置精度、静特性、阶跃响应、系统频宽等测试项")));

    auto *placeholder = new QLabel(QStringLiteral("功能待开发"), this);
    placeholder->setAlignment(Qt::AlignCenter);
    placeholder->setStyleSheet(QStringLiteral(
        "color:#5B687E; font-size:22px; background:transparent;"));
    layout->addWidget(placeholder, 1);
}
