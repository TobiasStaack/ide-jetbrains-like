/**
 * @file views/problems_view.h
 * @brief "Problems" tool window: compiler / interpreter diagnostics of the last build or run.
 */
#pragma once

#include "run/run_service.h"

#include <QTreeWidget>
#include <vector>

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
    QString m_current_file;            ///< File for the "File" scope.
};

} // namespace ts_ide
