/**
 * @file views/project_view.cpp
 * @brief Implementation of c_project_view.
 */
#include "ts_ide/views/project_view.h"
#include "ts_ide/core/icon_painter.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QKeyEvent>
#include <QPainter>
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
        QStyledItemDelegate::paint(painter, option, index);
        const QString hint = index.data(k_hint_role).toString();
        if (hint.isEmpty())
        {
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const int text_x =
            opt.rect.left() + opt.decorationSize.width() + 10 + opt.fontMetrics.horizontalAdvance(opt.text) + 8;
        painter->save();
        painter->setPen(get_palette().text_muted);
        painter->drawText(QRect(text_x, opt.rect.top(), opt.rect.right() - text_x, opt.rect.height()),
                          Qt::AlignVCenter | Qt::AlignLeft, hint);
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
    setIndentation(19);
    // Tree.border insets of the Islands theme (QTreeView resets viewport margins, so use QSS padding).
    setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 12px; }"));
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
    if (m_root.isEmpty())
    {
        return;
    }

    QTreeWidgetItem* root_item = create_item(nullptr, m_root);
    QString hint = m_root;
    if (hint.startsWith(QDir::homePath()))
    {
        hint = QLatin1Char('~') + hint.mid(QDir::homePath().size());
    }
    root_item->setData(0, k_hint_role, hint);
    root_item->setIcon(0, c_icon_painter::make_icon(e_icon::project_root));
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

void c_project_view::drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const
{
    const QTreeWidgetItem* item = itemFromIndex(index);
    if (!item || (item->childIndicatorPolicy() != QTreeWidgetItem::ShowIndicator && item->childCount() == 0))
    {
        return;
    }
    const QRect arrow(rect.right() - 16, rect.center().y() - 6, 12, 12);
    c_icon_painter::draw(*painter, arrow, item->isExpanded() ? e_icon::chevron_down : e_icon::chevron_right,
                         get_palette().text_muted);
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

void c_project_view::apply_vcs_color(QTreeWidgetItem* item) const
{
    const QString path = item->data(0, k_path_role).toString();
    QColor color = get_palette().text;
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
