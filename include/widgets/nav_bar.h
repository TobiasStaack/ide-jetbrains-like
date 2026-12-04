/**
 * @file widgets/nav_bar.h
 * @brief Navigation bar (breadcrumbs) shown at the left of the status bar, with its child popups.
 */
#pragma once

#include <QPointer>
#include <QWidget>

#include <vector>

namespace ts_ide
{

class c_nav_popup;

/**
 * @brief The reference "NewNavBarPanel" placed in the status bar: project › dir › … › file.
 *
 * A single click selects an item and opens a popup with its children above it; choosing a folder in the popup
 * extends the bar and opens the next popup, choosing a file activates it. A double click activates the item.
 */
class c_nav_bar : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the navigation bar.
     * @param parent Owning widget.
     */
    explicit c_nav_bar(QWidget* parent = nullptr);

    /**
     * @brief Rebuilds the items for a file inside a project (closes an open popup).
     * @param project_root Project root (may be empty).
     * @param file_path    Active file (empty = only the project).
     */
    void set_location(const QString& project_root, const QString& file_path);

    /**
     * @brief Returns the preferred size (all items fully visible).
     * @return Size hint.
     */
    QSize sizeHint() const override;

    /**
     * @brief Returns the minimum size; the bar may shrink and then clips its leading items.
     * @return Minimum size hint.
     */
    QSize minimumSizeHint() const override;

signals:
    /**
     * @brief An item was activated (file: open it, directory: reveal it in the project view).
     * @param path Absolute path of the item.
     */
    void activated(const QString& path);

protected:
    /**
     * @brief Paints chevrons, highlights, icons and names.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Selects the item under the mouse and opens its popup.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Activates the item under the mouse.
     * @param event Mouse event.
     */
    void mouseDoubleClickEvent(QMouseEvent* event) override;

    /**
     * @brief Tracks the hovered item.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

    /**
     * @brief Clears the hovered item.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override;

private:
    /** @brief One bar item. */
    struct item_t
    {
        QString path;             ///< Absolute path.
        QString name;             ///< Shown name.
        bool dir = false;         ///< True for directories.
        bool module_root = false; ///< True for the project root (the reference module content root).
    };

    std::vector<item_t> m_items;   ///< Items from the root to the file.
    std::vector<QRect> m_rects;    ///< Item component rectangles (chevron included) before scrolling.
    int m_hovered = -1;            ///< Hovered item index.
    int m_selected = -1;           ///< Selected item index (while its popup is open).
    QPointer<c_nav_popup> m_popup; ///< Open child popup.

    /** @brief Recomputes m_rects from the items and the font. */
    void layout_items();

    /**
     * @brief Returns the horizontal scroll offset that keeps the last item visible.
     * @return Offset (zero or negative).
     */
    int scroll_offset() const;

    /**
     * @brief Returns the item at a widget position.
     * @param pos Position.
     * @return Item index or -1.
     */
    int item_at(const QPoint& pos) const;

    /**
     * @brief Selects an item and shows the popup with its children (nothing for files or empty folders).
     * @param index Item index.
     * @param children Children to list (empty = read them from disk).
     * @param initial Child to preselect (empty = the next bar item, else the first).
     */
    void show_popup(int index, const QStringList& children = QStringList(), const QString& initial = QString());

    /**
     * @brief Handles a child chosen in the popup (the reference autoExpand / popupLoop).
     * @param index Bar item whose popup was open.
     * @param child Chosen child path.
     */
    void complete(int index, const QString& child);

    /** @brief Closes the popup and clears the selection. */
    void close_popup();
};

} // namespace ts_ide
