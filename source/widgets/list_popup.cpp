/**
 * @file widgets/list_popup.cpp
 * @brief Implementation of c_list_popup.
 */
#include "widgets/list_popup.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ts_ide
{

namespace
{

constexpr int k_list_border = 5;           ///< The reference popup list border (JBUI.Borders.empty(5)).
constexpr int k_row_height = 26;           ///< Popup row height in the new UI (List row plus selection insets).
constexpr int k_separator_height = 9;      ///< PopupMenuSeparator.height.
constexpr int k_separator_indent = 10;     ///< PopupMenuSeparator.withToEdge (horizontal inset of the line).
constexpr int k_text_inset = 8;            ///< Popup.Selection.innerInsets left / right.
constexpr int k_icon_gap = 6;              ///< Gap between the icon column and the text.
constexpr int k_shortcut_gap = 16;         ///< Minimum gap between the row text and the shortcut.
constexpr int k_max_rows = 15;             ///< The reference ListPopup default maximum row count before scrolling.
constexpr qreal k_selection_arc = 8;       ///< Popup.Selection.arc (diameter).
constexpr qreal k_popup_radius = 8;        ///< Corner radius of the popup window.
constexpr int k_index_role = Qt::UserRole; ///< Item data role holding the index into the item vector.
constexpr int k_caption_height = 22;       ///< Height of a separator caption (the reference group header label).
constexpr int k_inline_size = 22;          ///< Width of one inline action button.
constexpr int k_inline_gap = 2;            ///< Gap between inline action buttons.

/**
 * @brief Returns the rectangle of an inline action button of a row.
 * @param row_rect     Row rectangle.
 * @param item         Row.
 * @param index        Index of the inline action.
 * @return Button rectangle.
 */
QRect inline_rect(const QRect& row_rect, const list_popup_item_t& item, int index)
{
    const int count = static_cast<int>(item.inline_actions.size());
    int right = row_rect.x() + row_rect.width() - 3 - (item.children ? 16 + k_text_inset : 0);
    right -= (count - 1 - index) * (k_inline_size + k_inline_gap);
    return QRect(right - k_inline_size, row_rect.y() + (row_rect.height() - k_inline_size) / 2, k_inline_size,
                 k_inline_size);
}

/**
 * @brief Returns the x position where the chevron of a row with children starts.
 * @param row_rect Row rectangle.
 * @return X position.
 */
int chevron_left(const QRect& row_rect)
{
    return row_rect.x() + row_rect.width() - k_text_inset - 16;
}

/**
 * @brief Paints the rows (the reference PopupListElementRenderer).
 */
class c_list_popup_delegate : public QStyledItemDelegate
{
public:
    /**
     * @brief Creates the delegate.
     * @param items      Rows of the popup.
     * @param icon_space True to reserve the icon column.
     * @param parent     Owner.
     */
    c_list_popup_delegate(const std::vector<list_popup_item_t>& items, bool icon_space, QObject* parent)
        : QStyledItemDelegate(parent), m_items(items), m_icon_space(icon_space)
    {
    }

    /**
     * @brief Paints a row.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Model index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        const list_popup_item_t& item = m_items[index.data(k_index_role).toInt()];
        const QRect rect = option.rect;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (item.separator && !item.separator_text.isEmpty())
        {
            // The reference new UI group header: a separator line (not on the first row) above a grey caption.
            if (index.row() > 0)
            {
                painter->setPen(QPen(pal.menu_border, 1));
                const qreal y = rect.top() + k_separator_height / 2 + 0.5;
                painter->drawLine(QPointF(rect.left() + k_separator_indent - k_list_border, y),
                                  QPointF(rect.right() - k_separator_indent + k_list_border, y));
            }
            QFont font = option.font;
            font.setPixelSize(std::max(9, QFontInfo(option.font).pixelSize() - 1));
            painter->setFont(font);
            painter->setPen(pal.text_muted);
            painter->drawText(QRect(rect.x() + k_text_inset, rect.bottom() - k_caption_height + 1,
                                    rect.width() - 2 * k_text_inset, k_caption_height),
                              Qt::AlignVCenter | Qt::AlignLeft, item.separator_text);
            painter->restore();
            return;
        }
        if (item.separator)
        {
            // Menu.separatorColor, one pixel stripe in the middle of the row.
            painter->setPen(QPen(pal.menu_border, 1));
            const qreal y = rect.center().y() + 0.5;
            painter->drawLine(QPointF(rect.left() + k_separator_indent - k_list_border, y),
                              QPointF(rect.right() - k_separator_indent + k_list_border, y));
            painter->restore();
            return;
        }
        if ((option.state & QStyle::State_Selected) && item.enabled)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.selection);
            painter->drawRoundedRect(rect, k_selection_arc / 2, k_selection_arc / 2);
        }
        int x = rect.x() + k_text_inset;
        if (m_icon_space)
        {
            if (!item.icon.isNull())
            {
                item.icon.paint(painter, QRect(x, rect.y() + (rect.height() - 16) / 2, 16, 16));
            }
            else if (item.checked)
            {
                c_icon_painter::draw_svg(*painter, QRectF(x, rect.y() + (rect.height() - 16) / 2.0, 16, 16),
                                         QStringLiteral("checkmark"), item.enabled ? pal.icon : pal.text_disabled);
            }
            x += 16 + k_icon_gap;
        }
        // QRect::right() is one pixel short of the row width that sizeHint() measured.
        int right = rect.x() + rect.width() - k_text_inset - (item.children ? 16 : 0);
        const bool selected = (option.state & QStyle::State_Selected) && item.enabled;
        if (selected && !item.inline_actions.empty())
        {
            // The reference shows the inline actions only on the hovered / selected row, replacing the shortcut.
            for (int i = 0; i < static_cast<int>(item.inline_actions.size()); ++i)
            {
                const QRect button = inline_rect(rect, item, i);
                // A fixed 16 px icon centred with integer maths, like the reference's inline action buttons.
                const QRect icon_rect(button.left() + (button.width() - 16) / 2, button.top() + (button.height() - 16) / 2,
                                      16, 16);
                item.inline_actions[i].icon.paint(painter, icon_rect);
            }
            right = inline_rect(rect, item, 0).left() - k_icon_gap;
        }
        else if (!item.shortcut.isEmpty())
        {
            // The reference PopupListElementRenderer shortcut label: right aligned, MenuItem.acceleratorForeground
            // (MenuItem.acceleratorSelectionForeground on the selected row).
            painter->setFont(option.font);
            painter->setPen(!item.enabled ? pal.text_disabled : selected ? pal.accelerator_selected : pal.accelerator);
            painter->drawText(QRect(x, rect.y(), right - x, rect.height()), Qt::AlignVCenter | Qt::AlignRight,
                              item.shortcut);
            right -= option.fontMetrics.horizontalAdvance(item.shortcut) + k_shortcut_gap;
        }
        painter->setFont(option.font);
        // List.selectionForeground on the selected row.
        painter->setPen(!item.enabled ? pal.text_disabled : selected ? pal.selection_text : pal.text);
        const QRect text_rect(x, rect.y(), right - x, rect.height());
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft,
                          option.fontMetrics.elidedText(item.text, Qt::ElideRight, text_rect.width()));
        if (!item.hint.isEmpty())
        {
            // The reference "&nbsp;&nbsp;<span style='color:gray'>" hint after the text.
            const int hint_x = x + option.fontMetrics.horizontalAdvance(item.text + QStringLiteral("  "));
            painter->setPen(pal.text_muted);
            painter->drawText(QRect(hint_x, rect.y(), std::max(0, right - hint_x), rect.height()),
                              Qt::AlignVCenter | Qt::AlignLeft, item.hint);
        }
        if (item.children)
        {
            c_icon_painter::draw_svg(
                *painter, QRectF(rect.right() - k_text_inset - 16, rect.y() + (rect.height() - 16) / 2.0, 16, 16),
                QStringLiteral("chevron_right"), item.enabled ? pal.icon : pal.text_disabled);
        }
        painter->restore();
    }

    /**
     * @brief Returns the row size.
     * @param option Style option.
     * @param index  Model index.
     * @return Size.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const list_popup_item_t& item = m_items[index.data(k_index_role).toInt()];
        if (item.separator)
        {
            if (!item.separator_text.isEmpty())
            {
                const int caption = k_text_inset * 2 + option.fontMetrics.horizontalAdvance(item.separator_text);
                return QSize(caption, (index.row() > 0 ? k_separator_height : 0) + k_caption_height);
            }
            return QSize(0, k_separator_height);
        }
        // Fractional advances are rounded up, otherwise elidedText() in paint() cuts the widest row.
        const QFontMetricsF metrics(option.font);
        int width = 2 * k_text_inset + static_cast<int>(std::ceil(metrics.horizontalAdvance(item.text)));
        if (!item.hint.isEmpty())
        {
            width += option.fontMetrics.horizontalAdvance(QStringLiteral("  ") + item.hint);
        }
        if (!item.shortcut.isEmpty())
        {
            width += k_shortcut_gap + option.fontMetrics.horizontalAdvance(item.shortcut);
        }
        width += m_icon_space ? 16 + k_icon_gap : 0;
        width += item.children ? 16 + 2 * k_text_inset : 0;
        return QSize(width, k_row_height);
    }

private:
    const std::vector<list_popup_item_t>& m_items; ///< Rows (owned by the popup).
    bool m_icon_space;                             ///< Reserve the icon column.
};

} // namespace

c_list_popup::c_list_popup(const QString& title, std::vector<list_popup_item_t> items, bool icon_space, QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), m_items(std::move(items))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_TranslucentBackground);
    const palette_t& pal = get_palette();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1 + k_list_border);
    layout->setSpacing(0);

    // Popup.Header: bold title with the 12,10,10,10 header insets of the new UI (no separate background).
    m_title = new QLabel(title, this);
    QFont bold = m_title->font();
    bold.setBold(true);
    m_title->setFont(bold);
    on_theme_changed(m_title, [=]() { const palette_t& pal = get_palette(); m_title->setStyleSheet(QStringLiteral("QLabel { color: %1; padding: 8px 12px 6px 12px; }").arg(pal.text.name())); });
    m_title->setVisible(!title.isEmpty());
    layout->addWidget(m_title);

    // Speed search field shown once the user types.
    m_search = new QLabel(this);
    on_theme_changed(m_search, [=]() { const palette_t& pal = get_palette(); m_search->setStyleSheet(QStringLiteral("QLabel { color: %1; padding: 4px 12px; border-bottom: 1px solid %2; }")
                                .arg(pal.text.name(), pal.menu_border.name())); });
    m_search->hide();
    layout->addWidget(m_search);

    m_list = new QListWidget(this);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setItemDelegate(new c_list_popup_delegate(m_items, icon_space, m_list));
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    m_list->setStyleSheet(QStringLiteral("QListWidget { background: transparent; outline: none; }"));
    m_list->viewport()->setAutoFillBackground(false);
    m_list->installEventFilter(this);
    m_list->viewport()->installEventFilter(this);
    auto* list_row = new QHBoxLayout();
    list_row->setContentsMargins(k_list_border, title.isEmpty() ? k_list_border : 0, k_list_border, 0);
    list_row->addWidget(m_list);
    layout->addLayout(list_row);

    populate();
    // The reference popup preselects the first enabled row; hover moves the selection.
    connect(m_list, &QListWidget::itemEntered, this,
            [this](QListWidgetItem* row)
            {
                if (row->flags() & Qt::ItemIsEnabled)
                {
                    m_list->setCurrentItem(row);
                    if (m_child && m_items[row->data(k_index_role).toInt()].children == nullptr)
                    {
                        m_child->close();
                    }
                }
            });
    fit_list();
}

void c_list_popup::populate()
{
    m_list->clear();
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i)
    {
        const list_popup_item_t& item = m_items[i];
        auto* row = new QListWidgetItem(m_list);
        row->setText(item.text);
        row->setData(k_index_role, i);
        if (!item.enabled || item.separator)
        {
            row->setFlags(Qt::NoItemFlags);
        }
        if (!m_list->currentItem() && item.enabled && !item.separator)
        {
            m_list->setCurrentItem(row);
        }
    }
}

void c_list_popup::set_items(std::vector<list_popup_item_t> items)
{
    const int current = m_list->currentRow();
    if (m_child)
    {
        m_child->close();
    }
    m_items = std::move(items);
    populate();
    if (current >= 0 && current < m_list->count() && (m_list->item(current)->flags() & Qt::ItemIsEnabled))
    {
        m_list->setCurrentRow(current);
    }
    set_filter(m_filter);
    if (isVisible())
    {
        // Keep the top edge in place for popups below their anchor.
        const QPoint top_left = pos();
        adjustSize();
        move(top_left);
    }
}

int c_list_popup::inline_action_at(QListWidgetItem* row, const QPoint& pos) const
{
    if (!row)
    {
        return -1;
    }
    const list_popup_item_t& item = m_items[row->data(k_index_role).toInt()];
    const QRect rect = m_list->visualItemRect(row);
    for (int i = 0; i < static_cast<int>(item.inline_actions.size()); ++i)
    {
        if (inline_rect(rect, item, i).contains(pos))
        {
            return i;
        }
    }
    return -1;
}

void c_list_popup::close_chain_and_run(std::function<void()> action)
{
    // Close the whole chain (submenus close their parents), then run the action.
    QPointer<c_list_popup> top = this;
    while (top->m_parent_popup)
    {
        top = top->m_parent_popup;
    }
    close();
    if (top && top != this)
    {
        top->close();
    }
    if (action)
    {
        action();
    }
}

void c_list_popup::show_above(QWidget* anchor)
{
    ensurePolished();
    fit_list();
    adjustSize();
    const QPoint top_left = anchor->mapToGlobal(QPoint(0, 0));
    show_at(QPoint(top_left.x(), top_left.y() - height() - 4));
}

void c_list_popup::show_at(const QPoint& global_pos)
{
    // The style sheet font is only known after polishing, so the rows are measured again with it.
    ensurePolished();
    fit_list();
    adjustSize();
    QPoint pos = global_pos;
    if (const QScreen* screen = QGuiApplication::screenAt(global_pos))
    {
        const QRect area = screen->availableGeometry();
        pos.setX(std::clamp(pos.x(), area.left(), std::max(area.left(), area.right() - width())));
        pos.setY(std::clamp(pos.y(), area.top(), std::max(area.top(), area.bottom() - height())));
    }
    move(pos);
    show();
}

void c_list_popup::set_min_width(int width)
{
    m_min_width = width;
    fit_list();
}

void c_list_popup::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(pal.menu_border, 1));
    painter.setBrush(pal.menu_bg);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), k_popup_radius, k_popup_radius);
}

bool c_list_popup::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_list && event->type() == QEvent::KeyPress)
    {
        return handle_key(static_cast<QKeyEvent*>(event));
    }
    if (watched == m_list->viewport() && event->type() == QEvent::MouseButtonRelease)
    {
        const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
        QListWidgetItem* row = m_list->itemAt(pos);
        if (!row || !(row->flags() & Qt::ItemIsEnabled))
        {
            return true;
        }
        const list_popup_item_t& item = m_items[row->data(k_index_role).toInt()];
        if (const int button = inline_action_at(row, pos); button >= 0)
        {
            close_chain_and_run(item.inline_actions[button].on_triggered);
            return true;
        }
        if (item.perform_group && pos.x() >= chevron_left(m_list->visualItemRect(row)) - k_text_inset)
        {
            open_submenu(row);
            return true;
        }
        activate(row);
        return true;
    }
    if (watched == m_list->viewport() && event->type() == QEvent::ToolTip)
    {
        const QPoint pos = static_cast<QHelpEvent*>(event)->pos();
        QListWidgetItem* row = m_list->itemAt(pos);
        if (const int button = inline_action_at(row, pos); button >= 0)
        {
            QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(),
                               m_items[row->data(k_index_role).toInt()].inline_actions[button].tooltip, m_list);
        }
        else
        {
            QToolTip::hideText();
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void c_list_popup::keyPressEvent(QKeyEvent* event)
{
    if (!handle_key(event))
    {
        QWidget::keyPressEvent(event);
    }
}

void c_list_popup::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    m_list->setFocus();
}

bool c_list_popup::handle_key(QKeyEvent* event)
{
    switch (event->key())
    {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        activate(m_list->currentItem());
        return true;
    case Qt::Key_Escape:
        if (!m_filter.isEmpty())
        {
            set_filter(QString());
        }
        else
        {
            close();
        }
        return true;
    case Qt::Key_Right:
        if (QListWidgetItem* row = m_list->currentItem(); row && m_items[row->data(k_index_role).toInt()].children)
        {
            open_submenu(row);
        }
        return true;
    case Qt::Key_Left:
        if (m_parent_popup)
        {
            close();
        }
        return true;
    case Qt::Key_Backspace:
        if (!m_filter.isEmpty())
        {
            set_filter(m_filter.chopped(1));
        }
        return true;
    default:
        break;
    }
    const QString text = event->text();
    if (!text.isEmpty() && text.at(0).isPrint() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))
    {
        set_filter(m_filter + text);
        return true;
    }
    return false;
}

void c_list_popup::set_filter(const QString& filter)
{
    m_filter = filter;
    m_search->setText(filter);
    m_search->setVisible(!filter.isEmpty());
    QListWidgetItem* first = nullptr;
    for (int i = 0; i < m_list->count(); ++i)
    {
        QListWidgetItem* row = m_list->item(i);
        const list_popup_item_t& item = m_items[row->data(k_index_role).toInt()];
        // Separators only make sense in the unfiltered list.
        const bool match = filter.isEmpty() ? true
                           : item.separator ? false
                                            : item.text.contains(filter, Qt::CaseInsensitive);
        m_list->setRowHidden(i, !match);
        if (match && !first && (row->flags() & Qt::ItemIsEnabled))
        {
            first = row;
        }
    }
    if (QListWidgetItem* current = m_list->currentItem(); !current || current->isHidden() || !filter.isEmpty())
    {
        m_list->setCurrentItem(first);
    }
    fit_list();
}

void c_list_popup::fit_list()
{
    int height = 0;
    int rows = 0;
    int width = 0;
    for (int i = 0; i < m_list->count(); ++i)
    {
        if (m_list->isRowHidden(i))
        {
            continue;
        }
        const QSize hint = m_list->sizeHintForIndex(m_list->model()->index(i, 0));
        width = std::max(width, hint.width());
        if (rows < k_max_rows)
        {
            height += hint.height();
        }
        ++rows;
    }
    const int scroll = rows > k_max_rows ? 12 : 0;
    const int title = m_title->isVisible() ? m_title->sizeHint().width() - 2 * k_list_border : 0;
    m_list->setFixedSize(std::max({ width, title, 160, m_min_width - 2 * k_list_border - 2 }) + scroll,
                         std::max(height, k_row_height));
    if (isVisible())
    {
        // Keep the bottom edge in place; status bar popups sit above their widget.
        const int bottom = geometry().bottom();
        adjustSize();
        move(x(), bottom - this->height() + 1);
    }
}

void c_list_popup::activate(QListWidgetItem* row)
{
    if (!row || row->isHidden() || !(row->flags() & Qt::ItemIsEnabled))
    {
        return;
    }
    const list_popup_item_t& item = m_items[row->data(k_index_role).toInt()];
    if (item.children && !item.perform_group)
    {
        open_submenu(row);
        return;
    }
    if (item.keep_open)
    {
        // The callback may replace the rows (set_items), so it is copied first.
        std::function<void()> action = item.on_triggered;
        if (action)
        {
            action();
        }
        return;
    }
    close_chain_and_run(item.on_triggered);
}

void c_list_popup::open_submenu(QListWidgetItem* row)
{
    if (m_child)
    {
        m_child->close();
    }
    const list_popup_item_t& item = m_items[row->data(k_index_role).toInt()];
    auto* child = new c_list_popup(QString(), item.children(), true, parentWidget());
    child->m_parent_popup = this;
    m_child = child;
    const QRect rect = m_list->visualItemRect(row);
    child->show_at(m_list->viewport()->mapToGlobal(QPoint(rect.right() + k_list_border, rect.top() - k_list_border)));
}

} // namespace ts_ide
