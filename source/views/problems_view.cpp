/**
 * @file views/problems_view.cpp
 * @brief Implementation of c_problems_view.
 */
#include "views/problems_view.h"
#include "core/icon_painter.h"

#include <QFileInfo>
#include <QPainter>

namespace ts_ide
{

c_problems_view::c_problems_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setFrameShape(QFrame::NoFrame);
    setIndentation(16);
    // Tree.border insets of the Islands theme, as in the other tool window trees.
    setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 12px; }"));
    connect(this, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                if (item->data(0, Qt::UserRole).isValid())
                {
                    emit location_activated(item->data(0, Qt::UserRole).toString(),
                                            item->data(0, Qt::UserRole + 1).toInt(),
                                            item->data(0, Qt::UserRole + 2).toInt());
                }
            });
    connect(this, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item) { emit itemActivated(item, 0); });
}

void c_problems_view::add_problem(const problem_t& problem)
{
    for (const problem_t& existing : m_problems)
    {
        if (existing.file == problem.file && existing.line == problem.line && existing.message == problem.message)
        {
            return;
        }
    }
    m_problems.push_back(problem);
    rebuild();
    emit problems_changed();
}

void c_problems_view::clear_problems()
{
    // Build / run output problems only; language server diagnostics stay until the server updates them.
    m_problems.erase(std::remove_if(m_problems.begin(), m_problems.end(), [](const problem_t& p) { return !p.analysis; }),
                     m_problems.end());
    rebuild();
    emit problems_changed();
}

void c_problems_view::set_analysis_problems(const QString& path, std::vector<problem_t> problems)
{
    m_problems.erase(std::remove_if(m_problems.begin(), m_problems.end(),
                                    [&path](const problem_t& p) { return p.analysis && p.file == path; }),
                     m_problems.end());
    for (problem_t& problem : problems)
    {
        problem.analysis = true;
        m_problems.push_back(problem);
    }
    rebuild();
    emit problems_changed();
}

void c_problems_view::set_file_scope(bool file_scope)
{
    m_file_scope = file_scope;
    rebuild();
}

void c_problems_view::set_current_file(const QString& path)
{
    m_current_file = path;
    if (m_file_scope)
    {
        rebuild();
    }
}

void c_problems_view::counts(int& errors, int& warnings) const
{
    errors = 0;
    warnings = 0;
    for (const problem_t& problem : m_problems)
    {
        (problem.error ? errors : warnings)++;
    }
}

void c_problems_view::paintEvent(QPaintEvent* event)
{
    QTreeWidget::paintEvent(event);
    if (topLevelItemCount() > 0)
    {
        return;
    }
    QPainter painter(viewport());
    painter.setPen(get_palette().text_muted);
    QString text = tr("No problems found");
    if (m_file_scope)
    {
        text = m_current_file.isEmpty() ? tr("No file selected")
                                        : tr("No problems in %1").arg(QFileInfo(m_current_file).fileName());
    }
    painter.drawText(viewport()->rect(), Qt::AlignCenter, text);
}

void c_problems_view::rebuild()
{
    clear();
    QHash<QString, QTreeWidgetItem*> groups;
    for (const problem_t& problem : m_problems)
    {
        if (m_file_scope && problem.file != m_current_file)
        {
            continue;
        }
        QTreeWidgetItem* group = groups.value(problem.file);
        if (!group)
        {
            group = new QTreeWidgetItem(this);
            const QFileInfo info(problem.file);
            group->setText(0, info.fileName() + QStringLiteral("  ") + info.absolutePath());
            group->setIcon(0, c_icon_painter::file_icon(info.fileName()));
            group->setExpanded(true);
            groups.insert(problem.file, group);
        }
        auto* item = new QTreeWidgetItem(group);
        item->setText(0, QStringLiteral("%1  :%2").arg(problem.message).arg(problem.line));
        item->setIcon(
            0, c_icon_painter::make_icon(e_icon::problems, problem.error ? &palette_t::error : &palette_t::warning));
        item->setData(0, Qt::UserRole, problem.file);
        item->setData(0, Qt::UserRole + 1, problem.line);
        item->setData(0, Qt::UserRole + 2, problem.column);
        item->setToolTip(0, problem.message);
    }
    for (QTreeWidgetItem* group : groups)
    {
        // The reference counts "1 problem" / "N problems".
        const int count = group->childCount();
        group->setText(0, group->text(0) + QStringLiteral("   ") +
                              (count == 1 ? tr("1 problem") : tr("%1 problems").arg(count)));
    }
    expandAll();
    viewport()->update();
}

} // namespace ts_ide
