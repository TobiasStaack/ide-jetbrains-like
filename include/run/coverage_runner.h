/**
 * @file run/coverage_runner.h
 * @brief "Run with Coverage": instrumented build and run, then gcov / llvm-cov / coverage.py collection.
 */
#pragma once

#include <QHash>
#include <QMap>
#include <QObject>
#include <QString>

#include <functional>
#include <vector>

namespace ts_ide
{

class c_cmake_service;
class c_run_service;
class c_run_session;

/**
 * @brief Coverage state of one line (the reference LineCoverage FULL / PARTIAL / NONE).
 */
enum class e_line_coverage
{
    none = 0,    ///< Executable, never executed.
    partial = 1, ///< Executed, but not every branch was taken.
    full = 2     ///< Executed and every branch taken.
};

/**
 * @brief Coverage of one source file.
 */
struct coverage_file_t
{
    QString path;                     ///< Absolute path.
    QMap<int, e_line_coverage> lines; ///< 1-based line → state (only executable lines).
    int branches_total = 0;           ///< Branch count.
    int branches_covered = 0;         ///< Taken branches.

    /** @return Number of executable lines. */
    int lines_total() const { return static_cast<int>(lines.size()); }

    /** @return Number of executed lines. */
    int lines_covered() const;
};

/**
 * @brief One coverage suite (a "Run with Coverage" result).
 */
struct coverage_report_t
{
    QString name;                       ///< Suite name ("app").
    QString tool;                       ///< Collector ("gcov", "llvm-cov", "coverage.py").
    std::vector<coverage_file_t> files; ///< Files under the project root.
};

/**
 * @brief Parses the output of "gcov --json-format --stdout" (one JSON document per line, several runs may be
 *        concatenated); lines that several translation units contain are merged.
 * @param json   gcov output.
 * @param root   Project root (files outside are dropped).
 * @param ignore Directory whose files are dropped (the build directory).
 * @return Files.
 */
std::vector<coverage_file_t> parse_gcov_json(const QByteArray& json, const QString& root, const QString& ignore);

/**
 * @brief Parses "llvm-cov export -format=text" output.
 * @param json   llvm-cov output.
 * @param root   Project root.
 * @param ignore Directory whose files are dropped.
 * @return Files.
 */
std::vector<coverage_file_t> parse_llvm_cov_json(const QByteArray& json, const QString& root, const QString& ignore);

/**
 * @brief Parses a coverage.py JSON report ("coverage json").
 * @param json coverage.py report.
 * @param root Project root.
 * @return Files.
 */
std::vector<coverage_file_t> parse_coverage_py_json(const QByteArray& json, const QString& root);

/**
 * @brief Parses an lcov tracefile (".info": SF / DA / BRDA records).
 * @param text Tracefile contents.
 * @param root Project root (relative SF paths are resolved against it).
 * @return Files.
 */
std::vector<coverage_file_t> parse_lcov(const QByteArray& text, const QString& root);

/**
 * @brief Loads an external coverage report (the reference "Import External Coverage Report…"): gcov JSON (also
 *        ".gcov.json.gz"), llvm-cov export JSON, coverage.py JSON or an lcov tracefile, detected from the content.
 * @param path  Report file.
 * @param root  Project root.
 * @param error Receives the reason if nothing could be read.
 * @return Report (empty files on failure).
 */
coverage_report_t import_coverage_report(const QString& path, const QString& root, QString* error);

/**
 * @brief Writes an HTML coverage report (the reference "Generate Coverage Report…"): index.html with the
 *        Element / Line / Branch table and one page per file with the lines coloured by coverage.
 * @param report    Report.
 * @param root      Project root.
 * @param directory Output directory (created if needed).
 * @param error     Receives the reason on failure.
 * @return Path of index.html, or empty on failure.
 */
QString write_coverage_html(const coverage_report_t& report, const QString& root, const QString& directory,
                            QString* error);

/**
 * @brief Runs a target or script with coverage instrumentation and collects the result.
 */
class c_coverage_runner : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the runner.
     * @param runner Run service that executes the steps (owned elsewhere).
     * @param cmake  CMake service for the active profile and target (owned elsewhere).
     * @param parent Owner.
     */
    c_coverage_runner(c_run_service* runner, c_cmake_service* cmake, QObject* parent = nullptr);

    /**
     * @brief Sets the project root.
     * @param root Project root.
     */
    void set_root(const QString& root);

    /**
     * @brief Runs the current CMake target with coverage (gcov for gcc, llvm-cov for clang).
     * @param target Executable target (empty = the CMake service's current target).
     * @return False with an error message if nothing can be run.
     */
    bool run_cmake_target(const QString& target = QString());

    /**
     * @brief Runs a Python script under coverage.py.
     * @param script Absolute script path.
     * @return False with an error message if coverage.py is not installed.
     */
    bool run_python(const QString& script);

    /** @return True if "python3 -m coverage" is available. */
    static bool has_coverage_py();

signals:
    /**
     * @brief Coverage data was collected.
     * @param report Report.
     */
    void report_ready(const coverage_report_t& report);

    /**
     * @brief A message for the notification area.
     * @param text  Message.
     * @param error True for errors.
     */
    void notification(const QString& text, bool error);

private:
    /**
     * @brief Collects the report in the background once a session finished.
     * @param session Session.
     * @param collect Collector that runs off the GUI thread.
     */
    void collect_after(c_run_session* session, std::function<coverage_report_t()> collect);

    c_run_service* m_runner = nullptr;  ///< Run service.
    c_cmake_service* m_cmake = nullptr; ///< CMake service.
    QString m_root;                     ///< Project root.
};

} // namespace ts_ide
