/**
 * @file debug/debug_view.h
 * @brief "Debug" tool window: one tab per debug session with the reference's debugger toolbars, Threads &
 *        Variables, Console and debugger console tabs, plus the Evaluate and Breakpoints dialogs.
 */
#pragma once

#include <QDialog>
#include <QHash>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QTabBar;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_console_view;
class c_debug_session;
class c_flat_button;
struct debug_variable_t;

/**
 * @brief Installs the editor hooks that paint breakpoints, the execution point and inline values.
 */
void install_debug_editor_hooks();

/**
 * @brief Fills a tree item from a variable and makes it lazily expandable.
 * @param item     Item.
 * @param variable Variable.
 */
void fill_variable_item(QTreeWidgetItem* item, const debug_variable_t& variable);

/**
 * @brief Loads the children of an expandable variable item (called on expansion).
 * @param session Session.
 * @param item    Item filled by fill_variable_item().
 */
void expand_variable_item(c_debug_session* session, QTreeWidgetItem* item);

/**
 * @brief The reference's Evaluate dialog (Alt+F8).
 */
class c_evaluate_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param session    Session to evaluate in.
     * @param expression Initial expression (selection or word at the caret).
     * @param parent     Parent widget.
     */
    c_evaluate_dialog(c_debug_session* session, const QString& expression, QWidget* parent = nullptr);

    /** @brief Evaluates the expression and shows the result tree. */
    void evaluate();

private:
    c_debug_session* m_session; ///< Session.
    QComboBox* m_expression;    ///< Expression field with history.
    QTreeWidget* m_result;      ///< Result tree.
};

/**
 * @brief Content of one session tab.
 */
class c_debug_page : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the page.
     * @param session Session.
     * @param parent  Parent widget.
     */
    c_debug_page(c_debug_session* session, QWidget* parent = nullptr);

    /** @return Session. */
    c_debug_session* session() const;

    /**
     * @brief Shows a content tab.
     * @param index 0 Threads & Variables, 1 Console, 2 debugger console.
     */
    void show_content(int index);

    /** @brief Adds the expression of the evaluate field as a watch. */
    void add_watch_from_field();

signals:
    /**
     * @brief A debugger action button was pressed.
     * @param id Action id ("debug.resume" …).
     */
    void action_triggered(const QString& id);

    /**
     * @brief A console link or a frame was activated.
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& path, int line, int column);

protected:
    /**
     * @brief Handles Delete on watches.
     * @param watched Object.
     * @param event   Event.
     * @return True if consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Updates button states for the session state. */
    void update_state();
    /** @brief Rebuilds the thread combo and the frames list. */
    void update_frames();
    /** @brief Rebuilds the variables tree (watches first, then the scopes). */
    void update_variables();
    /** @brief Saves the watches. */
    void save_watches() const;

    c_debug_session* m_session;                   ///< Session.
    QHash<QString, c_flat_button*> m_buttons;     ///< Action buttons by id.
    QList<c_flat_button*> m_content_tabs;         ///< Content tab buttons.
    QStackedWidget* m_content = nullptr;          ///< Content tabs.
    QComboBox* m_threads = nullptr;               ///< Thread selector.
    QListWidget* m_frames = nullptr;              ///< Frames list.
    QLineEdit* m_evaluate = nullptr;              ///< Evaluate / add watch field.
    QTreeWidget* m_variables = nullptr;           ///< Variables tree.
    c_console_view* m_console = nullptr;          ///< Program output.
    c_console_view* m_debugger_console = nullptr; ///< Debugger (GDB / LLDB) console.
    QStringList m_watches;                        ///< Watch expressions.
    bool m_updating = false;                      ///< Suppresses selection feedback while rebuilding.
};

/**
 * @brief The Debug tool window content.
 */
class c_debug_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Parent widget.
     */
    explicit c_debug_view(QWidget* parent = nullptr);

    /**
     * @brief Sets the provider of the editor context (file, 1-based caret line, selection or word at the caret).
     * @param provider Provider; returns false without an editor.
     */
    void set_editor_context(const std::function<bool(QString& file, int& line, QString& word)>& provider);

    /**
     * @brief Executes a debugger action.
     * @param id Action id ("debug.resume", "debug.step_over", "debug.evaluate", "debug.view_breakpoints",
     *           "debug.mute_breakpoints", "debug.toggle_breakpoint" …).
     * @return True if the id is a debugger action.
     */
    bool trigger(const QString& id);

    /** @return The page of the current session (may be null). */
    c_debug_page* current_page() const;

signals:
    /**
     * @brief A location was activated (frame, console link).
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& path, int line, int column);

    /** @brief A session was created (the window should be shown). */
    void session_started();

private:
    /**
     * @brief Adds a tab for a new session.
     * @param session Session.
     */
    void add_session(c_debug_session* session);

    QTabBar* m_tabs = nullptr;                              ///< Session tabs.
    QStackedWidget* m_pages = nullptr;                      ///< Session pages (index 0 = empty state).
    QLabel* m_empty = nullptr;                              ///< Empty state.
    std::function<bool(QString&, int&, QString&)> m_editor; ///< Editor context provider.
};

} // namespace ts_ide
