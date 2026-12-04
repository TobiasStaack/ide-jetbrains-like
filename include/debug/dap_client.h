/**
 * @file debug/dap_client.h
 * @brief Debug Adapter Protocol transport: starts an adapter process and exchanges framed JSON messages.
 */
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <functional>

namespace ts_ide
{

/**
 * @brief Callback for a DAP response.
 * @param success True if the adapter reported success.
 * @param body    Response body (or an object with "message" on failure).
 */
using dap_callback_t = std::function<void(bool success, const QJsonObject& body)>;

/**
 * @brief Talks to one debug adapter over its standard input / output.
 */
class c_dap_client : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates an idle client.
     * @param parent QObject parent.
     */
    explicit c_dap_client(QObject* parent = nullptr);

    /** @brief Kills the adapter if it is still running. */
    ~c_dap_client() override;

    /**
     * @brief Starts the adapter process.
     * @param program   Adapter executable.
     * @param arguments Adapter arguments.
     * @param directory Working directory.
     * @return True if the process started.
     */
    bool start(const QString& program, const QStringList& arguments, const QString& directory);

    /**
     * @brief Sends a request.
     * @param command   DAP command.
     * @param arguments Request arguments.
     * @param callback  Called with the response (may be empty).
     * @return Sequence number of the request.
     */
    int request(const QString& command, const QJsonObject& arguments = {}, const dap_callback_t& callback = {});

    /** @return True while the adapter process runs. */
    bool is_running() const;

    /** @brief Kills the adapter process. */
    void kill();

signals:
    /**
     * @brief The adapter sent an event.
     * @param event Event name.
     * @param body  Event body.
     */
    void event_received(const QString& event, const QJsonObject& body);

    /**
     * @brief The adapter wrote to its standard error.
     * @param text Text.
     */
    void stderr_text(const QString& text);

    /** @brief The adapter process exited. */
    void adapter_exited();

private:
    /** @brief Parses complete messages from the receive buffer. */
    void parse();

    /**
     * @brief Dispatches one decoded message.
     * @param message Message object.
     */
    void dispatch(const QJsonObject& message);

    QProcess* m_process = nullptr;          ///< Adapter process.
    QByteArray m_buffer;                    ///< Received, not yet parsed bytes.
    int m_seq = 0;                          ///< Last sequence number sent.
    QHash<int, dap_callback_t> m_callbacks; ///< Pending callbacks by request sequence number.
};

} // namespace ts_ide
