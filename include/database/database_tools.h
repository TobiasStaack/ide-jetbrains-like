/**
 * @file database/database_tools.h
 * @brief The reference DatabaseTools tool windows: "Database" (explorer), "Database Output" and "Database Changes".
 */
#pragma once

#include "database/db_store.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <functional>

class QMenu;
class QPlainTextEdit;
class QStackedWidget;
class QTabBar;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_code_editor;
class c_db_result_page;
class c_flat_button;
class c_tool_window;

/**
 * @brief Owns the three database tool windows and the data source connections of the open project.
 */
class c_database_tools : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Which window activate_requested() asks for.
     */
    enum class e_window
    {
        explorer, ///< "Database".
        output,   ///< "Database Output".
        changes   ///< "Database Changes".
    };

    /**
     * @brief Creates the tool windows.
     * @param parent Widget that owns the tool windows.
     */
    explicit c_database_tools(QWidget* parent);

    /**
     * @brief Closes every connection.
     */
    ~c_database_tools() override;

    /**
     * @brief Returns the "Database" tool window.
     * @return Tool window.
     */
    c_tool_window* explorer_window() const { return m_explorer_window; }

    /**
     * @brief Returns the "Database Output" tool window.
     * @return Tool window.
     */
    c_tool_window* output_window() const { return m_output_window; }

    /**
     * @brief Returns the "Database Changes" tool window.
     * @return Tool window.
     */
    c_tool_window* changes_window() const { return m_changes_window; }

    /**
     * @brief Switches to another project: closes connections and loads `.tside/data_sources.json`.
     * @param root Project root (may be empty).
     */
    void set_project(const QString& root);

    /**
     * @brief Sets the function that opens a file in the editor (used for query consoles and DDL).
     * @param opener Function returning the editor of the opened file.
     */
    void set_editor_opener(std::function<c_code_editor*(const QString&)> opener);

    /**
     * @brief Sets the function that opens a non-code page in an editor tab (used for the table data editor).
     * @param opener Function taking a pseudo path, a page factory and a tab icon; returns nullptr on failure.
     */
    void set_page_opener(
        std::function<c_code_editor*(const QString&, const std::function<QWidget*()>&, const QString&)> opener)
    {
        m_page_opener = std::move(opener);
    }

    /**
     * @brief Adds the explorer's View Options entries to an Options menu.
     * @param menu Menu to fill.
     */
    void add_explorer_options(QMenu* menu);

    /**
     * @brief Makes an opened editor a query console when its file is one (`.tside/consoles/<data source id>/`).
     * @param editor Newly opened editor.
     */
    void attach_editor(c_code_editor* editor);

signals:
    /**
     * @brief Asks the workspace to show a tool window.
     * @param window Window to show.
     */
    void activate_requested(c_database_tools::e_window window);

protected:
    /**
     * @brief Catches Ctrl+Enter in query console editors.
     * @param watched Editor.
     * @param event   Event.
     * @return True when the event was handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void build_explorer();
    void build_output();
    void build_changes();

    /**
     * @brief Rebuilds the top level of the tree from m_sources.
     */
    void rebuild_tree();

    /**
     * @brief Loads the children of a node on first expansion.
     * @param item Node.
     */
    void load_children(QTreeWidgetItem* item);

    /**
     * @brief Returns the data source of a node.
     * @param item Node (any depth).
     * @return Pointer into m_sources, or nullptr.
     */
    data_source_t* source_of(QTreeWidgetItem* item);

    /**
     * @brief Returns the data source with an id.
     * @param id Id.
     * @return Pointer into m_sources, or nullptr.
     */
    data_source_t* source_by_id(const QString& id);

    /**
     * @brief Opens the connection of a data source, reporting failures in the Output tab.
     * @param source Data source.
     * @return True when connected.
     */
    bool connect_source(const data_source_t& source);

    /**
     * @brief Opens the Data Sources dialog.
     * @param selected Id to select, may be empty.
     * @param add_kind Product to add a new data source for, may be empty.
     */
    void edit_sources(const QString& selected, const QString& add_kind = {});

    /**
     * @brief Opens a query console of a data source.
     * @param source Data source.
     * @param path   Existing console file; empty creates a new console ("console", "console_1", …).
     */
    void open_console(const data_source_t& source, QString path = {});

    /**
     * @brief Shows the "Jump to Query Console" popup (existing consoles and a new one).
     * @param source Data source.
     * @param anchor Widget below which the popup opens, or nullptr for the cursor position.
     */
    void jump_to_console(const data_source_t& source, QWidget* anchor);

    /**
     * @brief Returns the console files of a data source, most recently changed first.
     * @param source Data source.
     * @return File paths.
     */
    QStringList consoles_of(const data_source_t& source) const;

    /**
     * @brief Opens the table data editor of a table or view node.
     * @param item Node.
     */
    void edit_data(QTreeWidgetItem* item);

    /**
     * @brief Writes the DDL of a node into a file and opens it.
     * @param item Node.
     */
    void go_to_ddl(QTreeWidgetItem* item);

    /**
     * @brief Executes the selection, or asks which statement around the caret to execute (the reference popup).
     * @param editor Console editor.
     */
    void execute_console(c_code_editor* editor);

    /**
     * @brief Executes one statement: queries open a result tab, other statements are logged.
     * @param source Data source.
     * @param sql    Statement.
     * @param title  Result tab title.
     * @return True on success.
     */
    bool run_statement(const data_source_t& source, QString sql, const QString& title);

    /**
     * @brief Adds a result tab to Database Output.
     * @param page  Page.
     * @param title Tab title.
     */
    void add_result_tab(c_db_result_page* page, const QString& title);

    /**
     * @brief Appends a line to the Output log.
     * @param text  Text.
     * @param error Whether to mark it as error.
     */
    void log(const QString& text, bool error = false);

    /**
     * @brief Returns every open result page: table editors in editor tabs and Database Output tabs.
     * @return Pages.
     */
    QList<c_db_result_page*> all_pages() const;

    /**
     * @brief Rebuilds the Database Changes tree from all editable result pages.
     */
    void refresh_changes();

    /**
     * @brief Updates the enabled state of the explorer header actions.
     */
    void update_actions();

    /**
     * @brief Shows the explorer context menu.
     * @param pos Position in the tree viewport.
     */
    void show_context_menu(const QPoint& pos);

    /**
     * @brief Fills the "New" menu.
     * @param menu Menu.
     */
    void fill_new_menu(QMenu* menu);

    QWidget* m_parent = nullptr;                            ///< Owner of the tool windows.
    QString m_root;                                         ///< Project root.
    QList<data_source_t> m_sources;                         ///< Data sources.
    std::function<c_code_editor*(const QString&)> m_opener; ///< Opens files in the editor.
    std::function<c_code_editor*(const QString&, const std::function<QWidget*()>&, const QString&)>
        m_page_opener;                                ///< Opens pages in editor tabs.
    QList<QPointer<c_db_result_page>> m_editor_pages; ///< Table editors shown in editor tabs.
    QHash<QString, QString> m_session_passwords;      ///< Passwords not saved to the settings, by id.
    QHash<QObject*, QString> m_consoles;              ///< Console editors and their data source ids.

    c_tool_window* m_explorer_window = nullptr; ///< "Database".
    QStackedWidget* m_explorer_pages = nullptr; ///< Empty state / tree.
    QTreeWidget* m_tree = nullptr;              ///< Data source tree.
    QList<c_flat_button*> m_actions;            ///< Explorer header actions (properties, refresh, …).
    QStringList m_hidden_kinds;                 ///< Object kinds hidden by the Filter.

    c_tool_window* m_output_window = nullptr; ///< "Database Output".
    QTabBar* m_output_tabs = nullptr;         ///< "Output" + result tabs.
    QStackedWidget* m_output_pages = nullptr; ///< Pages of the tabs.
    QPlainTextEdit* m_log = nullptr;          ///< Output log.

    c_tool_window* m_changes_window = nullptr; ///< "Database Changes".
    QStackedWidget* m_changes_pages = nullptr; ///< Empty state / tree.
    QTreeWidget* m_changes = nullptr;          ///< Pending changes.
    c_flat_button* m_submit = nullptr;         ///< Submit.
    c_flat_button* m_rollback = nullptr;       ///< Roll back.
};

} // namespace ts_ide
