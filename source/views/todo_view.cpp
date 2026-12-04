/**
 * @file views/todo_view.cpp
 * @brief Implementation of c_todo_view.
 */
#include "views/todo_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/action_state.h"
#include "widgets/flat_button.h"

#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QThread>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_file_role = Qt::UserRole;           ///< Absolute file of an item node.
constexpr int k_line_role = Qt::UserRole + 1;       ///< 1-based line of an item node.
constexpr int k_column_role = Qt::UserRole + 2;     ///< 1-based column of an item node.
constexpr int k_prefix_role = Qt::UserRole + 3;     ///< Grey text before the node name.
constexpr int k_suffix_role = Qt::UserRole + 4;     ///< Grey text after the node name.
constexpr int k_todo_role = Qt::UserRole + 5;       ///< True for TODO item nodes.
const QColor k_todo_color(0x8b, 0xb3, 0x3d);        ///< Editor scheme key TODO_DEFAULT_ATTRIBUTES (foreground).
constexpr qint64 k_max_file_size = 2 * 1024 * 1024; ///< Larger files are not scanned.

/**
 * @brief Paints "<grey prefix><name><grey suffix>"; TODO items use the TODO colour, like the reference renderer.
 */
class c_todo_delegate : public QStyledItemDelegate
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
        const palette_t& pal = get_palette();
        auto draw = [&](const QString& text, const QColor& color)
        {
            if (text.isEmpty())
            {
                return;
            }
            painter->setPen(
                row_text_color(color, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
            painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                              opt.fontMetrics.elidedText(text, Qt::ElideRight, rect.width()));
            rect.setLeft(rect.left() + opt.fontMetrics.horizontalAdvance(text));
        };
        draw(index.data(k_prefix_role).toString(), pal.text_muted);
        draw(index.data(Qt::DisplayRole).toString(), index.data(k_todo_role).toBool() ? k_todo_color : pal.text);
        draw(index.data(k_suffix_role).toString(), pal.text_muted);
        painter->restore();
    }
};

/**
 * @brief Returns whether a directory is skipped by the project scan (VCS, build output, IDE state).
 * @param name Directory name.
 * @return True to skip.
 */
bool is_skipped_dir(const QString& name)
{
    return name.startsWith(QLatin1Char('.')) || name.startsWith(QLatin1String("build")) ||
           name.startsWith(QLatin1String("cmake-build-")) || name == QLatin1String("node_modules") ||
           name == QLatin1String("out") || name == QLatin1String("target");
}

} // namespace

c_todo_view::c_todo_view(QWidget* parent) : QWidget(parent), m_cancel(std::make_shared<std::atomic_bool>(false))
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* toolbar = new QWidget(this);
    auto* tools = new QVBoxLayout(toolbar);
    tools->setContentsMargins(4, 2, 4, 2);
    tools->setSpacing(2);
    auto add_tool = [this, toolbar, tools](e_icon icon, const QString& tip)
    {
        auto* button = new c_flat_button(icon, {}, e_button_style::ghost, toolbar);
        button->setFixedSize(26, 26);
        button->setToolTip(tip);
        tools->addWidget(button);
        return button;
    };
    c_flat_button* previous = add_tool(e_icon::chevron_up, tr("Previous TODO (Ctrl+Alt+Up)"));
    c_flat_button* next = add_tool(e_icon::chevron_down, tr("Next TODO (Ctrl+Alt+Down)"));
    c_flat_button* filter = add_tool(e_icon::none, tr("Filter TODO Items"));
    filter->set_svg(QStringLiteral("filter"));
    c_flat_button* autoscroll = add_tool(e_icon::none, tr("Navigate with Single Click"));
    autoscroll->set_svg(QStringLiteral("autoscroll_to_source"));
    autoscroll->setCheckable(true);
    c_flat_button* expand = add_tool(e_icon::expand_all, tr("Expand All (Ctrl+NumPad +)"));
    c_flat_button* collapse = add_tool(e_icon::collapse_all, tr("Collapse All (Ctrl+NumPad -)"));
    c_flat_button* group = add_tool(e_icon::none, tr("Group By"));
    group->set_svg(QStringLiteral("group_by"));
    c_flat_button* preview = add_tool(e_icon::none, tr("Show Preview"));
    preview->set_svg(QStringLiteral("preview_details"));
    preview->setCheckable(true);
    tools->addStretch(1);
    layout->addWidget(toolbar);

    QSettings settings;
    m_show_packages = settings.value(QStringLiteral("todo/show_packages"), false).toBool();
    m_flatten_packages = settings.value(QStringLiteral("todo/flatten_packages"), false).toBool();
    m_autoscroll = settings.value(QStringLiteral("todo/autoscroll"), false).toBool();
    m_preview = settings.value(QStringLiteral("todo/preview"), false).toBool();
    autoscroll->setChecked(m_autoscroll);
    preview->setChecked(m_preview);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    m_tree = new QTreeWidget(splitter);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setItemDelegate(new c_todo_delegate(m_tree));
    m_preview_text = new QPlainTextEdit(splitter);
    m_preview_text->setReadOnly(true);
    m_preview_text->setFrameShape(QFrame::NoFrame);
    m_preview_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_preview_text->setVisible(m_preview);
    layout->addWidget(splitter, 1);

    connect(expand, &QAbstractButton::clicked, m_tree, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_tree,
            [this]()
            {
                m_tree->collapseAll();
                if (m_tree->topLevelItemCount() > 0)
                {
                    m_tree->topLevelItem(0)->setExpanded(true);
                }
            });
    connect(previous, &QAbstractButton::clicked, this, [this]() { select_adjacent(-1); });
    connect(next, &QAbstractButton::clicked, this, [this]() { select_adjacent(1); });
    connect(filter, &QAbstractButton::clicked, this, [this, filter]() { show_filter_menu(filter); });
    connect(group, &QAbstractButton::clicked, this, [this, group]() { show_group_menu(group); });
    connect(autoscroll, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_autoscroll = on;
                QSettings().setValue(QStringLiteral("todo/autoscroll"), on);
            });
    connect(preview, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_preview = on;
                QSettings().setValue(QStringLiteral("todo/preview"), on);
                m_preview_text->setVisible(on);
                update_preview();
            });
    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                update_preview();
                if (m_autoscroll && item && item->data(0, k_todo_role).toBool())
                {
                    emit location_activated(item->data(0, k_file_role).toString(), item->data(0, k_line_role).toInt(),
                                            item->data(0, k_column_role).toInt());
                }
            });
    bind_tree_expander(m_tree, expand, collapse);
    bind_occurrences(m_tree, previous, next,
                     [](const QTreeWidgetItem* item) { return item->data(0, k_todo_role).toBool(); });
    connect(m_tree, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                if (item->data(0, k_todo_role).toBool())
                {
                    emit location_activated(item->data(0, k_file_role).toString(), item->data(0, k_line_role).toInt(),
                                            item->data(0, k_column_role).toInt());
                }
            });
}

c_todo_view::~c_todo_view()
{
    release_view_states(this);
    *m_cancel = true;
}

void c_todo_view::set_project(const QString& root)
{
    m_root = root;
    m_project.clear();
    refresh();
}

void c_todo_view::set_current_file(const QString& path)
{
    m_current_file = path;
    m_file_items = path.isEmpty() ? std::vector<todo_item_t>() : scan_file(path);
    if (m_current_scope)
    {
        rebuild();
    }
}

void c_todo_view::set_current_file_scope(bool current_file)
{
    m_current_scope = current_file;
    if (current_file)
    {
        set_current_file(m_current_file);
        return;
    }
    rebuild();
}

void c_todo_view::refresh()
{
    *m_cancel = true;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    if (m_root.isEmpty())
    {
        m_scanning = false;
        rebuild();
        return;
    }
    m_scanning = true;
    rebuild();
    const QString root = m_root;
    std::shared_ptr<std::atomic_bool> cancel = m_cancel;
    QPointer<c_todo_view> self(this);
    QThread* thread = QThread::create(
        [root, cancel, self]()
        {
            std::vector<todo_item_t> items;
            QStringList pending = { root };
            while (!pending.isEmpty() && !*cancel)
            {
                const QDir dir(pending.takeFirst());
                const QFileInfoList entries =
                    dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
                for (const QFileInfo& info : entries)
                {
                    if (info.isDir())
                    {
                        if (!info.isSymLink() && !is_skipped_dir(info.fileName()))
                        {
                            pending << info.absoluteFilePath();
                        }
                    }
                    else if (info.size() <= k_max_file_size)
                    {
                        std::vector<todo_item_t> found = scan_file(info.absoluteFilePath());
                        items.insert(items.end(), found.begin(), found.end());
                    }
                }
            }
            if (*cancel)
            {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, cancel, items]()
                {
                    if (self && !*cancel)
                    {
                        self->m_project = items;
                        self->m_scanning = false;
                        self->rebuild();
                    }
                },
                Qt::QueuedConnection);
        });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

std::vector<todo_item_t> c_todo_view::scan_file(const QString& path)
{
    std::vector<todo_item_t> items;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return items;
    }
    const QByteArray data = file.read(k_max_file_size);
    if (data.left(8000).contains('\0'))
    {
        return items;
    }
    static const QRegularExpression pattern(QStringLiteral("\\b(todo|fixme)\\b.*"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression comment(QStringLiteral("(//|/\\*|^\\s*\\*|#|<!--|^\\s*--)"));
    const QStringList lines = QString::fromUtf8(data).split(QLatin1Char('\n'));
    bool in_block = false;
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString& line = lines[i];
        const QRegularExpressionMatch c = comment.match(line);
        int start = c.hasMatch() ? c.capturedStart() : -1;
        if (in_block)
        {
            start = 0;
        }
        if (line.contains(QLatin1String("/*")))
        {
            in_block = !line.mid(line.indexOf(QLatin1String("/*"))).contains(QLatin1String("*/"));
        }
        else if (in_block && line.contains(QLatin1String("*/")))
        {
            in_block = false;
        }
        if (start < 0)
        {
            continue;
        }
        const QRegularExpressionMatch m = pattern.match(line, start);
        if (!m.hasMatch())
        {
            continue;
        }
        QString text = m.captured(0);
        const int end = text.indexOf(QLatin1String("*/"));
        if (end >= 0)
        {
            text.truncate(end);
        }
        items.push_back({ path, i + 1, int(m.capturedStart()) + 1, text.trimmed() });
    }
    return items;
}

void c_todo_view::rebuild()
{
    m_tree->clear();
    const std::vector<todo_item_t>& items = m_current_scope ? m_file_items : m_project;
    auto* root = new QTreeWidgetItem(m_tree);
    if (!m_current_scope && m_scanning)
    {
        root->setText(0, tr("Searching for TODO items…"));
        return;
    }
    if (m_current_scope && m_current_file.isEmpty())
    {
        root->setText(0, tr("No file is open"));
        return;
    }
    std::vector<QString> order;
    QHash<QString, std::vector<const todo_item_t*>> by_file;
    size_t shown = 0;
    for (const todo_item_t& item : items)
    {
        if (!accepts(item))
        {
            continue;
        }
        ++shown;
        if (!by_file.contains(item.file))
        {
            order.push_back(item.file);
        }
        by_file[item.file].push_back(&item);
    }
    root->setText(0, tr("Found %1 TODO %2 in %3 %4")
                         .arg(shown)
                         .arg(shown == 1 ? tr("item") : tr("items"))
                         .arg(order.size())
                         .arg(order.size() == 1 ? tr("file") : tr("files")));
    QHash<QString, QTreeWidgetItem*> directories;
    for (const QString& path : order)
    {
        const QFileInfo info(path);
        QTreeWidgetItem* parent = root;
        if (m_show_packages && !m_root.isEmpty())
        {
            const QString directory = QDir(m_root).relativeFilePath(info.absolutePath());
            const QStringList parts = m_flatten_packages || directory == QLatin1String(".")
                                          ? QStringList { directory }
                                          : directory.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            QString key;
            for (const QString& part : parts)
            {
                if (part == QLatin1String("."))
                {
                    break;
                }
                key += QLatin1Char('/') + part;
                QTreeWidgetItem* node = directories.value(key);
                if (!node)
                {
                    node = new QTreeWidgetItem(parent, { part });
                    node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("folder")));
                    node->setExpanded(true);
                    directories.insert(key, node);
                }
                parent = node;
            }
        }
        auto* file_node = new QTreeWidgetItem(parent, { info.fileName() });
        file_node->setIcon(0, c_icon_painter::file_icon(info.fileName()));
        const size_t count = by_file[path].size();
        file_node->setData(0, k_suffix_role,
                           QStringLiteral("  %1 %2").arg(count).arg(count == 1 ? tr("item") : tr("items")));
        file_node->setToolTip(0, QDir::toNativeSeparators(path));
        for (const todo_item_t* item : by_file[path])
        {
            auto* node = new QTreeWidgetItem(file_node, { item->text });
            node->setData(0, k_prefix_role, QStringLiteral("(%1, %2) ").arg(item->line).arg(item->column));
            node->setData(0, k_todo_role, true);
            node->setData(0, k_file_role, item->file);
            node->setData(0, k_line_role, item->line);
            node->setData(0, k_column_role, item->column);
        }
        file_node->setExpanded(true);
    }
    root->setExpanded(true);
}

void c_todo_view::file_saved(const QString& path)
{
    if (m_root.isEmpty() || !path.startsWith(m_root + QLatin1Char('/')))
    {
        return;
    }
    m_project.erase(std::remove_if(m_project.begin(), m_project.end(),
                                   [&path](const todo_item_t& item) { return item.file == path; }),
                    m_project.end());
    const std::vector<todo_item_t> found = scan_file(path);
    m_project.insert(m_project.end(), found.begin(), found.end());
    if (path == m_current_file)
    {
        m_file_items = found;
    }
    rebuild();
}

bool c_todo_view::accepts(const todo_item_t& item) const
{
    return m_filter.isEmpty() || item.text.startsWith(m_filter, Qt::CaseInsensitive);
}

void c_todo_view::show_filter_menu(QWidget* anchor)
{
    QMenu menu(this);
    auto* group = new QActionGroup(&menu);
    const auto add = [this, &menu, group](const QString& text, const QString& filter)
    {
        QAction* action = menu.addAction(text);
        action->setCheckable(true);
        action->setChecked(m_filter == filter);
        group->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, filter]()
                {
                    m_filter = filter;
                    rebuild();
                });
    };
    add(tr("Show All"), QString());
    add(QStringLiteral("TODO"), QStringLiteral("TODO"));
    add(QStringLiteral("FIXME"), QStringLiteral("FIXME"));
    menu.exec(anchor->mapToGlobal(QPoint(anchor->width(), 0)));
}

void c_todo_view::show_group_menu(QWidget* anchor)
{
    QMenu menu(this);
    QAction* packages = menu.addAction(tr("Packages"));
    packages->setCheckable(true);
    packages->setChecked(m_show_packages);
    QAction* flatten = menu.addAction(tr("Flatten Packages"));
    flatten->setCheckable(true);
    flatten->setChecked(m_flatten_packages);
    flatten->setEnabled(m_show_packages);
    connect(packages, &QAction::toggled, this,
            [this](bool on)
            {
                m_show_packages = on;
                QSettings().setValue(QStringLiteral("todo/show_packages"), on);
                rebuild();
            });
    connect(flatten, &QAction::toggled, this,
            [this](bool on)
            {
                m_flatten_packages = on;
                QSettings().setValue(QStringLiteral("todo/flatten_packages"), on);
                rebuild();
            });
    menu.exec(anchor->mapToGlobal(QPoint(anchor->width(), 0)));
}

void c_todo_view::update_preview()
{
    if (!m_preview)
    {
        return;
    }
    QTreeWidgetItem* item = m_tree->currentItem();
    if (!item || !item->data(0, k_todo_role).toBool())
    {
        m_preview_text->clear();
        return;
    }
    QFile file(item->data(0, k_file_role).toString());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        m_preview_text->clear();
        return;
    }
    m_preview_text->setPlainText(QString::fromUtf8(file.readAll()));
    QTextCursor cursor(m_preview_text->document()->findBlockByNumber(item->data(0, k_line_role).toInt() - 1));
    m_preview_text->setTextCursor(cursor);
    m_preview_text->centerCursor();
}

void c_todo_view::select_adjacent(int step)
{
    std::vector<QTreeWidgetItem*> nodes;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        nodes.push_back(*it);
    }
    QTreeWidgetItem* current = m_tree->currentItem();
    const auto found = current && current->isSelected() ? std::find(nodes.begin(), nodes.end(), current) : nodes.end();
    int index = found == nodes.end() ? (step > 0 ? -1 : -2) : int(found - nodes.begin());
    if (index == -2)
    {
        return;
    }
    for (index += step; index >= 0 && index < int(nodes.size()); index += step)
    {
        if (nodes[size_t(index)]->data(0, k_todo_role).toBool())
        {
            m_tree->setCurrentItem(nodes[size_t(index)]);
            emit m_tree->itemActivated(nodes[size_t(index)], 0);
            return;
        }
    }
}

} // namespace ts_ide
