#include "serial/SerialLink.h"

#include <QSerialPort>
#include <QSerialPortInfo>

SerialLink::SerialLink(QObject *parent)
    : QObject(parent)
{
}

bool SerialLink::open(const SerialSettings &settings, QString *errorText)
{
    close();

    if (settings.portName.isEmpty()) {
        if (errorText)
            *errorText = QStringLiteral("未选择串口");
        return false;
    }

    m_port = new QSerialPort(this);
    m_port->setPortName(settings.portName);
    m_port->setBaudRate(settings.baudRate);

    switch (settings.dataBits) {
    case 5:  m_port->setDataBits(QSerialPort::Data5); break;
    case 6:  m_port->setDataBits(QSerialPort::Data6); break;
    case 7:  m_port->setDataBits(QSerialPort::Data7); break;
    default: m_port->setDataBits(QSerialPort::Data8); break;
    }

    switch (settings.parity) {
    case 1:  m_port->setParity(QSerialPort::OddParity); break;
    case 2:  m_port->setParity(QSerialPort::EvenParity); break;
    case 3:  m_port->setParity(QSerialPort::MarkParity); break;
    case 4:  m_port->setParity(QSerialPort::SpaceParity); break;
    default: m_port->setParity(QSerialPort::NoParity); break;
    }

    switch (settings.stopBits) {
    case 1:  m_port->setStopBits(QSerialPort::OneAndHalfStop); break;
    case 2:  m_port->setStopBits(QSerialPort::TwoStop); break;
    default: m_port->setStopBits(QSerialPort::OneStop); break;
    }

    switch (settings.flowControl) {
    case 1:  m_port->setFlowControl(QSerialPort::HardwareControl); break;
    case 2:  m_port->setFlowControl(QSerialPort::SoftwareControl); break;
    default: m_port->setFlowControl(QSerialPort::NoFlowControl); break;
    }

    if (!m_port->open(QIODevice::ReadWrite)) {
        if (errorText)
            *errorText = m_port->errorString();
        m_port->deleteLater();
        m_port = nullptr;
        return false;
    }

    connect(m_port, &QSerialPort::readyRead, this, &SerialLink::handleReadyRead);
    connect(m_port, &QSerialPort::errorOccurred, this, &SerialLink::handleError);
    return true;
}

void SerialLink::close()
{
    if (!m_port)
        return;

    if (m_port->isOpen())
        m_port->close();
    m_port->deleteLater();
    m_port = nullptr;
}

bool SerialLink::isOpen() const
{
    return m_port && m_port->isOpen();
}

QString SerialLink::portName() const
{
    return m_port ? m_port->portName() : QString();
}

qint64 SerialLink::send(const QByteArray &data)
{
    if (!isOpen())
        return -1;

    const qint64 written = m_port->write(data);
    m_port->flush();
    return written;
}

void SerialLink::handleReadyRead()
{
    if (!m_port)
        return;

    const QByteArray chunk = m_port->readAll();
    if (!chunk.isEmpty())
        emit dataReceived(chunk);
}

void SerialLink::handleError()
{
    if (!m_port)
        return;

    const QSerialPort::SerialPortError error = m_port->error();
    if (error == QSerialPort::NoError || error == QSerialPort::TimeoutError)
        return;

    emit linkError(m_port->errorString());
}
