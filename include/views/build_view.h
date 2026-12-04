/**
 * @file views/build_view.h
 * @brief "Build" tool window content: the reference BuildTreeConsoleView (event tree left, console right).
 */
#pragma once

#include <QDateTime>
#include <QHash>
#include <QIcon>
#include <QPointer>
#include <QWidget>

class QSplitter;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QListWidget;

namespace ts_ide
{

class c_console_view;
class c_run_session;

/**
 * @brief One compiler diagnostic parsed from build output.
 */
struct build_message_t
{
    QString file;      ///< Absolute or build-relative file path (empty for linker / tool messages).
    int line = 0;      ///< 1-based line (0 if unknown).
    int column = 0;    ///< 1-based column (0 if unknown).
    bool error = true; ///< True for errors, false for warnings.
    QString text;      ///< Message text without the location prefix.
    QString detail;    ///< Full output lines of the message including notes and the source excerpt.
};

/**
 * @brief Parses one output line as a gcc, clang or MSVC diagnostic.
 * @param line    Output line without the line break.
 * @param message Receives the parsed diagnostic.
 * @return True if the line starts a diagnostic.
 */
bool parse_build_diagnostic(const QString& line, build_message_t& message);

/**
 * @brief Tree of build events plus console: one build (or sync) run at a time.
 */
class c_build_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param sync   True for the "Sync" tab (CMake configure), false for "Build Output".
     * @param parent Owning widget.
     */
    explicit c_build_view(bool sync, QWidget* parent = nullptr);

    /**
     * @brief Sets the directory relative paths in the output are resolved against.
     * @param directory Project root.
     */
    void set_base_directory(const QString& directory);

    /**
     * @brief Mirrors a run session (a build) into the view, replacing the previous build.
     * @param session Running session (not owned).
     */
    void attach(c_run_session* session);

    /**
     * @brief Starts a new run that is fed through append_output() and finish() (CMake sync).
     * @param title Root node title (e.g. "Sync 'Debug'").
     */
    void start(const QString& title);

    /**
     * @brief Appends output of the current run.
     * @param text  Output text.
     * @param error True for stderr.
     */
    void append_output(const QString& text, bool error);

    /**
     * @brief Finishes the current run.
     * @param success True if the run succeeded.
     */
    void finish(bool success);

    /** @brief Clears the tree and the console (the empty state). */
    void clear();

    /** @return True while a run is in progress. */
    bool is_running() const { return m_running; }

    /** @return Number of errors and warnings of the run (the Previous / Next Occurrence targets). */
    int problem_count() const { return m_errors + m_warnings; }

    /** @brief Expands every node of the tree. */
    void expand_all();

    /** @brief Collapses every node below the root. */
    void collapse_all();

    /**
     * @brief Selects the next or previous error / warning node and opens it.
     * @param step +1 for the next occurrence, -1 for the previous one.
     */
    void select_adjacent(int step);

    /**
     * @brief Toggles showing warnings in the tree (the reference "Show Warnings" filter).
     * @param show True to show warning nodes.
     */
    void set_show_warnings(bool show);

    /** @return True if warnings are shown. */
    bool show_warnings() const { return m_show_warnings; }

    /**
     * @brief Toggles showing successful steps (the reference "Show Successful Steps" filter, off by default).
     * @param show True to show target and step nodes that neither failed nor warned.
     */
    void set_show_successful(bool show);

    /** @return The root node text ("Build: finished At …"), empty before the first run. */
    QString summary() const;

    /** @return The root node status icon. */
    QIcon status_icon() const;

signals:
    /**
     * @brief A message node was activated.
     * @param file   Absolute file path.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& file, int line, int column);

    /** @brief The running state changed (enables Stop / Rerun in the header). */
    void running_changed();

private:
    /**
     * @brief Handles one complete output line.
     * @param line Line text without the line break.
     */
    void handle_line(const QString& line);

    /**
     * @brief Adds a diagnostic node below its file node.
     * @param message Parsed diagnostic.
     */
    void add_message(const build_message_t& message);

    /**
     * @brief Returns the node of a target, creating it on first use.
     * @param name Target name.
     * @return Target node.
     */
    QTreeWidgetItem* target_node(const QString& name);

    /** @brief Updates the root node text, icon and duration. */
    void update_root();

    /** @brief Applies the warning and successful-step filters to every node. */
    void apply_filters();

    /**
     * @brief Shows the console text that belongs to a node.
     * @param item Selected node.
     */
    void show_node(QTreeWidgetItem* item);

    /**
     * @brief Resolves a path from the output against the base and build directories.
     * @param path Path text.
     * @return Absolute path.
     */
    QString resolve(const QString& path) const;

    bool m_sync = false;                        ///< Sync tab (configure output) rather than build output.
    QStackedWidget* m_stack = nullptr;          ///< Empty state / content.
    QLabel* m_empty = nullptr;                  ///< Empty state text.
    QSplitter* m_splitter = nullptr;            ///< Tree | console.
    QTreeWidget* m_tree = nullptr;              ///< Build events.
    c_console_view* m_console = nullptr;        ///< Output of the selected node.
    QTreeWidgetItem* m_root = nullptr;          ///< Root node of the run.
    QTreeWidgetItem* m_last_message = nullptr;  ///< Last diagnostic node (notes are appended to it).
    QHash<QString, QTreeWidgetItem*> m_files;   ///< File path → file node.
    QHash<QString, QTreeWidgetItem*> m_targets; ///< Target name → target node.
    QPointer<c_run_session> m_session;          ///< Mirrored session.
    QString m_title;                            ///< Run title.
    QString m_base;                             ///< Project root.
    QString m_build_dir;                        ///< Directory of the build tool (from "-B"/"--build" or ninja).
    QString m_output;                           ///< Complete console text.
    QString m_partial;                          ///< Incomplete trailing line.
    QDateTime m_started;                        ///< Start time.
    qint64 m_elapsed = 0;                       ///< Duration in ms once finished.
    int m_errors = 0;                           ///< Error count.
    int m_warnings = 0;                         ///< Warning count.
    bool m_running = false;                     ///< Run in progress.
    bool m_success = false;                     ///< Last run succeeded.
    bool m_show_warnings = true;                ///< Warning nodes visible.
    bool m_show_successful = false;             ///< Successful target / step nodes visible.
};

/**
 * @brief Build runs of one tab with the reference MultipleBuildsView list: every run gets its own view, finished
 *        unpinned runs are replaced by the next run, pinned runs stay until they are unpinned.
 */
class c_build_history : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the history.
     * @param sync   True for the "Sync" tab.
     * @param parent Owning widget.
     */
    explicit c_build_history(bool sync, QWidget* parent = nullptr);

    /**
     * @brief Sets the base directory of every run.
     * @param directory Project root.
     */
    void set_base_directory(const QString& directory);

    /**
     * @brief Creates the view of a new run, dropping finished unpinned runs.
     * @return The new view (selected).
     */
    c_build_view* new_run();

    /** @return The selected run (never nullptr). */
    c_build_view* current() const;

    /**
     * @brief Pins or unpins the selected run.
     * @param pinned True to keep it when the next run starts.
     */
    void set_pinned(bool pinned);

    /** @return True if the selected run is pinned. */
    bool is_pinned() const;

    /** @brief Removes every run and shows the empty state. */
    void clear();

    /**
     * @brief Applies the filters to every run.
     * @param warnings   Show warnings.
     * @param successful Show successful steps.
     */
    void set_filters(bool warnings, bool successful);

signals:
    /**
     * @brief Forwarded c_build_view::location_activated of any run.
     * @param file   File.
     * @param line   Line.
     * @param column Column.
     */
    void location_activated(const QString& file, int line, int column);

    /** @brief The selected run changed or a run started / finished. */
    void state_changed();

private:
    /** @brief Refreshes the run list texts and its visibility. */
    void update_list();

    bool m_sync = false;               ///< Sync tab.
    QString m_base;                    ///< Project root.
    QSplitter* m_splitter = nullptr;   ///< Run list | run view.
    QListWidget* m_list = nullptr;     ///< Runs (shown when there is more than one).
    QStackedWidget* m_pages = nullptr; ///< One c_build_view per run.
    QList<c_build_view*> m_runs;       ///< Runs, oldest first.
    QList<c_build_view*> m_pinned;     ///< Pinned runs.
    bool m_warnings = true;            ///< Warning filter.
    bool m_successful = false;         ///< Successful steps filter.
};

} // namespace ts_ide
