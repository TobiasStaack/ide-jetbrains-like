/**
 * @file analysis/inspect_code.h
 * @brief Code › Inspect Code… for C/C++: the "Specify Inspection Scope" dialog, a parallel clang-tidy runner over
 *        the compilation database and the inspection results view.
 */
#pragma once

#include <QDialog>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QProcess;
class QRadioButton;
class QTreeWidget;

namespace ts_ide
{

/**
 * @brief One clang-tidy finding.
 */
struct inspection_problem_t
{
    QString file;     ///< Absolute file path.
    int line = 0;     ///< 1-based line.
    int column = 0;   ///< 1-based column.
    QString severity; ///< "error", "warning" or "note".
    QString message;  ///< Message without the check name.
    QString check;    ///< Check name ("bugprone-integer-division"); "clang-diagnostic-*" for compiler warnings.
};

/**
 * @brief Parses clang-tidy output.
 * @param output    clang-tidy standard output.
 * @param directory Directory relative paths are resolved against.
 * @return Findings (notes are dropped).
 */
QList<inspection_problem_t> parse_clang_tidy_output(const QString& output, const QString& directory);

/**
 * @brief Finds the directory that holds compile_commands.json for a project.
 * @param root      Project root.
 * @param build_dir Build directory of the active CMake profile (checked first; may be empty).
 * @return Directory, or empty if there is no compilation database.
 */
QString find_compile_database(const QString& root, const QString& build_dir);

/**
 * @brief Lists the source files of a compilation database.
 * @param database_dir Directory holding compile_commands.json.
 * @return Absolute paths of the translation units.
 */
QStringList compile_database_files(const QString& database_dir);

/**
 * @brief The clang-tidy checks used when the project has no .clang-tidy file (Settings › Editor › Inspections ›
 *        C/C++ › Clang-Tidy).
 * @return Checks string.
 */
QString clang_tidy_default_checks();

/**
 * @brief Stores the checks used when the project has no .clang-tidy file.
 * @param checks Checks string (empty = the built-in default).
 */
void set_clang_tidy_default_checks(const QString& checks);

/**
 * @brief Runs clang-tidy on a set of files with a bounded number of parallel processes.
 */
class c_clang_tidy_runner : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the runner.
     * @param parent QObject parent.
     */
    explicit c_clang_tidy_runner(QObject* parent = nullptr);

    /** @brief Stops all processes. */
    ~c_clang_tidy_runner() override;

    /**
     * @brief Starts the analysis.
     * @param files        Files to inspect.
     * @param database_dir Directory of compile_commands.json (may be empty: clang-tidy then uses default flags).
     * @param root         Project root (looked up for .clang-tidy).
     */
    void start(const QStringList& files, const QString& database_dir, const QString& root);

    /** @brief Cancels the analysis. */
    void cancel();

    /** @return True while processes are running. */
    bool is_running() const { return m_running > 0 || !m_queue.isEmpty(); }

signals:
    /**
     * @brief Progress after each file.
     * @param done  Files finished.
     * @param total Files in total.
     * @param file  File that just finished.
     */
    void progress(int done, int total, const QString& file);

    /**
     * @brief All files were inspected (or the run was cancelled).
     * @param problems  Findings.
     * @param cancelled True if cancelled.
     */
    void finished(const QList<inspection_problem_t>& problems, bool cancelled);

private:
    /** @brief Starts queued files up to the parallelism limit. */
    void pump();

    QStringList m_queue;                    ///< Files not started yet.
    QList<QProcess*> m_processes;           ///< Running processes.
    QList<inspection_problem_t> m_problems; ///< Findings so far.
    QString m_database;                     ///< compile_commands.json directory.
    QString m_root;                         ///< Project root.
    QString m_checks;                       ///< --checks argument (empty = .clang-tidy decides).
    bool m_prefer_config = true;            ///< Prefer .clang-tidy files over the IDE checks.
    int m_total = 0;                        ///< Files in total.
    int m_done = 0;                         ///< Files finished.
    int m_running = 0;                      ///< Running processes.
    bool m_cancelled = false;               ///< Cancel requested.
};

/**
 * @brief Scope chosen in "Specify Inspection Scope".
 */
enum class e_inspection_scope
{
    project,     ///< Whole project.
    uncommitted, ///< Uncommitted files.
    file         ///< The current file.
};

/**
 * @brief "Specify Inspection Scope" (Code › Inspect Code…).
 */
class c_inspect_code_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Builds the dialog.
     * @param current_file File in the editor (empty = none).
     * @param has_vcs      The project is under version control.
     * @param parent       Parent widget.
     */
    c_inspect_code_dialog(const QString& current_file, bool has_vcs, QWidget* parent = nullptr);

    /** @return Selected scope. */
    e_inspection_scope scope() const;

    /** @return "Include test sources". */
    bool include_tests() const;

private:
    QRadioButton* m_project = nullptr;     ///< "Whole project".
    QRadioButton* m_uncommitted = nullptr; ///< "Uncommitted files".
    QRadioButton* m_file = nullptr;        ///< "File '<name>'".
    QCheckBox* m_tests = nullptr;          ///< "Include test sources".
};

/**
 * @brief Inspection results: inspection › file › problem, with the problem description on the right.
 */
class c_inspection_results_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Parent widget.
     */
    explicit c_inspection_results_view(QWidget* parent = nullptr);

    /**
     * @brief Shows a "running" state.
     * @param scope_name Scope title ("Project 'demo'").
     * @param total      Files to inspect.
     */
    void begin(const QString& scope_name, int total);

    /**
     * @brief Updates the progress line.
     * @param done  Files finished.
     * @param total Files in total.
     */
    void set_progress(int done, int total);

    /**
     * @brief Shows the results.
     * @param problems Findings.
     * @param root     Project root (for relative paths).
     */
    void set_results(const QList<inspection_problem_t>& problems, const QString& root);

signals:
    /**
     * @brief A problem was activated.
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& path, int line, int column);

    /** @brief "Rerun Inspection" was clicked. */
    void rerun_requested();

private:
    QLabel* m_title = nullptr;     ///< Scope / progress line.
    QTreeWidget* m_tree = nullptr; ///< Results.
    QLabel* m_details = nullptr;   ///< Description of the selected problem.
    QString m_scope;               ///< Scope title.
};

} // namespace ts_ide
