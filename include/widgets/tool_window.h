/**
 * @file widgets/tool_window.h
 * @brief Generic tool window: island with a header row (title, tabs, actions) and content.
 */
#pragma once

#include "core/theme.h"
#include "widgets/island.h"

#include <QList>

class QHBoxLayout;
class QVBoxLayout;
class QButtonGroup;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief Tool window frame matching IntelliJ's "Project", "Terminal", "Problems" … panels.
 */
class c_tool_window : public c_island
{
    Q_OBJECT

public:
    /**
     * @brief Creates the frame.
     * @param title         Title shown on the left of the header.
     * @param title_chevron True to append a drop-down chevron to the title.
     * @param parent        Owning widget.
     */
    c_tool_window(const QString& title, bool title_chevron, QWidget* parent = nullptr);

    /**
     * @brief Adds a pill-style tab next to the title.
     * @param text Tab label.
     * @return Index of the new tab.
     */
    int add_tab(const QString& text);

    /**
     * @brief Inserts an arbitrary widget into the header after the title (e.g. a closable tab bar).
     * @param widget Widget (reparented).
     */
    void add_header_widget(QWidget* widget);

    /**
     * @brief Selects a tab programmatically.
     * @param index Tab index returned by add_tab().
     */
    void set_current_tab(int index);

    /**
     * @brief Returns the selected tab index (-1 if there are no tabs).
     * @return Current tab.
     */
    int current_tab() const;

    /**
     * @brief Adds an icon button to the left action group (after the tabs).
     * @param icon    Button icon.
     * @param tooltip Tooltip text.
     * @return The created button.
     */
    c_flat_button* add_left_action(e_icon icon, const QString& tooltip);

    /**
     * @brief Adds an icon button to the right action group (before the kebab menu).
     * @param icon    Button icon.
     * @param tooltip Tooltip text.
     * @return The created button.
     */
    c_flat_button* add_action(e_icon icon, const QString& tooltip);

    /**
     * @brief Installs the content widget below the header.
     * @param content Widget to embed; ownership is transferred.
     */
    void set_content(QWidget* content);

    /**
     * @brief Returns the kebab ("more") button so callers can attach a menu.
     * @return Kebab button.
     */
    c_flat_button* kebab_button() const;

    /**
     * @brief Returns the title button (clickable when it has a chevron).
     * @return Title button.
     */
    c_flat_button* title_button() const;

    /**
     * @brief Returns the header row, which also serves as the drag handle of the tool window.
     * @return Header widget.
     */
    QWidget* header_widget() const;

signals:
    /// Emitted when the minimise ("—") button is clicked.
    void hide_requested();
    /**
     * @brief Emitted when the user picks another tab.
     * @param index New tab index.
     */
    void tab_changed(int index);

protected:
    /**
     * @brief Shows the header actions while the mouse is over the tool window (IntelliJ behaviour).
     * @param event Enter event.
     */
    void enterEvent(QEnterEvent* event) override;
    /**
     * @brief Hides the header actions again.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override;

private:
    /**
     * @brief Registers a header button that is only visible on hover.
     * @param button Button.
     */
    void add_hover_action(QWidget* button);

    QList<QWidget*> m_hover_actions;  ///< Right header buttons shown on hover only.
    QVBoxLayout* m_root = nullptr;    ///< Vertical layout (header + content).
    QHBoxLayout* m_header = nullptr;  ///< Header row layout.
    QWidget* m_header_widget = nullptr; ///< Header row (drag handle).
    int m_left_insert = 1;            ///< Insert position for tabs / left actions.
    int m_right_insert = 0;           ///< Insert position for right actions.
    QButtonGroup* m_tabs = nullptr;   ///< Exclusive tab group.
    QWidget* m_content = nullptr;     ///< Current content widget.
    c_flat_button* m_title = nullptr; ///< Title button.
    c_flat_button* m_kebab = nullptr; ///< Kebab button.
};

} // namespace ts_ide
