/**
 * @file ts_ide/app/projects_panel.h
 * @brief Left "Projects and Files" island of the welcome screen.
 */
#pragma once

#include <QWidget>

class QLineEdit;
class QListWidget;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief Panel offering open / new / clone actions, a project search box and the recent project list.
 */
class c_projects_panel : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Builds the panel content.
     * @param parent Owning widget.
     */
    explicit c_projects_panel(QWidget* parent = nullptr);

    /**
     * @brief Replaces the recent project list.
     * @param projects Absolute project directories, newest first.
     */
    void set_recent_projects(const QStringList& projects);

signals:
    /// "Open" clicked.
    void open_requested();
    /**
     * @brief "New" clicked.
     * @param global_pos Position for the drop-down menu.
     */
    void new_requested(const QPoint& global_pos);
    /// "Clone Repository" clicked.
    void clone_requested();
    /**
     * @brief A recent project was activated.
     * @param path Project directory.
     */
    void recent_activated(const QString& path);
    /**
     * @brief "Remove from Recent Projects" chosen.
     * @param path Project directory.
     */
    void recent_removed(const QString& path);

protected:
    /**
     * @brief Paints the rounded island background and separators.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    /** @brief Applies the search filter to the list. */
    void filter();

    QLineEdit* m_search = nullptr;   ///< "Search projects" input.
    QListWidget* m_recent = nullptr; ///< Recent projects.
    int m_separator_top = 0;         ///< Y of the line above the search box.
    int m_separator_bottom = 0;      ///< Y of the line below the search box.
};

} // namespace ts_ide
