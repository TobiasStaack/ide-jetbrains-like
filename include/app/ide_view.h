/**
 * @file app/ide_view.h
 * @brief Project workspace: tool window bars, tool windows, editor area and all IDE actions.
 */
#pragma once

#include "core/menu_model.h"
#include "dialogs/settings_dialog.h"
#include "editor/code_formatter.h"
#include "editor/reformat_options.h"
#include "run/run_configuration.h"
#include "run/run_service.h"

#include <QWidget>

#include <functional>

class QListWidget;
class QSplitter;
class QStackedWidget;
class QButtonGroup;
class QTabBar;

namespace ts_ide
{

class c_code_editor;
class c_commit_view;
class c_console_view;
class c_editor_area;
class c_find_bar;
class c_flat_button;
class c_git_log_view;
class c_git_service;
class c_menu_factory;
class c_problems_view;
class c_project_view;
class c_status_bar;
class c_structure_view;
class c_terminal_view;
class c_tool_window;
class c_code_insight;
class c_lsp_manager;
class c_usages_view;

/**
 * @brief Identifies every tool window of the workspace.
 */
enum class e_tool_window
{
    project,      ///< Project tree (left top).
    commit,       ///< Commit panel (left top).
    structure,    ///< File structure (left bottom).
    run,          ///< Run / build console (bottom).
    terminal,     ///< Terminal (bottom).
    problems,     ///< Problems (bottom).
    git,          ///< Git log + console (bottom).
    find,         ///< Find results: usages, hierarchies (bottom).
    cmake,        ///< CMake configure output per profile (bottom).
    notifications, ///< Notifications (right).
    bookmarks,     ///< Bookmarks (left, below the split; outside the default layout).
    todo,          ///< TODO (bottom; outside the default layout).
    services       ///< Services (bottom).
};

/**
 * @brief The IntelliJ-like workspace shown while a project (or a loose file) is open.
 */
class c_ide_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the workspace.
     * @param status_bar Shared status bar of the main window.
     * @param parent     Owning widget.
     */
    c_ide_view(c_status_bar* status_bar, QWidget* parent = nullptr);

    /**
     * @brief Opens a project directory (empty = "light edit" mode without project).
     * @param root Absolute directory.
     */
    void open_project(const QString& root);

    /**
     * @brief Returns the open project root.
     * @return Root path (empty in light edit mode).
     */
    QString project_root() const;

    /**
     * @brief Opens a file in the editor and optionally jumps to a location.
     * @param path   Absolute path.
     * @param line   1-based line (0 = keep).
     * @param column 1-based column.
     */
    void open_file(const QString& path, int line = 0, int column = 0);

    /**
     * @brief Executes an action by id (menus, shortcuts, Search Everywhere).
     * @param id Action identifier.
     * @return True if the id was handled.
     */
    bool handle_action(const QString& id);

    /**
     * @brief Evaluates a menu enablement rule.
     * @param state Rule.
     * @return True if entries with this rule are enabled.
     */
    bool is_enabled(e_menu_state state) const;

    /**
     * @brief Shows, focuses or hides a tool window.
     * @param tool   Tool window.
     * @param toggle True to hide it when it is already visible.
     */
    void activate_tool(e_tool_window tool, bool toggle = false);

    /**
     * @brief Shows the project tool window and selects a file or directory in it.
     * @param path Absolute path inside the project.
     */
    void reveal_in_project(const QString& path);

    /**
     * @brief Saves all editors and refreshes VCS state.
     * @return False if a file could not be saved.
     */
    bool save_all();

    /**
     * @brief Closes all editors (asking about unsaved changes).
     * @return False if the user cancelled.
     */
    bool close_all_editors();

    /**
     * @brief Applies settings (font size, line numbers, overrides …).
     * @param settings Settings to apply.
     */
    void apply_settings(const ide_settings_t& settings);

    /**
     * @brief Returns the active settings.
     * @return Settings.
     */
    const ide_settings_t& settings() const;

    /** @return CMake model of the project (profiles, targets, CMake actions). */
    class c_cmake_service* cmake() const;

    /**
     * @brief Sets the menu factory used for context menus.
     * @param factory Factory owned by the main window.
     */
    void set_menu_factory(c_menu_factory* factory);

    /**
     * @brief Returns the git service.
     * @return Git service.
     */
    c_git_service* git() const;

    /**
     * @brief Returns the recently opened files.
     * @return Paths, newest first.
     */
    QStringList recent_files() const;

    /**
     * @brief Adds a message to the Notifications tool window.
     * @param text  Message.
     * @param error True for errors (red).
     */
    void notify(const QString& text, bool error = false);

    /**
     * @brief Shows the VCS (branch) popup at a position.
     * @param global_pos Position.
     */
    void show_vcs_menu(const QPoint& global_pos);

    /**
     * @brief Shows the run configuration popup at a position.
     * @param global_pos Position.
     */
    void show_run_config_menu(const QPoint& global_pos);

    /**
     * @brief Opens the "Run/Debug Configurations" dialog.
     * @param add_type Optional type to add immediately (nullptr = just edit).
     */
    void edit_configurations(const e_config_type* add_type = nullptr);

    /**
     * @brief Runs a configuration by name (compound configurations start all members).
     * @param name Configuration name.
     */
    void run_configuration(const QString& name);

    /**
     * @brief Creates a temporary configuration for a file, selects it and runs it (gutter ▶ / Run File).
     * @param path File to run.
     */
    void run_file(const QString& path);

    /**
     * @brief Returns the configuration store of the project.
     * @return Store.
     */
    const c_run_configuration_store& configurations() const;

signals:
    /**
     * @brief Branch changed (for the title bar).
     * @param branch Branch name (empty when not a repository).
     */
    void branch_changed(const QString& branch);

    /**
     * @brief Run configuration changed (for the title bar).
     * @param name Configuration name.
     */
    void run_configuration_changed(const QString& name);

    /**
     * @brief Icon of the selected run configuration changed (for the title bar).
     * @param icon_name SVG resource name.
     */
    void run_configuration_icon_changed(const QString& icon_name);

    /**
     * @brief A process started or stopped (for the title bar run/stop button).
     * @param running True while running.
     */
    void running_changed(bool running);

    /**
     * @brief Search Everywhere should open.
     * @param scope Scope index (see e_search_scope).
     */
    void search_requested(int scope);

    /**
     * @brief An action the workspace cannot handle (forwarded to the main window).
     * @param id Action id.
     */
    void unhandled_action(const QString& id);

    /**
     * @brief A settings page should be opened (e.g. "CMake" from the CMake tool window).
     * @param page Page title.
     */
    void settings_page_requested(const QString& page);

private:
    /**
     * @brief Opens the "More Tool Windows" popup (the reference ShowMoreToolWindowsAction) listing the tool
     *        windows that have no stripe button.
     * @param more The "More" stripe button the popup is aligned with.
     */
    void show_more_tool_windows(QWidget* more);

    /** @brief Builds left / right tool window bars. */
    void build_tool_strips();
    /** @brief Builds every tool window. */
    void build_tool_windows();
    /** @brief Wires services to the views. */
    void connect_services();
    /**
     * @brief Updates the checked state of the tool strip buttons.
     */
    void sync_strip_buttons();
    /**
     * @brief Handles a new active editor.
     * @param editor Editor (nullptr if none).
     */
    void on_editor_changed(c_code_editor* editor);
    /** @brief Runs the selected run configuration ("Current File" when none is selected). */
    void run_selected();
    /** @brief Publishes the selected configuration to the title bar. */
    void publish_selection();
    /**
     * @brief Adds a Run tool window tab for a session.
     * @param session New session.
     */
    void add_run_page(c_run_session* session);
    /**
     * @brief Returns the session of the selected Run tab.
     * @return Session or nullptr.
     */
    c_run_session* current_session() const;
    /** @brief Builds the project. */
    void build_project();

    /** @return CMake target of the selected run configuration (empty = none / all targets). */
    QString current_cmake_target() const;

    /**
     * @brief Builds one CMake target (or the whole project when @p target is empty).
     * @param target      Target name.
     * @param clean_first Rebuild instead of an incremental build.
     */
    void build_target(const QString& target, bool clean_first);

    /**
     * @brief Executes a CMake action from the Build or Tools | CMake menu.
     * @param id Action identifier (build.install, cmake.reload …).
     */
    void cmake_action(const QString& id);

    /** @brief Shows the running processes popup (Run | Show Running List). */
    void show_running_list();
    /**
     * @brief Shows the project tree context menu.
     * @param global_pos Position.
     */
    void show_tree_menu(const QPoint& global_pos);
    /**
     * @brief Shows the Options (kebab) popup of the Project tool window.
     * @param global_pos Position below the Options button.
     */
    void show_project_options(const QPoint& global_pos);
    /**
     * @brief Executes a project-tree action.
     * @param id Action id ("tree.*").
     */
    void handle_tree_action(const QString& id);
    /**
     * @brief "Reformat Code" in the editor (the reference's FileInEditorProcessor): formats with the given options
     *        and shows the "Formatted N lines" hint with its "Show the Reformat dialog" link.
     * @param editor  Editor.
     * @param options Run options.
     */
    void reformat_in_editor(c_code_editor* editor, const layout_code_options_t& options);
    /** @brief Shows "Reformat File: <name>" for the current editor and runs it (Ctrl+Alt+Shift+L). */
    void show_reformat_file_dialog();
    /**
     * @brief "Reformat Code" on the Project tree selection: the "Reformat Files" dialog for a file, the
     *        directory dialog for a directory, then formats every matching file.
     * @param path Selected file or directory.
     */
    void reformat_from_tree(const QString& path);
    /**
     * @brief Computes the lines of a file changed since the last revision.
     * @param path       Absolute file path.
     * @param text       Current text.
     * @param tracked    Receives whether the file is tracked by VCS.
     * @return Changed ranges (empty if unchanged; all lines for a file added since the last revision).
     */
    std::vector<line_range_t> vcs_changed_lines(const QString& path, const QString& text, bool* tracked) const;

    /**
     * @brief Executes an editor action.
     * @param id Action id ("edit.*", "code.*").
     * @return True if handled.
     */
    bool handle_editor_action(const QString& id);
    /**
     * @brief reference C/C++ editor actions (Switch Header/Source, Generate popup, Document, Show Assembly ...).
     * @param id     Action id.
     * @param editor Current editor.
     * @return True if handled.
     */
    bool handle_cpp_action(const QString& id, class c_code_editor* editor);
    /**
     * @brief Shows / hides the "This file does not belong to any project target" banner of an editor.
     * @param editor Editor.
     */
    void update_target_banner(class c_code_editor* editor);
    /**
     * @brief "Fix..." of the target banner: offers the CMake targets to add the file to.
     * @param editor Editor.
     */
    void fix_target_membership(class c_code_editor* editor);
    /**
     * @brief Opens a new terminal tab.
     * @param directory Working directory.
     * @param command   Program and arguments (empty = login shell).
     * @param title     Tab title (empty = "Local").
     */
    void add_terminal(const QString& directory, const QStringList& command = {}, const QString& title = {});
    /**
     * @brief Closes a terminal tab (hangs up its shell).
     * @param index Tab index.
     */
    void close_terminal(int index);

    c_status_bar* m_status;                   ///< Shared status bar.
    c_menu_factory* m_menus = nullptr;        ///< Menu factory (context menus).
    c_git_service* m_git = nullptr;           ///< Git service.
    c_run_service* m_runner = nullptr;        ///< Build / run service.
    class c_cmake_service* m_cmake = nullptr; ///< CMake profiles / targets / configure.
    c_tool_window* m_cmake_window = nullptr;  ///< "CMake" tool window.
    /** @brief Runs a CMake Application configuration through the CMake model. */
    bool run_cmake_configuration(const struct run_configuration_t& c);
    ide_settings_t m_settings;             ///< Active settings.
    QString m_root;                        ///< Project root.
    c_run_configuration_store m_configs;   ///< Run configurations of the project.
    QTabBar* m_run_tabs = nullptr;         ///< One tab per run session.
    QStackedWidget* m_run_pages = nullptr; ///< Console pages of the sessions.

    class c_tool_window_layout* m_layout = nullptr; ///< Stripes, tool window areas and their drag & drop.
    QHash<int, c_flat_button*> m_strip_buttons;     ///< Tool → strip button.

    QSplitter* m_vertical = nullptr;   ///< Top area / bottom panel.
    QSplitter* m_horizontal = nullptr; ///< Left area / editor / right area.

    c_tool_window* m_project_window = nullptr;      ///< "Project".
    bool m_autoscroll_from_source = false;          ///< Project option "Always Select Opened File".
    std::function<void()> m_update_project_actions; ///< Updates the Project header actions' state.
    c_tool_window* m_commit_window = nullptr;       ///< "Commit".
    c_tool_window* m_structure_window = nullptr;    ///< "Structure".
    c_tool_window* m_run_window = nullptr;          ///< "Run".
    c_tool_window* m_terminal_window = nullptr;     ///< "Terminal".
    c_tool_window* m_problems_window = nullptr;     ///< "Problems".
    c_tool_window* m_git_window = nullptr;          ///< "Git".
    c_tool_window* m_notify_window = nullptr;       ///< "Notifications".
    c_tool_window* m_bookmarks_window = nullptr;    ///< "Bookmarks".
    class c_bookmarks_view* m_bookmarks = nullptr;  ///< Bookmark lists.
    c_tool_window* m_todo_window = nullptr;         ///< "TODO".
    class c_todo_view* m_todo = nullptr;            ///< TODO items.
    c_tool_window* m_services_window = nullptr;     ///< "Services".
    c_tool_window* m_find_window = nullptr;         ///< "Find" (usages, hierarchies).
    c_usages_view* m_usages = nullptr;              ///< Find results.
    c_lsp_manager* m_lsp = nullptr;                 ///< Language servers.
    c_code_insight* m_insight = nullptr;            ///< Language-aware actions.

    c_project_view* m_tree = nullptr;        ///< Project tree.
    c_commit_view* m_commit = nullptr;       ///< Commit panel.
    c_structure_view* m_structure = nullptr; ///< Structure view.
    QStackedWidget* m_terminals = nullptr;   ///< Terminal pages.
    QTabBar* m_terminal_tabs = nullptr;      ///< Closable terminal tabs in the tool window header.
    int m_terminal_counter = 0;              ///< Numbering of "Local (n)" tabs.
    c_problems_view* m_problems = nullptr;   ///< Problems.
    c_git_log_view* m_git_log = nullptr;     ///< Git log / console.
    QListWidget* m_notifications = nullptr;  ///< Notification list.
    c_editor_area* m_editors = nullptr;      ///< Editor area.
    c_find_bar* m_find = nullptr;            ///< Find / replace bar.
    QStringList m_tree_clipboard;            ///< Files copied / cut in the tree.
    bool m_tree_cut = false;                 ///< Clipboard holds a cut.
};

} // namespace ts_ide
