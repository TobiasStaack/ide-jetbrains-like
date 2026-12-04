/**
 * @file run/run_service.h
 * @brief Detects the project's build system and runs build / run processes as independent sessions.
 */
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>

namespace ts_ide
{

/**
 * @brief Build systems recognised by c_run_service.
 */
enum class e_build_system
{
    none,   ///< No build file found.
    cmake,  ///< CMakeLists.txt (C / C++).
    meson,  ///< meson.build (C / C++).
    make,   ///< Makefile.
    cargo,  ///< Cargo.toml (Rust).
    maven,  ///< pom.xml (Java).
    gradle, ///< build.gradle(.kts) (Java / Kotlin).
    npm,    ///< package.json (Node.js / TypeScript).
    python, ///< pyproject.toml / requirements.txt / setup.py / *.py.
    go,     ///< go.mod.
    dotnet  ///< *.csproj / *.sln.
};

/**
 * @brief A compiler / interpreter diagnostic extracted from process output.
 */
struct problem_t
{
    QString file;      ///< Absolute file path.
    int line = 0;      ///< 1-based line.
    int column = 0;    ///< 1-based column (0 if unknown).
    bool error = true; ///< True for errors, false for warnings.
    QString message;   ///< Diagnostic text.
    bool analysis = false; ///< From a language server (kept separate from build output).
};

/**
 * @brief One running (or finished) process shown as a tab in the Run tool window.
 */
/**
 * @brief One program started directly (no shell) as part of a run session.
 */
struct process_step_t
{
    QString program;                 ///< Executable.
    QStringList arguments;           ///< Arguments.
    QString directory;               ///< Working directory (empty = session directory).
    QProcessEnvironment environment; ///< Environment (empty = system environment).
    QString input_file;              ///< File redirected to stdin (empty = none).
    QString label;                   ///< Line printed before the step starts.
    /// Called right before the step starts (e.g. to resolve a target's executable after the build); returning
    /// false aborts the session with the error text.
    std::function<bool(process_step_t& step, QString& error)> prepare;
};

class c_run_session : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates a session (not started yet).
     * @param title     Tab title (usually the configuration name).
     * @param command   Bash command line.
     * @param directory Working directory.
     * @param parent    QObject parent.
     */
    c_run_session(const QString& title, const QString& command, const QString& directory, QObject* parent = nullptr);

    /** @brief Terminates the process if it is still running. */
    ~c_run_session() override;

    /** @brief Starts (or restarts) the process. */
    void start();

    /**
     * @brief Makes the session run these programs in order (stopping at the first failure) instead of the
     *        shell command.
     * @param steps Steps.
     */
    void set_steps(const QList<process_step_t>& steps);

    /** @return Direct process steps (empty = shell command). */
    const QList<process_step_t>& steps() const;

    /** @brief Terminates the process group (SIGTERM, then SIGKILL). */
    void stop();

    /**
     * @brief Writes a line to the process' standard input.
     * @param text Text (a newline is appended).
     */
    void send_input(const QString& text);

    /**
     * @brief Returns whether the process is running.
     * @return True while running.
     */
    bool is_running() const;

    /**
     * @brief Returns whether the session is still starting (before-launch steps or a process not yet started), like
     *        the reference's ExecutionEnvironment.isStarting().
     * @return True while starting.
     */
    bool is_starting() const;

    /** @return Tab title. */
    QString title() const;
    /** @return Command line. */
    QString command() const;
    /** @return Working directory. */
    QString directory() const;

signals:
    /// The process was started.
    void started();
    /// The session left the starting state (the launched program is running).
    void launched();
    /**
     * @brief New output arrived.
     * @param text           Output chunk (ANSI sequences removed).
     * @param stderr_channel True for standard error.
     */
    void output(const QString& text, bool stderr_channel);
    /**
     * @brief The process ended.
     * @param exit_code  Exit code (-1 if crashed / killed).
     * @param elapsed_ms Run time in milliseconds.
     */
    void finished(int exit_code, qint64 elapsed_ms);
    /**
     * @brief A diagnostic was recognised in the output.
     * @param problem Parsed diagnostic.
     */
    void problem_found(const problem_t& problem);

private:
    /**
     * @brief Parses complete output lines for diagnostics.
     * @param text Output chunk.
     */
    void parse_problems(const QString& text);

    /** @brief Starts the current step (or the shell command). */
    void launch_step();

    QList<process_step_t> m_steps; ///< Direct steps (empty = shell command).
    int m_step = 0;                ///< Index of the running step.
    bool m_starting = false;       ///< True until the last step's process started.

    QString m_title;               ///< Tab title.
    QString m_command;             ///< Command line.
    QString m_directory;           ///< Working directory.
    QProcess* m_process = nullptr; ///< Running process.
    QElapsedTimer m_timer;         ///< Run time.
    QString m_partial_line;        ///< Incomplete trailing output line.
};

/**
 * @brief Owns all run sessions and knows the project's build system.
 */
class c_run_service : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the service.
     * @param parent QObject parent.
     */
    explicit c_run_service(QObject* parent = nullptr);

    /**
     * @brief Sets the project root and detects its build system.
     * @param root Absolute project directory (may be empty).
     */
    void set_root(const QString& root);

    /** @return Detected build system. */
    e_build_system build_system() const;

    /**
     * @brief Display name of a build system ("CMake", "npm", …).
     * @param system Build system.
     * @return Display name.
     */
    static QString build_system_name(e_build_system system);

    /**
     * @brief Shell command that builds the project.
     * @return Command line (empty if the project cannot be built).
     */
    QString build_command() const;

    /**
     * @brief Starts a command in a session.
     *
     * Without @p allow_parallel a running session with the same title is stopped and reused,
     * exactly like IntelliJ asks "Stop and rerun?" for single-instance configurations.
     * @param title          Session title.
     * @param command        Bash command line.
     * @param directory      Working directory (empty = project root).
     * @param allow_parallel Start an additional instance instead of restarting.
     * @return The session.
     */
    c_run_session* execute(const QString& title, const QString& command, const QString& directory = QString(),
                           bool allow_parallel = false);

    /**
     * @brief Like execute(), but runs programs directly instead of a shell command line.
     * @param title          Tab title.
     * @param steps          Programs run in order.
     * @param directory      Default working directory.
     * @param allow_parallel Allow several sessions with the same title.
     * @return Session.
     */
    c_run_session* execute_steps(const QString& title, const QList<process_step_t>& steps,
                                 const QString& directory = QString(), bool allow_parallel = false);

    /** @return All sessions (running and finished) in creation order. */
    const QList<c_run_session*>& sessions() const;

    /**
     * @brief Closes (stops and deletes) a session.
     * @param session Session to close.
     */
    void close_session(c_run_session* session);

    /** @brief Stops every running session. */
    void stop_all();

    /** @return True if any session is running. */
    bool is_running() const;

signals:
    /**
     * @brief A new session was created (the Run tool window adds a tab).
     * @param session New session.
     */
    void session_created(c_run_session* session);
    /**
     * @brief An existing session was restarted.
     * @param session Restarted session.
     */
    void session_restarted(c_run_session* session);
    /** @brief The running state of any session changed. */
    void running_changed();

private:
    QString m_root;                                 ///< Project root.
    e_build_system m_system = e_build_system::none; ///< Detected build system.
    QList<c_run_session*> m_sessions;               ///< All sessions.
    QList<process_step_t> m_pending_steps;          ///< Steps handed from execute_steps() to execute().
};

} // namespace ts_ide
