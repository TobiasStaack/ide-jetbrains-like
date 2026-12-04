/**
 * @file debug/dap_client.cpp
 * @brief Debug Adapter Protocol transport.
 */
#include "debug/dap_client.h"

#include <QJsonDocument>

namespace ts_ide
{

c_dap_client::c_dap_client(QObject* parent) : QObject(parent) {}

c_dap_client::~c_dap_client()
{
    kill();
}

bool c_dap_client::start(const QString& program, const QStringList& arguments, const QString& directory)
{
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(directory);
    connect(m_process, &QProcess::readyReadStandardOutput, this,
            [this]()
            {
                m_buffer += m_process->readAllStandardOutput();
                parse();
            });
    connect(m_process, &QProcess::readyReadStandardError, this,
            [this]() { emit stderr_text(QString::fromLocal8Bit(m_process->readAllStandardError())); });
    connect(m_process, &QProcess::finished, this, [this]() { emit adapter_exited(); });
    m_process->start(program, arguments);
    return m_process->waitForStarted(5000);
}

int c_dap_client::request(const QString& command, const QJsonObject& arguments, const dap_callback_t& callback)
{
    if (!is_running())
    {
        if (callback)
        {
            callback(false, QJsonObject { { QStringLiteral("message"), tr("The debugger is not running") } });
        }
        return 0;
    }
    const int seq = ++m_seq;
    const QJsonObject message { { QStringLiteral("seq"), seq },
                                { QStringLiteral("type"), QStringLiteral("request") },
                                { QStringLiteral("command"), command },
                                { QStringLiteral("arguments"), arguments } };
    const QByteArray json = QJsonDocument(message).toJson(QJsonDocument::Compact);
    if (callback)
    {
        m_callbacks.insert(seq, callback);
    }
    m_process->write("Content-Length: " + QByteArray::number(json.size()) + "\r\n\r\n" + json);
    return seq;
}

bool c_dap_client::is_running() const
{
    return m_process && m_process->state() != QProcess::NotRunning;
}

void c_dap_client::kill()
{
    if (is_running())
    {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    m_callbacks.clear();
}

void c_dap_client::parse()
{
    for (;;)
    {
        const int header_end = m_buffer.indexOf("\r\n\r\n");
        if (header_end < 0)
        {
            return;
        }
        int length = -1;
        for (const QByteArray& line : m_buffer.left(header_end).split('\n'))
        {
            if (line.trimmed().toLower().startsWith("content-length:"))
            {
                length = line.mid(line.indexOf(':') + 1).trimmed().toInt();
            }
        }
        if (length < 0)
        {
            // Not a header: drop it to resynchronise.
            m_buffer.remove(0, header_end + 4);
            continue;
        }
        if (m_buffer.size() < header_end + 4 + length)
        {
            return;
        }
        const QByteArray body = m_buffer.mid(header_end + 4, length);
        m_buffer.remove(0, header_end + 4 + length);
        dispatch(QJsonDocument::fromJson(body).object());
    }
}

void c_dap_client::dispatch(const QJsonObject& message)
{
    const QString type = message.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("event"))
    {
        emit event_received(message.value(QStringLiteral("event")).toString(),
                            message.value(QStringLiteral("body")).toObject());
    }
    else if (type == QLatin1String("response"))
    {
        const dap_callback_t callback = m_callbacks.take(message.value(QStringLiteral("request_seq")).toInt());
        if (callback)
        {
            const bool success = message.value(QStringLiteral("success")).toBool();
            QJsonObject body = message.value(QStringLiteral("body")).toObject();
            if (!success && !body.contains(QStringLiteral("message")))
            {
                body.insert(QStringLiteral("message"), message.value(QStringLiteral("message")));
            }
            callback(success, body);
        }
    }
}

} // namespace ts_ide
