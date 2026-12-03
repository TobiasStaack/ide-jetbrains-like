/**
 * @file vcs/commit_view.cpp
 * @brief Implementation of c_commit_view and the diff viewer.
 */
#include "vcs/commit_view.h"
#include "core/icon_painter.h"
#include "vcs/git_service.h"
#include "core/user_prefs.h"
#include "widgets/flat_button.h"

#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStackedWidget>
#include <QTextBlock>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

/// Item role storing the repository-relative path.
static constexpr int k_rel_role = Qt::UserRole + 1;

void show_diff_dialog(QWidget* parent, const QString& title, const QString& diff)
{
    const palette_t& pal = get_palette();
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Diff: %1").arg(title));
    dialog.resize(1000, 700);
    dialog.setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));
    auto* layout = new QVBoxLayout(&dialog);
    auto* view = new QPlainTextEdit(&dialog);
    view->setReadOnly(true);
    view->setFont(editor_font());
    view->setLineWrapMode(QPlainTextEdit::NoWrap);
    view->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: none; border-radius: 8px; }")
            .arg(pal.island_bg.name(), pal.editor_text.name()));
    layout->addWidget(view);

    QTextCursor cursor(view->document());
    for (const QString& line : diff.split(QLatin1Char('\n')))
    {
        QTextCharFormat text;
        text.setForeground(pal.editor_text);
        QTextBlockFormat block;
        if (line.startsWith(QLatin1String("+++")) || line.startsWith(QLatin1String("---")) ||
            line.startsWith(QLatin1String("diff ")) || line.startsWith(QLatin1String("index ")))
        {
            text.setForeground(pal.text_muted);
        }
        else if (line.startsWith(QLatin1Char('+')))
        {
            block.setBackground(QColor(0x29, 0x44, 0x36));
        }
        else if (line.startsWith(QLatin1Char('-')))
        {
            block.setBackground(QColor(0x48, 0x2b, 0x2f));
        }
        else if (line.startsWith(QLatin1String("@@")))
        {
            text.setForeground(pal.syn_number);
        }
        cursor.insertBlock(block, text);
        cursor.insertText(line, text);
    }
    view->moveCursor(QTextCursor::Start);

    auto* close = new QPushButton(QObject::tr("Close"), &dialog);
    close->setDefault(true);
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    dialog.exec();
}

c_commit_view::c_commit_view(c_git_service* git, QWidget* parent) : QWidget(parent), m_git(git)
{
    const palette_t& pal = get_palette();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack);

    // Page 0: no repository yet.
    auto* empty = new QWidget(m_stack);
    auto* empty_layout = new QVBoxLayout(empty);
    empty_layout->addStretch(1);
    auto* hint = new QLabel(tr("To track changes to code:"), empty);
    hint->setAlignment(Qt::AlignCenter);
    hint->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    auto* create = new QPushButton(tr("Create Git Repository..."), empty);
    create->setDefault(true);
    empty_layout->addWidget(hint);
    auto* create_row = new QHBoxLayout();
    create_row->addStretch(1);
    create_row->addWidget(create);
    create_row->addStretch(1);
    empty_layout->addLayout(create_row);
    empty_layout->addStretch(1);
    m_stack->addWidget(empty);
    connect(create, &QPushButton::clicked, m_git, &c_git_service::init);

    // Page 1: changes + message.
    auto* page = new QWidget(m_stack);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 0, 8, 8);
    layout->setSpacing(6);

    auto* toolbar = new QHBoxLayout();
    toolbar->setSpacing(2);
    auto add_tool = [&](e_icon icon, const QString& tip)
    {
        auto* button = new c_flat_button(icon, {}, e_button_style::ghost, page);
        button->setFixedSize(26, 26);
        button->setToolTip(tip);
        toolbar->addWidget(button);
        return button;
    };
    c_flat_button* refresh = add_tool(e_icon::expand_all, tr("Refresh"));
    c_flat_button* rollback = add_tool(e_icon::close_small, tr("Rollback..."));
    c_flat_button* diff = add_tool(e_icon::file_text, tr("Show Diff"));
    toolbar->addStretch(1);
    layout->addLayout(toolbar);
    connect(refresh, &QAbstractButton::clicked, m_git, &c_git_service::refresh);
    connect(rollback, &QAbstractButton::clicked, this, &c_commit_view::rollback_checked);
    connect(diff, &QAbstractButton::clicked, this, &c_commit_view::show_selected_diff);

    m_tree = new QTreeWidget(page);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(16);
    m_tree->setFrameShape(QFrame::NoFrame);
    layout->addWidget(m_tree, 3);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                const QString rel = item->data(0, k_rel_role).toString();
                if (!rel.isEmpty())
                {
                    show_selected_diff();
                }
            });
    connect(m_tree, &QTreeWidget::itemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                // Group check boxes toggle all their children.
                if (item->childCount() == 0)
                {
                    return;
                }
                const QSignalBlocker blocker(m_tree);
                for (int i = 0; i < item->childCount(); ++i)
                {
                    item->child(i)->setCheckState(0, item->checkState(0));
                }
            });

    m_amend = new QCheckBox(tr("Amend"), page);
    layout->addWidget(m_amend);
    m_message = new QPlainTextEdit(page);
    m_message->setPlaceholderText(tr("Commit Message"));
    m_message->setFont(ui_font());
    m_message->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: %1; border: 1px solid %2; border-radius: 6px; "
                       "padding: 4px; color: %3; }")
            .arg(pal.island_bg.name(), pal.menu_border.name(), pal.text.name()));
    layout->addWidget(m_message, 1);
    connect(m_amend, &QCheckBox::toggled, this,
            [this](bool on)
            {
                if (on && m_message->toPlainText().isEmpty())
                {
                    m_git->run(
                        { QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--pretty=%B") },
                        [this](int, const QString& out) { m_message->setPlainText(out.trimmed()); }, false);
                }
            });

    auto* buttons = new QHBoxLayout();
    m_commit = new QPushButton(tr("Commit"), page);
    m_commit->setDefault(true);
    m_commit_push = new QPushButton(tr("Commit and Push..."), page);
    buttons->addWidget(m_commit);
    buttons->addWidget(m_commit_push);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    m_stack->addWidget(page);
    connect(m_commit, &QPushButton::clicked, this, [this]() { do_commit(false); });
    connect(m_commit_push, &QPushButton::clicked, this, [this]() { do_commit(true); });

    connect(m_git, &c_git_service::state_changed, this, &c_commit_view::reload);
    reload();
}

void c_commit_view::reload()
{
    m_stack->setCurrentIndex(m_git->is_repository() ? 1 : 0);
    if (!m_git->is_repository())
    {
        return;
    }

    // Preserve unchecked state across refreshes.
    QStringList unchecked;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->childCount() == 0 && (*it)->checkState(0) == Qt::Unchecked)
        {
            unchecked << (*it)->data(0, k_rel_role).toString();
        }
    }

    const QSignalBlocker blocker(m_tree);
    m_tree->clear();
    auto* changes = new QTreeWidgetItem(m_tree);
    auto* unversioned = new QTreeWidgetItem(m_tree);
    QFont bold = m_tree->font();
    bold.setWeight(QFont::DemiBold);
    changes->setFont(0, bold);
    unversioned->setFont(0, bold);

    int tracked_count = 0;
    int untracked_count = 0;
    for (const git_change_t& change : m_git->changes())
    {
        const bool untracked = change.kind == e_change_kind::untracked;
        auto* item = new QTreeWidgetItem(untracked ? unversioned : changes);
        const QString name = change.path.section(QLatin1Char('/'), -1);
        const QString dir =
            change.path.contains(QLatin1Char('/')) ? change.path.section(QLatin1Char('/'), 0, -2) : QString();
        item->setText(0, dir.isEmpty() ? name : name + QStringLiteral("  ") + dir);
        item->setData(0, k_rel_role, change.path);
        item->setIcon(0, c_icon_painter::file_icon(name));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, unchecked.contains(change.path) || untracked ? Qt::Unchecked : Qt::Checked);
        QColor color(0x70, 0xae, 0xff);
        if (untracked)
        {
            color = QColor(0xd5, 0x7d, 0x73);
        }
        else if (change.kind == e_change_kind::added)
        {
            color = QColor(0x73, 0xbd, 0x79);
        }
        else if (change.kind == e_change_kind::deleted)
        {
            color = get_palette().text_muted;
        }
        item->setForeground(0, color);
        (untracked ? untracked_count : tracked_count)++;
    }

    changes->setText(0, tr("Changes  %n file(s)", nullptr, tracked_count));
    unversioned->setText(0, tr("Unversioned Files  %n file(s)", nullptr, untracked_count));
    for (QTreeWidgetItem* group : { changes, unversioned })
    {
        group->setFlags(group->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
        group->setExpanded(true);
        if (group->childCount() == 0)
        {
            group->setHidden(true);
        }
    }
    const bool any = tracked_count + untracked_count > 0;
    m_commit->setEnabled(any);
    m_commit_push->setEnabled(any);
}

void c_commit_view::show_selected_diff()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    if (!item || item->data(0, k_rel_role).toString().isEmpty())
    {
        return;
    }
    const QString rel = item->data(0, k_rel_role).toString();
    m_git->diff(rel, [this, rel](const QString& diff) { show_diff_dialog(this, rel, diff); });
}

void c_commit_view::rollback_checked()
{
    const QStringList files = checked_files();
    if (files.isEmpty())
    {
        return;
    }
    const auto answer = QMessageBox::warning(
        this, tr("Rollback Changes"),
        tr("Discard local changes in %n file(s)?\n\nThis cannot be undone.", nullptr, static_cast<int>(files.size())),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer == QMessageBox::Yes)
    {
        m_git->rollback(files);
    }
}

QStringList c_commit_view::checked_files() const
{
    QStringList files;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->childCount() == 0 && (*it)->checkState(0) == Qt::Checked &&
            !(*it)->data(0, k_rel_role).toString().isEmpty())
        {
            files << (*it)->data(0, k_rel_role).toString();
        }
    }
    return files;
}

void c_commit_view::do_commit(bool push)
{
    const QStringList files = checked_files();
    const QString message = m_message->toPlainText().trimmed();
    if (message.isEmpty())
    {
        m_message->setFocus();
        m_message->setPlaceholderText(tr("Commit Message — required"));
        return;
    }
    // Settings › Version Control › Commit › Advanced Commit Checks › Check TODO.
    if (commit_prefs::check_todo() && !files.isEmpty())
    {
        QProcess diff;
        diff.setWorkingDirectory(m_git->root());
        diff.start(vcs::git_executable(), QStringList { QStringLiteral("diff"), QStringLiteral("HEAD"),
                                                        QStringLiteral("--unified=0"), QStringLiteral("--") } + files);
        int todos = 0;
        if (diff.waitForFinished(5000))
        {
            for (const QString& line : QString::fromUtf8(diff.readAllStandardOutput()).split(QLatin1Char('\n')))
            {
                if (line.startsWith(QLatin1Char('+')) && !line.startsWith(QLatin1String("+++")) &&
                    (line.contains(QLatin1String("TODO")) || line.contains(QLatin1String("FIXME"))))
                {
                    ++todos;
                }
            }
        }
        if (todos > 0)
        {
            QMessageBox box(QMessageBox::Question, tr("TODO"),
                            tr("%n TODO item(s) found in the changes to be committed.", nullptr, todos),
                            QMessageBox::NoButton, this);
            QPushButton* commit = box.addButton(push ? tr("Commit and Push") : tr("Commit"), QMessageBox::AcceptRole);
            box.addButton(tr("Cancel"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() != commit)
            {
                return;
            }
        }
    }
    m_git->commit(files, message, m_amend->isChecked(), push);
    m_message->clear();
    m_amend->setChecked(false);
}

} // namespace ts_ide
