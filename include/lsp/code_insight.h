/**
 * @file lsp/code_insight.h
 * @brief Language-aware IDE actions on top of the language servers (navigation, completion, refactoring …).
 */
#pragma once

#include "views/usages_view.h"

#include <QJsonObject>
#include <QObject>

#include <functional>
#include <vector>

class QTimer;

namespace ts_ide
{

class c_code_editor;
class c_completion_popup;
class c_editor_area;
class c_lsp_client;
class c_lsp_manager;

/**
 * @brief Implements IntelliJ's code insight actions generically through LSP.
 *
 * Handled action ids:
 * code.completion, code.quick_fix, code.generate, code.optimize_imports, code.cleanup, code.inspect,
 * code.quick_doc, code.parameter_info, navigate.declaration, navigate.implementation, navigate.type_declaration,
 * navigate.super_method, navigate.related, navigate.symbol, navigate.next_error, navigate.prev_error,
 * navigate.call_hierarchy, navigate.type_hierarchy, edit.find_usages, edit.highlight_usages, refactor.rename,
 * refactor.this, refactor.extract, refactor.inline.
 */
class c_code_insight : public QObject
{
    Q_OBJECT

public:
    /** @brief Opens a file at a 1-based position. */
    using open_fn = std::function<void(const QString& path, int line, int column)>;
    /** @brief Adds a notification. */
    using notify_fn = std::function<void(const QString& text, bool error)>;
    /** @brief Shows results in the Find tool window. */
    using results_fn = std::function<void(const QString& title, const std::vector<location_t>& locations, bool hierarchy)>;

    /**
     * @brief Creates the controller.
     * @param editors Editor area.
     * @param lsp     Language server manager.
     * @param window  Window used as parent for popups and dialogs.
     */
    c_code_insight(c_editor_area* editors, c_lsp_manager* lsp, QWidget* window);

    /**
     * @brief Sets the callbacks into the workspace.
     * @param open    Open file.
     * @param notify  Notification.
     * @param results Find tool window.
     */
    void set_callbacks(open_fn open, notify_fn notify, results_fn results);

    /**
     * @brief Connects an editor (hover, Ctrl+click, auto completion, usage highlighting).
     * @param editor Editor.
     */
    void attach(c_code_editor* editor);

    /**
     * @brief Executes an action.
     * @param id Action id.
     * @return True if handled.
     */
    bool handle_action(const QString& id);

    /**
     * @brief Applies an LSP WorkspaceEdit to open editors and files on disk.
     * @param edit WorkspaceEdit.
     * @return Number of changed files.
     */
    int apply_workspace_edit(const QJsonObject& edit);

private:
    /**
     * @brief Returns the client of the current editor (sends pending changes first).
     * @param editor Receives the editor.
     * @param quiet  Do not notify if there is no server.
     * @return Client or nullptr.
     */
    c_lsp_client* client(c_code_editor*& editor, bool quiet = false);
    /**
     * @brief TextDocumentPositionParams for the caret.
     * @param editor Editor.
     * @return Params.
     */
    static QJsonObject position_params(c_code_editor* editor);
    /**
     * @brief Parses Location / Location[] / LocationLink[].
     * @param value Result.
     * @return Locations.
     */
    static std::vector<location_t> parse_locations(const QJsonValue& value);
    /**
     * @brief Navigates: one result opens directly, several show a chooser popup (IntelliJ behaviour).
     * @param title     Popup title.
     * @param locations Targets.
     */
    void navigate(const QString& title, const std::vector<location_t>& locations);
    /**
     * @brief Requests a navigation target.
     * @param method LSP method.
     * @param title  Title for choosers.
     */
    void goto_request(const QString& method, const QString& title);
    /**
     * @brief Requests completion.
     * @param automatic True when triggered by typing (no message if nothing found).
     */
    void complete(bool automatic);
    /**
     * @brief Shows hover documentation.
     * @param editor     Editor.
     * @param line       0-based line.
     * @param column     0-based column.
     * @param global_pos Where to show it.
     */
    void hover(c_code_editor* editor, int line, int column, const QPoint& global_pos);
    /** @brief Shows signature help near the caret. */
    void parameter_info();
    /** @brief Find Usages (references) into the Find tool window. */
    void find_usages();
    /** @brief Rename refactoring. */
    void rename();
    /**
     * @brief Shows code actions as a popup (Alt+Enter, Generate, Refactor This …).
     * @param kinds Kind filter (empty = all at the caret including quick fixes).
     * @param title Popup title.
     * @param apply_single Apply directly if exactly one action is returned.
     */
    void code_actions(const QStringList& kinds, const QString& title, bool apply_single = false);
    /**
     * @brief Executes a code action / command object returned by the server.
     * @param client Client.
     * @param action CodeAction or Command.
     */
    void run_code_action(c_lsp_client* client, const QJsonObject& action);
    /**
     * @brief Moves the caret to the next / previous diagnostic.
     * @param forward Direction.
     */
    void next_error(bool forward);
    /** @brief Go to Symbol popup (workspace/symbol). */
    void go_to_symbol();
    /**
     * @brief Call or type hierarchy.
     * @param calls True for calls, false for types.
     */
    void hierarchy(bool calls);
    /** @brief Header ⇄ source (clangd) or the file with the same base name. */
    void related_file();
    /** @brief Highlights usages of the symbol under the caret (documentHighlight). */
    void highlight_usages();
    /**
     * @brief Shows rich text in a popup like IntelliJ's documentation popup.
     * @param html       Content.
     * @param global_pos Position.
     */
    void show_doc_popup(const QString& html, const QPoint& global_pos);

    c_editor_area* m_editors;                  ///< Editors.
    c_lsp_manager* m_lsp;                      ///< Servers.
    QWidget* m_window;                         ///< Parent for popups.
    c_completion_popup* m_popup = nullptr;     ///< Completion popup.
    QWidget* m_doc_popup = nullptr;            ///< Documentation popup.
    QTimer* m_completion_timer = nullptr;      ///< Auto-popup delay.
    QTimer* m_highlight_timer = nullptr;       ///< Usage highlight delay.
    int m_completion_request = 0;              ///< Pending completion request id.
    open_fn m_open;                            ///< Callback.
    notify_fn m_notify;                        ///< Callback.
    results_fn m_results;                      ///< Callback.
};

} // namespace ts_ide
