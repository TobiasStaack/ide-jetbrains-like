/**
 * @file app/tool_window_layout.h
 * @brief Tool window stripes and anchored tool window areas with drag & drop placement like the reference.
 */
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QString>

class QLabel;
class QMenu;
class QSplitter;
class QStackedWidget;
class QVBoxLayout;
class QWidget;

namespace ts_ide
{

class c_flat_button;
class c_tool_window;

/**
 * @brief Anchor and split position of a tool window; every slot is one stripe button group.
 */
enum class e_tool_slot
{
    left,         ///< Left stripe, top group: left area, upper part.
    left_split,   ///< Left stripe, below the separator: left area, lower part.
    bottom,       ///< Left stripe, bottom group: bottom area, left part.
    right,        ///< Right stripe, top group: right area, upper part.
    right_split,  ///< Right stripe, below the separator: right area, lower part.
    bottom_split, ///< Right stripe, bottom group: bottom area, right part.
    count         ///< Number of slots.
};

/**
 * @brief Owns the left / right stripes and the six tool window areas, and moves tools between them.
 *
 * Stripe buttons can be dragged within and between stripes, and tool windows can be dragged by their header
 * onto a stripe. The placement is persisted in QSettings ("tool_windows/<slot>").
 */
class c_tool_window_layout : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the stripes and areas.
     * @param host Workspace widget that parents stripes, areas and the drag image.
     */
    explicit c_tool_window_layout(QWidget* host);

    /**
     * @brief Registers a tool window.
     * @param id     Caller-defined tool id.
     * @param key    Stable name used for persistence.
     * @param window Tool window.
     * @param button Stripe button of the tool.
     * @param slot   Default slot.
     * @param on_stripe False for tools outside the reference default layout: they start in "More Tool Windows"
     *                  and get a stripe button once opened.
     */
    void add_tool(int id, const QString& key, c_tool_window* window, c_flat_button* button, e_tool_slot slot,
                  bool on_stripe = true);

    /**
     * @brief Adds a fixed (not draggable) widget after the left split group, e.g. the "More" button.
     * @param widget Widget.
     */
    void add_left_extra(QWidget* widget);

    /**
     * @brief Places all registered tools at their persisted (or default) slots; call once after add_tool().
     */
    void restore();

    /**
     * @brief Moves every tool back to its default slot and forgets the persisted placement.
     */
    void reset();

    /**
     * @brief Returns the left stripe.
     * @return Stripe widget.
     */
    QWidget* left_stripe() const;

    /**
     * @brief Returns the right stripe.
     * @return Stripe widget.
     */
    QWidget* right_stripe() const;

    /**
     * @brief Returns the left area (left and left split).
     * @return Splitter.
     */
    QSplitter* left_area() const;

    /**
     * @brief Returns the right area (right and right split).
     * @return Splitter.
     */
    QSplitter* right_area() const;

    /**
     * @brief Returns the bottom area (bottom and bottom split).
     * @return Splitter.
     */
    QSplitter* bottom_area() const;

    /**
     * @brief Returns whether a tool window is currently shown.
     * @param id Tool id.
     * @return True if visible.
     */
    bool is_shown(int id) const;

    /**
     * @brief Returns whether any tool window is shown in the slot of a tool.
     * @param id Tool id.
     * @return True if the slot of @p id shows a tool window.
     */
    bool is_slot_busy(int id) const;

    /**
     * @brief Shows a tool window in its slot (replacing the tool shown there).
     * @param id Tool id.
     */
    void show_tool(int id);

    /**
     * @brief Hides a tool window if it is shown.
     * @param id Tool id.
     */
    void hide_tool(int id);

    /**
     * @brief Hides every tool window.
     */
    void hide_all();

    /**
     * @brief Returns the tool window that contains the focus widget.
     * @return Tool id, or -1 when the focus is outside every tool window.
     */
    int focused_tool() const;

    /**
     * @brief Returns the tool window the reference treats as active: the focused one, else the last active one.
     * @return Tool id, or -1 if none.
     */
    int active_tool() const;

    /**
     * @brief Returns the last tool window that had the focus or was opened.
     * @return Tool id, or -1 if none.
     */
    int last_active_tool() const { return m_last_active; }

    /**
     * @brief Returns the slot a tool window is placed in.
     * @param id Tool id.
     * @return Slot of the tool.
     */
    e_tool_slot slot_of(int id) const;

    /**
     * @brief Returns the tool window of a tool.
     * @param id Tool id.
     * @return Tool window, or nullptr for an unknown id.
     */
    c_tool_window* tool_window(int id) const { return m_tools.value(id).window; }

    /**
     * @brief Tells whether a tool window is shown in the side or bottom areas.
     * @param side   True to check the left and right areas, false for the bottom areas.
     * @return True if a tool window is shown there.
     */
    bool any_shown(bool side) const;

    /**
     * @brief Hides the tool windows of the side or bottom areas.
     * @param side True for the left and right areas, false for the bottom areas.
     */
    void hide_area(bool side);

    /**
     * @brief Moves a tool window (and its stripe button) to another slot and persists the placement.
     * @param id   Tool id.
     * @param slot Target slot.
     */
    void move_tool(int id, e_tool_slot slot);

    /**
     * @brief Appends the window part of the reference tool window Options menu (View Mode, Move To, Resize,
     *        Remove from Sidebar, Help) to a menu.
     * @param menu Menu to fill.
     * @param id   Tool id.
     */
    void add_window_options(QMenu* menu, int id);

    /**
     * @brief Appends the stripe button context menu (the reference ToolWindowStripeButtonPopup group: Hide,
     *        Move To, Show Tool Window Names) to a menu.
     * @param menu Menu to fill.
     * @param id   Tool id.
     */
    void add_stripe_options(QMenu* menu, int id);

    /**
     * @brief Returns the registered tool ids in registration order.
     * @return Tool ids.
     */
    QList<int> tool_ids() const;

    /**
     * @brief Returns the stripe button of a tool.
     * @param id Tool id.
     * @return Button or null for unknown ids.
     */
    c_flat_button* tool_button(int id) const;

    /**
     * @brief Returns whether a tool has a button on a stripe (false after "Remove from Sidebar").
     * @param id Tool id.
     * @return True if the stripe button is shown.
     */
    bool is_on_stripe(int id) const;

    /**
     * @brief Adds a tool's button back to its stripe or removes it, and persists the choice.
     * @param id Tool id.
     * @param on True to show the stripe button.
     */
    void set_on_stripe(int id, bool on);

    /**
     * @brief Returns whether a tool applies to the open project (the reference ToolWindowFactory.isApplicable).
     * @param id Tool id.
     * @return False while the tool is hidden everywhere, including "More Tool Windows".
     */
    bool is_available(int id) const;

    /**
     * @brief Shows or hides a tool completely, for tools that only apply to some projects.
     * @param id        Tool id.
     * @param available False to hide the window, its stripe button and its "More Tool Windows" entry.
     */
    void set_available(int id, bool available);

signals:
    /**
     * @brief A tool window was shown, hidden or moved.
     */
    void changed();

protected:
    /**
     * @brief Starts, tracks, drops and cancels drags of stripe buttons and tool window headers.
     * @param watched Stripe button, header widget, title button or the host.
     * @param event   Event.
     * @return True if the event was consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /**
     * @brief Per-tool registration.
     */
    struct tool_t
    {
        QString key;                                  ///< Persistence key.
        c_tool_window* window = nullptr;              ///< Tool window.
        c_flat_button* button = nullptr;              ///< Stripe button.
        e_tool_slot default_slot = e_tool_slot::left; ///< Slot used without persisted placement.
        e_tool_slot slot = e_tool_slot::left;         ///< Current slot.
        bool on_stripe = true;                        ///< False after "Remove from Sidebar".
        bool default_on_stripe = true;                ///< False for tools outside the default layout.
        bool available = true;                        ///< False while the tool does not apply to the project.
    };

    /**
     * @brief Drop location while dragging.
     */
    struct drop_target_t
    {
        bool valid = false;                   ///< False when the cursor is not over a stripe.
        e_tool_slot slot = e_tool_slot::left; ///< Target group.
        int index = 0;                        ///< Position among the other buttons of the group.
    };

    /**
     * @brief Creates a stripe with three button groups.
     * @param left True for the left stripe.
     * @return Stripe widget.
     */
    QWidget* make_stripe(bool left);

    /**
     * @brief Moves a tool window into another slot at a group position.
     * @param id    Tool id.
     * @param slot  Target slot.
     * @param index Position among the other buttons of the group (-1 = append).
     */
    void place(int id, e_tool_slot slot, int index);

    /**
     * @brief Shows or hides the stacks and areas according to the shown tools.
     */
    void update_areas();

    /**
     * @brief Shows the right separator only when needed.
     */
    void update_separators();

    /** @brief Writes the order of every group to QSettings. */
    void save() const;

    /**
     * @brief Returns the tool id of a stripe button, header widget or title button.
     * @param watched Object.
     * @return Tool id or -1.
     */
    int tool_of(QObject* watched) const;

    /**
     * @brief Begins dragging a tool.
     * @param id         Tool id.
     * @param from_header True when the drag started on the tool window header.
     * @param global_pos Cursor position.
     */
    void begin_drag(int id, bool from_header, const QPoint& global_pos);

    /**
     * @brief Moves the drag image and the insertion gap.
     * @param global_pos Cursor position.
     */
    void update_drag(const QPoint& global_pos);

    /**
     * @brief Ends the drag.
     * @param drop True to drop at the current target, false to cancel.
     */
    void end_drag(bool drop);

    /**
     * @brief Computes the drop location under the cursor.
     * @param global_pos Cursor position.
     * @return Target (invalid when outside the stripes).
     */
    drop_target_t target_at(const QPoint& global_pos) const;

    /**
     * @brief Converts a position among the buttons of a group (ignoring the dragged button and the gap) into a
     *        layout index.
     * @param slot  Group.
     * @param index Position among the buttons.
     * @return Layout index.
     */
    int layout_index(e_tool_slot slot, int index) const;

    /**
     * @brief Returns whether a widget of a button group is a placeholder of the drag (the gap or the split hint).
     * @param widget Widget.
     * @return True for the gap and the split hint.
     */
    bool is_placeholder(const QWidget* widget) const;

    /**
     * @brief Returns whether the split group of a stripe has no buttons apart from the dragged one.
     * @param left True for the left stripe.
     * @return True if the split group is empty.
     */
    bool is_split_empty(bool left) const;

    /**
     * @brief Shows the separators, the split hint and the dashed gap border for the current drop target.
     */
    void update_split_hint();

    /**
     * @brief Computes the area in which the dragged tool window will appear when dropped into a slot.
     * @param slot Target slot.
     * @return Rectangle in host coordinates.
     */
    QRect drop_area_rect(e_tool_slot slot) const;

    /**
     * @brief Moves the drop area highlight and the drop tooltip to the current drop target.
     */
    void update_drop_feedback();

    /**
     * @brief Switches the drag image between the stripe button and the tool window thumbnail.
     * @param drag_out True while the cursor is not over a drop target.
     */
    void set_drag_out(bool drag_out);

    QWidget* m_host;                                                     ///< Workspace widget.
    QWidget* m_left_stripe = nullptr;                                    ///< Left stripe.
    QWidget* m_right_stripe = nullptr;                                   ///< Right stripe.
    QWidget* m_left_separator = nullptr;                                 ///< Separator between left and left split.
    QWidget* m_right_separator = nullptr;                                ///< Separator between right and right split.
    QVBoxLayout* m_left_extras = nullptr;                                ///< Fixed widgets after the left split group.
    QSplitter* m_left_area = nullptr;                                    ///< Left and left split stacks.
    QSplitter* m_right_area = nullptr;                                   ///< Right and right split stacks.
    QSplitter* m_bottom_area = nullptr;                                  ///< Bottom and bottom split stacks.
    QVBoxLayout* m_groups[static_cast<int>(e_tool_slot::count)] = {};    ///< Button group of each slot.
    QStackedWidget* m_stacks[static_cast<int>(e_tool_slot::count)] = {}; ///< Area of each slot.
    int m_active[static_cast<int>(e_tool_slot::count)] = { -1, -1, -1, -1, -1, -1 }; ///< Shown tool per slot.
    QHash<int, tool_t> m_tools;                                                      ///< Registered tools.
    QList<int> m_order;                                                              ///< Registration order.
    int m_last_active = -1; ///< Last focused or opened tool window.

    int m_press_tool = -1;           ///< Tool under a pending press.
    bool m_press_header = false;     ///< The pending press is on a header.
    QPoint m_press_pos;              ///< Global position of the pending press.
    int m_drag_tool = -1;            ///< Tool being dragged (-1 = no drag).
    QLabel* m_drag_image = nullptr;  ///< Image following the cursor.
    QPoint m_drag_hotspot;           ///< Cursor offset inside the drag image.
    QWidget* m_gap = nullptr;        ///< Insertion gap shown in the target group.
    QWidget* m_split_hint = nullptr; ///< Dashed placeholder below the separator of an empty split group.
    QWidget* m_drop_area = nullptr;  ///< Highlight of the area in which the tool window will appear.
    QLabel* m_drop_tip = nullptr;    ///< "Move to ..." tooltip next to the drag image.
    QPixmap m_button_image;          ///< Drag image of the stripe button.
    QPixmap m_thumbnail_image;       ///< Drag image of the tool window, used outside every drop target.
    bool m_drag_out = false;         ///< The drag image currently shows the thumbnail.
    drop_target_t m_target;          ///< Current drop target.
};

} // namespace ts_ide
