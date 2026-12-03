/**
 * @file ts_ide/widgets/title_bar.h
 * @brief Custom window header: logo, main menu, project / VCS widgets, run toolbar and window controls.
 */
#pragma once

#include <QWidget>

class QMenuBar;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief Frameless title bar that also lets the user drag the window.
 *
 * In welcome mode it shows a "TS IDE Home" breadcrumb; in project mode it shows
 * the project badge, the VCS branch widget and the run toolbar like IntelliJ's main toolbar.
 */
class c_title_bar : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Builds all header widgets.
     * @param parent Owning widget (the main window).
     */
    explicit c_title_bar(QWidget* parent = nullptr);

    /**
     * @brief Returns the inline menu bar (filled by the owner).
     * @return Menu bar.
     */
    QMenuBar* menu_bar() const;

    /**
     * @brief Switches between welcome mode and project mode.
     * @param project_name Project name (empty = welcome mode).
     */
    void set_project(const QString& project_name);

    /**
     * @brief Updates the VCS widget text.
     * @param branch Current branch (empty shows "Version Control").
     */
    void set_branch(const QString& branch);

    /**
     * @brief Updates the run configuration selector.
     * @param name Configuration name ("Current File", "CMake", …).
     */
    void set_run_configuration(const QString& name);

    /**
     * @brief Shows the type icon of the selected configuration in the selector.
     * @param icon_name SVG resource name (empty = no icon).
     */
    void set_run_configuration_icon(const QString& icon_name);

    /**
     * @brief Toggles the run button between "Run" and "Stop".
     * @param running True while a process is running.
     */
    void set_running(bool running);

    /**
     * @brief Opens the inline main menu (hamburger behaviour).
     */
    void show_main_menu();

signals:
    /// Minimise button.
    void minimize_requested();
    /// Maximise / restore button.
    void maximize_requested();
    /// Close button.
    void close_requested();
    /// Search icon.
    void search_requested();
    /**
     * @brief Settings (gear) button.
     * @param global_pos Position below the button.
     */
    void gear_requested(const QPoint& global_pos);
    /**
     * @brief Project widget clicked.
     * @param global_pos Position below the widget.
     */
    void project_menu_requested(const QPoint& global_pos);
    /**
     * @brief VCS widget clicked.
     * @param global_pos Position below the widget.
     */
    void vcs_menu_requested(const QPoint& global_pos);
    /**
     * @brief Run configuration selector clicked.
     * @param global_pos Position below the selector.
     */
    void run_config_menu_requested(const QPoint& global_pos);
    /// Run (or Stop) button.
    void run_requested();
    /// Build button.
    void build_requested();
    /**
     * @brief Kebab ("more actions") button.
     * @param global_pos Position below the button.
     */
    void more_requested(const QPoint& global_pos);

protected:
    /**
     * @brief Starts a compositor-driven window move.
     * @param event Mouse press event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Toggles maximisation on double click.
     * @param event Mouse event.
     */
    void mouseDoubleClickEvent(QMouseEvent* event) override;

    /**
     * @brief Paints the subtle project colour glow behind the left part of the header.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    /**
     * @brief Hides the inline menu bar again when no menu is open.
     */
    void hide_menu_bar_if_idle();

    QMenuBar* m_menu_bar = nullptr;        ///< Inline main menu.
    QWidget* m_project_widgets = nullptr;  ///< Project badge + VCS widget.
    QWidget* m_run_widgets = nullptr;      ///< Run configuration + run / build buttons.
    c_flat_button* m_home = nullptr;       ///< "TS IDE Home" breadcrumb (welcome mode).
    c_flat_button* m_project = nullptr;    ///< Project name button.
    c_flat_button* m_vcs = nullptr;        ///< VCS branch button.
    c_flat_button* m_run_config = nullptr; ///< Run configuration selector.
    c_flat_button* m_run = nullptr;        ///< Run / stop button.
    QWidget* m_badge = nullptr;            ///< Project initials badge.
    QString m_project_name;                ///< Current project name.
};

} // namespace ts_ide
