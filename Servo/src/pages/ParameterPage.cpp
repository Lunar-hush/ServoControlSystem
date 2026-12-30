#include "pages/ParameterPage.h"

#include "protocol/ServoProtocol.h"
#include "widgets/CommonWidgets.h"

#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

ParameterPage::ParameterPage(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(14);

    layout->addWidget(createPageHeader(
        QStringLiteral("参数装订"),
        QStringLiteral("读取与装订伺服控制器基础参数及 FOC 控制参数")));

    layout->addWidget(buildBasicGroup());
    layout->addWidget(buildFocGroup());
    layout->addStretch();
}

/* ---------------------------- 基础参数（待开发） ---------------------------- */

QWidget *ParameterPage::buildBasicGroup()
{
    auto *group = new QGroupBox(QStringLiteral("基础参数"), this);
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    auto *layout = new QVBoxLayout(group);
    layout->setContentsMargins(16, 16, 16, 16);

    auto *hint = new QLabel(QStringLiteral("功能待开发"), group);
    hint->setAlignment(Qt::AlignCenter);
    hint->setStyleSheet(QStringLiteral("color:#5B687E; font-size:18px; background:transparent;"));
    hint->setMinimumHeight(90);

    layout->addWidget(hint);
    return group;
}

/* ---------------------------- FOC 参数（外层容器） ---------------------------- */

QWidget *ParameterPage::buildFocGroup()
{
    auto *group = new QGroupBox(QStringLiteral("FOC 参数"), this);
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    auto *layout = new QVBoxLayout(group);
    layout->setContentsMargins(12, 16, 12, 12);
    layout->setSpacing(10);

    layout->addWidget(buildPiGroup());

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setSpacing(10);
    bottomRow->addWidget(buildLoopGroup(), 1);
    bottomRow->addWidget(buildEnableGroup(), 0);
    bottomRow->addWidget(buildRotorGroup(), 0);
    layout->addLayout(bottomRow);

    return group;
}

/* ---------------------------- PI 控制参数 ---------------------------- */

QWidget *ParameterPage::buildPiGroup()
{
    auto *group = new QGroupBox(QStringLiteral("PI 控制参数"), this);
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    auto *grid = new QGridLayout(group);
    grid->setContentsMargins(14, 14, 14, 10);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(10);

    const auto makeCaption = [group](const QString &text) {
        auto *label = new QLabel(text, group);
        label->setProperty("role", "caption");
        label->setMinimumWidth(52);
        return label;
    };

    struct LoopRow
    {
        QString name;
        quint8 loopId;            /* 协议环路号：0 位置 / 1 速度 / 2 电流 */
        QDoubleSpinBox **kp;
        QDoubleSpinBox **ki;
        QDoubleSpinBox **kd;      /* 位置环才有，其它为 nullptr */
    };

    const LoopRow rows[3] = {
        {QStringLiteral("电流环"), 2, &m_curKp, &m_curKi, nullptr},
        {QStringLiteral("速度环"), 1, &m_spdKp, &m_spdKi, nullptr},
        {QStringLiteral("位置环"), 0, &m_posKp, &m_posKi, &m_posKd},
    };

    for (int row = 0; row < 3; ++row) {
        const LoopRow &r = rows[row];

        grid->addWidget(makeCaption(r.name), row, 0);

        grid->addWidget(makeCaption(QStringLiteral("KP")), row, 1);
        *r.kp = makeSpin(group);
        grid->addWidget(*r.kp, row, 2);

        grid->addWidget(makeCaption(QStringLiteral("KI")), row, 3);
        *r.ki = makeSpin(group);
        grid->addWidget(*r.ki, row, 4);

        if (r.kd != nullptr) {
            grid->addWidget(makeCaption(QStringLiteral("KD")), row, 5);
            *r.kd = makeSpin(group);
            grid->addWidget(*r.kd, row, 6);
        } else {
            /* 电流/速度环没有 KD：占位保持列对齐 */
            grid->addWidget(new QWidget(group), row, 5);
            grid->addWidget(new QWidget(group), row, 6);
        }

        const QString loopName = r.name;
        const quint8 loopId = r.loopId;
        QDoubleSpinBox *kpSpin = *r.kp;
        QDoubleSpinBox *kiSpin = *r.ki;
        QDoubleSpinBox *kdSpin = (r.kd != nullptr) ? *r.kd : nullptr;   /* 电流/速度环没有 KD */

        auto *readBtn = new QPushButton(QStringLiteral("读取"), group);
        auto *writeBtn = new QPushButton(QStringLiteral("写入"), group);
        readBtn->setMinimumWidth(60);
        writeBtn->setMinimumWidth(60);

        /* 未读取过参数前禁用“写入”：避免界面全 0 时误写成 0 */
        writeBtn->setEnabled(false);
        if (loopId < 3U)
        {
            m_writeBtns[loopId] = writeBtn;
        }

        /* 读取：下发 0x03/0x01，回读数据由 MainWindow 转回 applyPiParam */
        connect(readBtn, &QPushButton::clicked, this, [this, loopId, loopName]() {
            emit tuneRequested(ServoProto::buildTuneReadPi(loopId));
            Q_UNUSED(loopName)
        });

        /* 写入：把界面上三个值×1000 组帧下发 0x03/0x02 */
        connect(writeBtn, &QPushButton::clicked, this,
                [this, loopId, loopName, kpSpin, kiSpin, kdSpin]() {
            const qint32 kp = qRound(kpSpin->value() * ServoProto::kTuneKpScale);
            const qint32 ki = qRound(kiSpin->value() * ServoProto::kTuneKpScale);
            const qint32 kd = kdSpin != nullptr
                                  ? qRound(kdSpin->value() * ServoProto::kTuneKpScale)
                                  : 0;
            emit tuneRequested(ServoProto::buildTuneWritePi(loopId, kp, ki, kd));
            Q_UNUSED(loopName)
        });

        auto *btnBox = new QHBoxLayout;
        btnBox->setSpacing(6);
        btnBox->addWidget(readBtn);
        btnBox->addWidget(writeBtn);
        grid->addLayout(btnBox, row, 7);
    }

    grid->setColumnStretch(2, 1);
    grid->setColumnStretch(4, 1);
    grid->setColumnStretch(6, 1);

    return group;
}

/* ---------------------------- 控制环路设置 ---------------------------- */

QWidget *ParameterPage::buildLoopGroup()
{
    auto *group = new QGroupBox(QStringLiteral("控制环路设置"), this);
    /* 垂直不用 Maximum：与同一行的使能/转子框齐高 */
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    auto *layout = new QHBoxLayout(group);
    layout->setContentsMargins(14, 14, 14, 10);
    layout->setSpacing(20);

    /* 每个单选固定宽度：选中/未选中宽度一致，文字不会左右移 */
    const auto makeRadio = [group](const QString &text) {
        auto *r = new QRadioButton(text, group);
        r->setFixedWidth(r->fontMetrics().horizontalAdvance(text) + 44);
        r->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        return r;
    };

    m_loopPos = makeRadio(QStringLiteral("位置环"));
    m_loopSpd = makeRadio(QStringLiteral("速度环"));
    m_loopCur = makeRadio(QStringLiteral("电流环"));
    m_loopPos->setChecked(true);

    /* 切换环路：下发 0x03/0x03（位置=0 / 速度=1 / 电流=2） */
    connect(m_loopPos, &QRadioButton::toggled, this, [this](bool on) {
        if (on) emit tuneRequested(ServoProto::buildTuneSetLoop(0));
    });
    connect(m_loopSpd, &QRadioButton::toggled, this, [this](bool on) {
        if (on) emit tuneRequested(ServoProto::buildTuneSetLoop(1));
    });
    connect(m_loopCur, &QRadioButton::toggled, this, [this](bool on) {
        if (on) emit tuneRequested(ServoProto::buildTuneSetLoop(2));
    });

    layout->addWidget(m_loopPos);
    layout->addWidget(m_loopSpd);
    layout->addWidget(m_loopCur);
    layout->addStretch();

    return group;
}

/* ---------------------------- 使能控制 ---------------------------- */

QWidget *ParameterPage::buildEnableGroup()
{
    auto *group = new QGroupBox(QStringLiteral("使能控制"), this);
    /* 与同行的控制环路设置/转子定位齐高 */
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    auto *layout = new QHBoxLayout(group);
    layout->setContentsMargins(14, 14, 14, 10);
    layout->setSpacing(8);

    m_enableBtn = new QPushButton(QStringLiteral("使能"), group);
    m_disableBtn = new QPushButton(QStringLiteral("失能"), group);
    m_enableBtn->setMinimumSize(64, 32);
    m_disableBtn->setMinimumSize(64, 32);

    connect(m_enableBtn, &QPushButton::clicked, this, [this]() {
        emit tuneRequested(ServoProto::buildTuneAction(ServoProto::kTuneEnable));
    });
    connect(m_disableBtn, &QPushButton::clicked, this, [this]() {
        emit tuneRequested(ServoProto::buildTuneAction(ServoProto::kTuneDisable));
    });

    layout->addWidget(m_enableBtn);
    layout->addWidget(m_disableBtn);

    return group;
}

/* ---------------------------- 转子定位 ---------------------------- */

QWidget *ParameterPage::buildRotorGroup()
{
    auto *group = new QGroupBox(QStringLiteral("转子定位"), this);
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    auto *layout = new QHBoxLayout(group);
    layout->setContentsMargins(14, 14, 14, 10);
    layout->setSpacing(8);

    m_alignBtn = new QPushButton(QStringLiteral("转子定位"), group);
    m_rotorBtn = new QPushButton(QStringLiteral("获取转子位置"), group);
    m_alignBtn->setMinimumSize(80, 32);
    m_rotorBtn->setMinimumSize(96, 32);

    /* 转子位置显示框（只读，供“获取转子位置”回填） */
    m_rotorPosView = new QLineEdit(group);
    m_rotorPosView->setReadOnly(true);
    m_rotorPosView->setPlaceholderText(QStringLiteral("--"));
    m_rotorPosView->setFixedWidth(96);
    m_rotorPosView->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    connect(m_alignBtn, &QPushButton::clicked, this, [this]() {
        emit tuneRequested(ServoProto::buildTuneAction(ServoProto::kTuneRotorAlign));
    });
    connect(m_rotorBtn, &QPushButton::clicked, this, [this]() {
        emit tuneRequested(ServoProto::buildTuneAction(ServoProto::kTuneGetRotor));
    });

    layout->addWidget(m_alignBtn);
    layout->addWidget(m_rotorBtn);
    layout->addWidget(m_rotorPosView);

    return group;
}

/* ---------------------------- 工具 ---------------------------- */

QDoubleSpinBox *ParameterPage::makeSpin(QWidget *parent)
{
    auto *spin = new QDoubleSpinBox(parent);
    spin->setRange(0.0, 999999.0);
    spin->setDecimals(3);
    spin->setSingleStep(0.1);
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin->setProperty("noButtons", true);
    spin->setMinimumWidth(96);
    return spin;
}

QDoubleSpinBox *ParameterPage::spinFor(int loop, int which) const
{
    if (which < 0 || which > 2)
        return nullptr;

    switch (loop) {
    case 0: {
        QDoubleSpinBox *arr[3] = {m_posKp, m_posKi, m_posKd};
        return arr[which];
    }
    case 1: {
        QDoubleSpinBox *arr[3] = {m_spdKp, m_spdKi, nullptr};
        return arr[which];
    }
    case 2: {
        QDoubleSpinBox *arr[3] = {m_curKp, m_curKi, nullptr};
        return arr[which];
    }
    default:
        return nullptr;
    }
}

void ParameterPage::applyPiParam(int loop, qint32 kp, qint32 ki, qint32 kd)
{
    const double scale = ServoProto::kTuneKpScale;

    if (auto *s = spinFor(loop, 0)) s->setValue(kp / scale);
    if (auto *s = spinFor(loop, 1)) s->setValue(ki / scale);
    if (auto *s = spinFor(loop, 2)) s->setValue(kd / scale);

    /* 读到该环路的真实参数后，才允许写入 */
    if (loop >= 0 && loop < 3 && m_writeBtns[loop] != nullptr)
        m_writeBtns[loop]->setEnabled(true);
}

void ParameterPage::applyRotorPos(qint32 pos)
{
    if (m_rotorPosView)
        m_rotorPosView->setText(QString::number(pos / 100.0, 'f', 2) + QStringLiteral("°"));
}
