/**
 * @file views/coverage_view.h
 * @brief "Coverage" tool window content: the reference CoverageView table (Element, Line %, Branch %).
 */
#pragma once

#include "run/coverage_runner.h"

#include <QHash>
#include <QWidget>

class QLabel;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

/**
 * @brief Coverage tree table of the last coverage suite.
 */
class c_coverage_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_coverage_view(QWidget* parent = nullptr);

    /**
     * @brief Sets the project root (the tree shows paths relative to it).
     * @param root Project root.
     */
    void set_project(const QString& root);

    /**
     * @brief Shows a coverage suite.
     * @param report Report.
     */
    void set_report(const coverage_report_t& report);

    /** @brief Removes the coverage data (the reference "Hide Coverage" action). */
    void clear();

    /** @return True if a suite is shown. */
    bool has_report() const { return !m_report.files.empty(); }

    /** @return The shown suite. */
    const coverage_report_t& report() const { return m_report; }

    /** @return Name of the shown suite. */
    QString suite_name() const { return m_report.name; }

    /**
     * @brief Returns the gutter marks of a file.
     * @param path Absolute path.
     * @return 0-based line → e_line_coverage as int (empty if the file has no coverage).
     */
    QHash<int, int> editor_marks(const QString& path) const;

    /**
     * @brief Toggles "Hide Fully Covered Files".
     * @param hide True to hide files with 100% line coverage.
     */
    void set_hide_fully_covered(bool hide);

    /** @return True if fully covered files are hidden. */
    bool hide_fully_covered() const { return m_hide_full; }

    /**
     * @brief Toggles opening the selected file in the editor.
     * @param on True to autoscroll.
     */
    void set_autoscroll(bool on);

    /** @return True if autoscroll to source is on. */
    bool autoscroll() const { return m_autoscroll; }

    /**
     * @brief Formats "<percent>% (<covered>/<total>)" like the reference percent columns.
     * @param covered Covered count.
     * @param total   Total count.
     * @return Text (empty for total 0).
     */
    static QString percent_text(int covered, int total);

signals:
    /**
     * @brief A file node was activated.
     * @param file   Absolute file path.
     * @param line   1-based line of the first uncovered line (1 if all are covered).
     * @param column Always 1.
     */
    void location_activated(const QString& file, int line, int column);

    /** @brief The shown suite changed (editors repaint their gutter). */
    void report_changed();

private:
    /** @brief Rebuilds the tree from the report. */
    void rebuild();

    QStackedWidget* m_stack = nullptr; ///< Empty state / table.
    QLabel* m_empty = nullptr;         ///< "No coverage results."
    QTreeWidget* m_tree = nullptr;     ///< Element / Line, % / Branch, %.
    QString m_root;                    ///< Project root.
    coverage_report_t m_report;        ///< Shown suite.
    QHash<QString, int> m_index;       ///< Path → index into m_report.files.
    bool m_hide_full = false;          ///< Hide fully covered files.
    bool m_autoscroll = false;         ///< Open the selected file.
};

} // namespace ts_ide
