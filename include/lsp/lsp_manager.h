/**
 * @file lsp/lsp_manager.h
 * @brief Starts language servers per language and keeps open documents in sync with them.
 */
#pragma once

#include "editor/code_editor.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <vector>

class QTimer;

namespace ts_ide
{

class c_lsp_client;

/**
 * @brief A known language server.
 */
struct lsp_server_t
{
    QString key;                 ///< Identifier ("clangd").
    QString display_name;        ///< Name shown to the user.
    QList<QStringList> commands; ///< Candidate command lines (first installed one wins).
    QStringList extensions;      ///< File extensions handled (lower case, without dot).
    QString install_hint;        ///< How to install it.
};

/**
 * @brief Owns the language server connections of one project.
 */
class c_lsp_manager : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the manager.
     * @param parent QObject parent.
     */
    explicit c_lsp_manager(QObject* parent = nullptr);

    /** @brief Stops all servers. */
    ~c_lsp_manager() override;

    /**
     * @brief Sets the project root and stops running servers.
     * @param root Project root (empty in light edit mode: servers use the file's directory).
     */
    void set_root(const QString& root);

    /** @return All known servers (for the settings page). */
    static const std::vector<lsp_server_t>& servers();

    /**
     * @brief Returns the command of a server: user override (QSettings "lsp/<key>") or first installed candidate.
     * @param server Server.
     * @return Command line, empty if not installed.
     */
    static QStringList resolve_command(const lsp_server_t& server);

    /**
     * @brief Returns the LSP language id of a file ("cpp", "python" …).
     * @param path File path.
     * @return Language id.
     */
    static QString language_id(const QString& path);

    /**
     * @brief Returns (and starts on demand) the client for a file.
     * @param path File path.
     * @return Client or nullptr if no server is available.
     */
    c_lsp_client* client_for(const QString& path);

    /**
     * @brief Starts tracking an editor: didOpen now, didChange on edits, didClose when it is destroyed.
     * @param editor Editor.
     */
    void attach(c_code_editor* editor);

    /**
     * @brief Sends pending changes of an editor immediately (call before every request).
     * @param editor Editor.
     */
    void flush(c_code_editor* editor);

    /**
     * @brief Notifies the server that a file was saved.
     * @param path File path.
     */
    void saved(const QString& path);

    /**
     * @brief Returns the diagnostics of a file.
     * @param path File path.
     * @return Diagnostics.
     */
    std::vector<diagnostic_t> diagnostics(const QString& path) const;

    /** @return Files that currently have diagnostics. */
    QStringList files_with_diagnostics() const;

signals:
    /**
     * @brief Diagnostics of a file changed.
     * @param path File path.
     */
    void diagnostics_changed(const QString& path);
    /**
     * @brief The server for a file type is not installed (emitted once per server and project).
     * @param server Display name.
     * @param hint   Install hint.
     */
    void server_missing(const QString& server, const QString& hint);
    /**
     * @brief Message for the notifications.
     * @param text  Text.
     * @param error Error flag.
     */
    void log_message(const QString& text, bool error);
    /**
     * @brief Progress for the status bar.
     * @param text Text (empty = done).
     */
    void progress(const QString& text);
    /**
     * @brief A server asked to apply a workspace edit.
     * @param edit WorkspaceEdit.
     */
    void apply_edit(const QJsonObject& edit);

private:
    /**
     * @brief Finds the server for a file.
     * @param path File path.
     * @return Server or nullptr.
     */
    static const lsp_server_t* server_for(const QString& path);
    /**
     * @brief Sends didChange (full text) for an editor.
     * @param editor Editor.
     */
    void send_change(c_code_editor* editor);

    QString m_root;                                          ///< Project root.
    QHash<QString, c_lsp_client*> m_clients;                 ///< Server key → client.
    QSet<QString> m_reported_missing;                        ///< Servers already reported as missing.
    QHash<QString, int> m_versions;                          ///< Path → document version.
    QHash<QString, std::vector<diagnostic_t>> m_diagnostics; ///< Path → diagnostics.
    QSet<c_code_editor*> m_dirty;                            ///< Editors with unsent changes.
    QTimer* m_change_timer = nullptr;                        ///< Debounces didChange.
};

} // namespace ts_ide
