#include "widgets/CommonWidgets.h"

#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QList>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyle>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

/* ============================ LedIndicator ============================ */

LedIndicator::LedIndicator(QWidget *parent)
    : QLabel(parent)
{
    setProperty("led", true);
    setProperty("status", "off");
    setFixedSize(14, 14);
}

void LedIndicator::setStatus(const QString &status)
{
    setProperty("status", status);
    applyStyle();
}

void LedIndicator::applyStyle()
{
    // 属性变化后需要重新求值样式表
    style()->unpolish(this);
    style()->polish(this);
    update();
}

/* ============================ MetricCard ============================ */

MetricCard::MetricCard(const QString &name, const QString &unit, QWidget *parent)
    : QFrame(parent)
{
    setObjectName("metricCard");
    setFrameShape(QFrame::NoFrame);

    auto *nameLabel = new QLabel(name, this);
    nameLabel->setObjectName("metricName");

    m_valueLabel = new QLabel(QStringLiteral("--"), this);
    m_valueLabel->setObjectName("metricValue");

    m_unitLabel = new QLabel(unit, this);
    m_unitLabel->setObjectName("metricUnit");

    auto *valueRow = new QHBoxLayout;
    valueRow->setContentsMargins(0, 0, 0, 0);
    valueRow->setSpacing(5);
    valueRow->addWidget(m_valueLabel);
    valueRow->addWidget(m_unitLabel, 0, Qt::AlignBottom);
    valueRow->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 9, 12, 9);
    layout->setSpacing(3);
    layout->addWidget(nameLabel);
    layout->addLayout(valueRow);
}

void MetricCard::setValue(const QString &value)
{
    m_valueLabel->setText(value);
}

void MetricCard::setValueColor(const QString &color)
{
    m_valueLabel->setStyleSheet(QStringLiteral("color:%1;").arg(color));
}

/* ============================ 辅助函数 ============================ */

QWidget *createPageHeader(const QString &title, const QString &subtitle)
{
    auto *w = new QWidget;
    auto *layout = new QVBoxLayout(w);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);

    auto *titleLabel = new QLabel(title, w);
    titleLabel->setObjectName("pageTitle");

    auto *subLabel = new QLabel(subtitle, w);
    subLabel->setObjectName("pageSubtitle");

    layout->addWidget(titleLabel);
    layout->addWidget(subLabel);
    return w;
}

QFrame *createHLine()
{
    auto *line = new QFrame;
    line->setObjectName("hLine");
    line->setFrameShape(QFrame::HLine);
    line->setFixedHeight(1);
    return line;
}

QWidget *createFieldRow(const QString &label, QWidget *editor,
                        const QString &unit, int labelWidth)
{
    auto *w = new QWidget;
    auto *layout = new QHBoxLayout(w);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *labelWidget = new QLabel(label, w);
    labelWidget->setProperty("role", "caption");
    labelWidget->setMinimumWidth(labelWidth);

    editor->setMinimumWidth(120);
    editor->setMaximumWidth(280);

    layout->addWidget(labelWidget);
    layout->addWidget(editor);

    if (!unit.isEmpty()) {
        auto *unitLabel = new QLabel(unit, w);
        unitLabel->setProperty("role", "hint");
        unitLabel->setMinimumWidth(36);
        layout->addWidget(unitLabel);
    }
    layout->addStretch();
    return w;
}

QSpinBox *makeSpinBox(int min, int max, int value, const QString &suffix)
{
    auto *box = new QSpinBox;
    box->setRange(min, max);
    box->setValue(value);
    if (!suffix.isEmpty())
        box->setSuffix(suffix);
    box->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    box->setButtonSymbols(QAbstractSpinBox::UpDownArrows);
    return box;
}

QDoubleSpinBox *makeDoubleSpinBox(double min, double max, double value,
                                  int decimals, const QString &suffix)
{
    auto *box = new QDoubleSpinBox;
    box->setRange(min, max);
    box->setDecimals(decimals);
    box->setValue(value);
    if (!suffix.isEmpty())
        box->setSuffix(suffix);
    box->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    box->setButtonSymbols(QAbstractSpinBox::UpDownArrows);
    return box;
}

QComboBox *makeComboBox(const QStringList &items, const QString &current)
{
    auto *box = new QComboBox;
    box->addItems(items);
    if (!current.isEmpty()) {
        const int idx = box->findText(current);
        if (idx >= 0)
            box->setCurrentIndex(idx);
    }
    return box;
}

/* ============================ ZoomablePlot ============================ */

ZoomablePlot::ZoomablePlot(QWidget *parent)
    : QWidget(parent)
{
}

void ZoomablePlot::setPlotMargins(int left, int top, int right, int bottom)
{
    m_left = left;
    m_top = top;
    m_right = right;
    m_bottom = bottom;
    update();
}

QRectF ZoomablePlot::plotRect() const
{
    return QRectF(m_left, m_top,
                  qMax(1, width() - m_left - m_right),
                  qMax(1, height() - m_top - m_bottom));
}

void ZoomablePlot::setDefaultRange(qreal xMin, qreal xMax, qreal yMin, qreal yMax)
{
    m_defXMin = xMin;
    m_defXMax = xMax;
    m_defYMin = yMin;
    m_defYMax = yMax;
    resetView();
}

void ZoomablePlot::setXRange(qreal xMin, qreal xMax)
{
    if (xMax <= xMin)
        return;

    /* 范围未变则不重绘：自动范围每帧调用时避免无限重绘 */
    if (qFuzzyCompare(m_xMin + 1.0, xMin + 1.0) && qFuzzyCompare(m_xMax + 1.0, xMax + 1.0))
        return;

    m_xMin = xMin;
    m_xMax = xMax;
    clampX();
    update();
}

void ZoomablePlot::setYRange(qreal yMin, qreal yMax)
{
    if (yMax <= yMin)
        return;

    /* 范围未变则不重绘：自动 Y 在 paintEvent 里调用时避免无限循环 */
    if (qFuzzyCompare(m_yMin + 1.0, yMin + 1.0) && qFuzzyCompare(m_yMax + 1.0, yMax + 1.0))
        return;

    m_yMin = yMin;
    m_yMax = yMax;
    update();
}

void ZoomablePlot::setMinX(qreal minX)
{
    m_minXEnabled = true;
    m_minX = minX;
    clampX();
    update();
}

void ZoomablePlot::clampX()
{
    /* 跨度上限：防止缩到把整段缓存都画出来 */
    if (m_maxSpanX > 0.0) {
        const qreal span = m_xMax - m_xMin;
        if (span > m_maxSpanX) {
            m_xMin = m_xMax - m_maxSpanX;      /* 保持右端（贴合最新数据） */
        }
    }

    if (!m_minXEnabled)
        return;

    const qreal span = m_xMax - m_xMin;
    if (span <= 0.0)
        return;

    /* 左边界不能小于 minX：整体右移，跨度不变 */
    if (m_xMin < m_minX) {
        m_xMin = m_minX;
        m_xMax = m_xMin + span;
    }
}

void ZoomablePlot::setMaxSpanX(qreal maxSpan)
{
    m_maxSpanX = maxSpan > 0.0 ? maxSpan : 0.0;
    clampX();
    update();
}

void ZoomablePlot::resetView()
{
    m_xMin = m_defXMin;
    m_xMax = m_defXMax;
    m_yMin = m_defYMin;
    m_yMax = m_defYMax;
    update();
}

QString ZoomablePlot::formatTick(qreal value, qreal step)
{
    // 取能精确表达刻度间隔的最小小数位，避免缩放后刻度取整失真（如 0.15 被写成 0.2）
    const qreal absStep = qAbs(step);
    int decimals = 0;
    if (absStep > 0.0) {
        decimals = 4;
        for (int d = 0; d <= 4; ++d) {
            const qreal scaled = absStep * std::pow(10.0, d);
            if (qAbs(scaled - std::round(scaled)) < 1e-6) {
                decimals = d;
                break;
            }
        }
    }

    QString text = QString::number(value, 'f', decimals);
    if (text.contains(QLatin1Char('.'))) {
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
    }
    if (text == QLatin1String("-0"))
        text = QStringLiteral("0");
    return text;
}

QList<qreal> ZoomablePlot::niceTicks(qreal min, qreal max, int targetCount)
{
    QList<qreal> ticks;
    if (!(max > min) || targetCount < 2)
        return ticks;

    const qreal rawStep = (max - min) / targetCount;
    const qreal magnitude = std::pow(10.0, std::floor(std::log10(rawStep)));
    const qreal norm = rawStep / magnitude;

    qreal niceStep = magnitude;
    if (norm <= 1.0)
        niceStep = magnitude;
    else if (norm <= 2.0)
        niceStep = 2.0 * magnitude;
    else if (norm <= 2.5)
        niceStep = 2.5 * magnitude;
    else if (norm <= 5.0)
        niceStep = 5.0 * magnitude;
    else
        niceStep = 10.0 * magnitude;

    // 从第一个落在范围内的整刻度开始，逐个累加避免浮点漂移影响末端判定
    const qreal first = std::ceil(min / niceStep - 1e-9) * niceStep;
    const int count = static_cast<int>(std::floor((max - first) / niceStep + 1e-6)) + 1;
    for (int i = 0; i < count && i < 50; ++i)
        ticks.append(first + niceStep * i);

    return ticks;
}

void ZoomablePlot::wheelEvent(QWheelEvent *event)
{
    if (!m_interactive) {
        event->accept();                    /* 运行中锁住视图：吞掉滚轮，不缩放 */
        return;
    }

    const int delta = event->angleDelta().y();
    if (delta == 0) {
        QWidget::wheelEvent(event);
        return;
    }

    // 上滚缩小范围（放大），下滚放大范围（缩小）
    const qreal factor = std::pow(0.85, delta / 120.0);
    zoomAt(event->position(), factor);
    onUserZoom();
    event->accept();
}

void ZoomablePlot::zoomAt(const QPointF &pos, qreal factor)
{
    const QRectF plot = plotRect();
    // 光标在绘图区内的相对位置（越界时夹到边界），用作缩放锚点
    const qreal fx = qBound(0.0, (pos.x() - plot.left()) / plot.width(), 1.0);
    const qreal fy = qBound(0.0, (pos.y() - plot.top()) / plot.height(), 1.0);

    if (m_axis != ZoomY) {
        const qreal span = m_xMax - m_xMin;
        const qreal anchor = m_xMin + fx * span;
        /* 只限制最小跨度（防缩到 0），上限放得很宽，允许长时间/大范围查看 */
        const qreal minSpan = qMax((m_defXMax - m_defXMin) / 1000.0, 1e-6);
        const qreal newSpan = qBound(minSpan, span * factor, 1e9);
        m_xMin = anchor - fx * newSpan;
        m_xMax = m_xMin + newSpan;
    }
    if (m_axis != ZoomX) {
        const qreal span = m_yMax - m_yMin;
        // 屏幕 y 向下对应数值减小
        const qreal anchor = m_yMax - fy * span;
        const qreal minSpan = qMax((m_defYMax - m_defYMin) / 1000.0, 1e-9);
        const qreal newSpan = qBound(minSpan, span * factor, 1e9);
        m_yMax = anchor + fy * newSpan;
        m_yMin = m_yMax - newSpan;
    }

    clampX();
    update();
}

void ZoomablePlot::mousePressEvent(QMouseEvent *event)
{
    if (!m_interactive) {
        /*
            运行中禁用拖拽，但必须 accept：
            如果交给 QWidget 默认实现（ignore），事件会向上传播，
            Qt 可能不再向本控件派发双击事件，导致“双击放大”失效
        */
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragPos = event->position();
        m_dragXMin = m_xMin;
        m_dragXMax = m_xMax;
        m_dragYMin = m_yMin;
        m_dragYMax = m_yMax;
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ZoomablePlot::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging) {
        QWidget::mouseMoveEvent(event);
        return;
    }

    const QRectF plot = plotRect();
    if (plot.width() <= 0.0)
        return;

    const qreal dx = event->position().x() - m_dragPos.x();
    const qreal dy = event->position().y() - m_dragPos.y();

    /* 小位移视为点击（避免和双击、单点操作打架） */
    if (!m_dragMoved) {
        if ((qAbs(dx) < 3.0) && (qAbs(dy) < 3.0))
            return;
        m_dragMoved = true;
        setCursor(Qt::ClosedHandCursor);
    }

    /* 水平拖动：平移时间轴（鼠标右移 = 看更早的数据） */
    const qreal spanX = m_dragXMax - m_dragXMin;
    const qreal shiftX = -dx / plot.width() * spanX;

    m_xMin = m_dragXMin + shiftX;
    m_xMax = m_dragXMax + shiftX;
    clampX();

    /* 垂直拖动：平移 Y 轴（鼠标下移 = 看到更大的值，曲线跟随鼠标） */
    const qreal spanY = m_dragYMax - m_dragYMin;
    if (spanY > 0.0 && plot.height() > 0.0) {
        const qreal shiftY = dy / plot.height() * spanY;
        m_yMin = m_dragYMin + shiftY;
        m_yMax = m_dragYMax + shiftY;
    }

    onUserPan();
    update();
    event->accept();
}

void ZoomablePlot::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragging && event->button() == Qt::LeftButton) {
        m_dragging = false;
        if (m_dragMoved) {
            unsetCursor();
            onPanFinished();        /* 交给派生类判断是否恢复跟随 */
        }
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void ZoomablePlot::contextMenuEvent(QContextMenuEvent *event)
{
    /*
        运行中仍允许右键菜单：
        滚轮缩放已在 wheelEvent 里锁住，这里的菜单只调“轴向/复原/保存”，
        不会突然改变视图，并且保留了“复原”这个必要入口
    */
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("chartMenu"));

    /* ---------- 滚轮缩放（子菜单） ---------- */
    auto *zoomMenu = menu.addMenu(QStringLiteral("滚轮缩放"));
    zoomMenu->setObjectName(QStringLiteral("chartMenu"));   /* 子菜单用同一紧凑样式 */

    auto *bothAct = zoomMenu->addAction(QStringLiteral("总体缩放（X + Y）"));
    auto *onlyXAct = zoomMenu->addAction(QStringLiteral("X 轴缩放"));
    auto *onlyYAct = zoomMenu->addAction(QStringLiteral("Y 轴缩放"));

    auto *axisGroup = new QActionGroup(zoomMenu);
    axisGroup->setExclusive(true);
    const QList<QAction *> axisActions = {bothAct, onlyXAct, onlyYAct};
    for (QAction *action : axisActions) {
        action->setCheckable(true);
        action->setActionGroup(axisGroup);
    }
    axisActions.at(static_cast<int>(m_axis))->setChecked(true);

    /* ---------- 复原 ---------- */
    auto *resetAct = menu.addAction(QStringLiteral("复原"));

    /* ---------- 保存图片（子菜单） ---------- */
    auto *saveMenu = menu.addMenu(QStringLiteral("保存图片"));
    saveMenu->setObjectName(QStringLiteral("chartMenu"));
    auto *saveAct = saveMenu->addAction(QStringLiteral("保存为 PNG"));

    QAction *chosen = menu.exec(event->globalPos());
    if (chosen) {
        if (chosen == resetAct) {
            resetView();
            onResetRequested();             /* 派生类恢复跟随/自动 Y 并重算 */
        } else if (chosen == saveAct) {
            saveChartImage();
        } else {
            const int index = axisActions.indexOf(chosen);
            if (index >= 0) {
                m_axis = static_cast<ZoomAxis>(index);
                onUserZoom();
            }
        }
        update();
    }
    event->accept();
}

void ZoomablePlot::saveChartImage()
{
    /* 优先存到系统图片目录；某些环境该路径为空，退回到程序目录 */
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty())
        dir = QCoreApplication::applicationDirPath();
    QDir().mkpath(dir);

    const QString file = dir + QStringLiteral("/曲线_%1.png")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));

    if (grab().save(file))
        QMessageBox::information(this, QStringLiteral("保存图片"), QStringLiteral("已保存：\n%1").arg(file));
    else
        QMessageBox::warning(this, QStringLiteral("保存图片"), QStringLiteral("保存失败：\n%1").arg(file));
}

void ZoomablePlot::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        resetView();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}
