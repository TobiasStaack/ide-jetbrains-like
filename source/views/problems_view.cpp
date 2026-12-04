/**
 * @file views/problems_view.cpp
 * @brief Implementation of c_problems_view.
 */
#include "views/problems_view.h"
#include "core/icon_painter.h"

#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTextBlock>

#include <algorithm>
#include <tuple>

namespace ts_ide
{

c_problems_view::c_problems_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    QSettings settings;
    m_show_errors = settings.value(QStringLiteral("problems/show_errors"), true).toBool();
    m_show_warnings = settings.value(QStringLiteral("problems/show_warnings"), true).toBool();
    m_sort_by_severity = settings.value(QStringLiteral("problems/sort_by_severity"), true).toBool();
    m_sort_by_name = settings.value(QStringLiteral("problems/sort_by_name"), false).toBool();
    m_sort_folders_first = settings.value(QStringLiteral("problems/sort_folders_first"), true).toBool();
    m_group_by_tool = settings.value(QStringLiteral("problems/group_by_tool"), false).toBool();
    m_preview = settings.value(QStringLiteral("problems/preview"), false).toBool();
    setFrameShape(QFrame::NoFrame);
    setIndentation(16);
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
    m_problems.erase(
        std::remove_if(m_problems.begin(), m_problems.end(), [](const problem_t& p) { return !p.analysis; }),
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

void c_problems_view::fill_options(QMenu* menu)
{
    const auto add_toggle = [this, menu](const QString& text, bool* value)
    {
        QAction* action = menu->addAction(text);
        action->setCheckable(true);
        action->setChecked(*value);
        connect(action, &QAction::toggled, this,
                [this, value](bool on)
                {
                    *value = on;
                    QSettings settings;
                    settings.setValue(QStringLiteral("problems/show_errors"), m_show_errors);
                    settings.setValue(QStringLiteral("problems/show_warnings"), m_show_warnings);
                    settings.setValue(QStringLiteral("problems/sort_by_severity"), m_sort_by_severity);
                    settings.setValue(QStringLiteral("problems/sort_by_name"), m_sort_by_name);
                    settings.setValue(QStringLiteral("problems/sort_folders_first"), m_sort_folders_first);
                    settings.setValue(QStringLiteral("problems/group_by_tool"), m_group_by_tool);
                    rebuild();
                });
    };
    menu->addSection(tr("Show"));
    add_toggle(tr("Errors"), &m_show_errors);
    add_toggle(tr("Warnings"), &m_show_warnings);
    menu->addSection(tr("Sort By"));
    add_toggle(tr("Folders First"), &m_sort_folders_first);
    add_toggle(tr("Severity"), &m_sort_by_severity);
    add_toggle(tr("Name"), &m_sort_by_name);
    menu->addSeparator();
    add_toggle(tr("Group by Tool"), &m_group_by_tool);
}

bool c_problems_view::can_show_quick_fixes() const
{
    const QList<QTreeWidgetItem*> selected = selectedItems();
    return selected.size() == 1 && selected.front()->data(0, Qt::UserRole + 1).isValid();
}

void c_problems_view::show_quick_fixes()
{
    if (!can_show_quick_fixes())
    {
        return;
    }
    const QTreeWidgetItem* item = selectedItems().front();
    emit quick_fixes_requested(item->data(0, Qt::UserRole).toString(), item->data(0, Qt::UserRole + 1).toInt(),
                               item->data(0, Qt::UserRole + 2).toInt());
}

QPlainTextEdit* c_problems_view::create_preview(QWidget* parent)
{
    m_preview_text = new QPlainTextEdit(parent);
    m_preview_text->setReadOnly(true);
    m_preview_text->setFrameShape(QFrame::NoFrame);
    m_preview_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_preview_text->setVisible(m_preview);
    connect(this, &QTreeWidget::currentItemChanged, m_preview_text, [this]() { set_preview(m_preview); });
    return m_preview_text;
}

void c_problems_view::set_preview(bool on)
{
    m_preview = on;
    QSettings().setValue(QStringLiteral("problems/preview"), on);
    if (!m_preview_text)
    {
        return;
    }
    m_preview_text->setVisible(on);
    const QTreeWidgetItem* item = currentItem();
    if (!on || !item || !item->data(0, Qt::UserRole + 1).isValid())
    {
        m_preview_text->clear();
        return;
    }
    QFile file(item->data(0, Qt::UserRole).toString());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        m_preview_text->clear();
        return;
    }
    m_preview_text->setPlainText(QString::fromUtf8(file.readAll()));
    QTextCursor cursor(m_preview_text->document()->findBlockByNumber(item->data(0, Qt::UserRole + 1).toInt() - 1));
    m_preview_text->setTextCursor(cursor);
    m_preview_text->centerCursor();
}

void c_problems_view::rebuild()
{
    clear();
    QHash<QString, QTreeWidgetItem*> groups;
    QHash<QString, QTreeWidgetItem*> tools;
    std::vector<problem_t> problems = m_problems;
    std::stable_sort(problems.begin(), problems.end(),
                     [this](const problem_t& a, const problem_t& b)
                     {
                         const auto key = [this](const problem_t& p)
                         {
                             return std::make_tuple(m_group_by_tool && !p.analysis,
                                                    m_sort_folders_first ? -int(p.file.count(QLatin1Char('/'))) : 0,
                                                    m_sort_by_name ? QFileInfo(p.file).fileName() : QString(),
                                                    m_sort_by_severity && !p.error, p.file, p.line);
                         };
                         return key(a) < key(b);
                     });
    for (const problem_t& problem : problems)
    {
        if ((m_file_scope && problem.file != m_current_file) || (problem.error ? !m_show_errors : !m_show_warnings))
        {
            continue;
        }
        const QString tool = problem.analysis ? tr("Language Server") : tr("Build");
        const QString key = m_group_by_tool ? tool + QLatin1Char('\n') + problem.file : problem.file;
        QTreeWidgetItem* group = groups.value(key);
        if (!group)
        {
            QTreeWidgetItem* tool_node = nullptr;
            if (m_group_by_tool)
            {
                tool_node = tools.value(tool);
                if (!tool_node)
                {
                    tool_node = new QTreeWidgetItem(this, { tool });
                    tool_node->setExpanded(true);
                    tools.insert(tool, tool_node);
                }
            }
            group = tool_node ? new QTreeWidgetItem(tool_node) : new QTreeWidgetItem(this);
            const QFileInfo info(problem.file);
            group->setText(0, info.fileName() + QStringLiteral("  ") + info.absolutePath());
            group->setIcon(0, c_icon_painter::file_icon(info.fileName()));
            group->setExpanded(true);
            groups.insert(key, group);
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
        const int count = group->childCount();
        group->setText(0, group->text(0) + QStringLiteral("   ") +
                              (count == 1 ? tr("1 problem") : tr("%1 problems").arg(count)));
    }
    expandAll();
    viewport()->update();
}

} // namespace ts_ide
