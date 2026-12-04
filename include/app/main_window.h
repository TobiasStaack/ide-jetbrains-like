/**
 * @file app/main_window.h
 * @brief Top-level frameless window: title bar, welcome screen / project workspace and status bar.
 */
#pragma once

#include <QElapsedTimer>
#include <QStringList>
#include <QWidget>

class QStackedWidget;

namespace ts_ide
{

class c_ide_view;
class c_menu_factory;
class c_projects_panel;
class c_search_everywhere;
class c_status_bar;
class c_title_bar;

/**
 * @brief Main application window replicating IntelliJ IDEA's window chrome and flows.
 */
class c_main_window : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the window and all child widgets.
     * @param parent Optional parent (normally nullptr).
     */
    explicit c_main_window(QWidget* parent = nullptr);

    /**
     * @brief Opens a project directory or a single file.
     * @param path Directory or file.
     */
    void open_path(const QString& path);

protected:
    /**
     * @brief Paints the outer frame background.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Asks to save modified files before closing.
     * @param event Close event.
     */
    void closeEvent(QCloseEvent* event) override;

    /**
     * @brief Autosaves when the window is deactivated.
     * @param event Change event.
     */
    void changeEvent(QEvent* event) override;

    /**
     * @brief Starts a compositor resize when pressing on the window border.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Updates the resize cursor near the window border.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

    /**
     * @brief Detects "Double Shift" application-wide.
     * @param watched Watched object.
     * @param event   Event.
     * @return Always false (events are never consumed).
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

    /**
     * @brief Accepts files and folders dragged from outside onto the frame, title bar, stripes or welcome screen.
     * @param event Drag enter event.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;

    /**
     * @brief Keeps accepting file drags while the mouse moves.
     * @param event Drag move event.
     */
    void dragMoveEvent(QDragMoveEvent* event) override;

    /**
     * @brief Opens a dropped folder as a project and dropped files in the editor.
     * @param event Drop event.
     */
    void dropEvent(QDropEvent* event) override;

private:
    /**
     * @brief Collects the local files and folders of a drag.
     * @param event Drag or drop event.
     * @return Absolute local paths (empty when the drag carries no files).
     */
    static QStringList dropped_paths(const QDropEvent* event);

    /**
     * @brief Central action dispatcher for menus, shortcuts and Search Everywhere.
     * @param id Action identifier.
     */
    void dispatch(const QString& id);

    /**
     * @brief Shows the workspace for a project (empty = light edit mode).
     * @param root Project directory.
     */
    void show_ide(const QString& root);

    /** @brief Returns to the welcome screen (closing the project). */
    void show_welcome();

    /**
     * @brief Adds a project to the recent list and persists it.
     * @param root Project directory.
     */
    void remember_project(const QString& root);

    /**
     * @brief Opens the settings dialog on a page.
     * @param page Page title (empty = default page).
     */
    void open_settings(const QString& page = QString());

    /**
     * @brief Creates a new file via a save dialog and opens it.
     * @param suffix Default suffix ("txt", "md").
     */
    void create_new_file(const QString& suffix);

    /**
     * @brief Shows the project switcher popup of the title bar.
     * @param global_pos Position.
     */
    void show_project_menu(const QPoint& global_pos);

    /**
     * @brief Computes which window edges are under a point.
     * @param pos Position in window coordinates.
     * @return Edges (empty if not near the border).
     */
    Qt::Edges edges_at(const QPoint& pos) const;

    c_title_bar* m_title = nullptr;          ///< Title bar.
    c_status_bar* m_status = nullptr;        ///< Status bar.
    QStackedWidget* m_pages = nullptr;       ///< Welcome / IDE pages.
    c_projects_panel* m_projects = nullptr;  ///< Welcome: projects panel.
    c_ide_view* m_ide = nullptr;             ///< Project workspace.
    c_menu_factory* m_menus = nullptr;       ///< Menu factory.
    c_search_everywhere* m_search = nullptr; ///< Search Everywhere popup.
    QStringList m_recent_projects;           ///< Recent project roots.
    QElapsedTimer m_shift_timer;             ///< Measures the Double Shift interval.
    bool m_shift_clean = false;              ///< Last Shift press had no other key in between.
};

} // namespace ts_ide
