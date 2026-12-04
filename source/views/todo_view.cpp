/**
 * @file views/todo_view.cpp
 * @brief Implementation of c_todo_view.
 */
#include "views/todo_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/flat_button.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QStyledItemDelegate>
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
        // The style paints only the background and selection; passing an invalid index to the base class would
        // let it re-read the display text and paint it a second time under the segments below.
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

    // The reference TodoPanel has a vertical toolbar on the left of the tree.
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
    c_flat_button* refresh_button = add_tool(e_icon::refresh, tr("Refresh"));
    c_flat_button* expand = add_tool(e_icon::expand_all, tr("Expand All (Ctrl+NumPad +)"));
    c_flat_button* collapse = add_tool(e_icon::collapse_all, tr("Collapse All (Ctrl+NumPad -)"));
    c_flat_button* previous = add_tool(e_icon::chevron_up, tr("Previous TODO (Ctrl+Alt+Up)"));
    c_flat_button* next = add_tool(e_icon::chevron_down, tr("Next TODO (Ctrl+Alt+Down)"));
    tools->addStretch(1);
    layout->addWidget(toolbar);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setItemDelegate(new c_todo_delegate(m_tree));
    layout->addWidget(m_tree, 1);

    connect(refresh_button, &QAbstractButton::clicked, this, &c_todo_view::refresh);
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
        return items; // Binary file.
    }
    // The reference default patterns, case-insensitive, matched inside comments only.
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
    for (const todo_item_t& item : items)
    {
        if (!by_file.contains(item.file))
        {
            order.push_back(item.file);
        }
        by_file[item.file].push_back(&item);
    }
    // IdeBundle "node.todo.summary".
    root->setText(0, tr("Found %1 TODO %2 in %3 %4")
                         .arg(items.size())
                         .arg(items.size() == 1 ? tr("item") : tr("items"))
                         .arg(order.size())
                         .arg(order.size() == 1 ? tr("file") : tr("files")));
    for (const QString& path : order)
    {
        const QFileInfo info(path);
        auto* file_node = new QTreeWidgetItem(root, { info.fileName() });
        file_node->setIcon(0, c_icon_painter::file_icon(info.fileName()));
        const size_t count = by_file[path].size();
        // IdeBundle "node.todo.items".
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

void c_todo_view::select_adjacent(int step)
{
    std::vector<QTreeWidgetItem*> items;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->data(0, k_todo_role).toBool())
        {
            items.push_back(*it);
        }
    }
    if (items.empty())
    {
        return;
    }
    const auto found = std::find(items.begin(), items.end(), m_tree->currentItem());
    int index = found == items.end() ? (step > 0 ? -1 : int(items.size())) : int(found - items.begin());
    index = std::clamp(index + step, 0, int(items.size()) - 1);
    m_tree->setCurrentItem(items[size_t(index)]);
    emit m_tree->itemActivated(items[size_t(index)], 0);
}

} // namespace ts_ide
