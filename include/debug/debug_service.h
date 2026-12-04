/**
 * @file debug/debug_service.h
 * @brief Debug sessions over the Debug Adapter Protocol and the project's line breakpoints.
 */
#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QProcessEnvironment>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>

namespace ts_ide
{

class c_dap_client;

/**
 * @brief What to debug.
 */
struct debug_launch_t
{
    QString name;                    ///< Session title (the run configuration name).
    QString language;                ///< "native" (C, C++, Rust …) or "python".
    QString program;                 ///< Executable or script.
    QStringList arguments;           ///< Program arguments.
    QString directory;               ///< Working directory.
    QProcessEnvironment environment; ///< Extra environment (empty = inherit).
    qint64 pid = 0;                  ///< Process to attach to (0 = launch the program).
    QString core_file;               ///< Core dump to open instead of running the program (GDB only).
};

/**
 * @brief A debug adapter found on this machine.
 */
struct debug_adapter_t
{
    QString name;          ///< Debugger name shown on its console tab ("GDB", "LLDB", "debugpy").
    QString program;       ///< Adapter executable.
    QStringList arguments; ///< Adapter arguments.
    QString id;            ///< DAP adapter id ("gdb", "lldb-dap", "debugpy").
};

/** @brief State of a debug session. */
enum class e_debug_state
{
    starting,  ///< The adapter is launching the program.
    running,   ///< The program runs.
    suspended, ///< The program is stopped (breakpoint, step, pause).
    terminated ///< The program and the adapter are gone.
};

/** @brief A thread of the debuggee. */
struct debug_thread_t
{
    int id = 0;   ///< DAP thread id.
    QString name; ///< Thread name.
};

/** @brief A stack frame of the selected thread. */
struct debug_frame_t
{
    int id = 0;   ///< DAP frame id.
    QString name; ///< Function name.
    QString file; ///< Absolute source path (empty if unknown).
    int line = 0; ///< 1-based line.
};

/** @brief A variable or an evaluation result. */
struct debug_variable_t
{
    QString name;       ///< Name or expression.
    QString value;      ///< Value text.
    QString type;       ///< Type (may be empty).
    int reference = 0;  ///< Children reference (0 = no children).
    bool error = false; ///< True if the value is an error message.
};

/**
 * @brief One debug session (one tab in the Debug tool window).
 */
class c_debug_session : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates a session (not started).
     * @param launch  What to debug.
     * @param adapter Adapter to use.
     * @param parent  QObject parent.
     */
    c_debug_session(const debug_launch_t& launch, const debug_adapter_t& adapter, QObject* parent = nullptr);

    /** @brief Kills the adapter. */
    ~c_debug_session() override;

    /** @brief Starts (or restarts) the adapter and the program. */
    void start();

    /** @brief Terminates the program and the adapter. */
    void stop();

    /** @brief Resumes the program. */
    void resume();

    /** @brief Suspends the program. */
    void pause();

    /** @brief Steps over the current line. */
    void step_over();

    /** @brief Steps into the call on the current line. */
    void step_into();

    /** @brief Steps into the call even if it has no debug information (instruction stepping fallback). */
    void force_step_into();

    /** @brief Steps out of the current function. */
    void step_out();

    /**
     * @brief Resumes until the given line is reached.
     * @param file Absolute file path.
     * @param line 1-based line.
     */
    void run_to_cursor(const QString& file, int line);

    /**
     * @brief Selects a thread and loads its frames.
     * @param id DAP thread id.
     */
    void select_thread(int id);

    /**
     * @brief Selects a frame and loads its scopes.
     * @param index Index into frames().
     */
    void select_frame(int index);

    /**
     * @brief Loads the children of a variable reference.
     * @param reference Variables reference.
     * @param callback  Receives the variables.
     */
    void variables(int reference, const std::function<void(const QList<debug_variable_t>&)>& callback);

    /**
     * @brief Evaluates an expression in the selected frame.
     * @param expression Expression.
     * @param context    DAP context ("watch", "repl", "hover").
     * @param callback   Receives the result.
     */
    void evaluate(const QString& expression, const QString& context,
                  const std::function<void(const debug_variable_t&)>& callback);

    /**
     * @brief Sends the line breakpoints of a file to the adapter.
     * @param file  Absolute file path.
     * @param lines 1-based lines.
     */
    void set_breakpoints(const QString& file, const QList<int>& lines);

    /** @return Launch parameters. */
    const debug_launch_t& launch() const;
    /** @return Adapter. */
    const debug_adapter_t& adapter() const;
    /** @return State. */
    e_debug_state state() const;
    /** @return Threads (valid while suspended). */
    const QList<debug_thread_t>& threads() const;
    /** @return Selected thread id. */
    int current_thread() const;
    /** @return Frames of the selected thread (valid while suspended). */
    const QList<debug_frame_t>& frames() const;
    /** @return Selected frame index (-1 if none). */
    int current_frame() const;
    /** @return Variables reference of the selected frame's scopes (name, reference). */
    const QList<QPair<QString, int>>& scopes() const;

signals:
    /** @brief The state changed. */
    void state_changed();
    /** @brief Threads and frames were reloaded. */
    void frames_changed();
    /** @brief A frame was selected and its scopes are loaded. */
    void frame_selected();
    /**
     * @brief The program wrote output.
     * @param text           Output.
     * @param stderr_channel True for standard error.
     */
    void program_output(const QString& text, bool stderr_channel);
    /**
     * @brief The debugger wrote console output.
     * @param text Output.
     */
    void debugger_output(const QString& text);
    /**
     * @brief The program exited.
     * @param exit_code Exit code.
     */
    void exited(int exit_code);

private:
    /**
     * @brief Handles an adapter event.
     * @param event Event name.
     * @param body  Event body.
     */
    void on_event(const QString& event, const QJsonObject& body);

    /** @brief Sends breakpoints and configurationDone after the "initialized" event. */
    void configure();

    /**
     * @brief Changes the state and notifies.
     * @param state New state.
     */
    void set_state(e_debug_state state);

    /**
     * @brief Sends a stepping or resume request for the current thread.
     * @param command   DAP command.
     * @param arguments Extra arguments.
     */
    void step(const QString& command, const QJsonObject& arguments = {});

    debug_launch_t m_launch;                           ///< Launch parameters.
    debug_adapter_t m_adapter;                         ///< Adapter.
    QPointer<c_dap_client> m_client;                   ///< Adapter connection.
    e_debug_state m_state = e_debug_state::terminated; ///< State.
    QList<debug_thread_t> m_threads;                   ///< Threads.
    int m_thread = 0;                                  ///< Selected thread.
    QList<debug_frame_t> m_frames;                     ///< Frames.
    int m_frame = -1;                                  ///< Selected frame.
    QList<QPair<QString, int>> m_scopes;               ///< Scopes of the selected frame.
    QString m_temp_file;                               ///< File of the run-to-cursor breakpoint.
    bool m_configured = false;                         ///< configurationDone was sent.
};

/**
 * @brief Owns the breakpoints and all debug sessions of the open project.
 */
class c_debug_service : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief The application-wide service (created on first use).
     * @return Service.
     */
    static c_debug_service* instance();

    /**
     * @brief Sets the project root and loads its breakpoints.
     * @param root Project directory.
     */
    void set_root(const QString& root);

    /**
     * @brief Breakpoint lines of a file.
     * @param file Absolute file path.
     * @return 1-based lines, sorted.
     */
    QList<int> breakpoints(const QString& file) const;

    /** @return All breakpoints (file → lines). */
    QMap<QString, QList<int>> all_breakpoints() const;

    /**
     * @brief Adds or removes a line breakpoint.
     * @param file Absolute file path.
     * @param line 1-based line.
     */
    void toggle_breakpoint(const QString& file, int line);

    /**
     * @brief Removes a line breakpoint.
     * @param file Absolute file path.
     * @param line 1-based line.
     */
    void remove_breakpoint(const QString& file, int line);

    /** @return True if breakpoints are muted. */
    bool muted() const;

    /**
     * @brief Mutes or unmutes all breakpoints.
     * @param muted True to mute.
     */
    void set_muted(bool muted);

    /**
     * @brief Finds an adapter for a language.
     * @param language "native" or "python".
     * @param adapter  Receives the adapter.
     * @param error    Receives the reason if none is installed.
     * @return True if found.
     */
    static bool find_adapter(const QString& language, debug_adapter_t& adapter, QString& error);

    /**
     * @brief Creates and starts a session.
     * @param launch  What to debug.
     * @param adapter Adapter.
     * @return Session.
     */
    c_debug_session* start_session(const debug_launch_t& launch, const debug_adapter_t& adapter);

    /** @return All sessions. */
    const QList<c_debug_session*>& sessions() const;

    /**
     * @brief Stops and deletes a session.
     * @param session Session.
     */
    void close_session(c_debug_session* session);

    /** @return Session shown in the Debug tool window (may be null). */
    c_debug_session* current_session() const;

    /**
     * @brief Makes a session current (its execution point is shown in the editor).
     * @param session Session (may be null).
     */
    void set_current_session(c_debug_session* session);

    /**
     * @brief Execution point of the current session.
     * @param file Receives the file.
     * @param line Receives the 1-based line.
     * @param top  Receives whether it is the top frame (the reference draws other frames differently).
     * @return True if the current session is suspended in a known source.
     */
    bool execution_point(QString& file, int& line, bool* top = nullptr) const;

    /**
     * @brief Inline values shown at line ends while suspended.
     * @param file Absolute file path.
     * @return 1-based line → text.
     */
    QMap<int, QString> inline_values(const QString& file) const;

signals:
    /** @brief Breakpoints or the mute state changed. */
    void breakpoints_changed();
    /**
     * @brief A session was created.
     * @param session Session.
     */
    void session_created(c_debug_session* session);
    /**
     * @brief A session is about to be deleted.
     * @param session Session.
     */
    void session_closing(c_debug_session* session);
    /** @brief The execution point or the inline values changed. */
    void execution_point_changed();

private:
    /**
     * @brief Creates the service.
     * @param parent QObject parent.
     */
    explicit c_debug_service(QObject* parent = nullptr);

    /** @brief Writes the breakpoints to QSettings. */
    void save() const;

    /**
     * @brief Sends a file's breakpoints to every live session.
     * @param file Absolute file path.
     */
    void push(const QString& file);

    /** @brief Recomputes the inline values of the current session. */
    void update_inline_values();

    QString m_root;                         ///< Project root.
    QMap<QString, QSet<int>> m_breakpoints; ///< Breakpoints by file.
    bool m_muted = false;                   ///< Mute Breakpoints.
    QList<c_debug_session*> m_sessions;     ///< Sessions.
    QPointer<c_debug_session> m_current;    ///< Current session.
    QString m_inline_file;                  ///< File of the inline values.
    QMap<int, QString> m_inline;            ///< Inline values.
};

} // namespace ts_ide
