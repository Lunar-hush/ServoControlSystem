#ifndef SERIALLINK_H
#define SERIALLINK_H

#include <QByteArray>
#include <QObject>
#include <QString>

class QSerialPort;

/*!
 * \brief 串口打开参数
 *
 * 与 SerialConfigDialog 的下拉项一一对应，索引值直接沿用。
 */
struct SerialSettings
{
    QString portName;
    int baudRate = 921600;
    int dataBits = 8;      // 5~8
    int parity = 0;        // 0 无 / 1 奇 / 2 偶 / 3 标记 / 4 空格
    int stopBits = 0;      // 0 1位 / 1 1.5位 / 2 2位
    int flowControl = 0;   // 0 无 / 1 硬件 / 2 软件
};

/*!
 * \brief 串口收发封装
 *
 * 只负责打开/关闭/收发原始字节；帧的组包与解析由协议层完成。
 */
class SerialLink : public QObject
{
    Q_OBJECT
public:
    explicit SerialLink(QObject *parent = nullptr);

    bool open(const SerialSettings &settings, QString *errorText = nullptr);
    void close();
    bool isOpen() const;
    QString portName() const;

    /*! 发送原始字节，返回实际写入的字节数 */
    qint64 send(const QByteArray &data);

signals:
    void dataReceived(const QByteArray &data);
    void linkError(const QString &text);

private slots:
    void handleReadyRead();
    void handleError();

private:
    QSerialPort *m_port = nullptr;
};

#endif // SERIALLINK_H
