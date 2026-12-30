#ifndef PARAMETERPAGE_H
#define PARAMETERPAGE_H

#include <QByteArray>
#include <QWidget>

class QDoubleSpinBox;
class QLineEdit;
class QPushButton;
class QRadioButton;

/*!
 * \brief 参数装订页
 *
 * 上：基础参数（待开发）
 * 下：FOC 参数（电流环 / 速度环 / 位置环的 KP/KI/KD 读写、环路设置、使能、相位对齐等）
 */
class ParameterPage : public QWidget
{
    Q_OBJECT
public:
    explicit ParameterPage(QWidget *parent = nullptr);

    /* ---- 中位机回读回填 ---- */
    void applyPiParam(int loop, qint32 kp, qint32 ki, qint32 kd);
    void applyRotorPos(qint32 pos);

signals:
    /*! 参数装订命令帧，由 MainWindow 通过串口发出 */
    void tuneRequested(const QByteArray &frame);

private:
    QWidget *buildBasicGroup();
    QWidget *buildFocGroup();
    QWidget *buildPiGroup();          /* PI 控制参数（KP/KI/KD 读写） */
    QWidget *buildLoopGroup();        /* 控制环路设置（三选一） */
    QWidget *buildEnableGroup();      /* 使能控制（使能/失能） */
    QWidget *buildRotorGroup();       /* 转子定位（相位对齐/获取转子位置） */
    QDoubleSpinBox *makeSpin(QWidget *parent);

    /*! 按环路号取对应的 KP/KI/KD 输入框 */
    QDoubleSpinBox *spinFor(int loop, int which) const;

    QDoubleSpinBox *m_curKp = nullptr;
    QDoubleSpinBox *m_curKi = nullptr;
    QDoubleSpinBox *m_spdKp = nullptr;
    QDoubleSpinBox *m_spdKi = nullptr;
    QDoubleSpinBox *m_posKp = nullptr;
    QDoubleSpinBox *m_posKi = nullptr;
    QDoubleSpinBox *m_posKd = nullptr;

    /*! 各环路的“写入”按钮（下标 = 协议环路号 0 位置/1 速度/2 电流）
        未读取过参数前禁用，避免把参数写成 0 */
    QPushButton *m_writeBtns[3] = {};

    QRadioButton *m_loopPos = nullptr;
    QRadioButton *m_loopSpd = nullptr;
    QRadioButton *m_loopCur = nullptr;

    QPushButton *m_enableBtn = nullptr;
    QPushButton *m_disableBtn = nullptr;
    QPushButton *m_alignBtn = nullptr;      /* 转子定位（原相位对齐） */
    QPushButton *m_rotorBtn = nullptr;      /* 获取转子位置 */
    QLineEdit *m_rotorPosView = nullptr;    /* 转子位置显示框 */
};

#endif // PARAMETERPAGE_H
