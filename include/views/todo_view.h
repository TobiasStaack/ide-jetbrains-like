/**
 * @file views/todo_view.h
 * @brief "TODO" tool window: TODO / FIXME comments of the project or the current file.
 */
#pragma once

#include <QTreeWidget>
#include <QWidget>
#include <atomic>
#include <memory>
#include <vector>

class QPlainTextEdit;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief One TODO comment.
 */
struct todo_item_t
{
    QString file;   ///< Absolute file path.
    int line = 0;   ///< 1-based line.
    int column = 0; ///< 1-based column of the pattern.
    QString text;   ///< Comment text from the pattern to the end of the line.
};

/**
 * @brief TODO panel: vertical toolbar plus the tree of the reference TodoPanel.
 */
class c_todo_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_todo_view(QWidget* parent = nullptr);

    /** @brief Destroys the view and cancels a running scan. */
    ~c_todo_view() override;

    /**
     * @brief Sets the project scanned by the "Project" scope.
     * @param root Project root (empty = nothing to scan).
     */
    void set_project(const QString& root);

    /**
     * @brief Sets the file shown by the "Current File" scope and rescans it.
     * @param path Absolute file path (empty = no file).
     */
    void set_current_file(const QString& path);

    /**
     * @brief Switches between the "Project" (false) and "Current File" (true) scopes.
     * @param current_file True to only show the current file.
     */
    void set_current_file_scope(bool current_file);

    /** @brief Rescans the project in the background. */
    void refresh();

    /**
     * @brief Rescans one saved file and updates its items in the "Project" scope.
     * @param path Absolute file path.
     */
    void file_saved(const QString& path);

    /**
     * @brief Scans one file for the reference default patterns "\btodo\b.*" and "\bfixme\b.*" in comments.
     * @param path Absolute file path.
     * @return TODO items in line order.
     */
    static std::vector<todo_item_t> scan_file(const QString& path);

signals:
    /**
     * @brief Emitted when a TODO item is opened.
     * @param file   Absolute file path.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& file, int line, int column);

private:
    /** @brief Rebuilds the tree for the active scope. */
    void rebuild();

    /**
     * @brief Selects the previous or next TODO item and opens it.
     * @param step -1 for previous, +1 for next.
     */
    void select_adjacent(int step);

    /**
     * @brief Shows the reference SetTodoFilterAction popup ("Show All" and one filter per pattern).
     * @param anchor Button below which the popup opens.
     */
    void show_filter_menu(QWidget* anchor);

    /**
     * @brief Shows the reference "TodoViewGroupByGroup" popup (Packages, Flatten Packages).
     * @param anchor Button below which the popup opens.
     */
    void show_group_menu(QWidget* anchor);

    /** @brief Shows the selected item in the preview pane while Preview is on. */
    void update_preview();

    /**
     * @brief Returns whether an item passes the current filter.
     * @param item TODO item.
     * @return True if shown.
     */
    bool accepts(const todo_item_t& item) const;

    QTreeWidget* m_tree = nullptr;              ///< Result tree.
    QString m_root;                             ///< Project root.
    QString m_current_file;                     ///< File of the "Current File" scope.
    bool m_current_scope = false;               ///< True while "Current File" is selected.
    bool m_scanning = false;                    ///< True while the project scan runs.
    std::vector<todo_item_t> m_project;         ///< Items of the last project scan.
    std::vector<todo_item_t> m_file_items;      ///< Items of the current file.
    std::shared_ptr<std::atomic_bool> m_cancel; ///< Cancels the running scan.
    QString m_filter;                           ///< Pattern filter ("TODO", "FIXME"), empty = Show All.
    bool m_show_packages = false;               ///< Group By › Packages.
    bool m_flatten_packages = false;            ///< Group By › Flatten Packages.
    bool m_autoscroll = false;                  ///< Navigate with Single Click.
    bool m_preview = false;                     ///< Show Preview.
    QPlainTextEdit* m_preview_text = nullptr;   ///< Preview pane.
};

} // namespace ts_ide
