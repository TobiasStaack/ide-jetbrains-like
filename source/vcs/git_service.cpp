/**
 * @file vcs/git_service.cpp
 * @brief Implementation of c_git_service.
 */
#include "vcs/git_service.h"
#include "core/user_prefs.h"

#include <QDir>
#include <QProcess>

namespace ts_ide
{

/**
 * @brief Starts "git <args>" in a directory and calls the handler with the merged output.
 * @param directory Working directory.
 * @param args      git arguments.
 * @param parent    Owner of the QProcess.
 * @param handler   Completion callback.
 */
static void start_git(const QString& directory, const QStringList& args, QObject* parent,
                      const c_git_service::result_handler_t& handler)
{
    auto* process = new QProcess(parent);
    process->setWorkingDirectory(directory);
    process->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(env);
    QObject::connect(process, &QProcess::finished, parent,
                     [process, handler](int code, QProcess::ExitStatus)
                     {
                         const QString output = QString::fromUtf8(process->readAll());
                         process->deleteLater();
                         if (handler)
                         {
                             handler(code, output);
                         }
                     });
    QObject::connect(process, &QProcess::errorOccurred, parent,
                     [process, handler](QProcess::ProcessError error)
                     {
                         if (error != QProcess::FailedToStart)
                         {
                             return;
                         }
                         process->deleteLater();
                         if (handler)
                         {
                             handler(-1, QStringLiteral("git executable not found"));
                         }
                     });
    process->start(vcs::git_executable(), args);
}

c_git_service::c_git_service(QObject* parent) : QObject(parent) {}

void c_git_service::set_root(const QString& root)
{
    m_root = root;
    m_repository = false;
    m_branch.clear();
    m_changes.clear();
    refresh();
}

bool c_git_service::is_repository() const
{
    return m_repository;
}

QString c_git_service::current_branch() const
{
    return m_branch;
}

const QStringList& c_git_service::ignored() const
{
    return m_ignored;
}

const std::vector<git_change_t>& c_git_service::changes() const
{
    return m_changes;
}

void c_git_service::refresh()
{
    if (m_root.isEmpty())
    {
        return;
    }
    run(
        { QStringLiteral("status"), QStringLiteral("--porcelain=v1"), QStringLiteral("-b"),
          QStringLiteral("--untracked-files=all"), QStringLiteral("--ignored=matching") },
        [this](int code, const QString& output)
        {
            m_repository = code == 0;
            m_changes.clear();
            m_ignored.clear();
            m_branch.clear();
            if (m_repository)
            {
                for (const QString& line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                {
                    if (line.startsWith(QLatin1String("## ")))
                    {
                        QString head = line.mid(3);
                        if (head.startsWith(QLatin1String("No commits yet on ")))
                        {
                            head = head.mid(18);
                        }
                        m_branch = head.section(QLatin1String("..."), 0, 0).section(QLatin1Char(' '), 0, 0);
                        continue;
                    }
                    if (line.size() < 4)
                    {
                        continue;
                    }
                    if (line.startsWith(QLatin1String("!! ")))
                    {
                        m_ignored << line.mid(3);
                        continue;
                    }
                    const QChar x = line.at(0);
                    const QChar y = line.at(1);
                    git_change_t change;
                    change.path = line.mid(3);
                    if (change.path.contains(QLatin1String(" -> ")))
                    {
                        change.path = change.path.section(QLatin1String(" -> "), 1);
                    }
                    if (change.path.startsWith(QLatin1Char('"')))
                    {
                        change.path = change.path.mid(1, change.path.size() - 2);
                    }
                    change.staged = x != QLatin1Char(' ') && x != QLatin1Char('?');
                    if (x == QLatin1Char('?'))
                    {
                        change.kind = e_change_kind::untracked;
                    }
                    else if (x == QLatin1Char('U') || y == QLatin1Char('U'))
                    {
                        change.kind = e_change_kind::conflicted;
                    }
                    else if (x == QLatin1Char('A'))
                    {
                        change.kind = e_change_kind::added;
                    }
                    else if (x == QLatin1Char('D') || y == QLatin1Char('D'))
                    {
                        change.kind = e_change_kind::deleted;
                    }
                    else if (x == QLatin1Char('R'))
                    {
                        change.kind = e_change_kind::renamed;
                    }
                    else
                    {
                        change.kind = e_change_kind::modified;
                    }
                    m_changes.push_back(change);
                }
            }
            emit state_changed();
        },
        false);
}

void c_git_service::run(const QStringList& args, result_handler_t handler, bool log)
{
    if (m_root.isEmpty())
    {
        return;
    }
    if (log)
    {
        emit console_output(QStringLiteral("$ git ") + args.join(QLatin1Char(' ')) + QLatin1Char('\n'));
    }
    start_git(m_root, args, this,
              [this, handler, log](int code, const QString& output)
              {
                  if (log && !output.isEmpty())
                  {
                      emit console_output(output.endsWith(QLatin1Char('\n')) ? output : output + QLatin1Char('\n'));
                  }
                  if (handler)
                  {
                      handler(code, output);
                  }
              });
}

void c_git_service::init()
{
    run({ QStringLiteral("init") },
        [this](int code, const QString& output)
        {
            emit notification(code == 0 ? tr("Created Git repository") : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::commit(const QStringList& files, const QString& message, bool amend, bool push_after,
                           const QStringList& extra)
{
    if (files.isEmpty() || message.trimmed().isEmpty())
    {
        emit notification(tr("Nothing to commit: select files and enter a message"), true);
        return;
    }
    QStringList add_args = { QStringLiteral("add"), QStringLiteral("-A"), QStringLiteral("--") };
    add_args += files;
    run(add_args,
        [this, files, message, amend, push_after, extra](int code, const QString& output)
        {
            if (code != 0)
            {
                emit notification(output.trimmed(), true);
                return;
            }
            QStringList args = { QStringLiteral("commit"), QStringLiteral("-m"), message };
            if (amend)
            {
                args << QStringLiteral("--amend");
            }
            args += extra;
            args << QStringLiteral("--");
            args += files;
            run(args,
                [this, files, push_after](int commit_code, const QString& commit_output)
                {
                    if (commit_code != 0)
                    {
                        emit notification(commit_output.trimmed(), true);
                    }
                    else
                    {
                        emit notification(tr("%n file(s) committed", nullptr, static_cast<int>(files.size())), false);
                    }
                    refresh();
                    if (commit_code == 0 && push_after)
                    {
                        push();
                    }
                });
        });
}

void c_git_service::push()
{
    run({ QStringLiteral("push"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("HEAD") },
        [this](int code, const QString& output)
        {
            emit notification(code == 0 ? tr("Pushed %1").arg(m_branch) : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::pull()
{
    run({ QStringLiteral("pull"), QStringLiteral("--rebase") },
        [this](int code, const QString& output)
        {
            emit notification(code == 0 ? tr("Project updated") : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::fetch()
{
    run({ QStringLiteral("fetch"), QStringLiteral("--all"), QStringLiteral("--prune") },
        [this](int code, const QString& output)
        {
            emit notification(code == 0 ? tr("Fetched all remotes") : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::checkout(const QString& branch)
{
    QString local = branch;
    QStringList args = { QStringLiteral("checkout") };
    // "origin/feature" → create a local tracking branch "feature".
    if (branch.contains(QLatin1Char('/')) && !branch.startsWith(QLatin1String("refs/")))
    {
        local = branch.section(QLatin1Char('/'), 1);
        args << QStringLiteral("-B") << local << QStringLiteral("--track") << branch;
    }
    else
    {
        args << branch;
    }
    run(args,
        [this, local](int code, const QString& output)
        {
            emit notification(code == 0 ? tr("Checked out %1").arg(local) : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::create_branch(const QString& branch)
{
    run({ QStringLiteral("checkout"), QStringLiteral("-b"), branch },
        [this, branch](int code, const QString& output)
        {
            emit notification(code == 0 ? tr("Created branch %1").arg(branch) : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::rollback(const QStringList& files)
{
    QStringList tracked;
    QStringList untracked;
    for (const git_change_t& change : m_changes)
    {
        if (!files.contains(change.path))
        {
            continue;
        }
        (change.kind == e_change_kind::untracked ? untracked : tracked) << change.path;
    }
    auto finish = [this](int code, const QString& output)
    {
        if (code != 0)
        {
            emit notification(output.trimmed(), true);
        }
        refresh();
    };
    if (!tracked.isEmpty())
    {
        run(QStringList { QStringLiteral("restore"), QStringLiteral("--staged"), QStringLiteral("--worktree"),
                          QStringLiteral("--") } +
                tracked,
            finish);
    }
    if (!untracked.isEmpty())
    {
        run(QStringList { QStringLiteral("clean"), QStringLiteral("-f"), QStringLiteral("--") } + untracked, finish);
    }
}

void c_git_service::list_branches(std::function<void(const QStringList&, const QStringList&)> handler)
{
    run(
        { QStringLiteral("branch"), QStringLiteral("-a"), QStringLiteral("--format=%(refname)") },
        [handler](int, const QString& output)
        {
            QStringList local;
            QStringList remote;
            for (const QString& ref : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            {
                if (ref.startsWith(QLatin1String("refs/heads/")))
                {
                    local << ref.mid(11);
                }
                else if (ref.startsWith(QLatin1String("refs/remotes/")) && !ref.endsWith(QLatin1String("/HEAD")))
                {
                    remote << ref.mid(13);
                }
            }
            handler(local, remote);
        },
        false);
}

void c_git_service::log(std::function<void(const std::vector<git_commit_t>&)> handler, int limit)
{
    run(
        { QStringLiteral("log"), QStringLiteral("--all"), QStringLiteral("-n"), QString::number(limit),
          QStringLiteral("--pretty=format:%h%x1f%s%x1f%an%x1f%ar%x1f%D") },
        [handler](int, const QString& output)
        {
            std::vector<git_commit_t> commits;
            for (const QString& line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            {
                const QStringList parts = line.split(QChar(0x1f));
                if (parts.size() < 5)
                {
                    continue;
                }
                commits.push_back({ parts[0], parts[1], parts[2], parts[3], parts[4] });
            }
            handler(commits);
        },
        false);
}

void c_git_service::diff(const QString& file, std::function<void(const QString&)> handler)
{
    run(
        { QStringLiteral("diff"), QStringLiteral("HEAD"), QStringLiteral("--"), file },
        [this, file, handler](int code, const QString& output)
        {
            if (code == 0 && !output.isEmpty())
            {
                handler(output);
                return;
            }
            // Untracked or repository without commits: show the whole file as added.
            run(
                { QStringLiteral("diff"), QStringLiteral("--no-index"), QStringLiteral("/dev/null"), file },
                [handler](int, const QString& added) { handler(added); }, false);
        },
        false);
}

void c_git_service::clone(const QString& url, const QString& directory, QObject* parent, result_handler_t handler)
{
    start_git(QString(), { QStringLiteral("clone"), url, directory }, parent, std::move(handler));
}

bool c_git_service::head_text(const QString& file, QString& text) const
{
    if (!m_repository)
    {
        return false;
    }
    QProcess process;
    process.setWorkingDirectory(m_root);
    process.start(QStringLiteral("git"),
                  { QStringLiteral("show"), QStringLiteral("HEAD:./") + QDir(m_root).relativeFilePath(file) });
    if (!process.waitForFinished(10000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        return false;
    }
    text = QString::fromUtf8(process.readAllStandardOutput());
    return true;
}

bool c_git_service::is_tracked(const QString& file) const
{
    const QString rel = QDir(m_root).relativeFilePath(file);
    if (!m_repository || rel.startsWith(QLatin1String("..")))
    {
        return false;
    }
    for (const git_change_t& change : m_changes)
    {
        if (change.path == rel && change.kind == e_change_kind::untracked)
        {
            return false;
        }
    }
    for (const QString& ignored : m_ignored)
    {
        if (rel == ignored || (ignored.endsWith(QLatin1Char('/')) && rel.startsWith(ignored)))
        {
            return false;
        }
    }
    return true;
}

bool c_git_service::has_changes(const QString& path) const
{
    QString rel = QDir(m_root).relativeFilePath(path);
    if (!m_repository || rel.startsWith(QLatin1String("..")))
    {
        return false;
    }
    if (rel == QLatin1String("."))
    {
        rel.clear();
    }
    const QString prefix = rel.isEmpty() ? QString() : rel + QLatin1Char('/');
    for (const git_change_t& change : m_changes)
    {
        if (change.kind != e_change_kind::untracked && (change.path == rel || change.path.startsWith(prefix)))
        {
            return true;
        }
    }
    return false;
}

} // namespace ts_ide
