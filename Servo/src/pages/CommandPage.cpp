#include "pages/CommandPage.h"

#include "chart/ChannelSeries.h"
#include "widgets/CommonWidgets.h"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDoubleSpinBox>
#include <QFontMetrics>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

namespace {

const QStringList kChannelNames = {
    QStringLiteral("通道 1"),
    QStringLiteral("通道 2"),
    QStringLiteral("通道 3"),
    QStringLiteral("通道 4"),
    QStringLiteral("通道 5"),
    QStringLiteral("通道 6"),
};

/*! 紧凑按钮 */
QPushButton *makeCompactButton(const QString &text, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setProperty("compact", true);
    button->setMinimumHeight(32);
    return button;
}

/*!
 * \brief 单通道曲线框
 *
 * 叠层绘制：网格 + 左右 Y 轴 + X 轴 Time(ms) + 左上角实时读数 + 右上角图例。
 * 背景使用当前主题的面板色，不使用黑色。
 * 缩放交互（滚轮/右键/双击）由 ZoomablePlot 提供。
 */
class CurveBox : public ZoomablePlot
{
public:
    /*! 单条曲线的显示开关与颜色（可右键图例修改） */
    struct CurveStyle
    {
        bool visible = true;
        QColor color;
    };

    explicit CurveBox(const QString &name, ChannelSeries *series, QWidget *parent = nullptr)
        : ZoomablePlot(parent)
        , m_name(name)
        , m_series(series)
    {
        setMinimumHeight(132);
        /* 顶部留 26px 给状态条（18px）+ 间隙，曲线区从状态条下方开始 */
        setPlotMargins(46, 26, 14, 36);
        setDefaultRange(0.0, 1000.0, 0.0, 0.8);
        setMouseTracking(true);     /* 不按键也能收到 mouseMove，用于坐标跟随 */

        for (int i = 0; i < 5; ++i)
            m_styles[i].color = defaultColor(i);
    }

    /*! 图例矩形（绘制与右键命中共用） */
    QRectF legendRect(const QRectF &plot) const
    {
        return QRectF(plot.right() - 118, plot.top() + 2, 114, 100);
    }

    /*! 停止后整体展示：X = 0 ~ 最新，Y 自动，避免窗口停在拖动/缩放的局部 */
    void showFullRange()
    {
        m_follow = false;
        m_autoY = true;
        if (m_series && !m_series->isEmpty()) {
            const qreal latest = qMax(qreal(m_series->latestCmdTick()) * m_cycleMs,
                                      qreal(m_series->fbMsAt(m_series->written() - 1)));
            setXRange(0.0, qMax(1.0, latest));
        }
        refreshFromSeries();
        update();
    }

    /*!
     * 设置指令周期（用于把样本序号换算成时间轴）
     * 同时把“最大可视跨度”限定为整段缓存时长，避免缩到一次画几万点
     */
    void setCycleMs(int ms)
    {
        m_cycleMs = ms > 0 ? ms : 5;
        if (m_series)
            setMaxSpanX(qreal(m_series->capacity()) * m_cycleMs);
    }

    /*! 曲线名称与默认颜色（图例/菜单/绘制共用） */
    static QStringList curveNames()
    {
        return {QStringLiteral("设置角度"), QStringLiteral("控制反馈"),
                QStringLiteral("电压"), QStringLiteral("电流"), QStringLiteral("温度")};
    }

    static QColor defaultColor(int index)
    {
        static const QColor colors[5] = {
            QColor(QStringLiteral("#E0E0E0")), QColor(QStringLiteral("#FF5252")),
            QColor(QStringLiteral("#FFD54F")), QColor(QStringLiteral("#4DD0E1")),
            QColor(QStringLiteral("#BA68C8")),
        };
        return (index >= 0 && index < 5) ? colors[index] : QColor(Qt::white);
    }

    /*! 每次开始测试时重置：指令周期、跟随最新、自动 Y、默认视图 */
    void resetForRun(int ms)
    {
        setCycleMs(ms);
        m_follow = true;
        m_autoY = true;
        resetView();
    }

    /*! 收到新数据后刷新：跟随最新 + 自动 Y 轴 + 重绘 */
    void refreshFromSeries();

    /*! 设置双击回调（用于“双击放大到整块绘图区 / 再次双击还原”） */
    void setDoubleClickHandler(std::function<void()> handler) { m_doubleClickHandler = std::move(handler); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.fillRect(rect(), QColor(QStringLiteral("#171E2A")));

        const QRectF plot = plotRect();

        // 刻度：按整齐步长（1/2/2.5/5×10^n）取值，缩放后依然可读
        const qreal xSpan = xMax() - xMin();
        const qreal ySpan = yMax() - yMin();
        const QList<qreal> xTicks = niceTicks(xMin(), xMax(), 10);
        const QList<qreal> yTicks = niceTicks(yMin(), yMax(), 4);
        const qreal tickStepX = xTicks.size() >= 2 ? xTicks.at(1) - xTicks.at(0) : xSpan / 10.0;
        const qreal tickStepY = yTicks.size() >= 2 ? yTicks.at(1) - yTicks.at(0) : ySpan / 4.0;

        // 点线网格（与刻度对齐）
        painter.setPen(QPen(QColor(QStringLiteral("#242E3D")), 1, Qt::DotLine));
        for (const qreal value : xTicks) {
            const qreal x = plot.left() + (value - xMin()) / xSpan * plot.width();
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
        for (const qreal value : yTicks) {
            const qreal y = plot.bottom() - (value - yMin()) / ySpan * plot.height();
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }

        // 外边框与坐标轴
        painter.setPen(QPen(QColor(QStringLiteral("#35405A")), 1));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        painter.setPen(QPen(QColor(QStringLiteral("#3A4456")), 1));
        painter.drawLine(plot.bottomLeft(), plot.bottomRight());
        painter.drawLine(plot.topLeft(), plot.bottomLeft());

        // 曲线数据（5 条：设置角度/控制反馈/电压/电流/温度）
        drawCurves(painter, plot);

        // 十字准线（鼠标在绘图区内时跟随）
        drawCrosshair(painter, plot);

        // 刻度文字（X/Y 统一 9pt Consolas，亮色）
        QFont axisFont = font();
        axisFont.setPointSize(9);
        axisFont.setFamily(QStringLiteral("Consolas"));
        painter.setFont(axisFont);
        painter.setPen(QColor(QStringLiteral("#AEBACD")));

        for (const qreal value : xTicks) {
            const qreal x = plot.left() + (value - xMin()) / xSpan * plot.width();
            painter.drawText(QRectF(x - 26, plot.bottom() + 2, 52, 14), Qt::AlignCenter,
                             formatTick(value, tickStepX));
        }

        QFont axisTitleFont = axisFont;
        axisTitleFont.setPointSize(8);
        painter.setFont(axisTitleFont);
        painter.drawText(QRectF(plot.left(), plot.bottom() + 17, plot.width(), 12),
                         Qt::AlignCenter, QStringLiteral("Time(ms)"));

        painter.setFont(axisFont);
        for (const qreal value : yTicks) {
            const qreal y = plot.bottom() - (value - yMin()) / ySpan * plot.height();
            painter.drawText(QRectF(0, y - 8, 42, 16), Qt::AlignRight | Qt::AlignVCenter,
                             formatTick(value, tickStepY));
        }

        // 左侧 Y 轴标签（放大并右移）
        QFont yLabelFont = font();
        yLabelFont.setPointSize(9);
        yLabelFont.setBold(true);
        painter.setFont(yLabelFont);
        painter.setPen(QColor(QStringLiteral("#AAB6C8")));
        painter.save();
        painter.translate(20, plot.center().y());
        painter.rotate(-90);
        painter.drawText(QRectF(-60, -14, 120, 12), Qt::AlignCenter,
                         QStringLiteral("位移"));
        painter.restore();

        // 左上角：实时读数（无背景框）
        QFont nameFont = font();
        nameFont.setPointSize(9);
        nameFont.setBold(true);
        // 通道名与实时数值合并为顶部状态条（见 drawCursorInfo），不再单独绘制

        // 右上角图例（5 条曲线，可右键控制显隐/颜色）
        const QRectF legend = legendRect(plot);
        painter.setPen(QPen(QColor(QStringLiteral("#3A4456")), 1));
        painter.setBrush(QColor(QStringLiteral("#1E2634")));
        painter.drawRoundedRect(legend, 3, 3);
        painter.setBrush(Qt::NoBrush);

        const QStringList legendTexts = curveNames();
        QFont legendFont = font();
        legendFont.setPointSize(9);
        painter.setFont(legendFont);
        qreal legendY = legend.top() + 14;
        for (int i = 0; i < legendTexts.size(); ++i) {
            const bool on = m_styles[i].visible;
            const QColor color = on ? m_styles[i].color : QColor(QStringLiteral("#4A5568"));
            painter.setPen(QPen(color, 2.5));
            painter.drawLine(QPointF(legend.left() + 8, legendY),
                             QPointF(legend.left() + 28, legendY));
            painter.setPen(on ? QColor(QStringLiteral("#D5DCE8"))
                              : QColor(QStringLiteral("#6B7688")));
            painter.drawText(QPointF(legend.left() + 34, legendY + 5), legendTexts.at(i));
            legendY += 18;
        }

        // 鼠标坐标信息（浮在最上层）
        drawCursorInfo(painter, plot);
    }

private:
    /*! 图例右键菜单：控制 5 条曲线显隐与颜色 */
    void showLegendMenu(const QPoint &globalPos);

    /*! 按像素列聚合绘制 5 条曲线（min/max，绘制量与窗口长度无关） */
    void drawCurves(QPainter &painter, const QRectF &plot);

    /*! 左上角坐标信息区（常驻：无鼠标时显示最新样本） */
    void drawCursorInfo(QPainter &painter, const QRectF &plot);

    /*! 鼠标十字辅助线（仅鼠标在绘图区内时绘制） */
    void drawCrosshair(QPainter &painter, const QRectF &plot);

    /*! 鼠标位置吸附到的采样点序号（-1 表示鼠标不在绘图区内）
     *
     * 按“帧头拍号 cmdTick”二分查找，而不是“时间÷周期猜序号”。
     * 串口丢帧时序号与拍号会脱钩，用序号猜会拾取到错位的点；
     * cmdTick 单调递增，二分查找在丢帧时依然准确。
     */
    qint64 cursorSampleTick() const
    {
        if (!m_cursorInside || m_cycleMs <= 0 || !m_series || m_series->isEmpty())
            return -1;

        const QRectF plot = plotRect();
        if (!plot.contains(m_cursorPos))
            return -1;

        const qreal x0 = xMin();
        const qreal x1 = xMax();
        if (x1 <= x0)
            return -1;

        /* 鼠标 X → 时间(ms) → 目标拍号 */
        const qreal rawMs = x0 + (m_cursorPos.x() - plot.left()) / plot.width() * (x1 - x0);
        const quint32 targetTick = quint32(qMax<qreal>(0.0, rawMs / qreal(m_cycleMs)));

        qint64 lo = m_series->oldest();
        qint64 hi = m_series->written() - 1;
        if (hi < lo)
            return -1;

        /* 二分找第一个 cmdTick >= targetTick 的样本 */
        while (lo < hi) {
            const qint64 mid = (lo + hi) / 2;
            if (m_series->cmdTickAt(mid) < targetTick)
                lo = mid + 1;
            else
                hi = mid;
        }

        /* 与左邻样本比一下哪个拍号更接近 */
        if (lo > m_series->oldest()
            && qAbs(qint64(m_series->cmdTickAt(lo)) - qint64(targetTick))
                   > qAbs(qint64(m_series->cmdTickAt(lo - 1)) - qint64(targetTick))) {
            --lo;
        }
        return lo;
    }

    /*! 鼠标移动：记录光标位置并重绘（拖动平移仍交给基类） */
    void mouseMoveEvent(QMouseEvent *event) override
    {
        m_cursorPos = event->position();
        m_cursorInside = true;
        ZoomablePlot::mouseMoveEvent(event);
        update();
    }

    /*! 鼠标离开：隐藏坐标信息区 */
    void leaveEvent(QEvent *event) override
    {
        m_cursorInside = false;
        update();
        ZoomablePlot::leaveEvent(event);
    }

    /*! 右键：图例区弹“显示/颜色”菜单，其余区域沿用缩放菜单 */
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const QRectF plot = plotRect();
        if (legendRect(plot).contains(event->pos())) {
            showLegendMenu(event->globalPos());
            event->accept();
            return;
        }
        ZoomablePlot::contextMenuEvent(event);
    }

    /*
        用户缩放后的处理：
        - “仅缩放 X 轴”：X 只改时间跨度并继续跟随，Y 保持自动（不影响）
        - “总体缩放”或“仅缩放 Y 轴”：关自动 Y，否则自动范围会每 33ms
          把用户调的 Y 改回去（表现为“Y 缩不动”）
    */
    void onUserZoom() override
    {
        const ZoomAxis axis = zoomAxis();
        if (axis != ZoomX)
            m_autoY = false;

        if (axis == ZoomX || axis == ZoomBoth) {
            /*
                以鼠标为中心缩放：必须暂停自动跟随，
                否则每 33ms 右端被拉回最新，缩放中心就被拉走了。
                双击通道可恢复跟随。
            */
            m_follow = false;
        }
    }

    /*! 用户拖拽平移：暂停时间轴跟随，Y 轴也改由拖动控制（否则自动 Y 会覆盖） */
    void onUserPan() override
    {
        m_follow = false;
        m_autoY = false;
    }

    /*
        拖拽结束：不再自动吸附最新（否则小幅拖动松手就被拉回，像是“拖不动”）。
        需要恢复滚动时双击通道即可；暂停期间通道名旁会有提示。
    */
    void onPanFinished() override {}

    /*
        右键“复原”：
        - 运行中：恢复跟随最新 + 自动 Y（波形继续滚动）
        - 已停止：整体展示（X = 0 ~ 最新时刻），Y 按全部数据自适应
    */
    void onResetRequested() override
    {
        const bool running = !isInteractionEnabled();   /* 运行中交互被锁 */

        m_autoY = true;
        m_follow = running;

        if (!running && m_series && !m_series->isEmpty()) {
            const qreal latestMs = qreal(m_series->latestCmdTick()) * m_cycleMs;
            setXRange(0.0, qMax(1.0, latestMs));
        }
        refreshFromSeries();
    }

    /*!
     * 双击：切换“单通道放大 / 均分显示”，并重置视图
     * - 运行中：跟随最新 + 自动 Y
     * - 已停止：整体展示（X = 0 ~ 最新时刻）
     */
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            const bool running = !isInteractionEnabled();

            m_autoY = true;
            m_follow = running;
            resetView();

            if (!running && m_series && !m_series->isEmpty()) {
                const qreal latestMs = qreal(m_series->latestCmdTick()) * m_cycleMs;
                setXRange(0.0, qMax(1.0, latestMs));
            }
            refreshFromSeries();

            if (m_doubleClickHandler)
                m_doubleClickHandler();
            event->accept();
            return;
        }
        ZoomablePlot::mouseDoubleClickEvent(event);
    }

    QString m_name;
    ChannelSeries *m_series = nullptr;
    int m_cycleMs = 5;
    bool m_follow = true;          // 默认跟随最新数据
    bool m_autoY = true;           // 默认按数据自动调整 Y 轴
    QPointF m_cursorPos;           // 光标位置（控件坐标）
    bool m_cursorInside = false;   // 光标是否在控件内
    std::function<void()> m_doubleClickHandler;   // 双击回调
    CurveStyle m_styles[5];        // 5 条曲线的显隐与颜色
    QVector<QPointF> m_points;     // 绘制缓冲，避免每帧分配
};

void CurveBox::showLegendMenu(const QPoint &globalPos)
{
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("chartMenu"));

    const QStringList names = curveNames();
    QAction *visibleActs[5] = {};
    for (int i = 0; i < 5; ++i) {
        visibleActs[i] = menu.addAction(names.at(i));
        visibleActs[i]->setCheckable(true);
        visibleActs[i]->setChecked(m_styles[i].visible);
    }

    menu.addSeparator();
    QMenu *colorMenu = menu.addMenu(QStringLiteral("设置颜色"));
    colorMenu->setObjectName(QStringLiteral("chartMenu"));
    QAction *colorActs[5] = {};
    for (int i = 0; i < 5; ++i)
        colorActs[i] = colorMenu->addAction(names.at(i) + QStringLiteral("…"));

    QAction *chosen = menu.exec(globalPos);
    if (!chosen)
        return;

    for (int i = 0; i < 5; ++i) {
        if (chosen == visibleActs[i]) {
            m_styles[i].visible = visibleActs[i]->isChecked();
            update();
            return;
        }
    }

    for (int i = 0; i < 5; ++i) {
        if (chosen == colorActs[i]) {
            const QColor picked = QColorDialog::getColor(
                m_styles[i].color, this, QStringLiteral("设置“%1”颜色").arg(names.at(i)));
            if (picked.isValid()) {
                m_styles[i].color = picked;
                update();
            }
            return;
        }
    }
}

void CurveBox::drawCurves(QPainter &painter, const QRectF &plot)
{
    if (!m_series || m_series->isEmpty() || m_cycleMs <= 0)
        return;

    const qreal x0 = xMin();
    const qreal x1 = xMax();
    if (x1 <= x0)
        return;

    const int cycle = m_cycleMs;
    const qreal width = plot.width();
    const qreal xSpan = x1 - x0;

    /* 时间(ms) -> 样本序号 */
    const qint64 t0 = qMax<qint64>(0, qint64(x0 / cycle));
    const qint64 t1 = qMin<qint64>(m_series->written() - 1, qint64(x1 / cycle) + 1);
    if (t1 < t0)
        return;

    const qint64 sampleCount = t1 - t0 + 1;
    const int cols = qMax(2, int(width));

    const qreal yLo = yMin();
    const qreal yHi = yMax();
    const qreal ySpan = (yHi - yLo) > 1e-9 ? (yHi - yLo) : 1.0;

    /* 毫秒时刻 -> 绘图 x 坐标（反馈曲线用真实毫秒时间轴） */
    const auto msToX = [&](qreal ms) {
        return plot.left() + (ms - x0) / xSpan * width;
    };
    /* 原始值(0.01 单位；温度 0.1℃) -> 绘图 y 坐标 */
    const auto valueToY = [&](int kind, qint16 raw) {
        const double scale = (kind == 4) ? 10.0 : 100.0;
        return plot.bottom() - (qreal(raw) / scale - yLo) / ySpan * plot.height();
    };

    /* 裁剪到绘图区：超出当前 Y 范围/窗口外的点不能画到框外 */
    painter.save();
    painter.setClipRect(plot.adjusted(0, 0, 0, 0));

    for (int v = 0; v < ChannelSeries::kValueCount; ++v) {
        if (!m_styles[v].visible)
            continue;

        m_points.clear();

        if (sampleCount <= cols) {
            /*
                样本比像素少（放大时）：逐点画折线，曲线才平滑；
                若仍按像素列聚合，相邻多列会取到同一样本，就成台阶了
            */
            m_points.reserve(int(sampleCount));
            quint32 lastFbMs = 0xFFFFFFFFU;   /* 反馈类：上次使用的应答时间戳 */
            for (qint64 t = t0; t <= t1; ++t) {
                qint16 vals[ChannelSeries::kValueCount];
                if (!m_series->sampleAt(t, vals))
                    continue;

                qreal xMs = 0.0;
                if (v == 0) {
                    /* 指令线：拍号 × 周期 */
                    xMs = qreal(m_series->cmdTickAt(t)) * cycle;
                } else {
                    /*
                        反馈类：有新应答 → 画在真实毫秒时刻（精确对齐）；
                        没有新应答（fbMs 未变）→ 按拍时间轴延续当前值，
                        避免设备暂停应答时反馈曲线“中断成一堆竖线”。
                    */
                    const quint32 ms = m_series->fbMsAt(t);
                    if (ms != lastFbMs) {
                        lastFbMs = ms;
                        xMs = qreal(ms);
                    } else {
                        xMs = qreal(m_series->cmdTickAt(t)) * cycle;
                    }
                }
                m_points.append(QPointF(msToX(xMs), valueToY(v, vals[v])));
            }
        } else {
            /* 样本比像素多：每列取 min/max，绘制量与窗口长度无关且不丢毛刺 */
            m_points.reserve(cols * 2);
            quint32 lastAggFbMs = 0xFFFFFFFFU;
            for (int px = 0; px < cols; ++px) {
                const qint64 a = t0 + (t1 - t0) * px / cols;
                qint64 b = t0 + (t1 - t0) * (px + 1) / cols;
                if (b <= a)
                    b = a + 1;

                qint16 lo = 0;
                qint16 hi = 0;
                if (!m_series->rangeMinMax(a, b, v, &lo, &hi))
                    continue;

                /* 同逐点路径：有新应答用真实毫秒，无新应答按拍时间轴延续 */
                const qint64 mid = (a + b) / 2;
                qreal xMs = 0.0;
                if (v == 0) {
                    xMs = qreal(m_series->cmdTickAt(mid)) * cycle;
                } else {
                    const quint32 ms = m_series->fbMsAt(mid);
                    if (ms != lastAggFbMs) {
                        lastAggFbMs = ms;
                        xMs = qreal(ms);
                    } else {
                        xMs = qreal(m_series->cmdTickAt(mid)) * cycle;
                    }
                }
                const qreal x = msToX(xMs);
                m_points.append(QPointF(x, valueToY(v, hi)));
                m_points.append(QPointF(x, valueToY(v, lo)));
            }
        }

        if (m_points.size() >= 2) {
            painter.setPen(QPen(m_styles[v].color, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawPolyline(m_points.constData(), int(m_points.size()));
        }
    }

    painter.restore();
}

void CurveBox::drawCursorInfo(QPainter &painter, const QRectF &plot)
{
    if (!m_series || m_cycleMs <= 0)
        return;

    /* 鼠标在绘图区内：吸附到最近的采样点；否则取最新样本；无数据时显示 0 与 -- */
    qreal tMs = 0.0;
    qint64 tick = cursorSampleTick();

    if (tick >= 0) {
        /* 时间用帧头拍号（丢帧时也不会有偏差） */
        tMs = qreal(m_series->cmdTickAt(tick)) * m_cycleMs;
    } else if (m_series->written() > 0) {
        tick = m_series->written() - 1;
        tMs = qreal(m_series->cmdTickAt(tick)) * m_cycleMs;
    }

    qint16 vals[ChannelSeries::kValueCount];
    const bool hasSample = m_series->sampleAt(tick, vals);

    const QString units[ChannelSeries::kValueCount] = {
        QStringLiteral("°"), QStringLiteral("°"), QStringLiteral("V"),
        QStringLiteral("A"), QStringLiteral("℃")
    };

    /* ---------- 顶部细状态条：位于绘图区上方，不遮挡曲线 ---------- */
    const QRectF bar(plot.left() + 2, plot.top() - 22,
                     qMax(10.0, plot.width() - 4), 18);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(30, 38, 52, 200));
    painter.drawRoundedRect(bar, 3, 3);
    painter.setBrush(Qt::NoBrush);

    QFont infoFont = font();
    infoFont.setPointSize(8);
    infoFont.setFamily(QStringLiteral("Consolas"));
    painter.setFont(infoFont);
    const QFontMetrics fm(infoFont);
    const qreal baseY = bar.center().y() + fm.ascent() / 2.0 - 1.0;

    painter.save();
    painter.setClipRect(bar.adjusted(0, 0, -2, 0));

    qreal x = bar.left() + 6;

    /* 通道名 */
    painter.setPen(QColor(QStringLiteral("#4EA8FF")));
    painter.drawText(QPointF(x, baseY), m_name);
    x += fm.horizontalAdvance(m_name) + 10;

    /* Time */
    const QString timeText = QStringLiteral("T=%1ms").arg(qRound(tMs));
    painter.setPen(QColor(QStringLiteral("#D5DCE8")));
    painter.drawText(QPointF(x, baseY), timeText);
    x += fm.horizontalAdvance(timeText) + 12;

    /* 5 个曲线值：小圆点 + 数值（颜色与曲线一致，隐藏的不显示） */
    for (int i = 0; i < ChannelSeries::kValueCount; ++i) {
        if (!m_styles[i].visible)
            continue;

        painter.setPen(Qt::NoPen);
        painter.setBrush(m_styles[i].color);
        painter.drawEllipse(QPointF(x + 3.0, baseY - 3.5), 2.5, 2.5);
        painter.setBrush(Qt::NoBrush);
        x += 9;

        const QString value = hasSample
                                  ? QString::number(qreal(vals[i]) / ((i == 4) ? 10.0 : 100.0),
                                                    'f', 3) + units[i]
                                  : QStringLiteral("--");
        painter.setPen(m_styles[i].color);
        painter.drawText(QPointF(x, baseY), value);
        x += fm.horizontalAdvance(value) + 10;
    }

    painter.restore();
}

void CurveBox::drawCrosshair(QPainter &painter, const QRectF &plot)
{
    const qint64 tick = cursorSampleTick();
    if (tick < 0)
        return;

    painter.save();
    painter.setClipRect(plot);

    /* 竖线吸附到最近的采样点（X 用帧头拍号，与曲线绘制一致），横线跟随鼠标 */
    const qreal x0 = xMin();
    const qreal x1 = xMax();
    const qreal sampleX = plot.left()
                          + (qreal(m_series->cmdTickAt(tick)) * m_cycleMs - x0) / (x1 - x0) * plot.width();

    painter.setPen(QPen(QColor(150, 175, 210, 160), 1, Qt::DashLine));
    painter.drawLine(QPointF(sampleX, plot.top()), QPointF(sampleX, plot.bottom()));
    painter.drawLine(QPointF(plot.left(), m_cursorPos.y()),
                     QPointF(plot.right(), m_cursorPos.y()));

    painter.restore();
}

void CurveBox::refreshFromSeries()
{
    /* 拖动过程中不做数据驱动刷新，避免定时器把视图改回去 */
    if (isDragging())
        return;

    if (!m_series || m_series->isEmpty()) {
        update();
        return;
    }

    const int cycle = m_cycleMs > 0 ? m_cycleMs : 5;
    const qreal latestMs = qreal(m_series->latestCmdTick()) * cycle;

    /* 跟随最新：保持当前时间跨度，把窗口右端移到最新点（允许出现负数时间区域） */
    if (m_follow) {
        qreal span = xMax() - xMin();
        if (span < qreal(cycle * 10))
            span = 1000.0;
    
        /*
            右端固定为“最新指令拍 + 1 拍余量”。
            不再用 fbMs 参与（两套时钟差会让右端每帧跳几 ms，看起来在抖）；
            1 拍余量足够容纳反馈毫秒戳的落点，不会把点裁掉。
        */
        const qreal right = latestMs + qreal(cycle);
        qreal left = right - span;
        if (right <= left)
            left = right - 1.0;
        setXRange(left, right);
    }

    /* 自动 Y 轴：按“位置类”曲线（设置角度/控制反馈）确定范围。
        电压/电流/温度量纲不同（尤其是温度异常值会把角度轴撑到几百），
        不参与自动缩放；用户若把两条位置线都隐藏，则退回按全部可见曲线。
    */
    if (m_autoY) {
        const qint64 t0 = qint64(xMin() / cycle);
        const qint64 t1 = qint64(xMax() / cycle) + 1;

        bool has = false;
        qreal lo = 0.0;
        qreal hi = 0.0;

        const auto consider = [&](int v) {
            qint16 rlo = 0;
            qint16 rhi = 0;
            if (!m_series->rangeMinMax(t0, t1, v, &rlo, &rhi))
                return;
            /* 原始值：位置/电压/电流为 0.01 单位，温度为 0.1℃ */
            const double scale = (v == 4) ? 10.0 : 100.0;
            const qreal vlo = qreal(rlo) / scale;
            const qreal vhi = qreal(rhi) / scale;
            if (!has) {
                lo = vlo;
                hi = vhi;
                has = true;
            } else {
                lo = qMin(lo, vlo);
                hi = qMax(hi, vhi);
            }
        };

        /* 优先只看位置类（Y 轴标签就是“位移”） */
        if (m_styles[0].visible)
            consider(0);
        if (m_styles[1].visible)
            consider(1);

        /* 两条位置线都被隐藏：退回全部可见曲线 */
        if (!has) {
            for (int v = 0; v < ChannelSeries::kValueCount; ++v) {
                if (m_styles[v].visible)
                    consider(v);
            }
        }

        if (has) {
            if (hi - lo < 0.1) {
                lo -= 0.1;
                hi += 0.1;
            }
            const qreal pad = (hi - lo) * 0.1;
            setYRange(lo - pad, hi + pad);
        }
    }

    update();
}

} // namespace

CommandPage::CommandPage(QWidget *parent)
    : QWidget(parent)
{
    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(10, 8, 0, 8);
    pageLayout->setSpacing(8);

    pageLayout->addWidget(buildToolbar());

    // 曲线区与左侧 Tab 联动：Tab1 -> 4 个曲线框，Tab2 -> 2 个曲线框
    m_curveStack = new QStackedWidget(this);
    m_curveStack->addWidget(buildCurveTable(0, 4));
    m_curveStack->addWidget(buildCurveTable(4, 2));

    // 顶部留出与 QGroupBox 标题相同的 14px，使左右两侧框顶对齐
    auto *curveWrap = new QWidget(this);
    auto *curveWrapLayout = new QVBoxLayout(curveWrap);
    curveWrapLayout->setContentsMargins(0, 14, 0, 0);
    curveWrapLayout->setSpacing(0);
    curveWrapLayout->addWidget(m_curveStack);

    auto *body = new QHBoxLayout;
    body->setSpacing(8);
    body->addWidget(buildControlPanel());
    body->addWidget(curveWrap, 1);

    pageLayout->addLayout(body, 1);

    /* 曲线刷新定时器：33ms 一次，把“数据写入”与“界面重绘”解耦 */
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setInterval(33);
    connect(m_refreshTimer, &QTimer::timeout, this, &CommandPage::updateCurves);

    /* 初始按“曲线数量 = 1”收缩参数组与曲线框 */
    applyChannelCount(1);
}

QWidget *CommandPage::buildToolbar()
{
    auto *bar = new QWidget(this);

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *startBtn = new QPushButton(QStringLiteral("开始测试"), bar);
    startBtn->setProperty("compact", true);
    startBtn->setProperty("type", "success");
    startBtn->setMinimumHeight(30);
    startBtn->setMinimumWidth(96);

    auto *stopBtn = new QPushButton(QStringLiteral("停止测试"), bar);
    stopBtn->setProperty("compact", true);
    stopBtn->setProperty("type", "danger");
    stopBtn->setMinimumHeight(30);
    stopBtn->setMinimumWidth(96);

    connect(startBtn, &QPushButton::clicked, this, &CommandPage::startRequested);
    connect(stopBtn, &QPushButton::clicked, this, &CommandPage::stopRequested);

    /* 保存按钮指针，运行中需要禁用“开始测试” */
    m_startBtn = startBtn;
    m_stopBtn = stopBtn;

    layout->addWidget(startBtn);
    layout->addWidget(stopBtn);
    layout->addStretch();

    return bar;
}

QWidget *CommandPage::buildControlPanel()
{
    auto *panel = new QWidget(this);
    panel->setFixedWidth(468);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    /* ---------------- 时序参数 ---------------- */
    auto *timeGroup = new QGroupBox(QStringLiteral("时序参数"), panel);
    timeGroup->setObjectName("timingGroup");
    auto *timeGrid = new QGridLayout(timeGroup);
    timeGrid->setContentsMargins(10, 12, 10, 6);
    timeGrid->setHorizontalSpacing(8);
    timeGrid->setVerticalSpacing(6);

    auto *intervalLabel = new QLabel(QStringLiteral("指令周期"), timeGroup);
    intervalLabel->setProperty("role", "caption");
    // 指令周期与协议保持一致，1 字节下发（1~255ms）
    auto *intervalSpin = makeSpinBox(1, 255, 5);
    intervalSpin->setSuffix(QStringLiteral(" ms"));
    intervalSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    intervalSpin->setProperty("noButtons", true);
    m_cycleSpin = intervalSpin;
    connect(intervalSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &CommandPage::parametersChanged);

    timeGrid->addWidget(intervalLabel, 0, 0);
    timeGrid->addWidget(intervalSpin, 0, 1);
    timeGrid->setColumnStretch(1, 1);

    /* ---------------- 通道设置 ---------------- */
    auto *channelGroup = new QGroupBox(QStringLiteral("通道设置"), panel);
    channelGroup->setObjectName("timingGroup");
    auto *channelGrid = new QGridLayout(channelGroup);
    channelGrid->setContentsMargins(10, 12, 10, 6);
    channelGrid->setHorizontalSpacing(8);
    channelGrid->setVerticalSpacing(6);

    auto *channelLabel = new QLabel(QStringLiteral("通道数量"), channelGroup);
    channelLabel->setProperty("role", "caption");

    m_channelCombo = new QComboBox(channelGroup);
    for (int n = 1; n <= ServoProto::kChannelCount; ++n)
        m_channelCombo->addItem(QString::number(n), n);
    m_channelCombo->setCurrentIndex(0);      /* 默认 1 通道 */
    connect(m_channelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
                if (!m_channelCombo)
                    return;
                applyChannelCount(m_channelCombo->itemData(index).toInt());
                emit parametersChanged();
            });

    channelGrid->addWidget(channelLabel, 0, 0);
    channelGrid->addWidget(m_channelCombo, 0, 1);
    channelGrid->setColumnStretch(1, 1);

    /* 两个框左右均分 */
    auto *topRow = new QHBoxLayout;
    topRow->setSpacing(8);
    topRow->addWidget(timeGroup, 1);
    topRow->addWidget(channelGroup, 1);
    layout->addLayout(topRow);

    /* ---------------- 电机参数 Tab ---------------- */
    auto *tabs = new QTabWidget(panel);
    m_tabs = tabs;

    // 内容装入滚动区：窗口缩小时不再压缩重叠，而是出滚动条
    const auto makeScrollable = [](QWidget *content) {
        auto *scroll = new QScrollArea;
        scroll->setWidget(content);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        return scroll;
    };

    tabs->addTab(makeScrollable(buildMotorTab(0, 4)), QStringLiteral("Tab 1"));
    tabs->addTab(makeScrollable(buildMotorTab(4, 2)), QStringLiteral("Tab 2"));
    layout->addWidget(tabs, 1);

    // 切换 Tab 时同步切换右侧曲线表；如果处于放大状态则先还原，避免跨组错位
    connect(tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (m_maximizedChannel >= 0)
            toggleChannelMaximize(m_maximizedChannel);
        if (m_curveStack)
            m_curveStack->setCurrentIndex(index);
    });

    return panel;
}

QWidget *CommandPage::buildMotorTab(int firstMotor, int motorCount)
{
    auto *container = new QWidget;

    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(5);

    // 通道组一律保持自然高度，不随窗口拉伸；底部用 stretch 把空白推下去
    for (int i = 0; i < motorCount; ++i) {
        auto *group = buildMotorGroup(firstMotor + i, container);
        m_channelGroups[firstMotor + i] = group;
        layout->addWidget(group, 0);
    }

    layout->addStretch();

    return container;
}

void CommandPage::applyChannelCount(int count)
{
    m_channelCount = qBound(1, count, ServoProto::kChannelCount);

    /* 1) 左侧参数组 */
    for (int i = 0; i < ServoProto::kChannelCount; ++i) {
        if (m_channelGroups[i])
            m_channelGroups[i]->setVisible(i < m_channelCount);
    }

    /* 2) Tab2 仅超过 4 通道时显示 */
    if (m_tabs) {
        m_tabs->setTabVisible(1, m_channelCount > 4);
        if (m_channelCount <= 4 && m_tabs->currentIndex() != 0)
            m_tabs->setCurrentIndex(0);
    }

    /* 3) 右侧曲线框 */
    m_maximizedChannel = -1;
    for (int i = 0; i < m_curveBoxes.size(); ++i)
        m_curveBoxes.at(i)->setVisible(i < m_channelCount);
}

QWidget *CommandPage::buildMotorGroup(int motorIndex, QWidget *parent)
{
    auto *group = new QGroupBox(kChannelNames.at(motorIndex), parent);
    group->setObjectName("motorGroup");
    /* 高度固定为内容高度：窗口拉高时不被拉伸，内部控件不分散 */
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    auto *grid = new QGridLayout(group);
    grid->setContentsMargins(10, 10, 10, 6);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(7);

    // 指令模式：下拉框（单点/阶梯/正弦/方波/扫频）
    auto *modeLabel = new QLabel(QStringLiteral("指令模式"), group);
    modeLabel->setProperty("role", "caption");
    auto *modeCombo = new QComboBox(group);
    modeCombo->addItems({QStringLiteral("单点"), QStringLiteral("阶梯"),
                         QStringLiteral("正弦"), QStringLiteral("方波"),
                         QStringLiteral("扫频")});
    modeCombo->setCurrentIndex(0);
    modeCombo->setMinimumHeight(26);

    // 四个数值栏：纯数字，无上下箭头
    const auto makePlainSpin = [group](double min, double max, double value) {
        auto *spin = makeDoubleSpinBox(min, max, value, 2);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setProperty("noButtons", true);
        spin->setMinimumHeight(26);
        return spin;
    };

    auto *angleLabel = new QLabel(QStringLiteral("位移"), group);
    angleLabel->setProperty("role", "caption");
    auto *angleSpin = makePlainSpin(-90, 90, 0);

    auto *freqLabel = new QLabel(QStringLiteral("频率"), group);
    freqLabel->setProperty("role", "caption");
    auto *freqSpin = makePlainSpin(0, 100, 0);

    auto *phaseLabel = new QLabel(QStringLiteral("周期"), group);
    phaseLabel->setProperty("role", "caption");
    auto *phaseSpin = makePlainSpin(-360, 360, 0);

    auto *posLabel = new QLabel(QStringLiteral("偏置"), group);
    posLabel->setProperty("role", "caption");
    auto *posSpin = makePlainSpin(-90, 90, 0);

    grid->addWidget(modeLabel, 0, 0);
    grid->addWidget(modeCombo, 0, 1, 1, 3);

    /* ---------- 参数区：随指令模式切换 ---------- */
    auto *paramStack = new QStackedWidget(group);

    // 页 0：波形参数（正弦/方波）
    auto *wavePage = new QWidget(paramStack);
    auto *waveGrid = new QGridLayout(wavePage);
    waveGrid->setContentsMargins(0, 0, 0, 0);
    waveGrid->setHorizontalSpacing(8);
    waveGrid->setVerticalSpacing(7);
    waveGrid->addWidget(angleLabel, 0, 0);
    waveGrid->addWidget(angleSpin, 0, 1);
    waveGrid->addWidget(freqLabel, 0, 2);
    waveGrid->addWidget(freqSpin, 0, 3);
    waveGrid->addWidget(phaseLabel, 1, 0);
    waveGrid->addWidget(phaseSpin, 1, 1);
    waveGrid->addWidget(posLabel, 1, 2);
    waveGrid->addWidget(posSpin, 1, 3);
    waveGrid->setColumnStretch(1, 1);
    waveGrid->setColumnStretch(3, 1);

    // 页 1：单点指令（单点指令按钮 + 目标输入框，运动时间输入框）
    auto *singlePage = new QWidget(paramStack);
    auto *singleLayout = new QVBoxLayout(singlePage);
    singleLayout->setContentsMargins(0, 0, 0, 0);
    singleLayout->setSpacing(7);

    auto *commandRow = new QHBoxLayout;
    commandRow->setSpacing(8);
    auto *commandLabel = new QLabel(QStringLiteral("单点指令"), singlePage);
    commandLabel->setProperty("role", "caption");
    commandLabel->setMinimumWidth(56);
    auto *commandValue = makePlainSpin(-90, 90, 0);
    commandRow->addWidget(commandLabel);
    commandRow->addWidget(commandValue, 1);

    auto *timeRow = new QHBoxLayout;
    timeRow->setSpacing(8);
    auto *motionTimeLabel = new QLabel(QStringLiteral("运动时间"), singlePage);
    motionTimeLabel->setProperty("role", "caption");
    motionTimeLabel->setMinimumWidth(56);
    auto *motionTimeSpin = makePlainSpin(0, 32, 0);
    timeRow->addWidget(motionTimeLabel);
    timeRow->addWidget(motionTimeSpin, 1);

    singleLayout->addLayout(commandRow);
    singleLayout->addLayout(timeRow);

    // 页 2：阶梯波参数（步进值 / 停留时长 / 最大值）
    auto *stepPage = new QWidget(paramStack);
    auto *stepGrid = new QGridLayout(stepPage);
    stepGrid->setContentsMargins(0, 0, 0, 0);
    stepGrid->setHorizontalSpacing(8);
    stepGrid->setVerticalSpacing(7);

    auto *stepLabel = new QLabel(QStringLiteral("步进值"), stepPage);
    stepLabel->setProperty("role", "caption");
    auto *stepSpin = makePlainSpin(-90, 90, 0);

    auto *stepMaxLabel = new QLabel(QStringLiteral("最大值"), stepPage);
    stepMaxLabel->setProperty("role", "caption");
    auto *stepMaxSpin = makePlainSpin(-90, 90, 0);

    auto *dwellLabel = new QLabel(QStringLiteral("停留时长"), stepPage);
    dwellLabel->setProperty("role", "caption");
    auto *dwellSpin = makePlainSpin(0, 32, 0);

    stepGrid->addWidget(stepLabel, 0, 0);
    stepGrid->addWidget(stepSpin, 0, 1);
    stepGrid->addWidget(stepMaxLabel, 0, 2);
    stepGrid->addWidget(stepMaxSpin, 0, 3);
    stepGrid->addWidget(dwellLabel, 1, 0);
    stepGrid->addWidget(dwellSpin, 1, 1, 1, 3);
    stepGrid->setColumnStretch(1, 1);
    stepGrid->setColumnStretch(3, 1);

    // 页 3：扫频参数（起始频率 / 最大频率 / 步进频率 / 幅值 / 偏置 / 周期）
    auto *sweepPage = new QWidget(paramStack);
    auto *sweepGrid = new QGridLayout(sweepPage);
    sweepGrid->setContentsMargins(0, 0, 0, 0);
    sweepGrid->setHorizontalSpacing(8);
    sweepGrid->setVerticalSpacing(7);

    auto *startFreqLabel = new QLabel(QStringLiteral("起始频率"), sweepPage);
    startFreqLabel->setProperty("role", "caption");
    auto *startFreqSpin = makePlainSpin(0, 1000, 0);

    auto *maxFreqLabel = new QLabel(QStringLiteral("最大频率"), sweepPage);
    maxFreqLabel->setProperty("role", "caption");
    auto *maxFreqSpin = makePlainSpin(0, 1000, 0);

    auto *stepFreqLabel = new QLabel(QStringLiteral("步进频率"), sweepPage);
    stepFreqLabel->setProperty("role", "caption");
    auto *stepFreqSpin = makePlainSpin(0, 1000, 0);

    auto *amplitudeLabel = new QLabel(QStringLiteral("幅值"), sweepPage);
    amplitudeLabel->setProperty("role", "caption");
    auto *amplitudeSpin = makePlainSpin(0, 90, 0);

    auto *offsetLabel = new QLabel(QStringLiteral("偏置"), sweepPage);
    offsetLabel->setProperty("role", "caption");
    auto *offsetSpin = makePlainSpin(-90, 90, 0);

    auto *sweepCycleLabel = new QLabel(QStringLiteral("周期"), sweepPage);
    sweepCycleLabel->setProperty("role", "caption");
    auto *sweepCycleSpin = makePlainSpin(0, 10000, 0);

    sweepGrid->addWidget(startFreqLabel, 0, 0);
    sweepGrid->addWidget(startFreqSpin, 0, 1);
    sweepGrid->addWidget(maxFreqLabel, 0, 2);
    sweepGrid->addWidget(maxFreqSpin, 0, 3);
    sweepGrid->addWidget(stepFreqLabel, 1, 0);
    sweepGrid->addWidget(stepFreqSpin, 1, 1);
    sweepGrid->addWidget(amplitudeLabel, 1, 2);
    sweepGrid->addWidget(amplitudeSpin, 1, 3);
    sweepGrid->addWidget(offsetLabel, 2, 0);
    sweepGrid->addWidget(offsetSpin, 2, 1);
    sweepGrid->addWidget(sweepCycleLabel, 2, 2);
    sweepGrid->addWidget(sweepCycleSpin, 2, 3);
    sweepGrid->setColumnStretch(1, 1);
    sweepGrid->setColumnStretch(3, 1);

    paramStack->addWidget(wavePage);
    paramStack->addWidget(singlePage);
    paramStack->addWidget(stepPage);
    paramStack->addWidget(sweepPage);

    grid->addWidget(paramStack, 1, 0, 1, 4);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    grid->setColumnStretch(3, 1);

    // 单点 -> 页 1，阶梯 -> 页 2，扫频 -> 页 3，正弦/方波 -> 页 0
    const auto pageForMode = [](int mode) {
        switch (mode) {
        case 0:
            return 1; // 单点
        case 1:
            return 2; // 阶梯
        case 4:
            return 3; // 扫频
        default:
            return 0; // 正弦 / 方波
        }
    };

    connect(modeCombo, &QComboBox::currentIndexChanged, group,
            [paramStack, pageForMode](int index) {
                paramStack->setCurrentIndex(pageForMode(index));
            });

    // 初始同步（setCurrentIndex 发生在 connect 之前，需手动对齐一次）
    paramStack->setCurrentIndex(pageForMode(modeCombo->currentIndex()));

    // 记录控件指针，供 configFrame() 采集参数
    ChannelControls &ctl = m_channels[motorIndex];
    ctl.mode = modeCombo;
    ctl.singlePos = commandValue;
    ctl.singleTime = motionTimeSpin;
    ctl.stepValue = stepSpin;
    ctl.stepDwell = dwellSpin;
    ctl.stepMax = stepMaxSpin;
    ctl.waveAmplitude = angleSpin;
    ctl.waveFreq = freqSpin;
    ctl.waveCycle = phaseSpin;
    ctl.waveOffset = posSpin;
    ctl.sweepStart = startFreqSpin;
    ctl.sweepMax = maxFreqSpin;
    ctl.sweepStep = stepFreqSpin;
    ctl.sweepAmp = amplitudeSpin;
    ctl.sweepOffset = offsetSpin;
    ctl.sweepCycle = sweepCycleSpin;

    // 任何参数或模式变化都意味着需要重新下发参数帧
    for (auto *spin : group->findChildren<QDoubleSpinBox *>()) {
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this, &CommandPage::parametersChanged);
    }
    connect(modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &CommandPage::parametersChanged);

    return group;
}

ServoProto::ConfigFrame CommandPage::configFrame() const
{
    ServoProto::ConfigFrame config;
    const int cycle = m_cycleSpin ? m_cycleSpin->value() : 5;
    config.cycleMs = static_cast<quint8>(qBound(1, cycle, 255));

    // 位移/幅值类按 0.01 量化，时间类按 1ms，计数类取整；超范围夹紧到 int16
    const auto toHundredths = [](const QDoubleSpinBox *spin) -> qint16 {
        if (!spin)
            return 0;
        return static_cast<qint16>(qBound(-327.68, spin->value(), 327.67) * 100.0);
    };
    const auto toWhole = [](const QDoubleSpinBox *spin) -> qint16 {
        if (!spin)
            return 0;
        return static_cast<qint16>(qBound(0.0, spin->value(), 32767.0));
    };

    for (int i = 0; i < ServoProto::kChannelCount; ++i) {
        ServoProto::ChannelParam &dst = config.channels[i];

        /*
            未启用的通道：用“阶梯 + 参数全 0”。
            阶梯时长为 0，下位机第一拍就标记完成，不会像单点那样持续运行、拖住整次测试
        */
        if (i >= m_channelCount) {
            dst.mode = ServoProto::Mode::Step;
            for (int k = 0; k < 8; ++k)
                dst.values[k] = 0;
            continue;
        }

        const ChannelControls &ctl = m_channels[i];
        dst.mode = static_cast<ServoProto::Mode>(ctl.mode ? ctl.mode->currentIndex() : 0);
        for (int k = 0; k < 8; ++k)
            dst.values[k] = 0;

        switch (dst.mode) {
        case ServoProto::Mode::Single:
            dst.values[0] = toHundredths(ctl.singlePos);
            /*
                运动时间：界面单位是“秒”，协议 P2 是“毫秒”（int16，最大 32767ms ≈ 32.7s）
                之前没换算，20s 被当成 20ms 下发，导致一点开始就结束
            */
            dst.values[1] = ctl.singleTime
                                ? static_cast<qint16>(qBound(0.0, ctl.singleTime->value() * 1000.0, 32767.0))
                                : 0;
            break;
        case ServoProto::Mode::Step:
            dst.values[0] = toHundredths(ctl.stepValue);
            /* 停留时长：界面单位是“秒”，协议 P2 是“毫秒” */
            dst.values[1] = ctl.stepDwell
                                ? static_cast<qint16>(qBound(0.0, ctl.stepDwell->value() * 1000.0, 32767.0))
                                : 0;
            dst.values[2] = toHundredths(ctl.stepMax);
            break;
        case ServoProto::Mode::Sine:
        case ServoProto::Mode::Square:
            dst.values[0] = toHundredths(ctl.waveAmplitude);
            dst.values[1] = toHundredths(ctl.waveFreq);
            dst.values[2] = toWhole(ctl.waveCycle);
            dst.values[3] = toHundredths(ctl.waveOffset);
            break;
        case ServoProto::Mode::Sweep:
            dst.values[0] = toHundredths(ctl.sweepStart);
            dst.values[1] = toHundredths(ctl.sweepMax);
            dst.values[2] = toHundredths(ctl.sweepStep);
            dst.values[3] = toHundredths(ctl.sweepAmp);
            dst.values[4] = toHundredths(ctl.sweepOffset);
            dst.values[5] = toWhole(ctl.sweepCycle);
            break;
        }
    }

    return config;
}

void CommandPage::beginRun(int cycleMs)
{
    m_cycleMs = cycleMs > 0 ? cycleMs : 5;

    /* 先只标记“等首帧”：真正清空放到收到第一帧上传数据时做，
       避免“点了开始但迟迟没数据”时先清空、界面突然全白 */
    m_awaitingFirst = true;

    for (QWidget *w : m_curveBoxes) {
        auto *box = static_cast<CurveBox *>(w);
        box->setCycleMs(m_cycleMs);
        box->setInteractionEnabled(false);   /* 运行中锁住缩放/拖拽/右键 */
    }

    m_refreshTimer->start();
}

void CommandPage::endRun()
{
    m_awaitingFirst = false;
    if (m_refreshTimer)
        m_refreshTimer->stop();

    /* 停止后自动整体展示（0 ~ 最新）：避免窗口停在拖动/缩放后的局部，看不到后半段数据 */
    for (QWidget *w : m_curveBoxes) {
        if (!w->isVisible())
            continue;
        auto *box = static_cast<CurveBox *>(w);
        box->setInteractionEnabled(true);
        box->showFullRange();
    }
}

void CommandPage::setStartEnabled(bool enabled)
{
    if (m_startBtn)
        m_startBtn->setEnabled(enabled);
}

void CommandPage::appendUploadFrame(const QByteArray &payload)
{
    const int perChannel = ServoProto::kUploadChannelBytes;      // 10
    if (payload.size() < ServoProto::kUploadPayloadSize)
        return;

    const uchar *base = reinterpret_cast<const uchar *>(payload.constData());

    /* 帧头 8 字节：指令拍号 cmdTick(u32) + 反馈毫秒时刻 fbMs(u32)，小端 */
    const quint32 cmdTick = quint32(base[0])
                            | (quint32(base[1]) << 8)
                            | (quint32(base[2]) << 16)
                            | (quint32(base[3]) << 24);
    const quint32 fbMs = quint32(base[4])
                         | (quint32(base[5]) << 8)
                         | (quint32(base[6]) << 16)
                         | (quint32(base[7]) << 24);

    /* 本次测试的首帧：先清掉上一轮的全部缓存与视图状态，从 0 重新画 */
    if (m_awaitingFirst) {
        m_awaitingFirst = false;
        for (int ch = 0; ch < ServoProto::kChannelCount; ++ch)
            m_series[ch].clear();
        for (QWidget *w : m_curveBoxes)
            static_cast<CurveBox *>(w)->resetForRun(m_cycleMs);
    }

    const uchar *frames = base + ServoProto::kUploadHeadBytes;
    for (int ch = 0; ch < ServoProto::kChannelCount; ++ch) {
        const uchar *p = frames + ch * perChannel;
        qint16 v[ChannelSeries::kValueCount];
        for (int k = 0; k < ChannelSeries::kValueCount; ++k) {
            v[k] = qint16(quint16(p[k * 2]) | (quint16(p[k * 2 + 1]) << 8));
        }
        m_series[ch].append(v, cmdTick, fbMs);
    }
}

void CommandPage::updateCurves()
{
    for (QWidget *w : m_curveBoxes) {
        if (w->isVisible())
            static_cast<CurveBox *>(w)->refreshFromSeries();
    }
}

void CommandPage::toggleChannelMaximize(int channel)
{
    /* 再次双击同一通道 → 还原为均分显示 */
    const bool restore = (m_maximizedChannel == channel);

    for (int i = 0; i < m_curveBoxes.size(); ++i) {
        const bool inRange = (i < m_channelCount);
        m_curveBoxes.at(i)->setVisible(inRange && (restore || i == channel));
    }

    m_maximizedChannel = restore ? -1 : channel;

    /* 尺寸变化后立即按当前数据重算一次（停止测试时定时器不在跑，不重算会停在旧范围） */
    for (QWidget *w : m_curveBoxes) {
        if (w->isVisible())
            static_cast<CurveBox *>(w)->refreshFromSeries();
    }
}

QWidget *CommandPage::buildCurveTable(int firstMotor, int motorCount)
{
    auto *container = new QWidget;

    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);

    for (int i = 0; i < motorCount; ++i)
    {
        const int channel = firstMotor + i;
        auto *box = new CurveBox(kChannelNames.at(channel),
                                 &m_series[channel], container);
        box->setCycleMs(m_cycleMs);
        box->setDoubleClickHandler([this, channel]() { toggleChannelMaximize(channel); });
        m_curveBoxes.append(box);
        layout->addWidget(box, 1);
    }

    return container;
}
