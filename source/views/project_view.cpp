/**
 * @file views/project_view.cpp
 * @brief Implementation of c_project_view.
 */
#include "views/project_view.h"
#include "dialogs/settings_pages_appearance.h"
#include "dialogs/file_transfer_dialog.h"
#include "core/icon_painter.h"

#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFile>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QKeyEvent>
#include <QPainter>
#include <QApplication>
#include <QStyledItemDelegate>
#include <QTimer>
#include <algorithm>

namespace ts_ide
{

namespace
{

/// DragAndDrop.borderColor of the reference Islands Dark theme (control-brand-border → blue-80).
const QColor c_drop_border(0x38, 0x71, 0xE1);

/// DragAndDrop.rowBackground of the reference Islands Dark theme (#3573F026).
const QColor c_drop_row_background(0x35, 0x73, 0xF0, 0x26);

} // namespace

namespace
{

/// Item data role holding the absolute path.
constexpr int k_path_role = Qt::UserRole + 1;
/// Item data role holding the secondary (muted) text.
constexpr int k_hint_role = Qt::UserRole + 2;
/// Item data role: directory children already loaded.
constexpr int k_loaded_role = Qt::UserRole + 3;
/// Item data role: true for directories.
constexpr int k_dir_role = Qt::UserRole + 4;

/**
 * @brief Returns true if a path equals a directory or lies inside it.
 * @param path      Absolute path.
 * @param directory Absolute directory.
 * @return True if path is the directory or one of its descendants.
 */
bool is_same_or_inside(const QString& path, const QString& directory)
{
    return path == directory || path.startsWith(directory + QLatin1Char('/'));
}

/**
 * @brief Copies a file or directory recursively.
 * @param from Source.
 * @param to   Destination (must not exist).
 * @return True on success.
 */
bool copy_entry(const QString& from, const QString& to)
{
    if (!QFileInfo(from).isDir())
    {
        return QFile::copy(from, to);
    }
    if (!QDir().mkpath(to))
    {
        return false;
    }
    for (const QFileInfo& child : QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
    {
        if (!copy_entry(child.absoluteFilePath(), QDir(to).filePath(child.fileName())))
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief Removes a file or a directory tree.
 * @param path Absolute path.
 * @return True on success.
 */
bool remove_entry(const QString& path)
{
    const QFileInfo info(path);
    return info.isDir() && !info.isSymLink() ? QDir(path).removeRecursively() : QFile::remove(path);
}

/**
 * @brief Moves a file or directory, falling back to copy and delete across file systems.
 * @param from Source.
 * @param to   Destination (must not exist).
 * @return True on success.
 */
bool move_entry(const QString& from, const QString& to)
{
    if (QDir().rename(from, to))
    {
        return true;
    }
    if (!copy_entry(from, to))
    {
        remove_entry(to);
        return false;
    }
    return remove_entry(from);
}

/**
 * @brief Returns whether the platform copy modifier is held during a drag.
 * @param modifiers Keyboard modifiers of the drag event.
 * @return True for a copy.
 */
bool copy_modifier_held(Qt::KeyboardModifiers modifiers)
{
#ifdef Q_OS_MACOS
    return modifiers.testFlag(Qt::AltModifier);
#else
    return modifiers.testFlag(Qt::ControlModifier);
#endif
}

/**
 * @brief Delegate drawing "name  muted-hint" like the root node "ts-ide ~/git/ts-ide".
 */
class c_project_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the default item and then the muted hint text.
     * @param painter Painter.
     * @param option  Style options.
     * @param index   Item index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        // Background / selection from the style, icon and text painted with IntelliJ's metrics:
        // icon 16 px, 2 px gap, text; muted hint 8 px after the name.
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString text = opt.text;
        const QIcon icon = opt.icon;
        opt.text.clear();
        opt.icon = QIcon();
        opt.features &= ~QStyleOptionViewItem::HasDecoration;
        QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        const QRect r = option.rect;
        const int icon_x = r.left() + 2;
        icon.paint(painter, QRect(icon_x, r.top() + (r.height() - 16) / 2, 16, 16));
        const int text_x = icon_x + 18;
        painter->save();
        painter->setFont(opt.font);
        const QVariant fg = index.data(Qt::ForegroundRole);
        painter->setPen(fg.isValid() ? fg.value<QBrush>().color() : get_palette().text);
        const QFontMetrics fm(opt.font);
        painter->drawText(QRect(text_x, r.top(), r.right() - text_x, r.height()), Qt::AlignVCenter | Qt::AlignLeft, text);
        const QString hint = index.data(k_hint_role).toString();
        if (!hint.isEmpty())
        {
            const int hint_x = text_x + fm.horizontalAdvance(text) + 8;
            painter->setFont(option.font);
            painter->setPen(get_palette().text_muted);
            painter->drawText(QRect(hint_x, r.top(), r.right() - hint_x, r.height()), Qt::AlignVCenter | Qt::AlignLeft, hint);
        }
        painter->restore();
    }

    /**
     * @brief Uses IntelliJ's 24 px row height.
     * @param option Style options.
     * @param index  Item index.
     * @return Size hint.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(24);
        return size;
    }
};

} // namespace

c_project_view::c_project_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    // Settings › Appearance › Tree Views › Use smaller indents.
    setIndentation(ide_option(QStringLiteral("appearance/smaller_indents"), false).toBool() ? 12 : 19);
    // Tree.border insets of the Islands theme (QTreeView resets viewport margins, so use QSS padding).
    // Selection is painted by drawRow() as one rounded bar; the stylesheet must not add its own.
    setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 12px; }"
                                 "QTreeView::item:selected, QTreeView::branch:selected { background: transparent; }"));
    setIconSize(QSize(16, 16));
    setUniformRowHeights(true);
    setAnimated(false);
    setFrameShape(QFrame::NoFrame);
    setItemDelegate(new c_project_delegate(this));
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    // Drag & drop is handled by the view itself; the model never rearranges items.
    setDragEnabled(true);
    setAcceptDrops(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    setDropIndicatorShown(false);
    // The reference tree neither auto-expands folders nor shows a drop indicator while dragging.
    setAutoExpandDelay(-1);
    setAutoScroll(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setFont(ui_font());

    m_watcher = new QFileSystemWatcher(this);
    auto* debounce = new QTimer(this);
    debounce->setSingleShot(true);
    debounce->setInterval(250);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, debounce, qOverload<>(&QTimer::start));
    connect(debounce, &QTimer::timeout, this, &c_project_view::refresh);

    connect(this, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { populate(item); });
    connect(this, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                if (!item->data(0, k_dir_role).toBool() && !item->data(0, k_path_role).toString().isEmpty())
                {
                    emit file_activated(item->data(0, k_path_role).toString());
                }
            });
    connect(this, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                if (QTreeWidgetItem* item = itemAt(pos); item && !item->isSelected())
                {
                    setCurrentItem(item);
                }
                emit context_menu_requested(viewport()->mapToGlobal(pos));
            });
}

void c_project_view::set_root(const QString& root)
{
    clear();
    if (!m_watcher->directories().isEmpty())
    {
        m_watcher->removePaths(m_watcher->directories());
    }
    m_root = QDir(root).absolutePath();
    m_marks.clear();
    if (m_root.isEmpty())
    {
        return;
    }
    {
        QFile file(QDir(m_root).filePath(QStringLiteral(".tside/directories.json")));
        if (file.open(QIODevice::ReadOnly))
        {
            const QJsonObject marks = QJsonDocument::fromJson(file.readAll()).object();
            for (auto it = marks.begin(); it != marks.end(); ++it)
            {
                const QString kind = it.value().toString();
                const e_dir_mark mark = kind == QLatin1String("excluded") ? e_dir_mark::excluded
                                        : kind == QLatin1String("library") ? e_dir_mark::library
                                        : kind == QLatin1String("sources") ? e_dir_mark::sources
                                                                          : e_dir_mark::none;
                m_marks.insert(QDir(m_root).filePath(it.key()), mark); // none = explicit "cancel exclusion"
            }
        }
    }

    QTreeWidgetItem* root_item = create_item(nullptr, m_root);
    QString hint = m_root;
    if (hint.startsWith(QDir::homePath()))
    {
        hint = QLatin1Char('~') + hint.mid(QDir::homePath().size());
    }
    root_item->setData(0, k_hint_role, hint);
    {
        // IntelliJ's module icon (folder with blue square) for the project root.
        QPixmap pixmap(32, 32);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), QStringLiteral("node_module"));
        painter.end();
        root_item->setIcon(0, QIcon(pixmap));
    }
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    root_item->setFont(0, bold);
    addTopLevelItem(root_item);
    root_item->setExpanded(true);

    auto* scratches = new QTreeWidgetItem(QStringList(tr("Scratches and Consoles")));
    scratches->setIcon(0, c_icon_painter::make_icon(e_icon::scratch));
    addTopLevelItem(scratches);
}

void c_project_view::refresh()
{
    // Remember expanded directories, then rebuild the affected subtrees.
    QStringList expanded;
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        if ((*it)->isExpanded())
        {
            expanded << (*it)->data(0, k_path_role).toString();
        }
    }
    const QString selected = selected_path();

    std::function<void(QTreeWidgetItem*)> reload = [&](QTreeWidgetItem* item)
    {
        if (!item->data(0, k_loaded_role).toBool())
        {
            return;
        }
        qDeleteAll(item->takeChildren());
        item->setData(0, k_loaded_role, false);
        populate(item);
        for (int i = 0; i < item->childCount(); ++i)
        {
            QTreeWidgetItem* child = item->child(i);
            if (expanded.contains(child->data(0, k_path_role).toString()))
            {
                child->setExpanded(true);
                reload(child);
            }
        }
    };
    if (topLevelItemCount() > 0)
    {
        reload(topLevelItem(0));
    }
    if (!selected.isEmpty())
    {
        reveal(selected);
    }
}

void c_project_view::reveal(const QString& path)
{
    if (m_root.isEmpty() || !path.startsWith(m_root))
    {
        return;
    }
    QTreeWidgetItem* item = topLevelItem(0);
    const QStringList parts = path.mid(m_root.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts)
    {
        item->setExpanded(true);
        populate(item);
        QTreeWidgetItem* next = nullptr;
        for (int i = 0; i < item->childCount(); ++i)
        {
            if (item->child(i)->text(0) == part)
            {
                next = item->child(i);
            }
        }
        if (!next)
        {
            break;
        }
        item = next;
    }
    clearSelection();
    setCurrentItem(item);
    scrollToItem(item);
}

QString c_project_view::selected_path() const
{
    const QTreeWidgetItem* item = currentItem();
    return item ? item->data(0, k_path_role).toString() : QString();
}

void c_project_view::set_vcs_changes(const std::vector<git_change_t>& changes, const QStringList& ignored)
{
    m_vcs.clear();
    m_ignored.clear();
    for (QString path : ignored)
    {
        if (path.endsWith(QLatin1Char('/')))
        {
            path.chop(1);
        }
        m_ignored << QDir(m_root).absoluteFilePath(path);
    }
    for (const git_change_t& change : changes)
    {
        m_vcs.insert(QDir(m_root).absoluteFilePath(change.path), change.kind);
    }
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        apply_vcs_color(*it);
    }
}

void c_project_view::collapse_all_nodes()
{
    collapseAll();
    if (topLevelItemCount() > 0)
    {
        topLevelItem(0)->setExpanded(true);
    }
}

void c_project_view::expand_all_nodes()
{
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        if ((*it)->data(0, k_dir_role).toBool() && (*it)->data(0, k_loaded_role).toBool())
        {
            (*it)->setExpanded(true);
        }
    }
}

void c_project_view::drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem opt = option;
    const bool drop_target = m_drop_target.isValid() && QModelIndex(m_drop_target) == index.siblingAtColumn(0);
    if (selectionModel()->isSelected(index))
    {
        // selection-bg-active (#2A4371) while the tree has focus, selection-bg-inactive (#33353B) otherwise.
        const QColor color = hasFocus() ? get_palette().selection : get_palette().selection_idle;
        // Ends 12 px before the island edge plus the (overlay) scrollbar column, as in IntelliJ.
        const QRect bar(viewport()->rect().left() + 2, option.rect.top(), viewport()->width() - 13, option.rect.height());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawRoundedRect(QRectF(bar), 4, 4);
        painter->restore();
        opt.state &= ~QStyle::State_Selected; // the item itself must not paint a second background
    }
    QTreeWidget::drawRow(painter, opt, index);
    if (drop_target)
    {
        // The reference RECTANGLE highlighter lies above the tree: a square fill and a 1 px border on the node bounds.
        const QRect node = node_rect(index.siblingAtColumn(0));
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->fillRect(node, c_drop_row_background);
        painter->setPen(c_drop_border);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(node.adjusted(0, 0, -1, -1));
        painter->restore();
    }
}

QRect c_project_view::node_rect(const QModelIndex& index) const
{
    // Matches the delegate layout: 2 px pad, 16 px icon, 2 px gap, name, 8 px gap, hint, 2 px pad.
    const QRect r = visualRect(index);
    const QFontMetrics fm(font());
    int width = 2 + 16 + 2 + fm.horizontalAdvance(index.data(Qt::DisplayRole).toString()) + 2;
    const QString hint = index.data(k_hint_role).toString();
    if (!hint.isEmpty())
    {
        width += 8 + fm.horizontalAdvance(hint);
    }
    return QRect(r.left(), r.top(), width, r.height());
}

QPixmap c_project_view::drag_pixmap(const QList<QTreeWidgetItem*>& items) const
{
    // The reference shows every node of a selection below 20, otherwise 11 nodes and an "and N more files" row.
    const int max_items = items.size() < 20 ? static_cast<int>(items.size()) : 10;
    const int shown = std::min(static_cast<int>(items.size()), max_items + 1);
    const int more = static_cast<int>(items.size()) - max_items;
    const bool more_row = shown < items.size();
    const QFontMetrics fm(font());
    const int row_height = 24;
    int width = 0;
    for (int i = 0; i < shown; ++i)
    {
        width = std::max(width, node_rect(indexFromItem(items[i])).width());
    }
    const QString more_text = more == 1 ? tr("and one more file") : tr("and %1 more files").arg(more);
    if (more_row)
    {
        width = std::max(width, 16 + 2 + fm.horizontalAdvance(more_text));
    }
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap(QSize(width, row_height * (shown + (more_row ? 1 : 0))) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setFont(font());
    int y = 0;
    for (int i = 0; i < shown; ++i)
    {
        // Rows are painted unselected and unfocused, so only the icon, the name and the hint appear.
        const QModelIndex index = indexFromItem(items[i]);
        QStyleOptionViewItem opt;
        initViewItemOption(&opt);
        opt.rect = QRect(0, y, width, row_height);
        opt.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_MouseOver);
        opt.font = font();
        itemDelegateForIndex(index)->paint(&painter, opt, index);
        y += row_height;
    }
    if (more_row)
    {
        // The "more" label carries an empty 16 px icon so it lines up with the names above.
        painter.setPen(get_palette().text);
        painter.drawText(QRect(16 + 2, y, width, row_height), Qt::AlignVCenter | Qt::AlignLeft, more_text);
    }
    return pixmap;
}

void c_project_view::drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const
{
    const QTreeWidgetItem* item = itemFromIndex(index);
    if (!item || (item->childIndicatorPolicy() != QTreeWidgetItem::ShowIndicator && item->childCount() == 0))
    {
        return;
    }
    // Tree.collapsedIcon / Tree.expandedIcon of the Islands theme (expui chevrons, untinted).
    const QRectF arrow(rect.right() - 18, rect.center().y() - 7.5, 16, 16);
    c_icon_painter::draw_svg(*painter, arrow,
                             item->isExpanded() ? QStringLiteral("tree_chevron_down") : QStringLiteral("tree_chevron_right"));
}

void c_project_view::keyPressEvent(QKeyEvent* event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentItem())
    {
        QTreeWidgetItem* item = currentItem();
        if (item->data(0, k_dir_role).toBool())
        {
            item->setExpanded(!item->isExpanded());
        }
        else if (!item->data(0, k_path_role).toString().isEmpty())
        {
            emit file_activated(item->data(0, k_path_role).toString());
        }
        return;
    }
    QTreeWidget::keyPressEvent(event);
}

QStringList c_project_view::mimeTypes() const
{
    return { QStringLiteral("text/uri-list") };
}

QMimeData* c_project_view::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    QList<QUrl> urls;
    for (const QTreeWidgetItem* item : items)
    {
        const QString path = item->data(0, k_path_role).toString();
        if (!path.isEmpty())
        {
            urls << QUrl::fromLocalFile(path);
        }
    }
    if (urls.isEmpty())
    {
        return nullptr;
    }
    auto* data = new QMimeData();
    data->setUrls(urls);
    return data;
}

Qt::DropActions c_project_view::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

void c_project_view::startDrag(Qt::DropActions supported_actions)
{
    QMimeData* data = mimeData(selectedItems());
    if (!data)
    {
        return;
    }
    auto* drag = new QDrag(this);
    drag->setMimeData(data);
    // The reference attaches the image with its top-left corner at the cursor hot spot.
    QList<QTreeWidgetItem*> items = selectedItems();
    std::sort(items.begin(), items.end(), [this](QTreeWidgetItem* a, QTreeWidgetItem* b)
              { return visualItemRect(a).top() < visualItemRect(b).top(); });
    drag->setPixmap(drag_pixmap(items));
    drag->setHotSpot(QPoint(0, 0));
    // Rows are never removed here: the file system watcher reloads the tree after any external move.
    drag->exec(supported_actions, Qt::MoveAction);
}

QStringList c_project_view::dropped_paths(const QMimeData* data)
{
    QStringList paths;
    if (!data || !data->hasUrls())
    {
        return paths;
    }
    for (const QUrl& url : data->urls())
    {
        if (!url.isLocalFile())
        {
            continue;
        }
        const QString path = QDir::cleanPath(QFileInfo(url.toLocalFile()).absoluteFilePath());
        if (QFileInfo::exists(path) && !paths.contains(path))
        {
            paths << path;
        }
    }
    // A dragged folder already carries its dragged descendants along.
    QStringList result;
    for (const QString& path : paths)
    {
        const bool nested = std::any_of(paths.begin(), paths.end(), [&path](const QString& other)
                                        { return other != path && is_same_or_inside(path, other); });
        if (!nested)
        {
            result << path;
        }
    }
    return result;
}

QTreeWidgetItem* c_project_view::drop_folder_at(const QPoint& pos) const
{
    QTreeWidgetItem* item = itemAt(pos);
    if (!item || item->data(0, k_path_role).toString().isEmpty())
    {
        return nullptr;
    }
    // Dropping onto a file targets the folder containing it, like the reference.
    if (!item->data(0, k_dir_role).toBool())
    {
        item = item->parent();
    }
    return item && item->data(0, k_dir_role).toBool() ? item : nullptr;
}

bool c_project_view::can_drop(const QStringList& sources, const QString& folder, bool move) const
{
    if (sources.isEmpty() || folder.isEmpty() || !QFileInfo(folder).isDir())
    {
        return false;
    }
    for (const QString& source : sources)
    {
        // Nothing may go into itself or one of its own subfolders, and the project root never moves.
        if (is_same_or_inside(folder, source) || (move && source == m_root))
        {
            return false;
        }
        // Moving into the folder it already lives in is a no-op the reference does not offer.
        if (move && QFileInfo(source).absolutePath() == folder)
        {
            return false;
        }
    }
    return true;
}

void c_project_view::set_drop_target(QTreeWidgetItem* item)
{
    const QPersistentModelIndex index = item ? QPersistentModelIndex(indexFromItem(item)) : QPersistentModelIndex();
    if (index != m_drop_target)
    {
        m_drop_target = index;
        viewport()->update();
    }
}

void c_project_view::dragEnterEvent(QDragEnterEvent* event)
{
    // The base class enters the dragging state that drives auto-scroll.
    QTreeWidget::dragEnterEvent(event);
    if (dropped_paths(event->mimeData()).isEmpty())
    {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
}

void c_project_view::dragMoveEvent(QDragMoveEvent* event)
{
    // The base class auto-scrolls near the edges; acceptance is decided here.
    QTreeWidget::dragMoveEvent(event);
    const QStringList sources = dropped_paths(event->mimeData());
    const bool move = event->source() == this && !copy_modifier_held(event->modifiers());
    QTreeWidgetItem* folder = drop_folder_at(event->position().toPoint());
    if (!folder || !can_drop(sources, folder->data(0, k_path_role).toString(), move))
    {
        set_drop_target(nullptr);
        event->ignore();
        return;
    }
    // The reference highlights the hovered row itself, even when the drop goes into the folder of a file.
    set_drop_target(itemAt(event->position().toPoint()));
    event->setDropAction(move ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
}

void c_project_view::dragLeaveEvent(QDragLeaveEvent* event)
{
    set_drop_target(nullptr);
    QTreeWidget::dragLeaveEvent(event);
}

void c_project_view::dropEvent(QDropEvent* event)
{
    // The model must not rearrange items, so the base implementation is skipped and the drag state reset here.
    set_drop_target(nullptr);
    stopAutoScroll();
    setState(QAbstractItemView::NoState);
    const QStringList sources = dropped_paths(event->mimeData());
    const bool move = event->source() == this && !copy_modifier_held(event->modifiers());
    QTreeWidgetItem* folder = drop_folder_at(event->position().toPoint());
    if (!folder || !can_drop(sources, folder->data(0, k_path_role).toString(), move))
    {
        event->ignore();
        return;
    }
    // The drag source must not delete anything itself, so the drop always reports a copy.
    event->setDropAction(Qt::CopyAction);
    event->accept();
    const QString target = folder->data(0, k_path_role).toString();
    // The dialog opens after the platform drag loop has finished.
    QTimer::singleShot(0, this, [this, sources, target, move]() { transfer(sources, target, move); });
}

void c_project_view::transfer(const QStringList& sources, const QString& folder, bool move)
{
    c_file_transfer_dialog dialog(move ? e_file_transfer::move : e_file_transfer::copy, sources, folder, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    const QString title = move ? tr("Move") : tr("Copy");
    const QString directory = dialog.directory();
    const QString new_name = sources.size() == 1 ? dialog.new_name() : QString();
    // A single copy may stay in its folder under a new name; everything else follows the drop rules.
    const bool renamed_copy = !move && !new_name.isEmpty() && new_name != QFileInfo(sources.first()).fileName();
    if (!can_drop(sources, directory, move) && !(renamed_copy && QFileInfo(directory).isDir()))
    {
        QMessageBox::warning(this, title, tr("Cannot transfer the selection into %1.").arg(directory));
        return;
    }

    QHash<QString, QString> moves;
    QStringList failed;
    QString first_target;
    bool overwrite_all = false;
    bool skip_all = false;
    for (const QString& source : sources)
    {
        const QString name = new_name.isEmpty() ? QFileInfo(source).fileName() : new_name;
        const QString target = QDir(directory).filePath(name);
        if (target == source)
        {
            continue;
        }
        if (QFileInfo::exists(target) || QFileInfo(target).isSymLink())
        {
            if (skip_all)
            {
                continue;
            }
            if (!overwrite_all)
            {
                // Name clash: ask like the reference's "File Already Exists" prompt.
                QMessageBox box(
                    QMessageBox::Question, tr("File Already Exists"),
                    tr("File '%1' already exists in directory '%2'.").arg(name, QDir::toNativeSeparators(directory)),
                    QMessageBox::NoButton, this);
                box.addButton(tr("Overwrite"), QMessageBox::AcceptRole);
                QPushButton* overwrite_rest =
                    sources.size() > 1 ? box.addButton(tr("Overwrite for All"), QMessageBox::AcceptRole) : nullptr;
                QPushButton* skip = box.addButton(tr("Skip"), QMessageBox::RejectRole);
                QPushButton* skip_rest =
                    sources.size() > 1 ? box.addButton(tr("Skip for All"), QMessageBox::RejectRole) : nullptr;
                QPushButton* cancel = box.addButton(QMessageBox::Cancel);
                box.setDefaultButton(skip);
                box.exec();
                const QAbstractButton* clicked = box.clickedButton();
                if (!clicked || clicked == cancel)
                {
                    break;
                }
                if (clicked == skip || (skip_rest && clicked == skip_rest))
                {
                    skip_all = clicked == skip_rest;
                    continue;
                }
                overwrite_all = overwrite_rest && clicked == overwrite_rest;
            }
            // The existing entry must not contain the source, or removing it would destroy the source too.
            if (is_same_or_inside(source, target) || !remove_entry(target))
            {
                failed << name;
                continue;
            }
        }
        if (!(move ? move_entry(source, target) : copy_entry(source, target)))
        {
            failed << name;
            continue;
        }
        if (move)
        {
            moves.insert(source, target);
        }
        if (first_target.isEmpty())
        {
            first_target = target;
        }
    }

    refresh();
    if (!first_target.isEmpty())
    {
        reveal(first_target);
    }
    if (!moves.isEmpty())
    {
        emit paths_moved(moves);
    }
    emit files_transferred();
    if (!failed.isEmpty())
    {
        QMessageBox::warning(this, title, tr("Cannot %1 %2").arg(title.toLower(), failed.join(QStringLiteral(", "))));
    }
}

void c_project_view::populate(QTreeWidgetItem* item)
{
    if (!item->data(0, k_dir_role).toBool() || item->data(0, k_loaded_role).toBool())
    {
        return;
    }
    item->setData(0, k_loaded_role, true);
    const QString path = item->data(0, k_path_role).toString();
    if (!m_watcher->directories().contains(path))
    {
        m_watcher->addPath(path);
    }

    QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden,
                                                    QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& info : entries)
    {
        if (info.fileName() == QLatin1String(".git"))
        {
            continue;
        }
        create_item(item, info.absoluteFilePath());
    }
}

QTreeWidgetItem* c_project_view::create_item(QTreeWidgetItem* parent, const QString& path)
{
    const QFileInfo info(path);
    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem();
    item->setText(0, info.fileName());
    item->setData(0, k_path_role, path);
    const bool dir = info.isDir();
    item->setData(0, k_dir_role, dir);
    if (dir)
    {
        item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        item->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
        // Build output folders are shown in orange like IntelliJ's excluded folders.
        const QString name = info.fileName();
        if (name == QLatin1String("build") || name == QLatin1String("node_modules") ||
            name == QLatin1String("target") || name == QLatin1String("out") || name == QLatin1String("dist") ||
            name.startsWith(QLatin1Char('.')))
        {
            item->setIcon(0, c_icon_painter::make_icon(e_icon::folder, QColor(0xc6, 0x7c, 0x3d)));
        }
    }
    else
    {
        item->setIcon(0, c_icon_painter::file_icon(info.fileName()));
    }
    apply_vcs_color(item);
    return item;
}

e_dir_mark c_project_view::own_mark(const QString& path) const
{
    const auto it = m_marks.constFind(path);
    if (it != m_marks.constEnd())
    {
        return *it;
    }
    // reference excludes its build directories automatically.
    const QFileInfo info(path);
    if (info.absolutePath() == m_root && info.fileName().startsWith(QLatin1String("cmake-build-")))
    {
        return e_dir_mark::excluded;
    }
    return e_dir_mark::none;
}

e_dir_mark c_project_view::mark_of(const QString& path) const
{
    QString current = path;
    while (!current.isEmpty() && current.size() >= m_root.size())
    {
        const e_dir_mark mark = own_mark(current);
        if (mark != e_dir_mark::none || m_marks.contains(current))
        {
            return mark;
        }
        const QString parent = QFileInfo(current).absolutePath();
        if (parent == current)
        {
            break;
        }
        current = parent;
    }
    return e_dir_mark::none;
}

void c_project_view::set_mark(const QString& path, e_dir_mark mark)
{
    const bool automatic = own_mark(path) == e_dir_mark::excluded && !m_marks.contains(path);
    if (mark == e_dir_mark::none && !automatic)
    {
        m_marks.remove(path);
    }
    else
    {
        m_marks.insert(path, mark);
    }
    QJsonObject json;
    for (auto it = m_marks.constBegin(); it != m_marks.constEnd(); ++it)
    {
        const char* kind = *it == e_dir_mark::excluded  ? "excluded"
                           : *it == e_dir_mark::library ? "library"
                           : *it == e_dir_mark::sources ? "sources"
                                                        : "none";
        json.insert(QDir(m_root).relativeFilePath(it.key()), QString::fromLatin1(kind));
    }
    QDir().mkpath(QDir(m_root).filePath(QStringLiteral(".tside")));
    QFile file(QDir(m_root).filePath(QStringLiteral(".tside/directories.json")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(QJsonDocument(json).toJson());
    }
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        apply_vcs_color(*it);
    }
}

void c_project_view::apply_vcs_color(QTreeWidgetItem* item) const
{
    const QString path = item->data(0, k_path_role).toString();
    QColor color = get_palette().text;
    if (!item->parent() && path == m_root)
    {
        item->setForeground(0, color); // the project root is never VCS-coloured in IntelliJ
        return;
    }
    const auto it = m_vcs.constFind(path);
    if (it != m_vcs.constEnd())
    {
        switch (*it)
        {
        case e_change_kind::modified:
        case e_change_kind::renamed:
            color = QColor(0x70, 0xae, 0xff);
            break;
        case e_change_kind::added:
            color = QColor(0x73, 0xbd, 0x79);
            break;
        case e_change_kind::deleted:
            color = QColor(0x6f, 0x73, 0x7a);
            break;
        case e_change_kind::untracked:
            color = QColor(0xe8, 0x8f, 0x89);
            break;
        case e_change_kind::conflicted:
            color = QColor(0xde, 0x6a, 0x66);
            break;
        }
    }
    else if (!path.isEmpty() && mark_of(path) == e_dir_mark::excluded)
    {
        color = QColor(0xd6, 0x9a, 0x6b); // excluded roots, like the reference' cmake-build-* directories
    }
    else if (std::any_of(m_ignored.begin(), m_ignored.end(), [&path](const QString& ignored)
                         { return path == ignored || path.startsWith(ignored + QLatin1Char('/')); }))
    {
        color = QColor(0xd6, 0x9a, 0x6b); // FILESTATUS_IDEA_FILESTATUS_IGNORED
    }
    else if (item->data(0, k_dir_role).toBool() &&
             ide_option(QStringLiteral("vcs/show_dirty_recursively"), false).toBool())
    {
        // "Show directories with changed descendants" is off by default in the reference; when on, only directories
        // containing modified (tracked) files are tinted blue.
        for (auto change = m_vcs.constBegin(); change != m_vcs.constEnd(); ++change)
        {
            if (change.value() != e_change_kind::untracked && change.key().startsWith(path + QLatin1Char('/')))
            {
                color = QColor(0x70, 0xae, 0xff);
                break;
            }
        }
    }
    item->setForeground(0, color);
}

} // namespace ts_ide
