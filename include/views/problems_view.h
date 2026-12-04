/**
 * @file views/problems_view.h
 * @brief "Problems" tool window: compiler / interpreter diagnostics of the last build or run.
 */
#pragma once

#include "run/run_service.h"

#include <QTreeWidget>
#include <vector>

class QMenu;
class QPlainTextEdit;

namespace ts_ide
{

/**
 * @brief Lists problems either for the current file or for the whole project.
 */
class c_problems_view : public QTreeWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_problems_view(QWidget* parent = nullptr);

    /**
     * @brief Adds a diagnostic (duplicates are ignored).
     * @param problem Diagnostic.
     */
    void add_problem(const problem_t& problem);

    /** @brief Removes all diagnostics. */
    void clear_problems();

    /**
     * @brief Replaces the language-server problems of one file (build problems are kept).
     * @param path     File.
     * @param problems New problems (analysis flag is set automatically).
     */
    void set_analysis_problems(const QString& path, std::vector<problem_t> problems);

    /**
     * @brief Switches between "File" (true) and "Project Errors" (false) scope.
     * @param file_scope True to only show the current file.
     */
    void set_file_scope(bool file_scope);

    /**
     * @brief Sets the file used by the "File" scope.
     * @param path Absolute file path (empty = no file).
     */
    void set_current_file(const QString& path);

    /**
     * @brief Returns the number of errors and warnings.
     * @param errors   Receives the error count.
     * @param warnings Receives the warning count.
     */
    void counts(int& errors, int& warnings) const;

    /**
     * @brief Appends the reference "ProblemsView.Options" popup: Show severity filters, Sort By and Group by Tool.
     * @param menu Menu to fill.
     */
    void fill_options(QMenu* menu);

    /**
     * @brief Returns whether Quick Fixes applies, like ShowProblemsViewQuickFixesAction: a problem node is selected.
     * @return True if a problem is selected.
     */
    bool can_show_quick_fixes() const;

    /** @brief Opens the selected problem and asks for its quick fixes. */
    void show_quick_fixes();

    /**
     * @brief Creates the preview pane shown next to the tree while Preview is on.
     * @param parent Owner of the pane.
     * @return Read-only text view.
     */
    QPlainTextEdit* create_preview(QWidget* parent);

    /**
     * @brief Turns the preview pane on or off (the reference ProblemsView.ShowPreview).
     * @param on True to show the preview.
     */
    void set_preview(bool on);

    /** @brief Returns whether Preview is on. */
    bool preview() const { return m_preview; }

signals:
    /**
     * @brief A problem was activated.
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& path, int line, int column);

    /** @brief Emitted whenever the problem list changes. */
    void problems_changed();

    /**
     * @brief Quick fixes were requested for a problem.
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void quick_fixes_requested(const QString& path, int line, int column);

protected:
    /**
     * @brief Paints the empty-state text ("No problems in …").
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    /** @brief Rebuilds the tree for the current scope. */
    void rebuild();

    std::vector<problem_t> m_problems; ///< All diagnostics.
    bool m_file_scope = true;          ///< Show only the current file.
    bool m_show_errors = true;         ///< Show › Errors.
    bool m_show_warnings = true;       ///< Show › Warnings.
    bool m_sort_by_severity = true;    ///< Sort By › Severity.
    bool m_sort_by_name = false;       ///< Sort By › Name.
    bool m_sort_folders_first = true;  ///< Sort By › Folders First.
    bool m_group_by_tool = false;      ///< Group by Tool.
    bool m_preview = false;            ///< Show Preview.
    QPlainTextEdit* m_preview_text = nullptr; ///< Preview pane (created by create_preview()).
    QString m_current_file;            ///< File for the "File" scope.
};

} // namespace ts_ide
