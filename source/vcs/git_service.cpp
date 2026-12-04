/**
 * @file vcs/git_service.cpp
 * @brief Implementation of c_git_service.
 */
#include "vcs/git_service.h"
#include "core/user_prefs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <QProcess>
#include <algorithm>

namespace ts_ide
{

/**
 * @brief Starts "git <args>" in a directory and calls the handler with the merged output.
 * @param directory Working directory.
 * @param args      git arguments.
 * @param parent    Owner of the QProcess.
 * @param handler   Completion callback.
 * @param extra_env Additional environment variables.
 */
static void start_git(const QString& directory, const QStringList& args, QObject* parent,
                      const c_git_service::result_handler_t& handler, const QHash<QString, QString>& extra_env = {})
{
    auto* process = new QProcess(parent);
    process->setWorkingDirectory(directory);
    process->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    for (auto it = extra_env.begin(); it != extra_env.end(); ++it)
    {
        env.insert(it.key(), it.value());
    }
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
    m_git_dir.clear();
    m_common_dir.clear();
    m_state = e_repo_state::normal;
    m_fresh = false;
    m_remotes.clear();
    m_upstreams.clear();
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

bool c_git_service::has_conflicts() const
{
    return std::any_of(m_changes.begin(), m_changes.end(),
                       [](const git_change_t& c) { return c.kind == e_change_kind::conflicted; });
}

bool c_git_service::has_tracked_changes() const
{
    return std::any_of(m_changes.begin(), m_changes.end(),
                       [](const git_change_t& c) { return c.kind != e_change_kind::untracked; });
}

void c_git_service::read_git_dir()
{
    m_state = e_repo_state::normal;
    m_remotes.clear();
    m_upstreams.clear();
    if (m_git_dir.isEmpty())
    {
        return;
    }
    const QDir dir(m_git_dir);
    if (dir.exists(QStringLiteral("rebase-merge")) || dir.exists(QStringLiteral("rebase-apply")))
    {
        m_state = e_repo_state::rebasing;
    }
    else if (dir.exists(QStringLiteral("MERGE_HEAD")))
    {
        m_state = e_repo_state::merging;
    }
    else if (dir.exists(QStringLiteral("CHERRY_PICK_HEAD")))
    {
        m_state = e_repo_state::cherry_picking;
    }
    else if (dir.exists(QStringLiteral("REVERT_HEAD")))
    {
        m_state = e_repo_state::reverting;
    }
    else if (m_branch == QLatin1String("HEAD"))
    {
        m_state = e_repo_state::detached;
    }
    QFile config(QDir(m_common_dir.isEmpty() ? m_git_dir : m_common_dir).filePath(QStringLiteral("config")));
    if (!config.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return;
    }
    static const QRegularExpression section(QStringLiteral(R"re(^\s*\[\s*(\w+)\s+"([^"]*)"\s*\])re"));
    static const QRegularExpression merge_key(QStringLiteral(R"(^\s*merge\s*=)"),
                                              QRegularExpression::CaseInsensitiveOption);
    QString kind;
    QString name;
    for (const QString& line : QString::fromUtf8(config.readAll()).split(QLatin1Char('\n')))
    {
        if (line.trimmed().startsWith(QLatin1Char('[')))
        {
            const QRegularExpressionMatch match = section.match(line);
            kind = match.hasMatch() ? match.captured(1).toLower() : QString();
            name = match.captured(2);
            if (kind == QLatin1String("remote") && !m_remotes.contains(name))
            {
                m_remotes << name;
            }
        }
        else if (kind == QLatin1String("branch") && merge_key.match(line).hasMatch())
        {
            m_upstreams.insert(name);
        }
    }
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
                        m_fresh = head.startsWith(QLatin1String("No commits yet on "));
                        if (m_fresh)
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
            if (!m_repository)
            {
                m_git_dir.clear();
                m_common_dir.clear();
                m_fresh = false;
                read_git_dir();
                emit state_changed();
                return;
            }
            if (!m_git_dir.isEmpty())
            {
                read_git_dir();
                emit state_changed();
                return;
            }
            run(
                { QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir"),
                  QStringLiteral("--git-common-dir") },
                [this](int rev_code, const QString& rev_output)
                {
                    const QStringList lines = rev_output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                    if (rev_code == 0 && lines.size() >= 2)
                    {
                        m_git_dir = lines.at(0).trimmed();
                        const QString common = lines.at(1).trimmed();
                        m_common_dir = QFileInfo(common).isAbsolute() ? common : QDir(m_root).absoluteFilePath(common);
                    }
                    read_git_dir();
                    emit state_changed();
                },
                false);
        },
        false);
}

void c_git_service::run(const QStringList& args, result_handler_t handler, bool log)
{
    run_with_env(args, {}, std::move(handler), log);
}

void c_git_service::run_with_env(const QStringList& args, const QHash<QString, QString>& env, result_handler_t handler,
                                 bool log)
{
    if (m_root.isEmpty())
    {
        return;
    }
    if (log)
    {
        emit console_output(QStringLiteral("$ git ") + args.join(QLatin1Char(' ')) + QLatin1Char('\n'));
    }
    start_git(
        m_root, args, this,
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
        },
        env);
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
    m_committing = true;
    emit state_changed();
    run(add_args,
        [this, files, message, amend, push_after, extra](int code, const QString& output)
        {
            if (code != 0)
            {
                m_committing = false;
                emit notification(output.trimmed(), true);
                refresh();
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
                    m_committing = false;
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
    if (m_fetching)
    {
        return;
    }
    m_fetching = true;
    emit state_changed();
    run({ QStringLiteral("fetch"), QStringLiteral("--all"), QStringLiteral("--prune") },
        [this](int code, const QString& output)
        {
            m_fetching = false;
            emit notification(code == 0 ? tr("Fetched all remotes") : output.trimmed(), code != 0);
            refresh();
        });
}

void c_git_service::checkout(const QString& branch)
{
    QString local = branch;
    QStringList args = { QStringLiteral("checkout") };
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
