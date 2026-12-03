/**
 * @file views/project_view.cpp
 * @brief Implementation of c_project_view.
 */
#include "views/project_view.h"
#include "dialogs/settings_pages_appearance.h"
#include "core/icon_painter.h"

#include <QDir>
#include <QFile>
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

/// Item data role holding the absolute path.
constexpr int k_path_role = Qt::UserRole + 1;
/// Item data role holding the secondary (muted) text.
constexpr int k_hint_role = Qt::UserRole + 2;
/// Item data role: directory children already loaded.
constexpr int k_loaded_role = Qt::UserRole + 3;
/// Item data role: true for directories.
constexpr int k_dir_role = Qt::UserRole + 4;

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
    else if (item->data(0, k_dir_role).toBool())
    {
        // Like IntelliJ: only directories containing modified (tracked) files are tinted blue.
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
