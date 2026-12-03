/**
 * @file vcs/git_log_view.cpp
 * @brief Implementation of c_git_log_view.
 */
#include "ts_ide/vcs/git_log_view.h"
#include "ts_ide/core/theme.h"
#include "ts_ide/vcs/commit_view.h"
#include "ts_ide/vcs/git_service.h"
#include "ts_ide/views/console_view.h"

#include <QHeaderView>
#include <QLineEdit>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

c_git_log_view::c_git_log_view(c_git_service* git, QWidget* parent) : QWidget(parent), m_git(git)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 0, 8, 6);
    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack);

    auto* log_page = new QWidget(m_stack);
    auto* log_layout = new QVBoxLayout(log_page);
    log_layout->setContentsMargins(0, 0, 0, 0);
    m_filter = new QLineEdit(log_page);
    m_filter->setPlaceholderText(tr("Text or hash"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setMaximumWidth(320);
    log_layout->addWidget(m_filter);

    m_log = new QTreeWidget(log_page);
    m_log->setColumnCount(4);
    m_log->setHeaderLabels({ tr("Subject"), tr("Author"), tr("Date"), tr("Hash") });
    m_log->setRootIsDecorated(false);
    m_log->setFrameShape(QFrame::NoFrame);
    m_log->header()->setStretchLastSection(false);
    m_log->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_log->header()->setStyleSheet(QStringLiteral("QHeaderView::section { background: %1; color: %2; border: none; "
                                                  "padding: 4px; }")
                                       .arg(get_palette().island_bg.name(), get_palette().text_muted.name()));
    log_layout->addWidget(m_log);
    m_stack->addWidget(log_page);

    m_console = new c_console_view(m_stack);
    m_stack->addWidget(m_console);

    connect(m_filter, &QLineEdit::textChanged, this,
            [this](const QString& text)
            {
                for (int i = 0; i < m_log->topLevelItemCount(); ++i)
                {
                    QTreeWidgetItem* item = m_log->topLevelItem(i);
                    const bool match = text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive) ||
                                       item->text(1).contains(text, Qt::CaseInsensitive) ||
                                       item->text(3).startsWith(text);
                    item->setHidden(!match);
                }
            });
    connect(m_log, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                const QString hash = item->text(3);
                m_git->run(
                    { QStringLiteral("show"), QStringLiteral("--stat"), QStringLiteral("-p"), hash },
                    [this, hash](int, const QString& out) { show_diff_dialog(this, hash, out); }, false);
            });
    connect(m_git, &c_git_service::console_output, this, [this](const QString& text)
            { m_console->append_text(text, text.startsWith(QLatin1String("$ ")) ? get_palette().link : QColor()); });
    connect(m_git, &c_git_service::state_changed, this, &c_git_log_view::reload);
}

void c_git_log_view::show_page(int page)
{
    m_stack->setCurrentIndex(page);
}

void c_git_log_view::reload()
{
    if (!m_git->is_repository())
    {
        m_log->clear();
        return;
    }
    m_git->log(
        [this](const std::vector<git_commit_t>& commits)
        {
            m_log->clear();
            for (const git_commit_t& commit : commits)
            {
                const QString subject = commit.refs.isEmpty()
                                            ? commit.subject
                                            : QStringLiteral("[%1]  %2").arg(commit.refs, commit.subject);
                auto* item = new QTreeWidgetItem(m_log, { subject, commit.author, commit.date, commit.hash });
                if (!commit.refs.isEmpty())
                {
                    item->setForeground(0, QColor(0xe0, 0xb1, 0x5c));
                }
                item->setForeground(1, get_palette().text_muted);
                item->setForeground(2, get_palette().text_muted);
                item->setForeground(3, get_palette().text_muted);
            }
            m_log->resizeColumnToContents(1);
            m_log->resizeColumnToContents(2);
            m_log->resizeColumnToContents(3);
        });
}

} // namespace ts_ide
