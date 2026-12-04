/**
 * @file vcs/git_operations.cpp
 * @brief Implementation of c_git_operations.
 */
#include "vcs/git_operations.h"
#include "vcs/git_dialogs.h"
#include "core/user_prefs.h"
#include "vcs/git_service.h"
#include "widgets/diff_viewer.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Runs git synchronously for the small queries that fill a dialog.
 * @param root Working directory.
 * @param args git arguments.
 * @param ok   Receives whether git exited with 0 (optional).
 * @return Standard output.
 */
QString git_sync(const QString& root, const QStringList& args, bool* ok = nullptr)
{
    QProcess process;
    process.setWorkingDirectory(root);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(env);
    process.start(vcs::git_executable(), args);
    const bool finished = process.waitForFinished(10000);
    if (ok)
    {
        *ok = finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

/**
 * @brief Splits git output into non-empty trimmed lines.
 * @param text Output.
 * @return Lines.
 */
QStringList lines_of(const QString& text)
{
    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (!line.trimmed().isEmpty())
        {
            lines << line.trimmed();
        }
    }
    return lines;
}

} // namespace

c_git_operations::c_git_operations(c_git_service* git, QWidget* parent) : QObject(parent), m_git(git), m_parent(parent)
{
}

void c_git_operations::report(const QString& text)
{
    emit m_git->notification(text, true);
}

void c_git_operations::pull()
{
    c_git_pull_dialog dialog(m_git->root(), m_git->current_branch(), m_git->remotes(), m_parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    m_git->run(dialog.arguments(),
               [this](int code, const QString& output)
               {
                   emit m_git->notification(code == 0 ? tr("Pulled") : output.trimmed(), code != 0);
                   m_git->refresh();
               });
}

void c_git_operations::merge()
{
    c_git_merge_dialog dialog(m_git->root(), m_git->current_branch(), m_parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    m_git->run(dialog.arguments(),
               [this](int code, const QString& output)
               {
                   emit m_git->notification(code == 0 ? tr("Merged") : output.trimmed(), code != 0);
                   m_git->refresh();
               });
}

void c_git_operations::new_tag(const QString& revision)
{
    c_git_tag_dialog dialog(m_git->root(), m_git->current_branch(), revision, m_parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    m_git->run(dialog.arguments(),
               [this](int code, const QString& output)
               {
                   emit m_git->notification(code == 0 ? tr("Tag created") : output.trimmed(), code != 0);
                   m_git->refresh();
               });
}

void c_git_operations::reset_head()
{
    c_git_reset_dialog dialog(m_git->root(), m_git->current_branch(), m_parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    m_git->run(dialog.arguments(),
               [this](int code, const QString& output)
               {
                   emit m_git->notification(code == 0 ? tr("Reset successful") : output.trimmed(), code != 0);
                   m_git->refresh();
               });
}

void c_git_operations::stash()
{
    c_git_stash_dialog dialog(m_git->root(), m_git->current_branch(), m_parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    m_git->run(dialog.arguments(),
               [this](int code, const QString& output)
               {
                   emit m_git->notification(code == 0 ? tr("Changes stashed") : output.trimmed(), code != 0);
                   m_git->refresh();
               });
}

void c_git_operations::unstash()
{
    c_git_unstash_dialog dialog(m_git->root(), m_git->current_branch(), m_parent);
    const bool accepted = dialog.exec() == QDialog::Accepted && !dialog.arguments().isEmpty();
    if (!accepted)
    {
        m_git->refresh();
        return;
    }
    m_git->run(dialog.arguments(),
               [this](int code, const QString& output)
               {
                   emit m_git->notification(code == 0 ? tr("Stash successfully applied") : output.trimmed(), code != 0);
                   m_git->refresh();
               });
}

void c_git_operations::rebase()
{
    c_git_rebase_dialog dialog(m_git->root(), m_git->current_branch(), m_parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    if (!dialog.interactive())
    {
        m_git->run(dialog.arguments(),
                   [this](int code, const QString& output)
                   {
                       emit m_git->notification(code == 0 ? tr("Rebase successful") : output.trimmed(), code != 0);
                       m_git->refresh();
                   });
        return;
    }
    const QString base = git_sync(m_git->root(), { QStringLiteral("merge-base"), QStringLiteral("HEAD"),
                                                   dialog.upstream() })
                             .trimmed();
    const QString first = git_sync(m_git->root(), { QStringLiteral("rev-list"), QStringLiteral("--reverse"),
                                                    base + QStringLiteral("..HEAD") })
                              .section(QLatin1Char('\n'), 0, 0)
                              .trimmed();
    if (first.isEmpty())
    {
        report(tr("There are no commits to rebase"));
        return;
    }
    interactive_rebase(first);
}

void c_git_operations::show_operations_popup(const QPoint& global_pos,
                                             const std::function<void(const QString&)>& dispatch,
                                             const std::function<bool(const QString&)>& enabled)
{
    auto* menu = new QMenu(m_parent);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(tr("Git"));
    const std::vector<std::pair<QString, QString>> entries = {
        { tr("Commit…"), QStringLiteral("vcs.commit") },
        { tr("Push…"), QStringLiteral("vcs.push") },
        { tr("Update Project…"), QStringLiteral("vcs.pull") },
        { tr("Pull…"), QStringLiteral("vcs.pull_dialog") },
        { tr("Fetch"), QStringLiteral("vcs.fetch") },
        {},
        { tr("Merge…"), QStringLiteral("vcs.merge") },
        { tr("Rebase…"), QStringLiteral("vcs.rebase") },
        { tr("Resolve Conflicts…"), QStringLiteral("vcs.resolve_conflicts") },
        {},
        { tr("Branches…"), QStringLiteral("vcs.branches") },
        { tr("New Branch…"), QStringLiteral("vcs.new_branch") },
        { tr("New Tag…"), QStringLiteral("vcs.new_tag") },
        { tr("Reset HEAD…"), QStringLiteral("vcs.reset_head") },
        {},
        { tr("Show Git Log"), QStringLiteral("view.vcs") },
        { tr("Rollback…"), QStringLiteral("vcs.rollback") },
        { tr("Stash Changes…"), QStringLiteral("vcs.stash") },
        { tr("Unstash Changes…"), QStringLiteral("vcs.unstash") },
    };
    int number = 1;
    for (const auto& [text, id] : entries)
    {
        if (id.isEmpty())
        {
            menu->addSeparator();
            continue;
        }
        const QString label = number <= 9 ? QStringLiteral("&%1. %2").arg(number).arg(text) : text;
        ++number;
        QAction* action = menu->addAction(label, menu, [dispatch, id = id]() { dispatch(id); });
        action->setEnabled(enabled(id));
    }
    menu->popup(global_pos);
}

QString c_git_operations::protected_branch_containing(const QString& hash) const
{
    for (const QString& ref : lines_of(git_sync(m_git->root(), { QStringLiteral("branch"), QStringLiteral("-r"),
                                                                 QStringLiteral("--format=%(refname:short)"),
                                                                 QStringLiteral("--contains"), hash })))
    {
        const QString name = ref.section(QLatin1Char('/'), 1);
        for (const QString& pattern : vcs::protected_branch_patterns())
        {
            if (QRegularExpression(QRegularExpression::anchoredPattern(pattern)).match(name).hasMatch())
            {
                return ref;
            }
        }
    }
    return {};
}

void c_git_operations::load_plan(
    const QString& oldest,
    std::function<void(const QString& base, std::vector<rebase_entry_t> plan, const QString& error)> handler)
{
    const QString root = m_git->root();
    const QStringList parents = git_sync(root, { QStringLiteral("rev-list"), QStringLiteral("--parents"),
                                                 QStringLiteral("-n"), QStringLiteral("1"), oldest })
                                    .trimmed()
                                    .split(QLatin1Char(' '), Qt::SkipEmptyParts)
                                    .mid(1);
    if (parents.size() > 1)
    {
        handler({}, {}, tr("Merge commits can't be edited with a rebase"));
        return;
    }
    const QString base = parents.isEmpty() ? QString() : parents.first();
    const QString range = base.isEmpty() ? QStringLiteral("HEAD") : base + QStringLiteral("..HEAD");
    const QString output = git_sync(root, { QStringLiteral("log"), QStringLiteral("--reverse"),
                                            QStringLiteral("--format=%H%x1f%P%x1f%an%x1f%s"), range });
    std::vector<rebase_entry_t> plan;
    for (const QString& line : lines_of(output))
    {
        const QStringList parts = line.split(QChar(0x1f));
        if (parts.size() < 4)
        {
            continue;
        }
        if (parts.at(1).split(QLatin1Char(' '), Qt::SkipEmptyParts).size() > 1)
        {
            handler({}, {}, tr("The range contains merge commits, which can't be rebased interactively"));
            return;
        }
        plan.push_back({ QStringLiteral("pick"), parts.at(0), parts.at(3), parts.at(2), {} });
    }
    if (plan.empty())
    {
        handler({}, {}, tr("The commit is not in the current branch"));
        return;
    }
    handler(base, std::move(plan), {});
}

void c_git_operations::run_rebase(const QString& base, const std::vector<rebase_entry_t>& entries)
{
    auto dir = std::make_shared<QTemporaryDir>();
    if (!dir->isValid())
    {
        report(tr("Could not create a temporary directory for the rebase"));
        return;
    }
    QString todo;
    int message_index = 0;
    for (const rebase_entry_t& entry : entries)
    {
        const bool reword = entry.action == QLatin1String("reword");
        todo += (reword ? QStringLiteral("pick") : entry.action) + QLatin1Char(' ') + entry.hash + QLatin1Char('\n');
        if (!entry.message.isEmpty())
        {
            const QString file = dir->filePath(QStringLiteral("message%1").arg(message_index++));
            QFile out(file);
            if (out.open(QIODevice::WriteOnly))
            {
                out.write(entry.message.toUtf8());
            }
            QString quoted = file;
            quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
            todo += QStringLiteral("exec git commit --amend --only --allow-empty -F '%1'\n").arg(quoted);
        }
    }
    const QString todo_file = dir->filePath(QStringLiteral("todo"));
    QFile out(todo_file);
    if (!out.open(QIODevice::WriteOnly))
    {
        report(tr("Could not write the rebase plan"));
        return;
    }
    out.write(todo.toUtf8());
    out.close();
    QString quoted = todo_file;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    const QHash<QString, QString> env = { { QStringLiteral("GIT_SEQUENCE_EDITOR"),
                                            QStringLiteral("cp '%1'").arg(quoted) },
                                          { QStringLiteral("GIT_EDITOR"), QStringLiteral("true") } };
    QStringList args { QStringLiteral("rebase"), QStringLiteral("-i"), QStringLiteral("--autostash"),
                       QStringLiteral("--no-autosquash") };
    args << (base.isEmpty() ? QStringLiteral("--root") : base);
    m_git->run_with_env(args, env,
                        [this, dir](int code, const QString& output)
                        {
                            emit m_git->notification(code == 0 ? tr("Rebase successful") : output.trimmed(), code != 0);
                            m_git->refresh();
                        });
}

void c_git_operations::drop_commits(const QStringList& hashes)
{
    if (hashes.isEmpty())
    {
        return;
    }
    if (QMessageBox::question(m_parent, tr("Drop Commits"),
                              tr("Drop %n commit(s) from the current branch?", nullptr, int(hashes.size()))) !=
        QMessageBox::Yes)
    {
        return;
    }
    load_plan(hashes.last(),
              [this, hashes](const QString& base, std::vector<rebase_entry_t> plan, const QString& error)
              {
                  if (!error.isEmpty())
                  {
                      report(error);
                      return;
                  }
                  for (rebase_entry_t& entry : plan)
                  {
                      if (hashes.contains(entry.hash))
                      {
                          entry.action = QStringLiteral("drop");
                      }
                  }
                  run_rebase(base, plan);
              });
}

void c_git_operations::squash_commits(const QStringList& hashes)
{
    if (hashes.size() < 2)
    {
        return;
    }
    load_plan(hashes.last(),
              [this, hashes](const QString& base, std::vector<rebase_entry_t> plan, const QString& error)
              {
                  if (!error.isEmpty())
                  {
                      report(error);
                      return;
                  }
                  QStringList messages;
                  std::vector<rebase_entry_t> squashed;
                  std::vector<rebase_entry_t> rest;
                  for (const rebase_entry_t& entry : plan)
                  {
                      if (hashes.contains(entry.hash))
                      {
                          squashed.push_back(entry);
                          messages << git_sync(m_git->root(), { QStringLiteral("log"), QStringLiteral("-1"),
                                                                QStringLiteral("--format=%B"), entry.hash })
                                          .trimmed();
                      }
                  }
                  bool ok = false;
                  const QString message =
                      QInputDialog::getMultiLineText(m_parent, tr("Squash Commits"), tr("Commit message:"),
                                                     messages.join(QStringLiteral("\n\n")), &ok);
                  if (!ok || message.trimmed().isEmpty())
                  {
                      return;
                  }
                  std::vector<rebase_entry_t> result;
                  bool placed = false;
                  for (const rebase_entry_t& entry : plan)
                  {
                      if (!hashes.contains(entry.hash))
                      {
                          result.push_back(entry);
                          continue;
                      }
                      if (placed)
                      {
                          continue;
                      }
                      placed = true;
                      for (size_t i = 0; i < squashed.size(); ++i)
                      {
                          rebase_entry_t item = squashed[i];
                          item.action = i == 0 ? QStringLiteral("pick") : QStringLiteral("fixup");
                          item.message = i + 1 == squashed.size() ? message : QString();
                          result.push_back(item);
                      }
                  }
                  run_rebase(base, result);
              });
}

void c_git_operations::reword(const QString& hash)
{
    const QString old_message =
        git_sync(m_git->root(), { QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%B"), hash })
            .trimmed();
    bool ok = false;
    const QString text =
        QInputDialog::getMultiLineText(m_parent, tr("Edit Commit Message"), QString(), old_message, &ok);
    if (!ok || text.trimmed().isEmpty() || text.trimmed() == old_message)
    {
        return;
    }
    const QString head = git_sync(m_git->root(), { QStringLiteral("rev-parse"), QStringLiteral("HEAD") }).trimmed();
    if (head == hash)
    {
        m_git->run({ QStringLiteral("commit"), QStringLiteral("--amend"), QStringLiteral("--only"),
                     QStringLiteral("-m"), text },
                   [this](int code, const QString& output)
                   {
                       if (code != 0)
                       {
                           report(output.trimmed());
                       }
                       m_git->refresh();
                   });
        return;
    }
    load_plan(hash,
              [this, hash, text](const QString& base, std::vector<rebase_entry_t> plan, const QString& error)
              {
                  if (!error.isEmpty())
                  {
                      report(error);
                      return;
                  }
                  for (rebase_entry_t& entry : plan)
                  {
                      if (entry.hash == hash)
                      {
                          entry.action = QStringLiteral("reword");
                          entry.message = text;
                      }
                  }
                  run_rebase(base, plan);
              });
}

void c_git_operations::interactive_rebase(const QString& hash)
{
    load_plan(hash,
              [this](const QString& base, std::vector<rebase_entry_t> plan, const QString& error)
              {
                  if (!error.isEmpty())
                  {
                      report(error);
                      return;
                  }
                  std::vector<git_rebase_row_t> rows;
                  for (const rebase_entry_t& entry : plan)
                  {
                      rows.push_back({ entry.action, entry.hash, entry.subject, entry.author, entry.message });
                  }
                  c_git_interactive_rebase_dialog dialog(m_git->root(), rows, m_parent);
                  if (dialog.exec() != QDialog::Accepted)
                  {
                      return;
                  }
                  std::vector<rebase_entry_t> result;
                  for (const git_rebase_row_t& row : dialog.plan())
                  {
                      rebase_entry_t entry { row.action, row.hash, row.subject, row.author, row.message };
                      if (entry.action == QLatin1String("reword") && entry.message.isEmpty())
                      {
                          entry.action = QStringLiteral("pick");
                      }
                      result.push_back(entry);
                  }
                  run_rebase(base, result);
              });
}

} // namespace ts_ide
