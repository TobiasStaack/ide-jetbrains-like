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
#include "widgets/run_widget_popup.h"

#include <QWidget>

#include <functional>

class QListWidget;
class QSplitter;
class QStackedWidget;
class QButtonGroup;
class QTabBar;

class QJsonArray;

namespace ts_ide
{

class c_code_editor;
class c_commit_view;
class c_console_view;
class c_editor_area;
class c_platform_actions;
class c_find_bar;
class c_flat_button;
class c_git_log_view;
class c_git_operations;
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
class c_debug_view;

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
    services,      ///< Services (bottom).
    pull_requests, ///< Pull Requests (left; outside the default layout).
    merge_requests,   ///< Merge Requests (left; outside the default layout).
    file_transfer,    ///< File Transfer log (bottom; outside the default layout).
    remote_host,      ///< Remote Host browser (right; outside the default layout).
    database,         ///< Database explorer (right).
    database_output,  ///< Database Output: query log and result grids (bottom; outside the default layout).
    database_changes, ///< Database Changes: pending grid edits (bottom; outside the default layout).
    gradle,           ///< Gradle (right; only for Gradle projects).
    maven,            ///< Maven (right; only for Maven projects).
    typescript,       ///< TypeScript compiler errors (bottom; only with tsconfig.json).
    debug,            ///< Debug sessions (bottom; outside the default layout until a session starts).
    build,            ///< Build events and output (bottom; outside the default layout until a build runs).
    hierarchy,        ///< Type / method / call hierarchy (right; outside the default layout).
    coverage,         ///< Coverage suite (right; outside the default layout).
    nuget,            ///< NuGet packages (bottom; only for .NET solutions).
    unit_tests,       ///< .NET Unit Tests (bottom; only for .NET solutions).
    npm,              ///< npm scripts (right; only with a package.json).
    bytecode          ///< Bytecode of Java classes (right; outside the default layout).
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

    /** @brief Releases the toolbar state bindings before the tool windows are destroyed. */
    ~c_ide_view() override;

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
     * @brief Asks the language server of the current (or any open) file for workspace symbols.
     * @param query Query text.
     * @param done  Called with the SymbolInformation array (not called without a server).
     */
    void query_workspace_symbols(const QString& query, std::function<void(const QJsonArray&)> done);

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
     * @brief Tells whether the project view has the focus, so edit actions apply to its selection.
     * @return True if the focus is inside the project view.
     */
    bool tree_focused() const;

    /**
     * @brief Maximizes the focused tool window, or restores the layout if one is maximized.
     */
    void toggle_maximized_tool();

    /**
     * @brief Refines the state of one action like the reference's AnAction.update() (language of the current file,
     *        build system, selected run configuration, running processes, paused debugger).
     * @param id      Action id.
     * @param enabled In: state from the e_menu_state rule; out: narrowed state.
     * @param visible In: visibility from the rules; out: narrowed visibility.
     */
    void update_action_state(const QString& id, bool& enabled, bool& visible) const;

    /**
     * @brief Returns whether an executor of the run widget can start the selected configuration or the current file.
     * @return True if Run / Debug are enabled.
     */
    bool can_run_selected() const;

    /**
     * @brief Returns whether anything can be stopped (a running process or a live debug session).
     * @return True if Stop is enabled.
     */
    bool has_stoppable() const;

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
     * @brief Shows the CMake profile switcher popup of the title bar at a position.
     * @param global_pos Position.
     */
    void show_profile_menu(const QPoint& global_pos);

    /**
     * @brief Shows the "More Actions" popup of the run widget at a position.
     * @param global_pos Position.
     */
    void show_run_more_menu(const QPoint& global_pos);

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
     * @brief Runs a temporary configuration of the web tooling (npm script, Jest / Vitest test).
     * @param config Configuration from web_tooling::configuration_for().
     * @param path   File the configuration was made for.
     */
    void run_web_configuration(const run_configuration_t& config, const QString& path);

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
     * @brief Profile switcher state changed (for the title bar).
     * @param profile Selected CMake profile (empty when the selected configuration is not a CMake one).
     * @param warning True when the profile cannot be loaded.
     */
    void run_profile_changed(const QString& profile, bool warning);

    /**
     * @brief The run widget's Build button became available or unavailable (for the title bar).
     * @param visible True when the selected configuration can be built.
     */
    void run_build_visible_changed(bool visible);

    /**
     * @brief A process started or stopped (for the title bar run/stop button).
     * @param running True while running.
     */
    void running_changed(bool running);

    /** @brief Inputs of the run / debug action states changed (configuration, editor, processes, debugger). */
    void run_actions_changed();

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
     * @brief Shows or hides the capability-dependent tool windows and their stripe buttons for the open project.
     */
    void apply_capabilities();
    /**
     * @brief Handles a new active editor.
     * @param editor Editor (nullptr if none).
     */
    void on_editor_changed(c_code_editor* editor);
    /** @brief Runs the selected run configuration ("Current File" when none is selected). */
    void run_selected();
    /**
     * @brief Collects the state the run widget popups show.
     * @return State.
     */
    run_widget_state_t run_widget_state() const;
    /**
     * @brief Builds the callbacks of the run widget popups.
     * @param reopen Reopens the run configuration popup at its position (used by the keep-open toggle).
     * @return Callbacks.
     */
    run_widget_handler_t run_widget_handler(std::function<void()> reopen = {});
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
     * @brief Executes the Run, Build and Refactor actions implemented in ide_view_run_tools.cpp (Debug…, Attach to
     *        Process, Open Core Dump, Show Execution Point, Rename File, Compile, Stop Background Processes).
     * @param id Action id.
     * @return True if the id was handled.
     */
    bool handle_run_tool_action(const QString& id);

    /**
     * @brief Finds the compile command of a source file in the CMake compilation database.
     * @param file      Absolute source path.
     * @param directory Receives the compile directory.
     * @return Shell command line, empty if the file has no build rule.
     */
    QString compile_command(const QString& file, QString& directory) const;

    /**
     * @brief Starts a native debug session that attaches to a process or opens a core dump.
     * @param name      Session title.
     * @param program   Executable.
     * @param pid       Process id (0 for a core dump).
     * @param core_file Core dump (empty when attaching).
     */
    void start_native_session(const QString& name, const QString& program, qint64 pid, const QString& core_file);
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
     * @brief Shows the reference's post-reformat hint (FileInEditorProcessor) with the "Show the Reformat dialog"
     *        link.
     * @param editor  Editor that was formatted.
     * @param message First line of the hint.
     */
    void show_reformat_hint(c_code_editor* editor, const QString& message);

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
     * @brief C/C++ analysis actions: Inspect Code (clang-tidy), Show Compiler Info, preprocessed file.
     * @param id     Action id.
     * @param editor Current editor (may be null).
     * @return True if handled.
     */
    bool handle_analysis_action(const QString& id, class c_code_editor* editor);
    /** @brief Creates the Pull Requests, Merge Requests, File Transfer and Remote Host tool windows. */
    void build_remote_tools();
    /**
     * @brief Handles the review and deployment actions ("view.pull_requests", "deploy.*", ...).
     * @param id Action id.
     * @return True if handled.
     */
    bool handle_remote_action(const QString& id);
    /**
     * @brief Runs clang-tidy over a scope and shows the results in the Problems "Inspection" tab.
     * @param files      Files to inspect.
     * @param scope_name Scope title ("Project 'demo'").
     */
    void run_inspection(const QStringList& files, const QString& scope_name);
    /**
     * @brief Java editor actions (Generate popup without a language server, Show Bytecode).
     * @param id     Action id.
     * @param editor Current editor.
     * @return True if handled.
     */
    bool handle_java_action(const QString& id, class c_code_editor* editor);
    /**
     * @brief Shows the "language server is not installed" banner with the Download link for Java/Kotlin files.
     * @param editor Editor.
     * @return True if the editor is a Java/Kotlin file without a server (banner shown).
     */
    bool update_java_banner(class c_code_editor* editor);
    /**
     * @brief Handles the banner link for Java/Kotlin files: asks, then downloads the server into the data dir.
     * @param editor Editor.
     * @return True if handled.
     */
    bool java_banner_action(class c_code_editor* editor);
    /**
     * @brief Shows the Run popup of a JUnit gutter marker (@Test method or test class).
     * @param path   File path.
     * @param editor Editor whose marker was clicked.
     * @param pos    Global popup position.
     * @return True if the marker was a Java test.
     */
    bool java_test_marker_menu(const QString& path, class c_code_editor* editor, const QPoint& pos);
    /**
     * @brief Gutter menu of a C/C++ test (Google Test, Catch, Doctest, Boost.Test): runs a temporary configuration.
     * @param path   File.
     * @param editor Editor (its run_marker_line() is the clicked line).
     * @param pos    Global menu position.
     * @return True if the line declares a test and the menu was shown.
     */
    bool cpp_test_marker_menu(const QString& path, class c_code_editor* editor, const QPoint& pos);
    /**
     * @brief Gutter menu of a C# test method or test class: runs "dotnet test" with a filter (ide_view_dotnet.cpp).
     * @param path   File.
     * @param editor Editor (its run_marker_line() is the clicked line).
     * @param pos    Global menu position.
     * @return True if the line declares a test and the menu was shown.
     */
    bool dotnet_test_marker_menu(const QString& path, class c_code_editor* editor, const QPoint& pos);
    /** @brief Opens the Project Structure dialog (Ctrl+Alt+Shift+S). */
    void show_project_structure();
    /**
     * @brief Creates the "Bytecode" tool window and its caret synchronisation.
     * @return Tool window.
     */
    class c_tool_window* create_bytecode_window();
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
    class c_reformat_runner* m_reformat = nullptr; ///< Running reformat task (null while idle).
    c_menu_factory* m_menus = nullptr;        ///< Menu factory (context menus).
    c_git_service* m_git = nullptr;           ///< Git service.
    c_run_service* m_runner = nullptr;        ///< Build / run service.
    class c_cmake_service* m_cmake = nullptr; ///< CMake profiles / targets / configure.
    c_tool_window* m_cmake_window = nullptr;  ///< "CMake" tool window.
    /** @brief Runs a CMake Application configuration through the CMake model. */
    bool run_cmake_configuration(const struct run_configuration_t& c);
    /** @brief Creates and removes the configurations of CMake targets and "All CTest" after a load or reload. */
    void sync_cmake_configurations();

    /** @brief Debugs the selected run configuration (or the current file). */
    void debug_selected();

    /**
     * @brief Builds (if the configuration says so) and debugs a run configuration.
     * @param c Configuration.
     */
    void debug_configuration(const struct run_configuration_t& c);

    /** @brief Creates the Debug tool window and installs the editor integration. */
    void build_debug_window();

    /** @brief Creates the Build, Hierarchy and Coverage tool windows (ide_view_bhc.cpp). */
    void build_bhc_windows();

    /**
     * @brief Returns the hierarchy browser for a new hierarchy: the selected tab, or a new tab if it is pinned.
     * @return Browser.
     */
    class c_hierarchy_view* bhc_hierarchy_target();

    /** @brief Points the Build, Hierarchy and Coverage tool windows at the opened project. */
    void bhc_project_opened();

    /**
     * @brief Handles the hierarchy, coverage and Build / Hierarchy / Coverage tool window actions.
     * @param id Action id.
     * @return True if the action was handled.
     */
    bool handle_bhc_action(const QString& id);

    class c_tool_window* m_build_window = nullptr;        ///< "Build".
    QStackedWidget* m_build_pages = nullptr;              ///< "Sync" / "Build Output" pages.
    class c_build_history* m_build_view = nullptr;        ///< "Build Output" runs.
    class c_build_history* m_sync_view = nullptr;         ///< "Sync" runs (CMake configure).
    class c_tool_window* m_hierarchy_window = nullptr;    ///< "Hierarchy".
    class c_hierarchy_view* m_hierarchy = nullptr;        ///< Hierarchy browser of the selected tab.
    QTabBar* m_hierarchy_tabs = nullptr;                  ///< One tab per hierarchy (pinned tabs stay).
    QStackedWidget* m_hierarchy_pages = nullptr;          ///< Hierarchy browsers.
    class c_tool_window* m_coverage_window = nullptr;     ///< "Coverage".
    class c_tool_window* m_bytecode_window = nullptr;     ///< "Bytecode".
    class c_bytecode_view* m_bytecode = nullptr;          ///< Content of "Bytecode".
    class c_coverage_view* m_coverage = nullptr;          ///< Coverage suite table.
    class c_coverage_runner* m_coverage_runner = nullptr; ///< Run with Coverage.
    ide_settings_t m_settings;             ///< Active settings.
    QString m_root;                        ///< Project root.
    c_run_widget_history m_run_history;    ///< Recent / pinned configurations of the run widget.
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
    c_tool_window* m_pull_requests_window = nullptr;   ///< "Pull Requests".
    class c_review_view* m_pull_requests = nullptr;    ///< GitHub pull requests.
    c_tool_window* m_merge_requests_window = nullptr;  ///< "Merge Requests".
    class c_review_view* m_merge_requests = nullptr;   ///< GitLab merge requests.
    c_tool_window* m_file_transfer_window = nullptr;   ///< "File Transfer".
    c_tool_window* m_remote_host_window = nullptr;     ///< "Remote Host".
    class c_remote_host_view* m_remote_host = nullptr; ///< Remote Host browser.
    c_tool_window* m_gradle_window = nullptr;          ///< "Gradle".
    class c_build_tool_view* m_gradle = nullptr;       ///< Gradle project tree.
    c_tool_window* m_maven_window = nullptr;           ///< "Maven".
    class c_build_tool_view* m_maven = nullptr;        ///< Maven project tree.
    c_tool_window* m_typescript_window = nullptr;      ///< "TypeScript".
    class c_dotnet_integration* m_dotnet = nullptr;    ///< .NET solution support (Solution pane, NuGet, Unit Tests).
    c_tool_window* m_nuget_window = nullptr;           ///< "NuGet".
    c_tool_window* m_unit_tests_window = nullptr;      ///< "Unit Tests".
    class c_typescript_view* m_typescript = nullptr;   ///< tsc errors.
    c_tool_window* m_npm_window = nullptr;             ///< "npm".
    class c_npm_view* m_npm = nullptr;                 ///< package.json scripts.
    class c_web_linters* m_web_linters = nullptr;      ///< ESLint / Prettier / Stylelint.
    c_tool_window* m_services_window = nullptr;     ///< "Services".
    class c_database_tools* m_database = nullptr;   ///< "Database", "Database Output" and "Database Changes".
    c_tool_window* m_debug_window = nullptr;        ///< "Debug".
    c_debug_view* m_debug_view = nullptr;           ///< Debug sessions.
    c_tool_window* m_find_window = nullptr;         ///< "Find" (usages, hierarchies).
    c_usages_view* m_usages = nullptr;              ///< Find results.
    QList<int> m_restore_horizontal;                ///< Horizontal splitter sizes before Maximize Tool Window.
    QList<int> m_restore_vertical;                  ///< Vertical splitter sizes before Maximize Tool Window.
    c_lsp_manager* m_lsp = nullptr;                 ///< Language servers.
    c_code_insight* m_insight = nullptr;            ///< Language-aware actions.

    c_project_view* m_tree = nullptr;        ///< Project tree.
    c_commit_view* m_commit = nullptr;       ///< Commit panel.
    c_structure_view* m_structure = nullptr; ///< Structure view.
    QStackedWidget* m_terminals = nullptr;   ///< Terminal pages.
    QTabBar* m_terminal_tabs = nullptr;      ///< Closable terminal tabs in the tool window header.
    int m_terminal_counter = 0;              ///< Numbering of "Local (n)" tabs.
    c_problems_view* m_problems = nullptr;   ///< Problems.
    QStackedWidget* m_problems_stack = nullptr;              ///< Problems content: problems / inspection results.
    class c_inspection_results_view* m_inspection = nullptr; ///< "Inspection" tab of Problems (created lazily).
    class c_clang_tidy_runner* m_tidy = nullptr;             ///< Running Inspect Code analysis.
    QStringList m_inspection_files;                          ///< Files of the last inspection (rerun).
    QString m_inspection_scope;                              ///< Scope title of the last inspection.
    c_git_log_view* m_git_log = nullptr;     ///< Git log / console.
    c_git_operations* m_git_ops = nullptr;   ///< Pull, Merge, Tag, Reset, Stash dialogs and the VCS Operations popup.
    QListWidget* m_notifications = nullptr;  ///< Notification list.
    c_editor_area* m_editors = nullptr;      ///< Editor area.
    c_find_bar* m_find = nullptr;            ///< Find / replace bar.
    c_platform_actions* m_platform = nullptr; ///< Navigation history, clipboard history, folding.
    QStringList m_tree_clipboard;            ///< Files copied / cut in the tree.
    bool m_tree_cut = false;                 ///< Clipboard holds a cut.
};

} // namespace ts_ide
