/**
 * @file web/npm_view.h
 * @brief The npm tool window: package.json files and their scripts, as in the reference.
 */
#pragma once

#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_tool_window;

/**
 * @brief Content of the npm tool window.
 */
class c_npm_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_npm_view(QWidget* parent = nullptr);

    /** @brief Releases the toolbar state bindings before the child widgets are destroyed. */
    ~c_npm_view() override;

    /**
     * @brief Tells whether a project has a package.json (the tool window is only offered then).
     * @param root Project root.
     * @return True if root/package.json exists.
     */
    static bool applies(const QString& root);

    /**
     * @brief Sets the project and reloads the tree.
     * @param root Project root.
     */
    void set_project(const QString& root);

    /**
     * @brief Adds the toolbar actions of the reference to the tool window header.
     * @param window Tool window.
     */
    void install_actions(c_tool_window* window);

    /**
     * @brief Re-reads all package.json files ("Reload Scripts").
     */
    void reload();

signals:
    /**
     * @brief A script should run.
     * @param package_json Path of the package.json.
     * @param script       Script name.
     */
    void run_requested(const QString& package_json, const QString& script);

    /**
     * @brief The run configuration of a script should be edited.
     * @param package_json Path of the package.json.
     * @param script       Script name.
     */
    void edit_requested(const QString& package_json, const QString& script);

    /**
     * @brief A location should be opened ("Jump to Source").
     * @param path File.
     * @param line 1-based line.
     */
    void location_requested(const QString& path, int line);

private:
    /**
     * @brief Returns the package.json files shown (detected root file plus added files).
     * @return Absolute paths.
     */
    QStringList files() const;

    /**
     * @brief Stores the added / removed files of the project.
     * @param added   Added files.
     * @param removed Removed (hidden) files.
     */
    void store_files(const QStringList& added, const QStringList& removed);

    /**
     * @brief Runs the script of an item (scripts only).
     * @param item Tree item.
     */
    void run_item(QTreeWidgetItem* item);

    /**
     * @brief Shows the context menu of an item.
     * @param pos Position in viewport coordinates.
     */
    void show_menu(const QPoint& pos);

    QTreeWidget* m_tree = nullptr; ///< package.json files and scripts.
    QString m_root;                ///< Project root.
    bool m_sort_by_name = false;   ///< "Sort by › Name" instead of definition order.
};

} // namespace ts_ide
