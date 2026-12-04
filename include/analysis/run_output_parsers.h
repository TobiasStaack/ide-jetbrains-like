/**
 * @file analysis/run_output_parsers.h
 * @brief Incremental parsers for program output: Google Sanitizers reports and unit test progress (Google Test and
 *        CTest), the data behind the reference "Sanitizers" tab and test tree of the Run tool window.
 */
#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace ts_ide
{

/**
 * @brief One stack frame of a sanitizer report.
 */
struct sanitizer_frame_t
{
    int index = 0;    ///< Frame number (#N).
    QString function; ///< Function (may be empty).
    QString file;     ///< Source file (empty if the frame has no location).
    int line = 0;     ///< 1-based line (0 if unknown).
    int column = 0;   ///< 1-based column (0 if unknown).
    QString module;   ///< Binary the frame belongs to when there is no source location.
};

/**
 * @brief A titled stack trace inside a report ("READ of size 4 ...", "freed by thread T0 here:").
 */
struct sanitizer_section_t
{
    QString title;                   ///< Section header line.
    QList<sanitizer_frame_t> frames; ///< Frames.
};

/**
 * @brief One complete sanitizer report.
 */
struct sanitizer_report_t
{
    QString tool;                        ///< "AddressSanitizer", "ThreadSanitizer", ...
    QString title;                       ///< Error kind ("heap-use-after-free", "runtime error: ...").
    QString summary;                     ///< SUMMARY line (without the "SUMMARY: " prefix).
    QList<sanitizer_section_t> sections; ///< Stack traces.
    QStringList notes;                   ///< Other report lines (shadow bytes, descriptions).
};

/**
 * @brief Collects sanitizer reports from streamed output.
 */
class c_sanitizer_parser
{
public:
    /**
     * @brief Feeds output text (may contain partial lines).
     * @param text Output chunk.
     * @return Reports that were completed by this chunk.
     */
    QList<sanitizer_report_t> feed(const QString& text);

    /**
     * @brief Flushes a pending report at the end of the process.
     * @return The pending report, if any.
     */
    QList<sanitizer_report_t> finish();

    /** @brief Forgets all state (new run). */
    void reset();

private:
    /**
     * @brief Processes one complete line.
     * @param line Line without the newline.
     * @param done Receives completed reports.
     */
    void line(const QString& line, QList<sanitizer_report_t>& done);

    QString m_partial;           ///< Incomplete last line.
    bool m_active = false;       ///< Inside a report.
    sanitizer_report_t m_report; ///< Report being collected.
};

/**
 * @brief Parses one stack frame line ("    #1 0x55d in main /src/a.cpp:5:3").
 * @param line  Output line.
 * @param frame Receives the frame.
 * @return True if the line is a frame.
 */
bool parse_sanitizer_frame(const QString& line, sanitizer_frame_t& frame);

/**
 * @brief State of one test.
 */
enum class e_test_status
{
    running, ///< Started, no result yet.
    passed,  ///< Passed.
    failed,  ///< Failed or crashed.
    ignored  ///< Skipped or disabled.
};

/**
 * @brief One test in the tree.
 */
struct test_result_t
{
    QString suite;                                ///< Suite / fixture ("Math"); empty for CTest tests.
    QString name;                                 ///< Test name.
    e_test_status state = e_test_status::running; ///< State.
    qint64 duration_ms = -1;                      ///< Duration (-1 if unknown).
    QStringList output;                           ///< Output lines printed while the test ran.
    QString failure_file;                         ///< First failure location (may be empty).
    int failure_line = 0;                         ///< 1-based line of the first failure.
};

/**
 * @brief Recognises Google Test and CTest progress lines in streamed output.
 */
class c_test_output_parser
{
public:
    /**
     * @brief Which framework produced the output.
     */
    enum class e_kind
    {
        none,         ///< No tests seen yet.
        gtest,        ///< Google Test.
        ctest,        ///< CTest.
        web,          ///< Jest / Vitest verbose reporter.
        teamcity,     ///< TeamCity service messages (Catch2 "-r teamcity").
        junit,        ///< JUnit XML at the end of the run (doctest "-r=junit").
        boost,        ///< Boost.Test with "--log_level=test_suite".
        junit_console, ///< JUnit Platform console launcher tree ("--details=tree").
        dotnet         ///< dotnet test console logger ("Passed Ns.Class.Method [3 ms]").
    };

    /**
     * @brief Feeds output text.
     * @param text Output chunk.
     * @return True if the test list changed.
     */
    bool feed(const QString& text);

    /** @brief Forgets all tests (new run). */
    void reset();

    /**
     * @brief Parses output that is only complete at the end of the run (JUnit XML).
     * @return True if the test list changed.
     */
    bool finish();

    /** @return Tests in the order they started. */
    const QList<test_result_t>& tests() const { return m_tests; }

    /** @return Detected framework. */
    e_kind kind() const { return m_kind; }

private:
    /**
     * @brief Processes one complete line.
     * @param line Line.
     * @return True if the test list changed.
     */
    bool line(const QString& line);

    /**
     * @brief Finds or adds a test.
     * @param suite Suite.
     * @param name  Name.
     * @return The test.
     */
    test_result_t& test(const QString& suite, const QString& name);

    /**
     * @brief Handles one TeamCity service message line.
     * @param text Line.
     * @return True if the test list changed.
     */
    bool teamcity(const QString& text);

    /**
     * @brief Handles one Boost.Test log line.
     * @param text Line.
     * @return True if the test list changed.
     */
    bool boost(const QString& text);

    QString m_partial;            ///< Incomplete last line.
    QString m_xml;                ///< Collected JUnit XML.
    QStringList m_suites;         ///< Open TeamCity / Boost suites.
    QList<test_result_t> m_tests; ///< Tests.
    int m_current = -1;           ///< Index of the running Google Test test.
    e_kind m_kind = e_kind::none; ///< Framework.
    QStringList m_junit_path;     ///< Containers of the JUnit console tree above the current line.
};

} // namespace ts_ide
