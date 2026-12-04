/**
 * @file views/usages_view.cpp
 * @brief Implementation of c_usages_view.
 */
#include "views/usages_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QMap>
#include <QStyledItemDelegate>
#include <QTextStream>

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
    setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 12px; }"));
    connect(this, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        const QString path = item->data(0, k_path_role).toString();
        if (!path.isEmpty())
        {
            emit location_activated(path, item->data(0, k_line_role).toInt() + 1, item->data(0, k_column_role).toInt() + 1);
        }
    });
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

void c_usages_view::show_results(const QString& title, const std::vector<location_t>& locations, const QString& root, bool hierarchy)
{
    clear();
    auto* top = new QTreeWidgetItem(this, { hierarchy ? title : tr("%1   %2 results").arg(title).arg(locations.size()) });
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    top->setFont(0, bold);

    auto result_row = [&](QTreeWidgetItem* parent, const location_t& loc, bool with_file) {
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
        // Nest by depth (call / type hierarchy).
        QList<QTreeWidgetItem*> stack{ top };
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
        // Group by file, like IntelliJ's usage tree (directory grouping folded into the file row).
        QMap<QString, std::vector<const location_t*>> by_file;
        for (const location_t& loc : locations)
        {
            by_file[loc.path].push_back(&loc);
        }
        for (auto it = by_file.constBegin(); it != by_file.constEnd(); ++it)
        {
            const QString relative = root.isEmpty() ? it.key() : QDir(root).relativeFilePath(it.key());
            auto* file_row = new QTreeWidgetItem(top, { QStringLiteral("%1   %2").arg(QFileInfo(it.key()).fileName(),
                                                                                       QString::number(it.value().size())) });
            file_row->setIcon(0, c_icon_painter::file_icon(QFileInfo(it.key()).fileName(), 16));
            file_row->setToolTip(0, relative);
            set_themed_foreground(file_row, 0, &palette_t::text);
            for (const location_t* loc : it.value())
            {
                result_row(file_row, *loc, false);
            }
        }
    }
    expandAll();
    if (QTreeWidgetItem* first = itemBelow(top); first && first->childCount() > 0)
    {
        setCurrentItem(first->child(0));
    }
}

void c_usages_view::step(bool forward)
{
    QTreeWidgetItem* item = currentItem();
    do
    {
        item = item ? (forward ? itemBelow(item) : itemAbove(item)) : topLevelItem(0);
    } while (item && item->data(0, k_path_role).toString().isEmpty());
    if (item)
    {
        setCurrentItem(item);
        emit itemActivated(item, 0);
    }
}

} // namespace ts_ide
