/**
 * @file lsp/lsp_client.h
 * @brief Language Server Protocol client (JSON-RPC 2.0 over stdio).
 */
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QProcessEnvironment>
#include <QStringList>

#include <functional>

class QProcess;

namespace ts_ide
{

/**
 * @brief Connection to one language server process.
 *
 * Messages sent before the "initialize" handshake has finished are queued. Server-to-client requests that
 * the IDE does not need are answered with neutral results so servers never block.
 */
class c_lsp_client : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Callback for a request.
     * @param result Result value (undefined on error).
     * @param error  Error message (empty on success).
     */
    using response_t = std::function<void(const QJsonValue& result, const QString& error)>;

    /**
     * @brief Creates the client (not started).
     * @param name    Server name for messages ("clangd").
     * @param command Program and arguments.
     * @param root    Project root (workspace folder).
     * @param parent  QObject parent.
     */
    c_lsp_client(const QString& name, const QStringList& command, const QString& root, QObject* parent = nullptr);

    /** @brief Shuts the server down ("shutdown" + "exit", then kill). */
    ~c_lsp_client() override;

    /**
     * @brief Starts the process and sends "initialize".
     * @return False if the program could not be started.
     */
    bool start();

    /**
     * @brief Sets the environment of the server process (call before start()).
     * @param environment Environment.
     */
    void set_environment(const QProcessEnvironment& environment);

    /**
     * @brief Sends a request.
     * @param method   LSP method.
     * @param params   Parameters.
     * @param callback Called with the response.
     * @return Request id (for cancellation).
     */
    int request(const QString& method, const QJsonValue& params, response_t callback);

    /**
     * @brief Sends a notification.
     * @param method LSP method.
     * @param params Parameters.
     */
    void notify(const QString& method, const QJsonValue& params);

    /**
     * @brief Cancels a pending request ($/cancelRequest).
     * @param id Request id.
     */
    void cancel(int id);

    /** @return True after the initialize handshake. */
    bool is_ready() const { return m_ready; }
    /** @return Server capabilities from the initialize result. */
    const QJsonObject& capabilities() const { return m_capabilities; }
    /**
     * @brief Returns whether a capability is advertised.
     * @param name Capability key ("definitionProvider" …).
     * @return True if present and not false.
     */
    bool supports(const QString& name) const;
    /** @return Server name. */
    QString name() const { return m_name; }

    /**
     * @brief Converts a path to a file:// URI.
     * @param path Absolute path.
     * @return URI.
     */
    static QString uri(const QString& path);
    /**
     * @brief Converts a file:// URI to a path.
     * @param uri URI.
     * @return Absolute path.
     */
    static QString path(const QString& uri);

signals:
    /** @brief The server finished the initialize handshake. */
    void ready();
    /**
     * @brief textDocument/publishDiagnostics arrived.
     * @param path        File.
     * @param diagnostics Diagnostic array.
     */
    void diagnostics(const QString& path, const QJsonArray& diagnostics);
    /**
     * @brief workspace/applyEdit from the server.
     * @param edit WorkspaceEdit.
     */
    void apply_edit(const QJsonObject& edit);
    /**
     * @brief Log / show message.
     * @param text  Message.
     * @param error True for errors.
     */
    void log_message(const QString& text, bool error);
    /**
     * @brief Progress text ($/progress) for the status bar.
     * @param text Text (empty when done).
     */
    void progress(const QString& text);
    /**
     * @brief The server process exited.
     * @param code Exit code.
     */
    void finished(int code);

private:
    /**
     * @brief Writes one message with Content-Length framing.
     * @param message JSON object.
     */
    void send(const QJsonObject& message);
    /** @brief Parses complete messages from the buffer. */
    void read();
    /**
     * @brief Dispatches one message.
     * @param message JSON object.
     */
    void handle(const QJsonObject& message);

    QString m_name;                        ///< Server name.
    QStringList m_command;                 ///< Program + arguments.
    QProcessEnvironment m_environment;     ///< Server environment (empty = inherit).
    QString m_root;                        ///< Workspace root.
    QProcess* m_process = nullptr;         ///< Server process.
    QByteArray m_buffer;                   ///< Unparsed bytes.
    int m_next_id = 1;                     ///< Request ids.
    QHash<int, response_t> m_pending;      ///< Pending requests.
    QList<QJsonObject> m_queue;            ///< Messages waiting for initialization.
    bool m_ready = false;                  ///< Initialized.
    QJsonObject m_capabilities;            ///< Server capabilities.
};

} // namespace ts_ide
