/**
 * @file widgets/title_bar.h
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
     * @brief Updates the CMake profile switcher in front of the run widget (the reference execution target combo).
     * @param profile Selected profile name (empty hides the switcher, e.g. for a non-CMake configuration).
     * @param warning True shows the reference warning icon (the profile cannot be loaded).
     */
    void set_profile(const QString& profile, bool warning = false);

    /**
     * @brief Shows or hides the Build button of the run widget (the reference hides it while it is disabled).
     * @param visible True to show it.
     */
    void set_build_visible(bool visible);

    /**
     * @brief Switches the run widget between idle and running: the run button becomes a green "Rerun" button and a
     *        red "Stop" button appears, like the reference.
     * @param running True while a process is running.
     */
    void set_running(bool running);

    /**
     * @brief Applies the reference executor and Stop action states to the run widget buttons.
     * @param can_run  True if Run and Debug can start the selected configuration (ExecutorAction.update()).
     * @param can_stop True if anything can be stopped; Stop is hidden otherwise (StopAction in NewUiRunToolbar).
     */
    void set_run_actions(bool can_run, bool can_stop);

    /**
     * @brief Opens the inline main menu (hamburger behaviour).
     */
    void show_main_menu();

    /**
     * @brief Returns the centre of the project badge, where the reference centres the project gradient.
     * @return X position in title bar coordinates, or -1 without a project.
     */
    int gradient_center_x() const;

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
    /**
     * @brief CMake profile switcher clicked.
     * @param global_pos Position below the switcher.
     */
    void profile_menu_requested(const QPoint& global_pos);
    /** @brief Run button clicked while nothing runs. */
    void run_requested();
    /** @brief Run button clicked while the selected configuration runs (the reference shows "Rerun" then). */
    void rerun_requested();
    /** @brief Debug button clicked. */
    void debug_requested();
    /** @brief Stop button clicked (only visible while running). */
    void stop_requested();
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
    c_flat_button* m_profile = nullptr;    ///< CMake profile switcher.
    c_flat_button* m_build = nullptr;      ///< Build button of the run widget.
    c_flat_button* m_run = nullptr;        ///< Run / rerun button.
    c_flat_button* m_debug = nullptr;      ///< Debug button.
    c_flat_button* m_stop = nullptr;       ///< Stop button (visible while running).
    bool m_running = false;                ///< True while the selected configuration runs.
    QWidget* m_badge = nullptr;            ///< Project initials badge.
    QString m_project_name;                ///< Current project name.
};

} // namespace ts_ide
