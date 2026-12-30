#include "pages/ReplayPage.h"

#include "widgets/CommonWidgets.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QStringConverter>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

namespace {

/*! 一条回放采样：时间 + 6 通道 × 5 条曲线（原始 0.01 单位） */
struct ReplaySample
{
    double t = 0.0;
    qint16 v[6][5] = {};
};

/*! 5 条物理量的默认颜色：与“指令配置”页完全一致 */
QColor defaultPhysicsColor(int kind)
{
    static const QColor colors[5] = {
        QColor(QStringLiteral("#E0E0E0")),   // 设置角度
        QColor(QStringLiteral("#FF5252")),   // 控制反馈
        QColor(QStringLiteral("#FFD54F")),   // 电压
        QColor(QStringLiteral("#4DD0E1")),   // 电流
        QColor(QStringLiteral("#BA68C8")),   // 温度
    };
    return (kind >= 0 && kind < 5) ? colors[kind] : QColor(Qt::white);
}

/*! 5 条物理量名称 */
QStringList physicsNames()
{
    return {QStringLiteral("设置角度"), QStringLiteral("控制反馈"),
            QStringLiteral("电压"), QStringLiteral("电流"), QStringLiteral("温度")};
}

/*! 线型按通道区分（颜色已经用来区分物理量了） */
Qt::PenStyle channelPenStyle(int ch)
{
    switch (ch) {
    case 0: return Qt::SolidLine;
    case 1: return Qt::DashLine;
    case 2: return Qt::DotLine;
    case 3: return Qt::DashDotLine;
    case 4: return Qt::DashDotDotLine;
    default: return Qt::SolidLine;
    }
}

/*! 毫秒 -> mm:ss */
QString formatDuration(double ms)
{
    const int totalSec = qMax(0, int(ms / 1000.0));
    return QStringLiteral("%1:%2")
        .arg(totalSec / 60, 2, 10, QLatin1Char('0'))
        .arg(totalSec % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

/*!
 * \brief 回放曲线控件
 *
 * 数据一次性加载（不回收到新数据），绘制按“样本密度”自动切换逐点/按列聚合，
 * 缩放、拖动、右键菜单由 ZoomablePlot 提供。
 */
class ReplayChart : public ZoomablePlot
{
public:
    explicit ReplayChart(QWidget *parent = nullptr)
        : ZoomablePlot(parent)
    {
        setMinimumHeight(320);
        setPlotMargins(46, 10, 10, 26);
        setDefaultRange(0.0, 1000.0, -10.0, 10.0);
        /* m_channelColors 默认无效：默认按物理量着色，与实时页一致 */
    }

    void setSamples(const QVector<ReplaySample> &samples)
    {
        m_samples = samples;
        m_autoY = true;          /* 新数据重新启用自动 Y */
        update();
    }

    void clearData()
    {
        m_samples.clear();
        update();
    }

    bool hasData() const { return !m_samples.isEmpty(); }
    double totalMs() const { return m_samples.isEmpty() ? 0.0 : m_samples.last().t; }

    void setChannelVisible(int ch, bool on)
    {
        if (ch < 0 || ch >= 6 || m_channelVisible[ch] == on)
            return;
        m_channelVisible[ch] = on;
        update();
    }

    /*! 图例矩形（绘制与右键命中共用） */
    QRectF legendRect(const QRectF &plot) const
    {
        return QRectF(plot.right() - 118, plot.top() + 6, 112, 100);
    }

    /*! 回放定位：窗口右端对齐到 positionMs（跨度保持） */
    void setPosition(double positionMs)
    {
        if (m_samples.isEmpty())
            return;

        const double span = qBound(1.0, xMax() - xMin(), qMax(1.0, totalMs()));
        const double right = qBound(span, positionMs, qMax(span, totalMs()));
        setXRange(right - span, right);
    }

    /*! 恢复原视图：X 覆盖全部数据，Y 由数据自适配 */
    void fitAll()
    {
        if (m_samples.isEmpty()) {
            setXRange(0.0, 1000.0);
            update();
            return;
        }
        setXRange(0.0, qMax(1.0, totalMs()));
        update();
    }

protected:
    /*! 用户缩放：只要不是“仅缩放 X 轴”，就关掉自动 Y（否则每帧被覆盖） */
    void onUserZoom() override
    {
        if (zoomAxis() != ZoomX)
            m_autoY = false;
    }

    /*! 右键“复原”：重新启用自动 Y 并立即重算 */
    void onResetRequested() override
    {
        m_autoY = true;
        update();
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

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.fillRect(rect(), QColor(QStringLiteral("#12161E")));

        const QRectF plot = plotRect();

        /* 有数据且自动 Y 开启时，按当前窗口确定 Y 范围 */
        if (!m_samples.isEmpty() && m_autoY)
            autoRangeY();

        const qreal xSpan = xMax() - xMin();
        const qreal ySpan = yMax() - yMin();
        const QList<qreal> xTicks = niceTicks(xMin(), xMax(), 10);
        const QList<qreal> yTicks = niceTicks(yMin(), yMax(), 6);
        const qreal stepX = xTicks.size() >= 2 ? xTicks.at(1) - xTicks.at(0) : xSpan / 10.0;
        const qreal stepY = yTicks.size() >= 2 ? yTicks.at(1) - yTicks.at(0) : ySpan / 6.0;

        /* 网格 */
        painter.setPen(QPen(QColor(QStringLiteral("#1E2634")), 1));
        for (const qreal value : xTicks) {
            const qreal x = plot.left() + (value - xMin()) / xSpan * plot.width();
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
        for (const qreal value : yTicks) {
            const qreal y = plot.bottom() - (value - yMin()) / ySpan * plot.height();
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }

        /* 坐标轴 */
        painter.setPen(QPen(QColor(QStringLiteral("#3A4456")), 1));
        painter.drawLine(plot.bottomLeft(), plot.bottomRight());
        painter.drawLine(plot.topLeft(), plot.bottomLeft());

        /* 曲线 */
        if (!m_samples.isEmpty())
            drawCurves(painter, plot);

        /* 刻度文字 */
        painter.setPen(QColor(QStringLiteral("#4E5A70")));
        QFont axisFont = font();
        axisFont.setPointSize(8);
        axisFont.setFamily(QStringLiteral("Consolas"));
        painter.setFont(axisFont);

        for (const qreal value : xTicks) {
            const qreal x = plot.left() + (value - xMin()) / xSpan * plot.width();
            painter.drawText(QRectF(x - 24, plot.bottom() + 4, 48, 14), Qt::AlignCenter,
                             formatTick(value, stepX));
        }
        for (const qreal value : yTicks) {
            const qreal y = plot.bottom() - (value - yMin()) / ySpan * plot.height();
            painter.drawText(QRectF(2, y - 8, leftMargin - 6, 16),
                             Qt::AlignRight | Qt::AlignVCenter,
                             formatTick(value, stepY));
        }

        /* 轴名 */
        painter.setPen(QColor(QStringLiteral("#5B687E")));
        painter.drawText(QRectF(plot.left(), plot.bottom() + 18, plot.width(), 14),
                         Qt::AlignCenter, QStringLiteral("Time(ms)"));

        /* 图例始终显示（未加载数据也能右键设置显隐/颜色） */
        drawLegend(painter, plot);

        /* 空数据提示 */
        if (m_samples.isEmpty()) {
            QFont titleFont = font();
            titleFont.setPointSize(15);
            painter.setFont(titleFont);
            painter.setPen(QColor(QStringLiteral("#5B687E")));
            painter.drawText(rect().adjusted(0, -30, 0, 0), Qt::AlignCenter,
                             QStringLiteral("加载原始数据后显示曲线"));

            QFont hintFont = font();
            hintFont.setPointSize(10);
            painter.setFont(hintFont);
            painter.setPen(QColor(QStringLiteral("#404A5C")));
            painter.drawText(rect().adjusted(0, 26, 0, 0), Qt::AlignCenter,
                             QStringLiteral("选择测试生成的 CSV 文件（DataFile 目录）"));
        }

        painter.setPen(QPen(QColor(QStringLiteral("#2A3444")), 1));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }

private:
    /*! 二分查找时间 t 对应的样本下标 */
    int indexAt(double t) const
    {
        const int n = m_samples.size();
        if (n == 0)
            return 0;
        if (t <= m_samples.first().t)
            return 0;
        if (t >= m_samples.last().t)
            return n - 1;

        int lo = 0;
        int hi = n - 1;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (m_samples.at(mid).t < t)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    }

    /*! 按当前窗口内的数据确定 Y 范围（变化不大时不调整，避免刻度抖动） */
    void autoRangeY()
    {
        const double x0 = xMin();
        const double x1 = xMax();
        if (x1 <= x0)
            return;

        const int i0 = indexAt(x0);
        const int i1 = indexAt(x1);
        if (i1 < i0)
            return;

        /* 抽样上限：大窗口下也只扫 2000 个点，保证每帧开销恒定 */
        const int count = i1 - i0 + 1;
        const int step = qMax(1, count / 2000);

        bool has = false;
        double gLo = 0.0;
        double gHi = 0.0;

        for (int ch = 0; ch < 6; ++ch) {
            if (!m_channelVisible[ch])
                continue;
            for (int kind = 0; kind < 5; ++kind) {
                if (!m_kindVisible[kind])
                    continue;
                /* 温度是 0.1℃ 单位，其余是 0.01 */
                const double scale = (kind == 4) ? 10.0 : 100.0;
                for (int i = i0; i <= i1; i += step) {
                    const double val = double(m_samples.at(i).v[ch][kind]) / scale;
                    if (!has) {
                        gLo = gHi = val;
                        has = true;
                    } else {
                        gLo = qMin(gLo, val);
                        gHi = qMax(gHi, val);
                    }
                }
            }
        }

        if (!has) {
            setYRange(-10.0, 10.0);
            return;
        }

        double lo = gLo;
        double hi = gHi;
        if (hi - lo < 0.1) {
            lo -= 0.1;
            hi += 0.1;
        }
        const double pad = (hi - lo) * 0.1;
        lo -= pad;
        hi += pad;

        /* 死区：新旧范围相差不多就不重设，防止 Y 轴跟着数据小幅抖动 */
        const double curSpan = yMax() - yMin();
        const bool close = (lo >= yMin() - curSpan * 0.1) && (hi <= yMax() + curSpan * 0.1)
                        && (lo <= yMin() + curSpan * 0.1) && (hi >= yMax() - curSpan * 0.1);
        if (!close)
            setYRange(lo, hi);
    }

    /*! 画曲线：样本比像素列少时逐点，多时按列 min/max */
    void drawCurves(QPainter &painter, const QRectF &plot)
    {
        const double x0 = xMin();
        const double x1 = xMax();
        if (x1 <= x0)
            return;

        const int n = m_samples.size();
        const int cols = qMax(2, int(plot.width()));
        const double yLo = yMin();
        const double yHi = yMax();
        const double ySpan = (yHi - yLo) > 1e-9 ? (yHi - yLo) : 1.0;
        const double xSpan = x1 - x0;

        const int i0 = indexAt(x0);
        const int i1 = indexAt(x1);
        const int count = i1 - i0 + 1;

        painter.save();
        painter.setClipRect(plot);
        painter.setBrush(Qt::NoBrush);

        for (int ch = 0; ch < 6; ++ch) {
            if (!m_channelVisible[ch])
                continue;

            /* kind 0..4：设置角度/控制反馈/电压/电流/温度，用线型区分 */
            for (int kind = 0; kind < 5; ++kind) {
                if (!m_kindVisible[kind])
                    continue;

                m_points.clear();

                if (count <= cols) {
                    m_points.reserve(count);
                    for (int i = i0; i <= i1; ++i) {
                        const ReplaySample &s = m_samples.at(i);
                        if (s.t < x0 || s.t > x1)
                            continue;
                        const qreal px = plot.left() + (s.t - x0) / xSpan * plot.width();
                        const double scale = (kind == 4) ? 10.0 : 100.0;
                        const qreal py = plot.bottom()
                                         - (double(s.v[ch][kind]) / scale - yLo) / ySpan * plot.height();
                        m_points.append(QPointF(px, py));
                    }
                } else {
                    m_points.reserve(cols * 2);
                    for (int c = 0; c < cols; ++c) {
                        const int a = i0 + (i1 - i0) * c / cols;
                        int b = i0 + (i1 - i0) * (c + 1) / cols;
                        if (b <= a)
                            b = a + 1;
                        if (b >= n)
                            b = n - 1;

                        qint16 lo = 32767;
                        qint16 hi = -32768;
                        for (int i = a; i <= b; ++i) {
                            const qint16 val = m_samples.at(i).v[ch][kind];
                            if (val < lo) lo = val;
                            if (val > hi) hi = val;
                        }
                        if (lo > hi)
                            continue;

                        const double tMid = m_samples.at((a + b) / 2).t;
                        const qreal px = plot.left() + (tMid - x0) / xSpan * plot.width();
                        const double vScale = (kind == 4) ? 10.0 : 100.0;
                        m_points.append(QPointF(px, plot.bottom()
                                                    - (double(hi) / vScale - yLo) / ySpan * plot.height()));
                        m_points.append(QPointF(px, plot.bottom()
                                                    - (double(lo) / vScale - yLo) / ySpan * plot.height()));
                    }
                }

                if (m_points.size() >= 2) {
                    /* 颜色：默认按物理量（与实时页一致）；通道被自定义时用覆盖色 */
                    const QColor color = m_channelColors[ch].isValid()
                                             ? m_channelColors[ch]
                                             : defaultPhysicsColor(kind);
                    QPen pen(color, ch == 5 ? 1.6 : 1.0);
                    pen.setStyle(channelPenStyle(ch));
                    painter.setPen(pen);
                    painter.drawPolyline(m_points.constData(), int(m_points.size()));
                }
            }
        }

        painter.restore();
    }

    /*! 右上角图例：5 条物理量（线型示例，可右键控制显隐/颜色） */
    void drawLegend(QPainter &painter, const QRectF &plot)
    {
        const QRectF legend = legendRect(plot);
        painter.setPen(QPen(QColor(QStringLiteral("#3A4456")), 1));
        painter.setBrush(QColor(30, 38, 52, 220));
        painter.drawRoundedRect(legend, 3, 3);
        painter.setBrush(Qt::NoBrush);

        const QStringList names = physicsNames();
        QFont legendFont = font();
        legendFont.setPointSize(9);
        painter.setFont(legendFont);

        qreal y = legend.top() + 14;
        for (int i = 0; i < 5; ++i) {
            const bool on = m_kindVisible[i];
            const QColor color = on ? defaultPhysicsColor(i) : QColor(QStringLiteral("#4A5568"));
            painter.setPen(QPen(color, 2.0));
            painter.drawLine(QPointF(legend.left() + 8, y), QPointF(legend.left() + 28, y));
            painter.setPen(on ? QColor(QStringLiteral("#D5DCE8"))
                              : QColor(QStringLiteral("#6B7688")));
            painter.drawText(QPointF(legend.left() + 34, y + 5), names.at(i));
            y += 18;
        }
    }

    /*! 图例右键菜单：控制 5 条物理量显隐 + 6 个通道颜色 */
    void showLegendMenu(const QPoint &globalPos)
    {
        QMenu menu(this);
        menu.setObjectName(QStringLiteral("chartMenu"));

        const QStringList names = physicsNames();
        QAction *kindActs[5] = {};
        for (int i = 0; i < 5; ++i) {
            kindActs[i] = menu.addAction(names.at(i));
            kindActs[i]->setCheckable(true);
            kindActs[i]->setChecked(m_kindVisible[i]);
        }

        menu.addSeparator();
        QMenu *colorMenu = menu.addMenu(QStringLiteral("通道颜色"));
        colorMenu->setObjectName(QStringLiteral("chartMenu"));
        QAction *colorActs[6] = {};
        for (int ch = 0; ch < 6; ++ch)
            colorActs[ch] = colorMenu->addAction(QStringLiteral("通道 %1…").arg(ch + 1));

        QAction *chosen = menu.exec(globalPos);
        if (!chosen)
            return;

        for (int i = 0; i < 5; ++i) {
            if (chosen == kindActs[i]) {
                m_kindVisible[i] = kindActs[i]->isChecked();
                update();
                return;
            }
        }

        for (int ch = 0; ch < 6; ++ch) {
            if (chosen == colorActs[ch]) {
                const QColor picked = QColorDialog::getColor(
                    m_channelColors[ch], this,
                    QStringLiteral("设置通道 %1 颜色").arg(ch + 1));
                if (picked.isValid()) {
                    m_channelColors[ch] = picked;
                    update();
                }
                return;
            }
        }
    }

    static constexpr int leftMargin = 46;

    QVector<ReplaySample> m_samples;
    bool m_channelVisible[6] = {true, false, false, false, false, false};
    bool m_kindVisible[5] = {true, true, true, true, true};   /* 默认 5 条全显示 */
    bool m_autoY = true;         /* 自动 Y：用户手动缩放后关闭 */
    QColor m_channelColors[6];   /* 默认无效 = 按物理量着色，可在右键菜单覆盖 */
    QVector<QPointF> m_points;
};

/* ======================= 页面 ======================= */

ReplayPage::ReplayPage(QWidget *parent)
    : QWidget(parent)
{
    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(24, 20, 24, 20);
    pageLayout->setSpacing(14);

    pageLayout->addWidget(createPageHeader(
        QStringLiteral("数据回放"),
        QStringLiteral("加载测试生成的 CSV 数据，回放 6 个通道的曲线")));

    pageLayout->addWidget(buildToolBar());

    auto *body = new QHBoxLayout;
    body->setSpacing(14);
    body->addWidget(buildPlotArea(), 1);
    body->addWidget(buildSidePanel(), 0);
    pageLayout->addLayout(body, 1);

    pageLayout->addWidget(buildPlaybackBar());

    m_playTimer = new QTimer(this);
    m_playTimer->setInterval(30);
    connect(m_playTimer, &QTimer::timeout, this, &ReplayPage::advancePlayback);
}

QWidget *ReplayPage::buildToolBar()
{
    auto *bar = new QFrame(this);
    bar->setObjectName("metricCard");

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(12);

    auto *fileCaption = new QLabel(QStringLiteral("数据文件"), bar);
    fileCaption->setProperty("role", "caption");

    m_filePath = new QLineEdit(bar);
    m_filePath->setReadOnly(true);
    m_filePath->setPlaceholderText(QStringLiteral("未选择文件"));
    m_filePath->setMinimumWidth(200);
    m_filePath->setMaximumWidth(320);

    auto *browseBtn = new QPushButton(QStringLiteral("浏览"), bar);
    connect(browseBtn, &QPushButton::clicked, this, &ReplayPage::browseFile);

    layout->addWidget(fileCaption);
    layout->addWidget(m_filePath);
    layout->addWidget(browseBtn);
    layout->addSpacing(14);

    auto *channelCaption = new QLabel(QStringLiteral("曲线通道"), bar);
    channelCaption->setProperty("role", "caption");
    layout->addWidget(channelCaption);

    for (int ch = 0; ch < 6; ++ch) {
        auto *box = new QCheckBox(QStringLiteral("通道 %1").arg(ch + 1), bar);
        box->setChecked(ch == 0);
        box->setStyleSheet(QStringLiteral("font-size:12px;"));
        m_channelBoxes[ch] = box;
        layout->addWidget(box);

        connect(box, &QCheckBox::toggled, this, [this, ch](bool on) {
            if (m_chart)
                m_chart->setChannelVisible(ch, on);
        });
    }

    layout->addStretch();

    auto *clearBtn = new QPushButton(QStringLiteral("数据清空"), bar);
    clearBtn->setProperty("type", "ghost");
    connect(clearBtn, &QPushButton::clicked, this, &ReplayPage::clearData);
    layout->addWidget(clearBtn);

    return bar;
}

QWidget *ReplayPage::buildPlotArea()
{
    auto *group = new QGroupBox(QStringLiteral("曲线显示"), this);

    auto *layout = new QVBoxLayout(group);
    layout->setContentsMargins(12, 16, 12, 12);

    m_chart = new ReplayChart(group);
    layout->addWidget(m_chart, 1);

    return group;
}

QWidget *ReplayPage::buildSidePanel()
{
    auto *container = new QWidget(this);
    container->setFixedWidth(300);

    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *actionGroup = new QGroupBox(QStringLiteral("判读操作"), container);
    auto *actionLayout = new QVBoxLayout(actionGroup);
    actionLayout->setContentsMargins(18, 16, 18, 16);
    actionLayout->setSpacing(10);

    auto *reportBtn = new QPushButton(QStringLiteral("生成报告"), actionGroup);
    reportBtn->setProperty("type", "primary");
    reportBtn->setMinimumHeight(40);
    actionLayout->addWidget(reportBtn);

    auto *hint = new QLabel(
        QStringLiteral("根据回放数据生成测试报告（后续实现）"), actionGroup);
    hint->setProperty("role", "hint");
    hint->setWordWrap(true);
    actionLayout->addWidget(hint);

    layout->addWidget(actionGroup);
    layout->addStretch();

    return container;
}

QWidget *ReplayPage::buildPlaybackBar()
{
    auto *bar = new QFrame(this);
    bar->setObjectName("metricCard");

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(16, 10, 16, 10);
    layout->setSpacing(14);

    m_playBtn = new QPushButton(QStringLiteral("播放"), bar);
    m_playBtn->setProperty("type", "ghost");
    connect(m_playBtn, &QPushButton::clicked, this, &ReplayPage::togglePlay);

    auto *stopBtn = new QPushButton(QStringLiteral("停止回放"), bar);
    stopBtn->setProperty("type", "ghost");
    connect(stopBtn, &QPushButton::clicked, this, &ReplayPage::stopPlayback);

    m_slider = new QSlider(Qt::Horizontal, bar);
    m_slider->setRange(0, 1000);
    m_slider->setValue(0);
    connect(m_slider, &QSlider::valueChanged, this, &ReplayPage::applySliderPosition);

    m_timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), bar);
    m_timeLabel->setProperty("role", "value");

    layout->addWidget(m_playBtn);
    layout->addWidget(stopBtn);
    layout->addWidget(m_slider, 1);
    layout->addWidget(m_timeLabel);

    return bar;
}

void ReplayPage::browseFile()
{
    /* 默认打开程序目录下的 DataFile（测试数据就在那里） */
    QString defaultDir = QCoreApplication::applicationDirPath() + QStringLiteral("/DataFile");
    if (!QDir(defaultDir).exists())
        defaultDir = QCoreApplication::applicationDirPath();

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择回放数据"), defaultDir,
        QStringLiteral("CSV 数据 (*.csv);;所有文件 (*.*)"));
    if (path.isEmpty())
        return;

    if (!loadFile(path)) {
        QMessageBox::warning(this, QStringLiteral("加载失败"),
                             QStringLiteral("无法解析该文件，请确认是测试生成的 CSV"));
    }
}

bool ReplayPage::loadFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);

    QVector<ReplaySample> samples;
    bool headerSeen = false;

    while (!stream.atEnd()) {
        QString line = stream.readLine();
        if (line.trimmed().isEmpty())
            continue;

        /* 注释行：参数信息，回放暂时不用，跳过 */
        if (line.startsWith(QLatin1Char('#')))
            continue;

        /* 第一条非注释行是表头 */
        if (!headerSeen) {
            headerSeen = true;
            continue;
        }

        const QStringList cols = line.split(QLatin1Char(','));
        if (cols.size() < 1 + 6 * 5)
            continue;

        ReplaySample sample;
        sample.t = cols.at(0).toDouble();
        bool ok = true;
        for (int ch = 0; ch < 6 && ok; ++ch) {
            for (int k = 0; k < 5; ++k) {
                const double value = cols.at(1 + ch * 5 + k).toDouble(&ok);
                if (!ok)
                    break;
                sample.v[ch][k] = qint16(qRound(value * 100.0));
            }
        }
        if (ok)
            samples.append(sample);
    }

    if (samples.isEmpty())
        return false;

    m_filePath->setText(path);
    m_chart->setSamples(samples);
    m_totalMs = m_chart->totalMs();
    m_windowSpan = qMin(2000.0, qMax(100.0, m_totalMs));
    m_positionMs = m_totalMs;

    m_chart->fitAll();

    m_slider->blockSignals(true);
    m_slider->setRange(0, qMax(1, int(m_totalMs)));
    m_slider->setValue(int(m_positionMs));
    m_slider->blockSignals(false);

    updateTimeLabel();
    return true;
}

void ReplayPage::clearData()
{
    stopPlayback();
    m_chart->clearData();
    m_filePath->clear();
    m_totalMs = 0.0;
    m_positionMs = 0.0;
    m_slider->blockSignals(true);
    m_slider->setRange(0, 1000);
    m_slider->setValue(0);
    m_slider->blockSignals(false);
    updateTimeLabel();
}

void ReplayPage::togglePlay()
{
    if (!m_chart || !m_chart->hasData())
        return;

    if (m_playTimer->isActive()) {
        m_playTimer->stop();
        m_playBtn->setText(QStringLiteral("播放"));
        return;
    }

    /*
        当前若是“全程总览”视图（跨度接近总时长），先切回播放窗口（默认 1 秒）
        并从开头开始，否则点播放看不出推进效果
    */
    const double curSpan = m_chart->xMax() - m_chart->xMin();
    if (curSpan >= m_totalMs * 0.9 || m_positionMs >= m_totalMs - 1.0) {
        m_windowSpan = qBound(50.0, 1000.0, qMax(50.0, m_totalMs));
        m_positionMs = m_windowSpan;
        applyPosition();
        updateTimeLabel();
    }

    m_playBtn->setText(QStringLiteral("暂停"));
    m_playTimer->start();
}

void ReplayPage::stopPlayback()
{
    if (m_playTimer)
        m_playTimer->stop();
    if (m_playBtn)
        m_playBtn->setText(QStringLiteral("播放"));
}

void ReplayPage::advancePlayback()
{
    if (!m_chart || !m_chart->hasData())
        return;

    /* 1:1 实时速度推进（定时器 30ms） */
    m_positionMs = qMin(m_totalMs, m_positionMs + m_playTimer->interval());
    applyPosition();

    m_slider->blockSignals(true);
    m_slider->setValue(int(m_positionMs));
    m_slider->blockSignals(false);

    updateTimeLabel();

    if (m_positionMs >= m_totalMs)
        stopPlayback();
}

void ReplayPage::applySliderPosition(int value)
{
    if (!m_chart || !m_chart->hasData())
        return;

    m_positionMs = qBound(0.0, double(value), m_totalMs);
    applyPosition();
    updateTimeLabel();
}

/*! 根据当前跨度与位置设置 X 窗口 */
void ReplayPage::applyPosition()
{
    if (!m_chart || !m_chart->hasData())
        return;

    const double span = qBound(10.0, m_windowSpan, qMax(10.0, m_totalMs));
    const double right = qBound(span, m_positionMs, qMax(span, m_totalMs));
    m_chart->setXRange(right - span, right);
}

void ReplayPage::updateTimeLabel()
{
    if (!m_timeLabel)
        return;
    m_timeLabel->setText(QStringLiteral("%1 / %2")
                             .arg(formatDuration(m_positionMs), formatDuration(m_totalMs)));
}
