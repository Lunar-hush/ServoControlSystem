#ifndef COMMONWIDGETS_H
#define COMMONWIDGETS_H

#include <QFrame>
#include <QLabel>
#include <QList>
#include <QWidget>

class QDoubleSpinBox;
class QSpinBox;
class QComboBox;
class QWheelEvent;
class QMouseEvent;
class QContextMenuEvent;

/*!
 * \brief 圆形状态指示灯
 * 通过动态属性 led + status 驱动 QSS 渐变，status 取 normal/alarm/warn/off
 */
class LedIndicator : public QLabel
{
    Q_OBJECT
public:
    explicit LedIndicator(QWidget *parent = nullptr);

    void setStatus(const QString &status);

private:
    void applyStyle();
};

/*!
 * \brief 实时监控数值卡片：名称 + 大号绿色数值 + 单位
 */
class MetricCard : public QFrame
{
    Q_OBJECT
public:
    explicit MetricCard(const QString &name, const QString &unit, QWidget *parent = nullptr);

    void setValue(const QString &value);
    void setValueColor(const QString &color);

private:
    QLabel *m_valueLabel = nullptr;
    QLabel *m_unitLabel = nullptr;
};

/*!
 * \brief 页面标题条：标题 + 副标题说明
 */
QWidget *createPageHeader(const QString &title, const QString &subtitle);

/*! 1px 水平分隔线 */
QFrame *createHLine();

/*! 带说明文字的字段行：label + editor + 可选单位 */
QWidget *createFieldRow(const QString &label, QWidget *editor,
                        const QString &unit = QString(), int labelWidth = 96);

/*! 便捷构造：整数输入框 */
QSpinBox *makeSpinBox(int min, int max, int value, const QString &suffix = QString());

/*! 便捷构造：浮点输入框 */
QDoubleSpinBox *makeDoubleSpinBox(double min, double max, double value,
                                  int decimals = 2, const QString &suffix = QString());

/*! 便捷构造：下拉框 */
QComboBox *makeComboBox(const QStringList &items, const QString &current = QString());

/*!
 * \brief 可缩放的曲线控件基类
 *
 * 统一管理视图范围与交互：
 *   - 鼠标滚轮以光标位置为中心缩放；
 *   - 右键菜单选择“总体缩放 / 仅缩放 X 轴 / 仅缩放 Y 轴”，或恢复默认视图；
 *   - 左键双击直接恢复默认视图。
 * 派生类只需在 paintEvent 中按 xMin()~xMax()、yMin()~yMax() 绘制并自行画曲线。
 */
class ZoomablePlot : public QWidget
{
public:
    /*! 缩放作用的坐标轴，顺序与右键菜单项一致 */
    enum ZoomAxis { ZoomBoth, ZoomX, ZoomY };

    explicit ZoomablePlot(QWidget *parent = nullptr);

    /*! 绘图区边距（左/上/右/下），用于计算光标位置对应的数据坐标 */
    void setPlotMargins(int left, int top, int right, int bottom);
    QRectF plotRect() const;

    /*! 设定默认视图范围，同时重置为当前视图 */
    void setDefaultRange(qreal xMin, qreal xMax, qreal yMin, qreal yMax);
    void resetView();

    qreal xMin() const { return m_xMin; }
    qreal xMax() const { return m_xMax; }
    qreal yMin() const { return m_yMin; }
    qreal yMax() const { return m_yMax; }

    ZoomAxis zoomAxis() const { return m_axis; }
    void setZoomAxis(ZoomAxis axis) { m_axis = axis; }

    /*! 设定视图范围（数据刷新时用：跟随最新/自动 Y 轴） */
    void setXRange(qreal xMin, qreal xMax);
    void setYRange(qreal yMin, qreal yMax);

    /*! 设定 X 轴最小允许值（时间轴传 0，避免出现负时间） */
    void setMinX(qreal minX);

    /*! 设定 X 轴最大跨度（0 表示不限制）；超出时保持右端内缩，防止一次画过多数据 */
    void setMaxSpanX(qreal maxSpan);

    /*! 是否正在拖拽平移（派生类可据此暂停数据驱动刷新） */
    bool isDragging() const { return m_dragging; }

    /*!
     * 交互开关：为 false 时忽略滚轮缩放、拖拽平移和右键菜单
     * （测试运行中锁住视图，只保留跟随最新 + 自动 Y）
     */
    void setInteractionEnabled(bool enabled) { m_interactive = enabled; }
    bool isInteractionEnabled() const { return m_interactive; }

    /*! 依据刻度间隔自动选择小数位并消除尾零，用于坐标文字 */
    static QString formatTick(qreal value, qreal step);

    /*! 在当前范围内取整刻度值（1/2/2.5/5 × 10^n），使缩放后坐标仍是整齐数字 */
    static QList<qreal> niceTicks(qreal min, qreal max, int targetCount);

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

    /*! 用户主动缩放（滚轮/右键）后的回调，派生类可据此退出“跟随最新” */
    virtual void onUserZoom() {}

    /*! 用户拖拽平移后的回调，派生类可据此退出“跟随最新” */
    virtual void onUserPan() {}

    /*! 拖拽结束（松开鼠标）后的回调，派生类可据此决定是否恢复跟随 */
    virtual void onPanFinished() {}

    /*! “复原”后的回调，派生类可在此恢复跟随/自动 Y 并重算 */
    virtual void onResetRequested() {}

private:
    void zoomAt(const QPointF &pos, qreal factor);

    /*! 保存当前曲线为 PNG（右键菜单用） */
    void saveChartImage();

    /*! X 轴左边界夹紧（保证不出现小于 minX 的时间） */
    void clampX();

    bool m_minXEnabled = false;
    qreal m_minX = 0.0;
    qreal m_maxSpanX = 0.0;        // >0 时限制 X 轴最大跨度

    bool m_dragging = false;
    bool m_dragMoved = false;
    bool m_interactive = true;     // false：运行中锁住缩放/拖拽/右键
    QPointF m_dragPos;
    qreal m_dragXMin = 0.0;
    qreal m_dragXMax = 0.0;
    qreal m_dragYMin = 0.0;
    qreal m_dragYMax = 0.0;

    qreal m_xMin = 0.0;
    qreal m_xMax = 1000.0;
    qreal m_yMin = 0.0;
    qreal m_yMax = 0.8;

    qreal m_defXMin = 0.0;
    qreal m_defXMax = 1000.0;
    qreal m_defYMin = 0.0;
    qreal m_defYMax = 0.8;

    ZoomAxis m_axis = ZoomBoth;

    int m_left = 46;
    int m_top = 10;
    int m_right = 14;
    int m_bottom = 36;
};

#endif // COMMONWIDGETS_H
