/**
 * @file analysis/run_page_tools.h
 * @brief Extras of a Run tool window tab: the test tree (Google Test / CTest) left of the console and the
 *        reference "Sanitizers" tab with navigable stack traces.
 */
#pragma once

#include "analysis/run_output_parsers.h"

#include <QWidget>
#include <functional>

class QLabel;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace ts_ide
{

class c_flat_button;
class c_run_session;

/// Opens a file at a 1-based line and column.
using open_location_fn = std::function<void(const QString& path, int line, int column)>;

/**
 * @brief Test tree with the reference status line, filters and rerun actions.
 */
class c_test_results_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param session Session whose output is parsed.
     * @param open    Navigation callback.
     * @param parent  Parent widget.
     */
    c_test_results_view(c_run_session* session, open_location_fn open, QWidget* parent = nullptr);

    /**
     * @brief Feeds session output.
     * @param text Output chunk.
     */
    void feed(const QString& text);

    /** @brief Clears the tree for a new run. */
    void reset();

    /**
     * @brief Marks the run as finished (running tests become failed).
     * @param elapsed_ms Run time.
     */
    void finish(qint64 elapsed_ms);

    /** @return True once a test was recognised. */
    bool has_tests() const { return !m_parser.tests().isEmpty(); }

signals:
    /** @brief The first test was recognised (the panel becomes visible). */
    void tests_detected();

    /**
     * @brief A test was selected: its own output is shown instead of the whole console.
     * @param output Output lines of the test (empty = show the whole console).
     */
    void test_output_selected(const QStringList& output);

private:
    /** @brief Rebuilds the tree and the status line. */
    void rebuild();

    /** @brief Restarts the session with only the failed tests. */
    void rerun_failed();

    c_run_session* m_session = nullptr;      ///< Session.
    open_location_fn m_open;                 ///< Navigation.
    c_test_output_parser m_parser;           ///< Parser.
    QTreeWidget* m_tree = nullptr;           ///< Tree.
    QLabel* m_status = nullptr;              ///< "Tests failed: 1, passed: 2 of 3 tests – 5 ms".
    c_flat_button* m_show_passed = nullptr;  ///< "Show Passed" toggle.
    c_flat_button* m_show_ignored = nullptr; ///< "Show Ignored" toggle.
    c_flat_button* m_rerun_failed = nullptr; ///< "Rerun Failed Tests".
    qint64 m_elapsed = -1;                   ///< Total time once finished.
    bool m_finished = false;                 ///< The run ended.
    QString m_original_command;              ///< Shell command before a filtered rerun.
    QStringList m_original_arguments;        ///< Last step arguments before a filtered rerun.
    bool m_captured = false;                 ///< The originals were captured.
};

/**
 * @brief The "Sanitizers" tab: one node per report, with its stack traces below.
 */
class c_sanitizer_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param open   Navigation callback.
     * @param parent Parent widget.
     */
    explicit c_sanitizer_view(open_location_fn open, QWidget* parent = nullptr);

    /**
     * @brief Feeds session output.
     * @param text Output chunk.
     */
    void feed(const QString& text);

    /** @brief Flushes pending reports at the end of the run. */
    void finish();

    /** @brief Clears all reports. */
    void reset();

    /** @return Number of reports shown. */
    int report_count() const { return m_count; }

signals:
    /** @brief The first report arrived (the tab becomes visible). */
    void reports_detected();

private:
    /**
     * @brief Adds reports to the tree.
     * @param reports Reports.
     */
    void add(const QList<sanitizer_report_t>& reports);

    open_location_fn m_open;       ///< Navigation.
    c_sanitizer_parser m_parser;   ///< Parser.
    QTreeWidget* m_tree = nullptr; ///< Reports.
    QLabel* m_details = nullptr;   ///< Notes of the selected report.
    int m_count = 0;               ///< Reports shown.
};

/**
 * @brief Wraps the console of a Run tab with the test tree and the "Console" / "Sanitizers" tabs.
 *
 * The extras stay hidden until the output contains tests or sanitizer reports, so plain programs look unchanged.
 *
 * @param layout  Layout of the Run tab page that holds the console.
 * @param console Console widget (moved into the wrapper).
 * @param session Session whose output is parsed.
 * @param open    Navigation callback.
 */
void install_run_page_tools(QVBoxLayout* layout, QWidget* console, c_run_session* session, open_location_fn open);

} // namespace ts_ide
