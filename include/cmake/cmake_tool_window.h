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
class c_console_view;
class c_tool_window;

/**
 * @brief Per-profile configure consoles plus the left toolbar and gear menu of the reference CMake tool window.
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

    c_cmake_service* m_service = nullptr;      ///< Model.
    QTabBar* m_tabs = nullptr;                 ///< Profile tabs.
    QStackedWidget* m_pages = nullptr;         ///< Consoles.
    QHash<QString, c_console_view*> m_consoles; ///< Profile → console.
    bool m_soft_wrap = false;                  ///< Soft-wrap toggle.
};

} // namespace ts_ide
