/**
 * @file cmake/cmake_tool_window.h
 * @brief Content of the reference "CMake" tool window: one console tab per profile with the configure output.
 */
#pragma once

#include <QHash>
#include <QWidget>

class QStackedWidget;
class QTabBar;

namespace ts_ide
{

class c_cmake_service;
class c_action_button;
class c_action_toolbar;
class c_console_view;
class c_tool_window;

/**
 * @brief Per-profile configure consoles of the reference CMake tool window.
 *
 * The header shows one tab per enabled profile. Each console has two vertical toolbars on its left, like the
 * reference CMakeOutputConsole: the CMake actions (Reload, Stop, Open CMakeCache File, gear popup) and the console
 * actions (Previous / Next message, Soft-Wrap, Scroll to the End, Print, Clear All).
 */
class c_cmake_tool_window : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the content and installs actions / header tabs into the frame.
     * @param service CMake service.
     * @param frame   Tool window frame ("CMake").
     */
    c_cmake_tool_window(c_cmake_service* service, c_tool_window* frame);

signals:
    /** @brief "CMake Settings" was chosen. */
    void settings_requested();
    /** @brief A "file:line" link in the output was activated. */
    void location_activated(const QString& path, int line, int column);
    /** @brief Output arrived (the IDE may show the tool window on errors). */
    void attention_requested();

private:
    /** @brief Recreates the profile tabs. */
    void rebuild_tabs();
    /** @brief Console of a profile (created on demand). */
    c_console_view* console(const QString& profile);
    /** @brief Appends text with the reference colouring (errors red). */
    void append(const QString& profile, const QString& text, bool error);
    /** @brief Moves the cursor to the next / previous "CMake Error" / "CMake Warning" message. */
    void step_message(bool forward);
    /** @brief Currently shown console. */
    c_console_view* current_console() const;
    /** @brief Updates the enabled and toggled state of the toolbar actions (the reference update()). */
    void update_actions();
    /**
     * @brief Shows the gear popup of the reference (CMake Settings, profile and reload actions).
     * @param anchor Button the popup opens next to.
     */
    void show_gear_menu(QWidget* anchor);
    /**
     * @brief Returns the profile of the selected tab.
     * @return Profile name (empty if none).
     */
    QString current_profile() const;
    /**
     * @brief Returns CMakeCache.txt of the selected profile.
     * @return Absolute path (empty if there is no profile).
     */
    QString cache_file() const;

    c_cmake_service* m_service = nullptr;      ///< Model.
    QTabBar* m_tabs = nullptr;                 ///< Profile tabs.
    QStackedWidget* m_pages = nullptr;         ///< Consoles.
    QHash<QString, c_console_view*> m_consoles; ///< Profile → console.
    bool m_soft_wrap = false;                  ///< Soft-wrap toggle.
    bool m_scroll_to_end = true;               ///< "Scroll to the End" toggle (follows new output).
    c_action_button* m_stop = nullptr;         ///< "Stop CMake Project Reload".
    c_action_button* m_cache = nullptr;        ///< "Open CMakeCache File".
    c_action_button* m_previous = nullptr;     ///< "Previous Error/Warning".
    c_action_button* m_next = nullptr;         ///< "Next Error/Warning".
    c_action_button* m_wrap = nullptr;         ///< "Soft-Wrap".
    c_action_button* m_scroll = nullptr;       ///< "Scroll to the End".
    c_action_button* m_clear = nullptr;        ///< "Clear All".
};

} // namespace ts_ide
