#ifndef SERIALCONFIGDIALOG_H
#define SERIALCONFIGDIALOG_H

#include "serial/SerialLink.h"

#include <QDialog>

class QComboBox;

/*!
 * \brief 串口配置对话框
 *
 * 仅包含串口通信参数：串口号、波特率、数据位、校验位、停止位、流控。
 * 底部：串口刷新 / 恢复默认设置 / 确认。
 */
class SerialConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SerialConfigDialog(QWidget *parent = nullptr);

    /*! 读取当前选择的串口参数 */
    SerialSettings settings() const;

signals:
    /*! 用户点击确认并关闭后发出 */
    void configurationConfirmed();

private:
    void refreshPortList();
    void restoreDefaults();

    QComboBox *m_port = nullptr;
    QComboBox *m_baud = nullptr;
    QComboBox *m_dataBits = nullptr;
    QComboBox *m_parity = nullptr;
    QComboBox *m_stopBits = nullptr;
    QComboBox *m_flowControl = nullptr;
};

#endif // SERIALCONFIGDIALOG_H
