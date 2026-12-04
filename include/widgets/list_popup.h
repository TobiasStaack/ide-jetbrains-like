/**
 * @file widgets/list_popup.h
 * @brief Titled list popup with speed search and submenus (the reference ListPopup created by
 *        JBPopupFactory.createActionGroupPopup with ActionSelectionAid.SPEEDSEARCH).
 */
#pragma once

#include <QIcon>
#include <QPointer>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;
class QListWidget;
class QListWidgetItem;

namespace ts_ide
{

/**
 * @brief Small icon button painted at the right end of the selected row (the reference ActionUtil.INLINE_ACTIONS).
 */
struct list_popup_inline_t
{
    QIcon icon;                         ///< 16 px icon.
    QString tooltip;                    ///< Tooltip text.
    std::function<void()> on_triggered; ///< Called after the popup chain closed.
};

/**
 * @brief One row of a c_list_popup.
 */
struct list_popup_item_t
{
    QString text;                                             ///< Row text.
    QString hint;                                             ///< Grey text after the row text (JBColor.GRAY spans).
    QString shortcut;                                         ///< Right aligned grey shortcut text (e.g. "Alt+1").
    QIcon icon;                                               ///< Optional 16 px icon painted in the icon column.
    bool enabled = true;                                      ///< False paints the row disabled and skips it.
    bool separator = false;                                   ///< True makes the row a separator line.
    bool checked = false;                                     ///< True paints a check mark in the icon column.
    std::function<void()> on_triggered;                       ///< Called after the popup chain closed.
    std::function<std::vector<list_popup_item_t>()> children; ///< Non-null makes the row a submenu.
    QString separator_text;     ///< Caption of a separator row (the reference Separator.create(text)).
    bool perform_group = false; ///< A row with children that runs on_triggered on click (the
                                ///< reference setPerformGroup); the chevron or Right opens it.
    bool keep_open = false;     ///< Clicking runs on_triggered without closing the popup.
    std::vector<list_popup_inline_t> inline_actions; ///< Buttons shown on the right of the selected row.

    /**
     * @brief Creates a separator row.
     * @return Separator item.
     */
    static list_popup_item_t make_separator()
    {
        list_popup_item_t item;
        item.separator = true;
        item.enabled = false;
        return item;
    }

    /**
     * @brief Creates a separator row with a caption (the reference new UI group header).
     * @param text Caption.
     * @return Separator item.
     */
    static list_popup_item_t make_separator(const QString& text)
    {
        list_popup_item_t item = make_separator();
        item.separator_text = text;
        return item;
    }
};

/**
 * @brief Rounded popup list with an optional title, speed search filtering and nested submenus.
 */
class c_list_popup : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the popup (shown with show_above() or show_at()).
     * @param title      Header text (empty = no header).
     * @param items      Rows.
     * @param icon_space True to reserve the 16 px icon column (the reference EmptyIcon.ICON_16 rows).
     * @param parent     Owner (used for the font); deleted on close.
     */
    c_list_popup(const QString& title, std::vector<list_popup_item_t> items, bool icon_space, QWidget* parent);

    /**
     * @brief Shows the popup above a widget, left aligned with it (status bar widget popups).
     * @param anchor Widget the popup belongs to.
     */
    void show_above(QWidget* anchor);

    /**
     * @brief Shows the popup with its top left corner at a global position, kept on the screen.
     * @param global_pos Top left corner.
     */
    void show_at(const QPoint& global_pos);

    /**
     * @brief Sets the minimum width of the popup (the reference JBPopup.setMinimumSize).
     * @param width Minimum width in pixels.
     */
    void set_min_width(int width);

    /**
     * @brief Replaces all rows, keeping the popup open (the reference refilter after a keep-open toggle).
     * @param items New rows.
     */
    void set_items(std::vector<list_popup_item_t> items);

protected:
    /**
     * @brief Paints the rounded background and border (Popup.background / Popup.borderColor).
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Handles keys and hover on the list.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if the event was consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

    /**
     * @brief Forwards keys that reach the popup itself.
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override;

    /**
     * @brief Focuses the list once shown.
     * @param event Show event.
     */
    void showEvent(QShowEvent* event) override;

private:
    std::vector<list_popup_item_t> m_items; ///< Rows, indexed by the list rows.
    QLabel* m_title = nullptr;              ///< Header.
    QLabel* m_search = nullptr;             ///< Speed search text.
    QListWidget* m_list = nullptr;          ///< Rows.
    QString m_filter;                       ///< Speed search pattern.
    QPointer<c_list_popup> m_parent_popup;  ///< Popup that opened this submenu.
    QPointer<c_list_popup> m_child;         ///< Open submenu.
    int m_min_width = 0;                    ///< Minimum popup width.

    /**
     * @brief Handles one key press.
     * @param event Key event.
     * @return True if consumed.
     */
    bool handle_key(QKeyEvent* event);

    /**
     * @brief Applies the speed search pattern: hides non-matching rows and separators, selects the first match.
     * @param filter Pattern (case-insensitive substring).
     */
    void set_filter(const QString& filter);

    /**
     * @brief Activates a row: opens its submenu or closes the popup chain and runs its action.
     * @param item Row (may be null).
     */
    void activate(QListWidgetItem* item);

    /**
     * @brief Opens the submenu of a row next to it.
     * @param item Row with children.
     */
    void open_submenu(QListWidgetItem* item);

    /**
     * @brief Fills the list widget from m_items.
     */
    void populate();

    /**
     * @brief Returns the inline button under a viewport position.
     * @param row Row.
     * @param pos Viewport position.
     * @return Index into the row's inline actions, or -1.
     */
    int inline_action_at(QListWidgetItem* row, const QPoint& pos) const;

    /**
     * @brief Closes the whole popup chain and runs an action.
     * @param action Action (may be empty).
     */
    void close_chain_and_run(std::function<void()> action);

    /** @brief Resizes the list to its visible rows, keeping the bottom edge for popups above the anchor. */
    void fit_list();
};

} // namespace ts_ide
