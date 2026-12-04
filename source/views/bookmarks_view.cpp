/**
 * @file views/bookmarks_view.cpp
 * @brief Implementation of c_bookmarks_view.
 */
#include "views/bookmarks_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTextStream>

namespace ts_ide
{

namespace
{

constexpr int k_kind_role = Qt::UserRole;          ///< 0 = list, 1 = bookmark, 2 = file group.
constexpr int k_list_role = Qt::UserRole + 1;      ///< Index of the list.
constexpr int k_bookmark_role = Qt::UserRole + 2;  ///< Index of the bookmark in its list.
constexpr int k_secondary_role = Qt::UserRole + 3; ///< Grey text after the node name.

/**
 * @brief Paints the node name followed by grey secondary text, like the reference SimpleColoredComponent.
 */
class c_two_part_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the item.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Model index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString secondary = index.data(k_secondary_role).toString();
        opt.text.clear();
        const QWidget* widget = opt.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
        painter->save();
        QRect rect = opt.rect.adjusted(4, 0, 0, 0);
        if (!opt.icon.isNull())
        {
            opt.icon.paint(painter, QRect(rect.left(), rect.top() + (rect.height() - 16) / 2, 16, 16));
            rect.setLeft(rect.left() + 22);
        }
        const QString text = index.data(Qt::DisplayRole).toString();
        painter->setPen(
            row_text_color(get_palette().text, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
        painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(text, Qt::ElideRight, rect.width()));
        rect.setLeft(rect.left() + opt.fontMetrics.horizontalAdvance(text) + 8);
        painter->setPen(row_text_color(get_palette().text_muted, (opt.state & QStyle::State_Selected) != 0,
                                       view_has_focus(opt.widget)));
        painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(secondary, Qt::ElideRight, rect.width()));
        painter->restore();
    }
};

/**
 * @brief Renders an icon resource into a QIcon (16x16, device pixel ratio 2).
 * @param name Icon resource base name.
 * @return Icon.
 */
QIcon svg_icon(const QString& name)
{
    return c_icon_painter::svg_icon(name);
}

} // namespace

c_bookmarks_view::c_bookmarks_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setFrameShape(QFrame::NoFrame);
    setIndentation(16);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setItemDelegate(new c_two_part_delegate(this));
    auto open = [this](QTreeWidgetItem* item)
    {
        if (item->data(0, k_kind_role).toInt() != 1)
        {
            return;
        }
        const bookmark_list_t& list = m_lists[size_t(item->data(0, k_list_role).toInt())];
        const bookmark_t& b = list.bookmarks[size_t(item->data(0, k_bookmark_role).toInt())];
        emit location_activated(b.file, b.line);
    };
    connect(this, &QTreeWidget::itemActivated, this, [open](QTreeWidgetItem* item, int) { open(item); });
    connect(this, &QTreeWidget::itemClicked, this,
            [this, open](QTreeWidgetItem* item, int)
            {
                if (m_single_click)
                {
                    open(item);
                }
            });
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                connect(menu.addAction(tr("Edit…\tF2")), &QAction::triggered, this, &c_bookmarks_view::edit_selected);
                connect(menu.addAction(tr("Delete\tDelete")), &QAction::triggered, this,
                        &c_bookmarks_view::delete_selected);
                menu.addSeparator();
                connect(menu.addAction(tr("Create Bookmark List…")), &QAction::triggered, this,
                        &c_bookmarks_view::create_list);
                menu.exec(viewport()->mapToGlobal(pos));
            });
}

void c_bookmarks_view::set_project(const QString& root)
{
    m_root = root;
    m_lists.clear();
    QFile file(QDir(root).filePath(QStringLiteral(".tside/bookmarks.json")));
    if (!root.isEmpty() && file.open(QIODevice::ReadOnly))
    {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        m_group_by_file = obj.value(QStringLiteral("groupByFile")).toBool();
        m_single_click = obj.value(QStringLiteral("singleClick")).toBool();
        for (const QJsonValue& lv : obj.value(QStringLiteral("lists")).toArray())
        {
            const QJsonObject lo = lv.toObject();
            bookmark_list_t list;
            list.name = lo.value(QStringLiteral("name")).toString();
            list.is_default = lo.value(QStringLiteral("default")).toBool();
            for (const QJsonValue& bv : lo.value(QStringLiteral("bookmarks")).toArray())
            {
                const QJsonObject bo = bv.toObject();
                bookmark_t b;
                b.file = QDir(root).absoluteFilePath(bo.value(QStringLiteral("file")).toString());
                b.line = bo.value(QStringLiteral("line")).toInt();
                b.description = bo.value(QStringLiteral("description")).toString();
                list.bookmarks.push_back(b);
            }
            m_lists.push_back(list);
        }
    }
    rebuild();
    emit bookmarks_changed();
}

bookmark_list_t& c_bookmarks_view::default_list()
{
    for (bookmark_list_t& list : m_lists)
    {
        if (list.is_default)
        {
            return list;
        }
    }
    bookmark_list_t list;
    list.name = m_root.isEmpty() ? tr("Bookmarks") : QFileInfo(m_root).fileName();
    list.is_default = true;
    m_lists.insert(m_lists.begin(), list);
    return m_lists.front();
}

bool c_bookmarks_view::toggle(const QString& file, int line)
{
    for (bookmark_list_t& list : m_lists)
    {
        for (auto it = list.bookmarks.begin(); it != list.bookmarks.end(); ++it)
        {
            if (it->file == file && it->line == line)
            {
                list.bookmarks.erase(it);
                rebuild();
                save();
                emit bookmarks_changed();
                return false;
            }
        }
    }
    bookmark_t b;
    b.file = file;
    b.line = line;
    default_list().bookmarks.push_back(b);
    rebuild();
    save();
    emit bookmarks_changed();
    return true;
}

QList<int> c_bookmarks_view::lines_of(const QString& file) const
{
    QList<int> lines;
    for (const bookmark_list_t& list : m_lists)
    {
        for (const bookmark_t& b : list.bookmarks)
        {
            if (b.file == file && b.line > 0)
            {
                lines << b.line;
            }
        }
    }
    return lines;
}

void c_bookmarks_view::create_list()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Create Bookmark List"), tr("Bookmark list name:"),
                                               QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }
    bookmark_list_t list;
    list.name = name;
    m_lists.push_back(list);
    rebuild();
    save();
}

bool c_bookmarks_view::can_edit_selected() const
{
    const QList<QTreeWidgetItem*> selected = selectedItems();
    return selected.size() == 1 && selected.front()->data(0, k_kind_role).toInt() != 2;
}

bool c_bookmarks_view::contains_file(const QString& file) const
{
    if (file.isEmpty())
    {
        return false;
    }
    for (const bookmark_list_t& list : m_lists)
    {
        for (const bookmark_t& bookmark : list.bookmarks)
        {
            if (bookmark.file == file || (QFileInfo(bookmark.file).isDir() && file.startsWith(bookmark.file + '/')))
            {
                return true;
            }
        }
    }
    return false;
}

void c_bookmarks_view::edit_selected()
{
    QTreeWidgetItem* item = currentItem();
    if (!item || item->data(0, k_kind_role).toInt() == 2)
    {
        return;
    }
    bookmark_list_t& list = m_lists[size_t(item->data(0, k_list_role).toInt())];
    bool ok = false;
    if (item->data(0, k_kind_role).toInt() == 0)
    {
        const QString name = QInputDialog::getText(this, tr("Rename Bookmark List"), tr("Bookmark list name:"),
                                                   QLineEdit::Normal, list.name, &ok)
                                 .trimmed();
        if (ok && !name.isEmpty())
        {
            list.name = name;
        }
    }
    else
    {
        bookmark_t& b = list.bookmarks[size_t(item->data(0, k_bookmark_role).toInt())];
        const QString text = QInputDialog::getText(this, tr("Edit Bookmark Description"), tr("Description:"),
                                                   QLineEdit::Normal, b.description, &ok);
        if (ok)
        {
            b.description = text.trimmed();
        }
    }
    if (ok)
    {
        rebuild();
        save();
        emit bookmarks_changed();
    }
}

void c_bookmarks_view::delete_selected()
{
    std::vector<std::pair<int, int>> bookmarks;
    std::vector<int> lists;
    for (QTreeWidgetItem* item : selectedItems())
    {
        const int kind = item->data(0, k_kind_role).toInt();
        if (kind == 0)
        {
            lists.push_back(item->data(0, k_list_role).toInt());
        }
        else if (kind == 1)
        {
            bookmarks.emplace_back(item->data(0, k_list_role).toInt(), item->data(0, k_bookmark_role).toInt());
        }
        else
        {
            for (int i = 0; i < item->childCount(); ++i)
            {
                bookmarks.emplace_back(item->child(i)->data(0, k_list_role).toInt(),
                                       item->child(i)->data(0, k_bookmark_role).toInt());
            }
        }
    }
    std::sort(bookmarks.begin(), bookmarks.end());
    bookmarks.erase(std::unique(bookmarks.begin(), bookmarks.end()), bookmarks.end());
    for (auto it = bookmarks.rbegin(); it != bookmarks.rend(); ++it)
    {
        auto& list = m_lists[size_t(it->first)].bookmarks;
        list.erase(list.begin() + it->second);
    }
    std::sort(lists.begin(), lists.end());
    for (auto it = lists.rbegin(); it != lists.rend(); ++it)
    {
        m_lists.erase(m_lists.begin() + *it);
    }
    rebuild();
    save();
    emit bookmarks_changed();
}

void c_bookmarks_view::select_location(const QString& file, int line)
{
    QTreeWidgetItem* best = nullptr;
    int best_distance = INT_MAX;
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        if ((*it)->data(0, k_kind_role).toInt() != 1)
        {
            continue;
        }
        const bookmark_t& b = m_lists[size_t((*it)->data(0, k_list_role).toInt())]
                                  .bookmarks[size_t((*it)->data(0, k_bookmark_role).toInt())];
        if (b.file == file && std::abs(b.line - line) < best_distance)
        {
            best = *it;
            best_distance = std::abs(b.line - line);
        }
    }
    if (best)
    {
        setCurrentItem(best);
        scrollToItem(best);
    }
}

void c_bookmarks_view::add_options(QMenu* menu)
{
    auto add_toggle = [this, menu](const QString& text, bool* value)
    {
        QAction* action = menu->addAction(text);
        action->setCheckable(true);
        action->setChecked(*value);
        connect(action, &QAction::toggled, this,
                [this, value](bool on)
                {
                    *value = on;
                    rebuild();
                    save();
                });
    };
    add_toggle(tr("Group Line Bookmarks by File"), &m_group_by_file);
    menu->addAction(tr("Ask Before Rewriting Mnemonic"))->setEnabled(false);
    menu->addAction(tr("Ask Before Deleting Multiple Bookmarks"))->setEnabled(false);
    menu->addSeparator();
    menu->addAction(tr("Enable Preview Tab"))->setEnabled(false);
    add_toggle(tr("Navigate with Single Click"), &m_single_click);
    menu->addAction(tr("Always Select Opened Element"))->setEnabled(false);
    menu->addSeparator();
}

void c_bookmarks_view::paintEvent(QPaintEvent* event)
{
    QTreeWidget::paintEvent(event);
    bool any = false;
    for (const bookmark_list_t& list : m_lists)
    {
        any = any || !list.bookmarks.empty();
    }
    if (any)
    {
        return;
    }
    QPainter painter(viewport());
    painter.setPen(get_palette().text_muted);
    const QStringList lines = { tr("No bookmarks added."), tr("Add Bookmark (%1) to code lines,").arg("F11"),
                                tr("symbols, files, and directories.") };
    const int h = fontMetrics().height();
    QRect rect(0, (viewport()->height() - h * int(lines.size())) / 2, viewport()->width(), h);
    for (const QString& line : lines)
    {
        painter.drawText(rect, Qt::AlignCenter, line);
        rect.translate(0, h);
    }
}

void c_bookmarks_view::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Delete)
    {
        delete_selected();
        return;
    }
    if (event->key() == Qt::Key_F2)
    {
        edit_selected();
        return;
    }
    QTreeWidget::keyPressEvent(event);
}

void c_bookmarks_view::rebuild()
{
    clear();
    bool any = false;
    for (const bookmark_list_t& list : m_lists)
    {
        any = any || !list.bookmarks.empty();
    }
    if (!any)
    {
        viewport()->update();
        return;
    }
    for (size_t li = 0; li < m_lists.size(); ++li)
    {
        const bookmark_list_t& list = m_lists[li];
        auto* group = new QTreeWidgetItem(this, { list.name });
        group->setIcon(0, svg_icon(QStringLiteral("bookmarks")));
        group->setData(0, k_kind_role, 0);
        group->setData(0, k_list_role, int(li));
        if (list.is_default)
        {
            group->setData(0, k_secondary_role, tr("Default"));
        }
        QHash<QString, QTreeWidgetItem*> files;
        for (size_t bi = 0; bi < list.bookmarks.size(); ++bi)
        {
            const bookmark_t& b = list.bookmarks[bi];
            const QString name = QFileInfo(b.file).fileName();
            QTreeWidgetItem* parent = group;
            if (m_group_by_file && b.line > 0)
            {
                parent = files.value(b.file);
                if (!parent)
                {
                    parent = new QTreeWidgetItem(group, { name });
                    parent->setIcon(0, c_icon_painter::file_icon(name));
                    parent->setData(0, k_kind_role, 2);
                    parent->setData(0, k_secondary_role,
                                    QDir::toNativeSeparators(QDir(m_root).relativeFilePath(QFileInfo(b.file).path())));
                    files.insert(b.file, parent);
                }
            }
            QString text = b.line > 0 ? QStringLiteral("%1:%2").arg(name).arg(b.line) : name;
            if (parent != group)
            {
                text = QString::number(b.line);
            }
            if (!b.description.isEmpty())
            {
                text = b.description;
            }
            auto* item = new QTreeWidgetItem(parent, { text });
            item->setIcon(0, b.line > 0 ? svg_icon(QStringLiteral("bookmarks")) : c_icon_painter::file_icon(name));
            item->setData(0, k_kind_role, 1);
            item->setData(0, k_list_role, int(li));
            item->setData(0, k_bookmark_role, int(bi));
            item->setData(0, k_secondary_role, b.line > 0 ? line_text(b.file, b.line) : QString());
            item->setToolTip(0, QDir::toNativeSeparators(b.file));
        }
        group->setExpanded(true);
    }
    expandAll();
}

void c_bookmarks_view::save() const
{
    if (m_root.isEmpty())
    {
        return;
    }
    QJsonArray lists;
    for (const bookmark_list_t& list : m_lists)
    {
        QJsonArray bookmarks;
        for (const bookmark_t& b : list.bookmarks)
        {
            QJsonObject bo;
            bo.insert(QStringLiteral("file"), QDir(m_root).relativeFilePath(b.file));
            bo.insert(QStringLiteral("line"), b.line);
            if (!b.description.isEmpty())
            {
                bo.insert(QStringLiteral("description"), b.description);
            }
            bookmarks.append(bo);
        }
        QJsonObject lo;
        lo.insert(QStringLiteral("name"), list.name);
        lo.insert(QStringLiteral("default"), list.is_default);
        lo.insert(QStringLiteral("bookmarks"), bookmarks);
        lists.append(lo);
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("lists"), lists);
    obj.insert(QStringLiteral("groupByFile"), m_group_by_file);
    obj.insert(QStringLiteral("singleClick"), m_single_click);
    QDir(m_root).mkpath(QStringLiteral(".tside"));
    QFile file(QDir(m_root).filePath(QStringLiteral(".tside/bookmarks.json")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(QJsonDocument(obj).toJson());
    }
}

QString c_bookmarks_view::line_text(const QString& file, int line)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return {};
    }
    QTextStream in(&f);
    for (int i = 1; !in.atEnd(); ++i)
    {
        const QString text = in.readLine();
        if (i == line)
        {
            return text.trimmed();
        }
    }
    return {};
}

} // namespace ts_ide
