/**
 * @file views/coverage_view.cpp
 * @brief Implementation of c_coverage_view.
 */
#include "views/coverage_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QSettings>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <map>

namespace ts_ide
{

namespace
{

constexpr int k_file_role = Qt::UserRole;     ///< Absolute file of a file node.
constexpr int k_line_role = Qt::UserRole + 1; ///< First uncovered line of a file node.

/**
 * @brief Directory node while building the tree.
 */
struct dir_node_t
{
    std::map<QString, dir_node_t> dirs;        ///< Subdirectories by name.
    std::vector<const coverage_file_t*> files; ///< Files directly in the directory.
    int lines = 0;                             ///< Executable lines below.
    int covered = 0;                           ///< Covered lines below.
    int branches = 0;                          ///< Branches below.
    int taken = 0;                             ///< Taken branches below.
};

} // namespace

c_coverage_view::c_coverage_view(QWidget* parent) : QWidget(parent)
{
    QSettings settings;
    m_hide_full = settings.value(QStringLiteral("coverage/hide_fully_covered"), false).toBool();
    m_autoscroll = settings.value(QStringLiteral("coverage/autoscroll"), false).toBool();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    layout->addWidget(m_stack);
    // The reference coverage.view.no.coverage.results empty text.
    m_empty = new QLabel(tr("No coverage results."), m_stack);
    m_empty->setAlignment(Qt::AlignCenter);
    m_stack->addWidget(m_empty);
    m_tree = new QTreeWidget(m_stack);
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({ tr("Element"), tr("Line, %"), tr("Branch, %") });
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setUniformRowHeights(true);
    m_tree->setSortingEnabled(false);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_tree->header()->resizeSection(1, 140);
    m_tree->header()->resizeSection(2, 140);
    m_tree->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_stack->addWidget(m_tree);

    auto open = [this](QTreeWidgetItem* item)
    {
        if (item && !item->data(0, k_file_role).toString().isEmpty())
        {
            emit location_activated(item->data(0, k_file_role).toString(), item->data(0, k_line_role).toInt(), 1);
        }
    };
    connect(m_tree, &QTreeWidget::itemActivated, this, open);
    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this, open](QTreeWidgetItem* item)
            {
                if (m_autoscroll)
                {
                    open(item);
                }
            });
    on_theme_changed(this, [this]()
                     { m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
}

void c_coverage_view::set_project(const QString& root)
{
    m_root = root;
}

void c_coverage_view::set_report(const coverage_report_t& report)
{
    m_report = report;
    m_index.clear();
    for (size_t i = 0; i < m_report.files.size(); ++i)
    {
        m_index.insert(m_report.files[i].path, static_cast<int>(i));
    }
    rebuild();
    emit report_changed();
}

void c_coverage_view::clear()
{
    m_report = coverage_report_t();
    m_index.clear();
    rebuild();
    emit report_changed();
}

QHash<int, int> c_coverage_view::editor_marks(const QString& path) const
{
    QHash<int, int> marks;
    const auto it = m_index.constFind(path);
    if (it == m_index.constEnd())
    {
        return marks;
    }
    const coverage_file_t& file = m_report.files[static_cast<size_t>(*it)];
    for (auto line = file.lines.cbegin(); line != file.lines.cend(); ++line)
    {
        marks.insert(line.key() - 1, static_cast<int>(line.value()));
    }
    return marks;
}

void c_coverage_view::set_hide_fully_covered(bool hide)
{
    m_hide_full = hide;
    QSettings().setValue(QStringLiteral("coverage/hide_fully_covered"), hide);
    rebuild();
}

void c_coverage_view::set_autoscroll(bool on)
{
    m_autoscroll = on;
    QSettings().setValue(QStringLiteral("coverage/autoscroll"), on);
}

QString c_coverage_view::percent_text(int covered, int total)
{
    if (total <= 0)
    {
        return QString();
    }
    const int percent = static_cast<int>(100.0 * covered / total);
    // The reference shows "<1%" rather than "0%" when anything at all is covered.
    const QString value = percent == 0 && covered > 0 ? QStringLiteral("<1") : QString::number(percent);
    return QStringLiteral("%1% (%2/%3)").arg(value).arg(covered).arg(total);
}

void c_coverage_view::rebuild()
{
    m_tree->clear();
    if (m_report.files.empty())
    {
        m_stack->setCurrentWidget(m_empty);
        return;
    }
    m_stack->setCurrentWidget(m_tree);
    dir_node_t top;
    for (const coverage_file_t& file : m_report.files)
    {
        if (m_hide_full && file.lines_covered() == file.lines_total() && file.branches_covered == file.branches_total)
        {
            continue;
        }
        const QString relative = QDir(m_root).relativeFilePath(file.path);
        QStringList parts = relative.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        parts.removeLast();
        dir_node_t* node = &top;
        auto add = [&file](dir_node_t* n)
        {
            n->lines += file.lines_total();
            n->covered += file.lines_covered();
            n->branches += file.branches_total;
            n->taken += file.branches_covered;
        };
        add(node);
        for (const QString& part : std::as_const(parts))
        {
            node = &node->dirs[part];
            add(node);
        }
        node->files.push_back(&file);
    }
    auto set_columns = [](QTreeWidgetItem* item, int covered, int lines, int taken, int branches)
    {
        item->setText(1, percent_text(covered, lines));
        item->setText(2, percent_text(taken, branches));
    };
    std::function<void(QTreeWidgetItem*, const dir_node_t&)> fill = [&](QTreeWidgetItem* parent, const dir_node_t& dir)
    {
        for (const auto& [name, sub] : dir.dirs)
        {
            // Compact chains of single-child directories ("src/core") like the reference compact middle packages.
            QString label = name;
            const dir_node_t* node = &sub;
            while (node->files.empty() && node->dirs.size() == 1)
            {
                label += QLatin1Char('/') + node->dirs.begin()->first;
                node = &node->dirs.begin()->second;
            }
            auto* item = new QTreeWidgetItem(parent);
            item->setText(0, label);
            item->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
            set_columns(item, node->covered, node->lines, node->taken, node->branches);
            fill(item, *node);
        }
        for (const coverage_file_t* file : dir.files)
        {
            auto* item = new QTreeWidgetItem(parent);
            item->setText(0, QFileInfo(file->path).fileName());
            item->setIcon(0, c_icon_painter::file_icon(QFileInfo(file->path).fileName()));
            set_columns(item, file->lines_covered(), file->lines_total(), file->branches_covered, file->branches_total);
            int first_uncovered = 1;
            for (auto it = file->lines.cbegin(); it != file->lines.cend(); ++it)
            {
                if (it.value() == e_line_coverage::none)
                {
                    first_uncovered = it.key();
                    break;
                }
            }
            item->setData(0, k_file_role, file->path);
            item->setData(0, k_line_role, first_uncovered);
            item->setToolTip(0, file->path);
        }
    };
    // The reference root node "all" carries the totals.
    auto* root = new QTreeWidgetItem(m_tree);
    root->setText(0, tr("all"));
    root->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
    set_columns(root, top.covered, top.lines, top.taken, top.branches);
    fill(root, top);
    m_tree->expandToDepth(1);
}

} // namespace ts_ide
