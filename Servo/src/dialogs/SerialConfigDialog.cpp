#include "dialogs/SerialConfigDialog.h"

#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace {

/*!
 * \brief 枚举当前系统实际存在的串口
 *
 * 读 HKLM\HARDWARE\DEVICEMAP\SERIALCOMM（Windows 标准的串口列表位置），
 * 不依赖 Qt SerialPort 模块。
 */
QStringList systemSerialPorts()
{
    QStringList ports;
#ifdef Q_OS_WIN
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM",
                      0, KEY_READ, &key) != ERROR_SUCCESS)
        return ports;

    wchar_t valueName[256];
    BYTE data[256];
    DWORD index = 0;

    while (true) {
        DWORD nameSize = 256;
        DWORD dataSize = static_cast<DWORD>(sizeof(data));
        DWORD type = 0;

        const LONG result = RegEnumValueW(key, index, valueName, &nameSize, nullptr,
                                          &type, data, &dataSize);
        if (result != ERROR_SUCCESS)
            break;

        if (type == REG_SZ) {
            QString port =
                QString::fromWCharArray(reinterpret_cast<const wchar_t *>(data)).trimmed();
            // 部分虚拟串口驱动在注册表里只写数字（如 20），补全成 COM20
            if (!port.isEmpty() && !port.startsWith(QLatin1String("COM"), Qt::CaseInsensitive)
                && port.toInt() > 0) {
                port.prepend(QStringLiteral("COM"));
            }
            if (!port.isEmpty() && !ports.contains(port))
                ports << port;
        }
        ++index;
    }
    RegCloseKey(key);
#endif
    return ports;
}

/*! 参数行：标签 + 下拉框 */
void addParamRow(QGridLayout *grid, int row, const QString &label, QWidget *editor,
                 QWidget *parent)
{
    auto *nameLabel = new QLabel(label, parent);
    nameLabel->setProperty("role", "caption");
    nameLabel->setMinimumWidth(64);

    grid->addWidget(nameLabel, row, 0);
    grid->addWidget(editor, row, 1);
}

} // namespace

SerialConfigDialog::SerialConfigDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("串口配置"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setModal(true);
    setFixedWidth(430);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);

    /* ---------------- 串口参数 ---------------- */
    auto *group = new QGroupBox(QStringLiteral("串口参数"), this);

    auto *grid = new QGridLayout(group);
    grid->setContentsMargins(14, 18, 14, 12);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);

    m_port = new QComboBox(group);
    m_port->setMinimumWidth(130);

    m_baud = new QComboBox(group);
    m_baud->addItems({QStringLiteral("9600"), QStringLiteral("19200"), QStringLiteral("38400"),
                      QStringLiteral("57600"), QStringLiteral("115200"), QStringLiteral("230400"),
                      QStringLiteral("460800"), QStringLiteral("921600"), QStringLiteral("2000000")});
    m_baud->setCurrentText(QStringLiteral("921600"));

    m_dataBits = new QComboBox(group);
    m_dataBits->addItems({QStringLiteral("8"), QStringLiteral("7"),
                          QStringLiteral("6"), QStringLiteral("5")});

    m_parity = new QComboBox(group);
    m_parity->addItems({QStringLiteral("无校验"), QStringLiteral("奇校验"),
                        QStringLiteral("偶校验"), QStringLiteral("标记"), QStringLiteral("空格")});

    m_stopBits = new QComboBox(group);
    m_stopBits->addItems({QStringLiteral("1"), QStringLiteral("1.5"), QStringLiteral("2")});

    m_flowControl = new QComboBox(group);
    m_flowControl->addItems({QStringLiteral("无"), QStringLiteral("硬件流控"),
                             QStringLiteral("软件流控")});

    addParamRow(grid, 0, QStringLiteral("串口号"), m_port, group);
    addParamRow(grid, 1, QStringLiteral("波特率"), m_baud, group);
    addParamRow(grid, 2, QStringLiteral("数据位"), m_dataBits, group);
    addParamRow(grid, 3, QStringLiteral("校验位"), m_parity, group);
    addParamRow(grid, 4, QStringLiteral("停止位"), m_stopBits, group);
    addParamRow(grid, 5, QStringLiteral("流控"), m_flowControl, group);

    layout->addWidget(group);

    /* ---------------- 底部按钮 ---------------- */
    auto *footer = new QHBoxLayout;
    footer->setSpacing(10);

    auto *refreshBtn = new QPushButton(QStringLiteral("串口刷新"), this);
    refreshBtn->setProperty("compact", true);
    connect(refreshBtn, &QPushButton::clicked, this, &SerialConfigDialog::refreshPortList);

    auto *defaultBtn = new QPushButton(QStringLiteral("恢复默认设置"), this);
    defaultBtn->setProperty("compact", true);
    connect(defaultBtn, &QPushButton::clicked, this, &SerialConfigDialog::restoreDefaults);

    auto *confirmBtn = new QPushButton(QStringLiteral("确认"), this);
    confirmBtn->setProperty("type", "primary");
    confirmBtn->setMinimumWidth(96);
    connect(confirmBtn, &QPushButton::clicked, this, [this]() {
        emit configurationConfirmed();
        accept();
    });

    footer->addWidget(refreshBtn);
    footer->addWidget(defaultBtn);
    footer->addStretch();
    footer->addWidget(confirmBtn);
    layout->addLayout(footer);

    refreshPortList();
    adjustSize();
}

SerialSettings SerialConfigDialog::settings() const
{
    SerialSettings s;
    s.portName = m_port->currentText().trimmed();
    s.baudRate = m_baud->currentText().toInt();
    s.dataBits = m_dataBits->currentText().toInt();
    s.parity = m_parity->currentIndex();
    s.stopBits = m_stopBits->currentIndex();
    s.flowControl = m_flowControl->currentIndex();
    return s;
}

void SerialConfigDialog::refreshPortList()
{
    const QString current = m_port->currentText();
    m_port->clear();

    QStringList ports = systemSerialPorts();

    // 按端口号数字排序（COM2 排在 COM10 之前）
    std::sort(ports.begin(), ports.end(), [](const QString &a, const QString &b) {
        return a.mid(3).toInt() < b.mid(3).toInt();
    });

    if (ports.isEmpty()) {
        m_port->addItem(QStringLiteral("无可用串口"));
        m_port->setEnabled(false);
        return;
    }

    m_port->setEnabled(true);
    m_port->addItems(ports);

    const int index = m_port->findText(current);
    m_port->setCurrentIndex(index >= 0 ? index : 0);
}

void SerialConfigDialog::restoreDefaults()
{
    m_port->setCurrentIndex(0);
    m_baud->setCurrentText(QStringLiteral("921600"));
    m_dataBits->setCurrentText(QStringLiteral("8"));
    m_parity->setCurrentText(QStringLiteral("无校验"));
    m_stopBits->setCurrentText(QStringLiteral("1"));
    m_flowControl->setCurrentText(QStringLiteral("无"));
}
