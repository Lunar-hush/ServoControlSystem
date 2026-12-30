#ifndef MONITORPANEL_H
#define MONITORPANEL_H

#include <QWidget>

/*!
 * \brief 右侧常驻实时监控面板（双设备）
 *
 * 设备1 / 设备2 两列并排，每列包含：
 *   数据监控（工作状态、指令字反馈、闸门状态、VBUS、28V、IPM温度、位置反馈、转速、Iq）
 *   故障标志（28V电源、270V电源、通道1~3、过温、过流、电位计、反馈超限、停转）
 *   综控反馈（电源类型/状态/电压/电流 + 继电器与故障指示）
 *   伺服控制软件版本号
 */
class MonitorPanel : public QWidget
{
    Q_OBJECT
public:
    explicit MonitorPanel(QWidget *parent = nullptr);

private:
    QWidget *buildDevicePanel(const QString &title, const QString &powerType);
};

#endif // MONITORPANEL_H
