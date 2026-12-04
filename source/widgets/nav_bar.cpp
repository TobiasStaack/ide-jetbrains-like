/**
 * @file widgets/nav_bar.cpp
 * @brief Implementation of c_nav_bar and its child popup.
 */
#include "widgets/nav_bar.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace ts_ide
{

namespace
{

constexpr int k_chevron_size = 16;   ///< AllIcons.General.ChevronRight width (StatusBar.Breadcrumbs.chevronInset is 0).
constexpr int k_ipad_h = 4;          ///< StatusBar.Breadcrumbs.itemBackgroundInsets default 2,4 (horizontal).
constexpr int k_ipad_v = 2;          ///< StatusBar.Breadcrumbs.itemBackgroundInsets default 2,4 (vertical).
constexpr int k_icon_gap = 4;        ///< The reference iconTextGap of nav bar items in the new UI.
constexpr qreal k_highlight_arc = 4; ///< AbstractNavBarUI.paintHighlight arc (diameter).
constexpr int k_popup_offset = 5;    ///< The reference navBarPopupOffset for every item but the first.
constexpr int k_panel_top = 3;       ///< StatusBar.Breadcrumbs.navBarInsets default 3,0,4,4 (top).
constexpr int k_list_border = 5;     ///< The reference popup list border (JBUI.Borders.empty(5)).
constexpr int k_popup_row = 22;      ///< Popup row height (font height plus the 1,2 item insets and selection insets).
constexpr int k_popup_max_rows = 20; ///< NavBarListWrapper.MAX_SIZE.
constexpr qreal k_selection_arc = 8; ///< Popup.Selection.arc (diameter).
constexpr qreal k_popup_radius = 8;  ///< Corner radius of the popup window.
constexpr int k_path_role = Qt::UserRole;    ///< Item data role holding the absolute path.
constexpr int k_dir_role = Qt::UserRole + 1; ///< Item data role holding the directory flag.

/**
 * @brief Returns the children of a directory like the reference nav bar lists them.
 *
 * Directories come first (weight 4), files after (weight 2), each group in natural name order; ".git" is hidden like
 * in the project view.
 * @param path Directory.
 * @return Absolute child paths.
 */
QStringList list_children(const QString& path)
{
    if (!QFileInfo(path).isDir())
    {
        return {};
    }
    const QFileInfoList entries =
        QDir(path).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::NoSort);
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::vector<QFileInfo> sorted;
    for (const QFileInfo& info : entries)
    {
        if (info.fileName() != QLatin1String(".git"))
        {
            sorted.push_back(info);
        }
    }
    std::sort(sorted.begin(), sorted.end(),
              [&collator](const QFileInfo& a, const QFileInfo& b)
              {
                  if (a.isDir() != b.isDir())
                  {
                      return a.isDir();
                  }
                  return collator.compare(a.fileName(), b.fileName()) < 0;
              });
    QStringList result;
    for (const QFileInfo& info : sorted)
    {
        result << info.absoluteFilePath();
    }
    return result;
}

/**
 * @brief Paints the rows of the popup list (the reference NavBarPopupListCellRenderer in a SelectablePanel).
 */
class c_nav_popup_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the rounded selection, the icon and the name.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Model index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect rect = option.rect;
        if (option.state & QStyle::State_Selected)
        {
            // List.selectionBackground with Popup.Selection.arc.
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.selection);
            painter->drawRoundedRect(rect, k_selection_arc / 2, k_selection_arc / 2);
        }
        int x = rect.x() + 6;
        const QString name = index.data(Qt::DisplayRole).toString();
        const QRectF icon_rect(x, rect.y() + (rect.height() - 16) / 2.0, 16, 16);
        if (index.data(k_dir_role).toBool())
        {
            c_icon_painter::draw_svg(*painter, icon_rect, QStringLiteral("folder"));
        }
        else
        {
            c_icon_painter::file_icon(name, 16).paint(painter, icon_rect.toRect());
        }
        x += 16 + k_icon_gap;
        painter->setPen(
            row_text_color(pal.text, (option.state & QStyle::State_Selected) != 0, view_has_focus(option.widget)));
        painter->setFont(option.font);
        painter->drawText(QRect(x, rect.y(), rect.right() - x - 6, rect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                          option.fontMetrics.elidedText(name, Qt::ElideRight, rect.right() - x - 6));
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
        const int text = option.fontMetrics.horizontalAdvance(index.data(Qt::DisplayRole).toString());
        return QSize(6 + 16 + k_icon_gap + text + 12, k_popup_row);
    }
};

} // namespace

/**
 * @brief Child popup of a nav bar item: a rounded list with speed search (the reference ListWithFilter).
 */
class c_nav_popup : public QWidget
{
public:
    std::function<void(const QString&)> on_complete; ///< Called with the chosen child path.
    std::function<void(int)> on_shift;               ///< Called with -1 / +1 for Left / Right.
    std::function<void()> on_closed;                 ///< Called when the popup hides.

    /**
     * @brief Creates the popup.
     * @param children Absolute child paths.
     * @param initial  Child to preselect.
     * @param parent   Owner (used for the font).
     */
    c_nav_popup(const QStringList& children, const QString& initial, QWidget* parent)
        : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_TranslucentBackground);
        const palette_t& pal = get_palette();
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(1 + k_list_border, 1 + k_list_border, 1 + k_list_border, 1 + k_list_border);
        layout->setSpacing(4);

        // Speed search field of ListWithFilter, shown once the user types.
        m_search = new QLabel(this);
        on_theme_changed(m_search, [=]() { const palette_t& pal = get_palette(); m_search->setStyleSheet(QStringLiteral("QLabel { color: %1; padding: 2px 6px; }").arg(pal.text.name())); });
        m_search->hide();
        layout->addWidget(m_search);

        m_list = new QListWidget(this);
        // Popup lists paint the focused selection while typing goes elsewhere (ALWAYS_PAINT_SELECTION_AS_FOCUSED).
        m_list->setProperty("ts_always_focused", true);
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setItemDelegate(new c_nav_popup_delegate(m_list));
        m_list->setUniformItemSizes(true);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setMouseTracking(true);
        m_list->setStyleSheet(QStringLiteral("QListWidget { background: transparent; outline: none; }"));
        m_list->viewport()->setAutoFillBackground(false);
        m_list->installEventFilter(this);
        layout->addWidget(m_list);
        int width = 0;
        for (const QString& path : children)
        {
            const QFileInfo info(path);
            auto* item = new QListWidgetItem(info.fileName(), m_list);
            item->setData(k_path_role, path);
            item->setData(k_dir_role, info.isDir());
            width = std::max(width, m_list->sizeHintForColumn(0));
            if (path == initial)
            {
                m_list->setCurrentItem(item);
            }
        }
        if (!m_list->currentItem() && m_list->count() > 0)
        {
            m_list->setCurrentRow(0);
        }
        // A single click completes, as in the reference popup list.
        connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { complete(item); });
        const int rows = std::min<int>(children.size(), k_popup_max_rows);
        const int scroll = children.size() > k_popup_max_rows ? 12 : 0;
        m_list->setFixedSize(std::max(width, 120) + scroll, rows * k_popup_row);
        adjustSize();
    }

protected:
    /**
     * @brief Paints the rounded popup background and border (Popup.background / Popup.borderColor).
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        const palette_t& pal = get_palette();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(pal.menu_border, 1));
        painter.setBrush(pal.menu_bg);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), k_popup_radius, k_popup_radius);
    }

    /**
     * @brief Handles speed search typing and nav bar keys on the list.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if the event was consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_list && event->type() == QEvent::KeyPress)
        {
            return handle_key(static_cast<QKeyEvent*>(event));
        }
        return QWidget::eventFilter(watched, event);
    }

    /**
     * @brief Forwards keys that reach the popup itself.
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override
    {
        if (!handle_key(event))
        {
            QWidget::keyPressEvent(event);
        }
    }

    /**
     * @brief Notifies the bar.
     * @param event Hide event.
     */
    void hideEvent(QHideEvent* event) override
    {
        QWidget::hideEvent(event);
        if (on_closed)
        {
            auto callback = std::move(on_closed);
            on_closed = nullptr;
            callback();
        }
    }

    /**
     * @brief Focuses the list once shown.
     * @param event Show event.
     */
    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        m_list->setFocus();
    }

private:
    QListWidget* m_list = nullptr; ///< Children.
    QLabel* m_search = nullptr;    ///< Speed search text.
    QString m_filter;              ///< Speed search pattern.

    /**
     * @brief Handles one key press.
     * @param event Key event.
     * @return True if consumed.
     */
    bool handle_key(QKeyEvent* event)
    {
        switch (event->key())
        {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            complete(m_list->currentItem());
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
        case Qt::Key_Left:
        case Qt::Key_Right:
            if (on_shift)
            {
                const int delta = event->key() == Qt::Key_Left ? -1 : 1;
                auto shift = on_shift;
                on_closed = nullptr;
                close();
                shift(delta);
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

    /**
     * @brief Applies the speed search pattern: hides non-matching rows and selects the first match.
     * @param filter Pattern (case-insensitive substring).
     */
    void set_filter(const QString& filter)
    {
        m_filter = filter;
        m_search->setText(filter);
        m_search->setVisible(!filter.isEmpty());
        QListWidgetItem* first = nullptr;
        for (int i = 0; i < m_list->count(); ++i)
        {
            QListWidgetItem* item = m_list->item(i);
            const bool match = filter.isEmpty() || item->text().contains(filter, Qt::CaseInsensitive);
            m_list->setRowHidden(i, !match);
            if (match && !first)
            {
                first = item;
            }
        }
        if (QListWidgetItem* current = m_list->currentItem(); !current || current->isHidden())
        {
            m_list->setCurrentItem(first);
        }
        // The popup sits above the status bar, so keep its bottom edge in place while it grows or shrinks.
        const int bottom = geometry().bottom();
        adjustSize();
        move(x(), bottom - height() + 1);
    }

    /**
     * @brief Completes with an item.
     * @param item Chosen item (may be null).
     */
    void complete(QListWidgetItem* item)
    {
        if (!item || item->isHidden())
        {
            return;
        }
        const QString path = item->data(k_path_role).toString();
        auto callback = on_complete;
        auto closed = std::move(on_closed);
        on_closed = nullptr;
        close();
        if (callback)
        {
            callback(path);
        }
        else if (closed)
        {
            closed();
        }
    }
};

c_nav_bar::c_nav_bar(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void c_nav_bar::set_location(const QString& project_root, const QString& file_path)
{
    if (m_popup)
    {
        m_popup->on_closed = nullptr;
        m_popup->close();
    }
    m_selected = -1;
    m_hovered = -1;
    m_items.clear();
    if (!project_root.isEmpty())
    {
        m_items.push_back({ project_root, QFileInfo(project_root).fileName(), true, true });
        if (!file_path.isEmpty() && file_path.startsWith(project_root + QLatin1Char('/')))
        {
            QString path = project_root;
            const QStringList parts = file_path.mid(project_root.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
            for (int i = 0; i < parts.size(); ++i)
            {
                path += QLatin1Char('/') + parts.at(i);
                m_items.push_back({ path, parts.at(i), i < parts.size() - 1, false });
            }
        }
    }
    else if (!file_path.isEmpty())
    {
        m_items.push_back({ file_path, QFileInfo(file_path).fileName(), false, false });
    }
    layout_items();
}

void c_nav_bar::layout_items()
{
    m_rects.clear();
    const QFontMetrics metrics(font());
    const int height = metrics.height() + 2 * k_ipad_v;
    const int top = (this->height() - height) / 2;
    int x = 0;
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        const item_t& item = m_items[i];
        const bool last = i + 1 == m_items.size();
        int width = (i == 0 ? 0 : k_chevron_size) + 2 * k_ipad_h + metrics.horizontalAdvance(item.name);
        // The new UI shows an icon only for module content roots (8x8) and the last item.
        if (item.module_root)
        {
            width += 8 + k_icon_gap;
        }
        else if (last)
        {
            width += 16 + k_icon_gap;
        }
        m_rects.emplace_back(x, top, width, height);
        x += width;
    }
    updateGeometry();
    update();
}

QSize c_nav_bar::sizeHint() const
{
    const int width = m_rects.empty() ? 0 : m_rects.back().right() + 1;
    return QSize(width, 32);
}

QSize c_nav_bar::minimumSizeHint() const
{
    return QSize(0, 32);
}

int c_nav_bar::scroll_offset() const
{
    // The reference scrolls the panel so that the last item stays visible.
    const int total = sizeHint().width();
    return total > width() ? width() - total : 0;
}

int c_nav_bar::item_at(const QPoint& pos) const
{
    const QPoint local = pos - QPoint(scroll_offset(), 0);
    for (size_t i = 0; i < m_rects.size(); ++i)
    {
        const QRect& rect = m_rects[i];
        if (local.x() >= rect.left() && local.x() <= rect.right())
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void c_nav_bar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (m_rects.size() != m_items.size())
    {
        return;
    }
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(scroll_offset(), 0);
    const QFontMetrics metrics(font());
    // The rects were laid out for the current height; recentre them if the widget was resized since.
    const int dy = (height() - (metrics.height() + 2 * k_ipad_v)) / 2 - (m_rects.empty() ? 0 : m_rects[0].top());
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        const item_t& item = m_items[i];
        QRect rect = m_rects[i].translated(0, dy);
        const int index = static_cast<int>(i);
        if (i > 0)
        {
            c_icon_painter::draw_svg(
                painter,
                QRectF(rect.x(), rect.y() + (rect.height() - k_chevron_size) / 2.0, k_chevron_size, k_chevron_size),
                QStringLiteral("chevron_right"));
            rect.setLeft(rect.left() + k_chevron_size);
        }
        const bool hovered = index == m_hovered;
        const bool selected = index == m_selected;
        if (hovered || selected)
        {
            // StatusBar.Breadcrumbs.hoverBackground, equal to StatusBar.Widget.hoverBackground in every theme.
            painter.setPen(Qt::NoPen);
            // The bar never takes the focus, so an item whose popup is open shows selectionInactiveBackground.
            painter.setBrush(selected ? pal.crumb_selection_inactive_bg : pal.status_widget_hover_bg);
            painter.drawRoundedRect(rect, k_highlight_arc / 2, k_highlight_arc / 2);
        }
        int x = rect.x() + k_ipad_h;
        if (item.module_root)
        {
            // AllIcons.Nodes.Module8x8, painted one pixel lower than centred.
            c_icon_painter::draw_svg(painter, QRectF(x, rect.y() + (rect.height() - 8) / 2.0 + 1, 8, 8),
                                     QStringLiteral("node_module8"));
            x += 8 + k_icon_gap;
        }
        else if (i + 1 == m_items.size())
        {
            const QRectF icon_rect(x, rect.y() + (rect.height() - 16) / 2.0, 16, 16);
            if (item.dir)
            {
                c_icon_painter::draw_svg(painter, icon_rect, QStringLiteral("folder"));
            }
            else
            {
                c_icon_painter::file_icon(item.name, 16).paint(&painter, icon_rect.toRect());
            }
            x += 16 + k_icon_gap;
        }
        // StatusBar.Breadcrumbs.foreground / hoverForeground / selectionInactiveForeground.
        painter.setPen(hovered || selected ? pal.status_widget_hover_fg : pal.status_widget_fg);
        painter.drawText(QRect(x, rect.y(), rect.right() - x + 1, rect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                         item.name);
    }
}

void c_nav_bar::mousePressEvent(QMouseEvent* event)
{
    const int index = item_at(event->pos());
    if (event->button() == Qt::LeftButton && index >= 0)
    {
        show_popup(index);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void c_nav_bar::mouseDoubleClickEvent(QMouseEvent* event)
{
    const int index = item_at(event->pos());
    if (event->button() == Qt::LeftButton && index >= 0)
    {
        const QString path = m_items[static_cast<size_t>(index)].path;
        close_popup();
        emit activated(path);
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void c_nav_bar::mouseMoveEvent(QMouseEvent* event)
{
    const int index = item_at(event->pos());
    if (index != m_hovered)
    {
        m_hovered = index;
        setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void c_nav_bar::leaveEvent(QEvent* event)
{
    m_hovered = -1;
    update();
    QWidget::leaveEvent(event);
}

void c_nav_bar::close_popup()
{
    if (m_popup)
    {
        m_popup->on_closed = nullptr;
        m_popup->close();
    }
    m_selected = -1;
    update();
}

void c_nav_bar::show_popup(int index, const QStringList& children, const QString& initial)
{
    if (index < 0 || index >= static_cast<int>(m_items.size()))
    {
        return;
    }
    if (m_popup)
    {
        m_popup->on_closed = nullptr;
        m_popup->close();
    }
    m_selected = index;
    update();
    const QStringList list = children.isEmpty() ? list_children(m_items[static_cast<size_t>(index)].path) : children;
    if (list.isEmpty())
    {
        // Files and empty folders have no popup; the item just stays selected until the next click elsewhere.
        m_selected = -1;
        return;
    }
    QString preselect = initial;
    if (preselect.isEmpty() && index + 1 < static_cast<int>(m_items.size()))
    {
        preselect = m_items[static_cast<size_t>(index) + 1].path;
    }
    auto* popup = new c_nav_popup(list, preselect, this);
    popup->setFont(font());
    popup->adjustSize();
    m_popup = popup;
    popup->on_complete = [this, index](const QString& child) { complete(index, child); };
    popup->on_shift = [this, index](int delta)
    {
        const int count = static_cast<int>(m_items.size());
        show_popup(((index + delta) % count + count) % count);
    };
    popup->on_closed = [this]()
    {
        m_selected = -1;
        update();
    };
    // Above the item, shifted left by navBarPopupOffset, as the reference does for a nav bar in the status bar.
    const QRect rect = m_rects[static_cast<size_t>(index)];
    QPoint pos = mapToGlobal(QPoint(rect.x() + scroll_offset() - (index == 0 ? 0 : k_popup_offset), k_panel_top));
    pos.ry() -= popup->height();
    if (QScreen* screen = this->screen())
    {
        const QRect available = screen->availableGeometry();
        pos.setX(std::clamp(pos.x(), available.left(), std::max(available.left(), available.right() - popup->width())));
        pos.setY(std::max(pos.y(), available.top()));
    }
    popup->move(pos);
    popup->show();
}

void c_nav_bar::complete(int index, const QString& child)
{
    // The reference autoExpand: a file (or an empty folder) navigates; a folder with a single child folder is
    // expanded further; otherwise the bar is extended and the next popup lists the children.
    if (!QFileInfo(child).isDir())
    {
        m_selected = -1;
        update();
        emit activated(child);
        return;
    }
    QStringList children = list_children(child);
    if (children.isEmpty())
    {
        m_selected = -1;
        update();
        emit activated(child);
        return;
    }
    std::vector<QString> expanded;
    QString current = child;
    QStringList popup_items;
    while (true)
    {
        if (children.isEmpty() || (children.size() == 1 && !QFileInfo(children.first()).isDir()))
        {
            // A leaf (or a single file): keep the previous state and offer the item itself.
            if (children.size() == 1)
            {
                expanded.push_back(current);
                popup_items = children;
            }
            else
            {
                popup_items = QStringList { current };
            }
            break;
        }
        if (children.size() == 1)
        {
            expanded.push_back(current);
            current = children.first();
            children = list_children(current);
            continue;
        }
        expanded.push_back(current);
        popup_items = children;
        break;
    }
    m_items.resize(static_cast<size_t>(index) + 1);
    for (const QString& path : expanded)
    {
        m_items.push_back({ path, QFileInfo(path).fileName(), true, false });
    }
    layout_items();
    show_popup(static_cast<int>(m_items.size()) - 1, popup_items, popup_items.first());
}

} // namespace ts_ide
