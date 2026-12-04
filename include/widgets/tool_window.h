/**
 * @file widgets/tool_window.h
 * @brief Generic tool window: island with a header row (title, tabs, actions) and content.
 */
#pragma once

#include "core/theme.h"
#include "widgets/island.h"
#include "widgets/list_popup.h"

#include <QAbstractButton>
#include <QList>

class QHBoxLayout;
class QVBoxLayout;
class QButtonGroup;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief Icon-only toolbar button like the reference ActionButton: hover and pressed fill, toggled state and the
 *        grey "disabled icon" of the reference GrayFilter.
 */
class c_action_button : public QAbstractButton
{
    Q_OBJECT

public:
    /**
     * @brief Creates the button.
     * @param svg      Icon resource name inside ":/icons/" (without ".svg").
     * @param text     Action text, shown in the tooltip and in the overflow popup.
     * @param shortcut Shortcut shown after the text in the tooltip (may be empty).
     * @param parent   Owning widget.
     */
    c_action_button(const QString& svg, const QString& text, const QString& shortcut = {}, QWidget* parent = nullptr);

    /**
     * @brief Changes the icon.
     * @param svg Icon resource name.
     */
    void set_svg(const QString& svg);

    /**
     * @brief Returns the icon resource name.
     * @return Resource name.
     */
    QString svg() const;

    /**
     * @brief Shows the reference dropdown corner on the icon (an action group that opens a popup).
     * @param dropdown True for a popup group.
     */
    void set_dropdown(bool dropdown);

    /**
     * @brief Returns the 22x22 size of the reference ActionToolbar.DEFAULT_MINIMUM_BUTTON_SIZE.
     * @return Size hint.
     */
    QSize sizeHint() const override;

    /**
     * @brief Draws an icon resource, greyed with the reference GrayFilter when disabled.
     * @param painter Active painter.
     * @param rect    Target rectangle (16x16 for toolbar icons).
     * @param svg     Icon resource name.
     * @param enabled False to draw the disabled variant.
     */
    static void paint_icon(QPainter& painter, const QRectF& rect, const QString& svg, bool enabled);

protected:
    /**
     * @brief Paints the background and the icon.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;
    /**
     * @brief Starts the hover fill.
     * @param event Enter event.
     */
    void enterEvent(QEnterEvent* event) override;
    /**
     * @brief Ends the hover fill.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override;

private:
    QString m_svg;           ///< Icon resource name.
    bool m_hovered = false;  ///< Mouse over the button.
    bool m_dropdown = false; ///< Draws the dropdown corner.
};

/**
 * @brief Toolbar with the reference NOWRAP layout strategy: actions that do not fit are hidden behind a chevron, and
 *        hovering or clicking the chevron shows them in a popup toolbar (ActionToolbarImpl auto popup).
 */
class c_action_toolbar : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates an empty toolbar.
     * @param orientation Qt::Horizontal (header toolbars) or Qt::Vertical (console side toolbars).
     * @param parent      Owning widget.
     */
    explicit c_action_toolbar(Qt::Orientation orientation, QWidget* parent = nullptr);

    /**
     * @brief Disconnects the item destruction handlers before the members go away.
     */
    ~c_action_toolbar() override;

    /**
     * @brief Adds an icon button at the end.
     * @param svg      Icon resource name.
     * @param text     Action text.
     * @param shortcut Shortcut shown in the tooltip.
     * @return The button.
     */
    c_action_button* add_action(const QString& svg, const QString& text, const QString& shortcut = {});

    /**
     * @brief Inserts an arbitrary widget (reparented into the toolbar).
     * @param index  Position (-1 = end).
     * @param widget Widget.
     */
    void insert_widget(int index, QWidget* widget);

    /**
     * @brief Returns the position of a widget.
     * @param widget Widget.
     * @return Index, or -1.
     */
    int index_of(QWidget* widget) const;

    /** @brief Adds a separator (the reference MySeparator: 7 px with a 1 px line). */
    void add_separator();

    /**
     * @brief Sets the gaps around each button (the reference ActionButtonBorder).
     * @param directional Gap along the toolbar direction on each side.
     * @param orthogonal  Gap across the toolbar on each side.
     */
    void set_button_gaps(int directional, int orthogonal);

    /**
     * @brief Returns the size that shows every action.
     * @return Size hint.
     */
    QSize sizeHint() const override;

    /**
     * @brief Returns the minimum size: the chevron alone, since overflowing actions move into the popup.
     * @return Minimum size hint.
     */
    QSize minimumSizeHint() const override;

protected:
    /**
     * @brief Lays the actions out again.
     * @param event Resize event.
     */
    void resizeEvent(QResizeEvent* event) override;
    /**
     * @brief Paints separators and the overflow chevron.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;
    /**
     * @brief Opens the overflow popup when the mouse reaches the chevron (reference processMouseMotionEvent).
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;
    /**
     * @brief Opens the overflow popup on a click on the chevron.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;
    /**
     * @brief Relayouts when an action is shown or hidden.
     * @param watched Child.
     * @param event   Event.
     * @return Always false.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Places the items and computes the chevron area. */
    void relayout();
    /** @brief Shows the actions in a popup toolbar. */
    void show_overflow_popup();
    /**
     * @brief Whether an item takes space (visible, or hidden while keeping its size like hover-only actions).
     * @param item Item.
     * @return True if it takes space.
     */
    static bool takes_space(QWidget* item);
    /**
     * @brief Returns the cell length of an item along the toolbar direction, including the button gaps.
     * @param item Item.
     * @return Length.
     */
    int item_length(QWidget* item) const;

    Qt::Orientation m_orientation; ///< Layout direction.
    QList<QWidget*> m_items;       ///< Buttons, widgets and separators in order.
    int m_directional = 0;         ///< Button gap along the direction.
    int m_orthogonal = 0;          ///< Button gap across the direction.
    int m_first_outside = -1;      ///< First item that does not fit (-1 = all fit).
    QRect m_chevron;               ///< Area that shows the chevron (empty = none).
    bool m_layout_pending = false; ///< Relayout queued.
};

/**
 * @brief Content tab of a tool window header (the reference ContentTabLabel painted by IslandsTabPainter): a rounded
 *        pill with a border while selected, blue while the tool window is focused, with an optional close button.
 */
class c_content_tab : public QAbstractButton
{
    Q_OBJECT

public:
    /**
     * @brief Creates the tab.
     * @param text     Tab text.
     * @param closable True to show the close button (the reference closeTabIcon).
     * @param parent   Owning widget.
     */
    c_content_tab(const QString& text, bool closable, QWidget* parent = nullptr);

    /**
     * @brief Tells whether the tab shows a close button.
     * @return True for a closable tab.
     */
    bool is_closable() const { return m_closable; }

    /**
     * @brief Returns the size of text, insets and close button.
     * @return Size hint.
     */
    QSize sizeHint() const override;

signals:
    /// Emitted when the close button is clicked.
    void close_requested();

protected:
    /**
     * @brief Paints the pill, the text and the close button.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;
    /**
     * @brief Tracks the hover state.
     * @param event Enter event.
     */
    void enterEvent(QEnterEvent* event) override;
    /**
     * @brief Tracks the hover state.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override;
    /**
     * @brief Tracks the close button hover.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;
    /**
     * @brief Closes the tab on a click on the close button or a middle click.
     * @param event Mouse event.
     */
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    /** @return Rectangle of the close button. */
    QRect close_rect() const;

    bool m_closable;            ///< Shows the close button.
    bool m_hovered = false;     ///< Mouse over the tab.
    bool m_close_hover = false; ///< Mouse over the close button.
};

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
    int add_tab(const QString& text, bool closable = false);

    /**
     * @brief Removes a tab; the previous tab (or the first) becomes selected when it was the current one.
     * @param index Tab index returned by add_tab().
     */
    void remove_tab(int index);

    /**
     * @brief Shows tab actions after the tabs (the reference ToolWindowEx.setTabActions()): a "+" button that emits
     *        new_tab_requested() and a dropdown (AllIcons.Toolbar.Expand) with further actions.
     * @param tooltip  Tooltip of the + button.
     * @param dropdown Builds the rows of the dropdown popup when it opens (empty function = no dropdown).
     */
    void set_tab_actions(const QString& tooltip, std::function<std::vector<list_popup_item_t>()> dropdown);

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
     * @brief Returns the number of tabs.
     * @return Tab count.
     */
    int tab_count() const;

    /**
     * @brief Selects the next or previous tab cyclically and emits tab_changed(), like the reference NextTab action.
     * @param forward True for the next tab.
     */
    void select_adjacent_tab(bool forward);

    /**
     * @brief Tells whether the selected tab can be closed (the reference ContentManager.canCloseContents()).
     * @return True if the selected tab is closable.
     */
    bool can_close_current_tab() const;

    /**
     * @brief Asks the owner to close the selected tab by emitting tab_close_requested().
     */
    void close_current_tab();

    /**
     * @brief Adds an icon button to the left action group (after the tabs).
     * @param icon    Button icon.
     * @param tooltip Tooltip text.
     * @return The created button.
     */
    c_flat_button* add_left_action(e_icon icon, const QString& tooltip);

    /**
     * @brief Adds an icon button to the right action group (before the kebab menu).
     * @param icon        Button icon.
     * @param tooltip     Tooltip title (the action text).
     * @param shortcut    Shortcut shown in grey after the title (may be empty).
     * @param description Optional tooltip description.
     * @return The created button.
     */
    c_flat_button* add_action(e_icon icon, const QString& tooltip, const QString& shortcut = {},
                              const QString& description = {});

    /**
     * @brief Hides a header action completely (the reference action is invisible), or makes it available again.
     *
     * Available actions are shown while the mouse is over the tool window, like every header action.
     *
     * @param button    Button returned by add_action().
     * @param available False to hide the button even on hover.
     */
    void set_action_available(QWidget* button, bool available);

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
     * @brief Emitted when the Options (kebab) button is clicked.
     * @param global_pos Global position below the button where the popup opens.
     */
    void options_requested(const QPoint& global_pos);
    /**
     * @brief Emitted when the user picks another tab.
     * @param index New tab index.
     */
    void tab_changed(int index);
    /**
     * @brief Emitted when the close button of a closable tab was clicked; the receiver calls remove_tab().
     * @param index Tab index.
     */
    void tab_close_requested(int index);
    /// Emitted by the + button after enable_new_tab().
    void new_tab_requested();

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

    /**
     * @brief Creates a 22x22 header toolbar button like the reference ActionButton.
     * @param icon Button icon.
     * @return The button (not yet added to a layout).
     */
    c_flat_button* make_action_button(e_icon icon);

    QList<QWidget*> m_hover_actions;         ///< Right header buttons shown on hover only.
    QList<QWidget*> m_unavailable;           ///< Hover buttons whose action is currently invisible.
    QVBoxLayout* m_root = nullptr;           ///< Vertical layout (header + content).
    QHBoxLayout* m_header = nullptr;         ///< Header row layout.
    QWidget* m_header_widget = nullptr;      ///< Header row (drag handle).
    int m_left_insert = 1;                   ///< Insert position for tabs / left actions.
    c_action_toolbar* m_actions = nullptr;   ///< Right toolbar (actions, Options, Hide) with overflow chevron.
    QButtonGroup* m_tabs = nullptr;          ///< Exclusive tab group.
    int m_next_tab = 0;                      ///< Id of the next tab.
    c_flat_button* m_new_tab = nullptr;      ///< "+" (New Tab) button.
    c_flat_button* m_tab_list = nullptr;     ///< Tab actions dropdown button.
    QWidget* m_content = nullptr;            ///< Current content widget.
    c_flat_button* m_title = nullptr;        ///< Title button.
    c_flat_button* m_kebab = nullptr;        ///< Kebab button.
};

} // namespace ts_ide
