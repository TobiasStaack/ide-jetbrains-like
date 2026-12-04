/**
 * @file views/usages_view.cpp
 * @brief Implementation of c_usages_view.
 */
#include "views/usages_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/action_state.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QMap>
#include <QMenu>
#include <QRegularExpression>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QTextStream>
#include <QTreeWidgetItemIterator>

#include <algorithm>

namespace ts_ide
{

namespace
{

constexpr int k_path_role = Qt::UserRole + 1;   ///< File path of a result row.
constexpr int k_line_role = Qt::UserRole + 2;   ///< 0-based line.
constexpr int k_column_role = Qt::UserRole + 3; ///< 0-based column.
constexpr int k_row_height = 24;                ///< Reference Tree.rowHeight.

/**
 * @brief Default item painting with the reference tree row height, so icons are not squeezed into text-high rows.
 */
class c_usage_row_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Returns the default size with the reference row height.
     * @param option Style option.
     * @param index  Model index.
     * @return Size hint.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(k_row_height);
        return size;
    }
};

} // namespace

c_usages_view::c_usages_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setFrameShape(QFrame::NoFrame);
    setUniformRowHeights(true);
    setIndentation(19);
    setItemDelegate(new c_usage_row_delegate(this));
    QSettings settings;
    m_group_by_directory = settings.value(QStringLiteral("usages/group_by_directory"), false).toBool();
    m_group_by_usage_type = settings.value(QStringLiteral("usages/group_by_usage_type"), false).toBool();
    m_group_by_module = settings.value(QStringLiteral("usages/group_by_module"), false).toBool();
    m_group_by_file_structure = settings.value(QStringLiteral("usages/group_by_file_structure"), false).toBool();
    bind_view_state(this, [this]() { emit occurrences_changed(); });
    setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 12px; }"));
    connect(this, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                const QString path = item->data(0, k_path_role).toString();
                if (!path.isEmpty())
                {
                    emit location_activated(path, item->data(0, k_line_role).toInt() + 1,
                                            item->data(0, k_column_role).toInt() + 1);
                }
            });
}

c_usages_view::~c_usages_view()
{
    release_view_states(this);
}

QString c_usages_view::line_text(const QString& path, int line)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return {};
    }
    QTextStream stream(&file);
    for (int i = 0; !stream.atEnd(); ++i)
    {
        const QString text = stream.readLine();
        if (i == line)
        {
            return text.trimmed();
        }
    }
    return {};
}

void c_usages_view::show_results(const QString& title, const std::vector<location_t>& locations, const QString& root,
                                 bool hierarchy)
{
    m_title = title;
    m_locations = locations;
    m_root = root;
    m_hierarchy = hierarchy;
    clear();
    auto* top =
        new QTreeWidgetItem(this, { hierarchy ? title : tr("%1   %2 results").arg(title).arg(locations.size()) });
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    top->setFont(0, bold);

    auto result_row = [&](QTreeWidgetItem* parent, const location_t& loc, bool with_file)
    {
        const QString text = loc.label.isEmpty() ? line_text(loc.path, loc.line) : loc.label;
        QString shown = QStringLiteral("%1  %2").arg(loc.line + 1).arg(text);
        if (with_file)
        {
            shown = QStringLiteral("%1   %2:%3").arg(text, QDir(root).relativeFilePath(loc.path)).arg(loc.line + 1);
        }
        auto* row = new QTreeWidgetItem(parent, { shown });
        row->setData(0, k_path_role, loc.path);
        row->setData(0, k_line_role, loc.line);
        row->setData(0, k_column_role, loc.column);
        row->setToolTip(0, QStringLiteral("%1:%2").arg(loc.path).arg(loc.line + 1));
        return row;
    };

    if (hierarchy)
    {
        QList<QTreeWidgetItem*> stack { top };
        for (const location_t& loc : locations)
        {
            while (stack.size() > loc.depth + 1)
            {
                stack.removeLast();
            }
            QTreeWidgetItem* row = result_row(stack.last(), loc, true);
            row->setIcon(0, c_icon_painter::file_icon(QFileInfo(loc.path).fileName(), 16));
            stack << row;
        }
    }
    else
    {
        const QRegularExpression quoted(QStringLiteral("'([^']+)'"));
        const QString word = quoted.match(title).captured(1);
        QHash<QString, QStringList> file_lines;
        const auto lines_of = [&file_lines](const QString& path) -> const QStringList&
        {
            auto it = file_lines.find(path);
            if (it == file_lines.end())
            {
                QStringList lines;
                QFile file(path);
                if (file.open(QIODevice::ReadOnly | QIODevice::Text))
                {
                    lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
                }
                it = file_lines.insert(path, lines);
            }
            return it.value();
        };
        QHash<QString, QTreeWidgetItem*> nodes;
        QHash<QTreeWidgetItem*, int> counts;
        const auto node = [&](QTreeWidgetItem* parent, const QString& key, const QString& text, const QIcon& icon)
        {
            QTreeWidgetItem*& item = nodes[key];
            if (!item)
            {
                item = new QTreeWidgetItem(parent, { text });
                item->setIcon(0, icon);
                set_themed_foreground(item, 0, &palette_t::text);
            }
            return item;
        };
        std::vector<const location_t*> sorted;
        for (const location_t& loc : locations)
        {
            sorted.push_back(&loc);
        }
        std::stable_sort(sorted.begin(), sorted.end(), [](const location_t* l, const location_t* r)
                         { return std::make_pair(l->path, l->line) < std::make_pair(r->path, r->line); });
        for (const location_t* loc : sorted)
        {
            const QString relative = root.isEmpty() ? loc->path : QDir(root).relativeFilePath(loc->path);
            const QStringList& lines = lines_of(loc->path);
            QTreeWidgetItem* parent = top;
            QString key;
            if (m_group_by_usage_type)
            {
                const QString type = usage_type(lines.value(loc->line), word);
                key += QStringLiteral("t:") + type + QLatin1Char('|');
                parent = node(parent, key, type, c_icon_painter::svg_icon(QStringLiteral("folder")));
            }
            if (m_group_by_module)
            {
                const QString module = relative.contains(QLatin1Char('/')) ? relative.section(QLatin1Char('/'), 0, 0)
                                                                           : QFileInfo(root).fileName();
                key += QStringLiteral("m:") + module + QLatin1Char('|');
                parent = node(parent, key, module, c_icon_painter::svg_icon(QStringLiteral("folder")));
            }
            if (m_group_by_directory)
            {
                QString directory = QFileInfo(relative).path();
                if (directory == QLatin1String("."))
                {
                    directory = QFileInfo(root).fileName();
                }
                key += QStringLiteral("d:") + directory + QLatin1Char('|');
                parent = node(parent, key, directory, c_icon_painter::svg_icon(QStringLiteral("folder")));
            }
            const QString name = QFileInfo(loc->path).fileName();
            key += QStringLiteral("f:") + loc->path + QLatin1Char('|');
            QTreeWidgetItem* file_row = node(parent, key, name, c_icon_painter::file_icon(name, 16));
            file_row->setToolTip(0, relative);
            ++counts[file_row];
            parent = file_row;
            if (m_group_by_file_structure)
            {
                const QString scope = enclosing_declaration(lines, loc->line);
                if (!scope.isEmpty())
                {
                    key += QStringLiteral("s:") + scope;
                    parent = node(parent, key, scope, c_icon_painter::svg_icon(QStringLiteral("method")));
                }
            }
            result_row(parent, *loc, false);
        }
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
        {
            it.key()->setText(0, QStringLiteral("%1   %2").arg(it.key()->text(0)).arg(it.value()));
        }
    }
    expandAll();
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        if (is_usage(*it))
        {
            setCurrentItem(*it);
            break;
        }
    }
}

QString c_usages_view::usage_type(const QString& line, const QString& word)
{
    const QString text = line.trimmed();
    if (text.startsWith(QLatin1String("#include")) || text.startsWith(QLatin1String("import ")) ||
        text.startsWith(QLatin1String("using ")))
    {
        return tr("Import");
    }
    if (!word.isEmpty())
    {
        const QString name = QRegularExpression::escape(word);
        if (QRegularExpression(QStringLiteral("\\b%1\\s*(=(?!=)|\\+=|-=|\\*=|/=|\\+\\+|--)").arg(name))
                .match(text)
                .hasMatch() ||
            QRegularExpression(QStringLiteral("(\\+\\+|--)\\s*%1\\b").arg(name)).match(text).hasMatch())
        {
            return tr("Value write");
        }
        if (QRegularExpression(QStringLiteral("\\b%1\\s*\\(").arg(name)).match(text).hasMatch())
        {
            return tr("Function call");
        }
    }
    return tr("Value read");
}

QString c_usages_view::enclosing_declaration(const QStringList& lines, int line)
{
    for (int i = std::min(line, int(lines.size()) - 1); i >= 0; --i)
    {
        const QString& text = lines.at(i);
        if (text.isEmpty() || text.at(0).isSpace() || text.startsWith(QLatin1Char('#')) ||
            text.startsWith(QLatin1String("//")) || text.startsWith(QLatin1Char('{')) ||
            text.startsWith(QLatin1Char('}')) || text.startsWith(QLatin1String("/*")) ||
            text.startsWith(QLatin1Char('*')))
        {
            continue;
        }
        if (text.contains(QLatin1Char('(')) || text.startsWith(QLatin1String("class ")) ||
            text.startsWith(QLatin1String("struct ")))
        {
            QString declaration = text.section(QLatin1Char('('), 0, 0).section(QLatin1Char('{'), 0, 0).trimmed();
            return declaration.section(QLatin1Char(' '), -1);
        }
        return {};
    }
    return {};
}

void c_usages_view::set_grouping(bool* rule, const QString& key, bool on)
{
    *rule = on;
    QSettings().setValue(QStringLiteral("usages/") + key, on);
    if (!m_title.isEmpty() && !m_hierarchy)
    {
        show_results(m_title, m_locations, m_root, m_hierarchy);
    }
}

void c_usages_view::set_rerun(std::function<void()> rerun)
{
    m_rerun = std::move(rerun);
    emit rerun_changed();
}

bool c_usages_view::can_rerun() const
{
    return static_cast<bool>(m_rerun);
}

void c_usages_view::rerun()
{
    if (m_rerun)
    {
        m_rerun();
    }
}

void c_usages_view::set_group_by_directory(bool on)
{
    set_grouping(&m_group_by_directory, QStringLiteral("group_by_directory"), on);
}

void c_usages_view::fill_group_options(QMenu* menu)
{
    const auto add = [this, menu](const QString& text, bool* rule, const QString& key)
    {
        QAction* action = menu->addAction(text);
        action->setCheckable(true);
        action->setChecked(*rule);
        action->setEnabled(!m_hierarchy);
        connect(action, &QAction::toggled, this, [this, rule, key](bool on) { set_grouping(rule, key, on); });
    };
    add(tr("Usage Type"), &m_group_by_usage_type, QStringLiteral("group_by_usage_type"));
    add(tr("Module"), &m_group_by_module, QStringLiteral("group_by_module"));
    add(tr("Directory"), &m_group_by_directory, QStringLiteral("group_by_directory"));
    add(tr("File Structure"), &m_group_by_file_structure, QStringLiteral("group_by_file_structure"));
}

void c_usages_view::step(bool forward)
{
    std::vector<QTreeWidgetItem*> nodes;
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        nodes.push_back(*it);
    }
    QTreeWidgetItem* current = currentItem();
    const auto found = current && current->isSelected() ? std::find(nodes.begin(), nodes.end(), current) : nodes.end();
    if (found == nodes.end() && !forward)
    {
        return;
    }
    const int step = forward ? 1 : -1;
    for (int index = (found == nodes.end() ? -1 : int(found - nodes.begin())) + step;
         index >= 0 && index < int(nodes.size()); index += step)
    {
        if (is_usage(nodes[size_t(index)]))
        {
            setCurrentItem(nodes[size_t(index)]);
            emit itemActivated(nodes[size_t(index)], 0);
            return;
        }
    }
}

bool c_usages_view::is_usage(const QTreeWidgetItem* item)
{
    return !item->data(0, k_path_role).toString().isEmpty();
}

bool c_usages_view::has_next_occurrence() const
{
    return has_occurrence(this, true, &c_usages_view::is_usage);
}

bool c_usages_view::has_previous_occurrence() const
{
    return has_occurrence(this, false, &c_usages_view::is_usage);
}

void c_usages_view::bind_occurrence_buttons(QAbstractButton* previous, QAbstractButton* next)
{
    bind_occurrences(this, previous, next, &c_usages_view::is_usage);
}

} // namespace ts_ide
