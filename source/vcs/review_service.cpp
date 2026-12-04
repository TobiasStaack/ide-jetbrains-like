/**
 * @file vcs/review_service.cpp
 * @brief Implementation of c_review_service.
 */
#include "vcs/review_service.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Reads the remote URLs of a repository from .git/config.
 * @param root Work tree root.
 * @return Pairs of (remote name, URL), "origin" first.
 */
std::vector<std::pair<QString, QString>> read_remotes(const QString& root)
{
    std::vector<std::pair<QString, QString>> remotes;
    QString git_dir = root + QStringLiteral("/.git");
    QFile git_file(git_dir);
    if (QFileInfo(git_dir).isFile() && git_file.open(QIODevice::ReadOnly))
    {
        const QString line = QString::fromUtf8(git_file.readAll()).trimmed();
        if (line.startsWith(QLatin1String("gitdir:")))
        {
            git_dir = QDir(root).absoluteFilePath(line.mid(7).trimmed());
            const QString common = git_dir + QStringLiteral("/commondir");
            QFile common_file(common);
            if (common_file.open(QIODevice::ReadOnly))
            {
                git_dir = QDir(git_dir).absoluteFilePath(QString::fromUtf8(common_file.readAll()).trimmed());
            }
        }
    }
    QFile config(git_dir + QStringLiteral("/config"));
    if (!config.open(QIODevice::ReadOnly))
    {
        return remotes;
    }
    static const QRegularExpression section(QStringLiteral("^\\[remote \"([^\"]+)\"\\]"));
    QString current;
    for (const QString& raw : QString::fromUtf8(config.readAll()).split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (line.startsWith(QLatin1Char('[')))
        {
            const QRegularExpressionMatch m = section.match(line);
            current = m.hasMatch() ? m.captured(1) : QString();
            continue;
        }
        if (!current.isEmpty() && line.startsWith(QLatin1String("url")))
        {
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq > 0)
            {
                remotes.emplace_back(current, line.mid(eq + 1).trimmed());
            }
        }
    }
    std::stable_sort(remotes.begin(), remotes.end(), [](const auto& a, const auto& b)
                     { return a.first == QLatin1String("origin") && b.first != QLatin1String("origin"); });
    return remotes;
}

/**
 * @brief Converts GitLab's lower-case states to the reference upper-case states.
 * @param state GitLab state ("opened", "closed", "merged", "locked").
 * @return "OPEN", "CLOSED" or "MERGED".
 */
QString gitlab_state(const QString& state)
{
    if (state == QLatin1String("merged"))
    {
        return QStringLiteral("MERGED");
    }
    return state == QLatin1String("opened") ? QStringLiteral("OPEN") : QStringLiteral("CLOSED");
}

/**
 * @brief Reads a GitHub item (list or details JSON object).
 * @param o JSON object.
 * @return Item.
 */
review_item_t github_item(const QJsonObject& o)
{
    review_item_t item;
    item.number = o.value(QStringLiteral("number")).toInt();
    item.title = o.value(QStringLiteral("title")).toString();
    item.state = o.value(QStringLiteral("state")).toString();
    item.draft = o.value(QStringLiteral("isDraft")).toBool();
    item.author = o.value(QStringLiteral("author")).toObject().value(QStringLiteral("login")).toString();
    item.created = o.value(QStringLiteral("createdAt")).toString();
    item.head = o.value(QStringLiteral("headRefName")).toString();
    item.base = o.value(QStringLiteral("baseRefName")).toString();
    item.url = o.value(QStringLiteral("url")).toString();
    item.body = o.value(QStringLiteral("body")).toString();
    for (const QJsonValue& l : o.value(QStringLiteral("labels")).toArray())
    {
        item.labels.push_back({ l.toObject().value(QStringLiteral("name")).toString(),
                                l.toObject().value(QStringLiteral("color")).toString() });
    }
    return item;
}

/**
 * @brief Reads a GitLab merge request JSON object.
 * @param o JSON object.
 * @return Item.
 */
review_item_t gitlab_item(const QJsonObject& o)
{
    review_item_t item;
    item.number = o.value(QStringLiteral("iid")).toInt();
    item.title = o.value(QStringLiteral("title")).toString();
    item.state = gitlab_state(o.value(QStringLiteral("state")).toString());
    item.draft = o.value(QStringLiteral("draft")).toBool() || o.value(QStringLiteral("work_in_progress")).toBool();
    item.author = o.value(QStringLiteral("author")).toObject().value(QStringLiteral("username")).toString();
    item.created = o.value(QStringLiteral("created_at")).toString();
    item.head = o.value(QStringLiteral("source_branch")).toString();
    item.base = o.value(QStringLiteral("target_branch")).toString();
    item.url = o.value(QStringLiteral("web_url")).toString();
    item.body = o.value(QStringLiteral("description")).toString();
    for (const QJsonValue& l : o.value(QStringLiteral("labels")).toArray())
    {
        item.labels.push_back(
            { l.isString() ? l.toString() : l.toObject().value(QStringLiteral("name")).toString(), {} });
    }
    return item;
}

} // namespace

c_review_service::c_review_service(e_review_host host, QObject* parent) : QObject(parent), m_host(host) {}

QString c_review_service::program() const
{
    return m_host == e_review_host::github ? QStringLiteral("gh") : QStringLiteral("glab");
}

void c_review_service::set_project(const QString& root)
{
    m_root = root;
    m_repository.clear();
    m_remote_host.clear();
    const QString wanted = m_host == e_review_host::github ? QStringLiteral("github") : QStringLiteral("gitlab");
    for (const auto& [name, url] : read_remotes(root))
    {
        QString host;
        QString repository;
        if (parse_remote(url, &host, &repository) && host.contains(wanted, Qt::CaseInsensitive))
        {
            m_remote_host = host;
            m_repository = repository;
            return;
        }
    }
}

bool c_review_service::parse_remote(const QString& url, QString* host, QString* repository)
{
    QString h;
    QString path;
    static const QRegularExpression scp(QStringLiteral("^(?:[^@/]+@)?([^:/]+):(?!//)(.+)$"));
    if (url.contains(QLatin1String("://")))
    {
        const QUrl u(url);
        h = u.host();
        path = u.path();
    }
    else if (const QRegularExpressionMatch m = scp.match(url); m.hasMatch())
    {
        h = m.captured(1);
        path = m.captured(2);
    }
    path.remove(QRegularExpression(QStringLiteral("^/+")));
    path.remove(QRegularExpression(QStringLiteral("(\\.git)?/*$")));
    if (h.isEmpty() || path.count(QLatin1Char('/')) < 1)
    {
        return false;
    }
    *host = h;
    *repository = path;
    return true;
}

QStringList c_review_service::repo_args() const
{
    if (m_repository.isEmpty())
    {
        return {};
    }
    const bool public_host =
        m_remote_host == QLatin1String("github.com") || m_remote_host == QLatin1String("gitlab.com");
    return { QStringLiteral("--repo"), public_host ? m_repository : m_remote_host + QLatin1Char('/') + m_repository };
}

void c_review_service::run(const QStringList& args, std::function<void(int, QByteArray, QString)> handler)
{
    auto* process = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GH_PROMPT_DISABLED"), QStringLiteral("1"));
    env.insert(QStringLiteral("GH_PAGER"), QStringLiteral("cat"));
    env.insert(QStringLiteral("GLAB_PAGER"), QStringLiteral("cat"));
    env.insert(QStringLiteral("PAGER"), QStringLiteral("cat"));
    env.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    env.insert(QStringLiteral("NO_PROMPT"), QStringLiteral("1"));
    process->setProcessEnvironment(env);
    if (!m_root.isEmpty())
    {
        process->setWorkingDirectory(m_root);
    }
    connect(process, &QProcess::finished, this,
            [process, handler](int code, QProcess::ExitStatus status)
            {
                handler(status == QProcess::NormalExit ? code : -1, process->readAllStandardOutput(),
                        QString::fromUtf8(process->readAllStandardError()).trimmed());
                process->deleteLater();
            });
    connect(process, &QProcess::errorOccurred, this,
            [process, handler](QProcess::ProcessError error)
            {
                if (error == QProcess::FailedToStart)
                {
                    handler(-1, {}, process->errorString());
                    process->deleteLater();
                }
            });
    process->start(program(), args);
}

void c_review_service::check_auth(std::function<void(e_review_auth)> handler)
{
    if (QStandardPaths::findExecutable(program()).isEmpty())
    {
        handler(e_review_auth::cli_missing);
        return;
    }
    QStringList args = { QStringLiteral("auth"), QStringLiteral("status") };
    if (!m_remote_host.isEmpty())
    {
        args << QStringLiteral("--hostname") << m_remote_host;
    }
    run(args, [handler](int code, const QByteArray&, const QString&)
        { handler(code == 0 ? e_review_auth::logged_in : e_review_auth::logged_out); });
}

void c_review_service::load_list(const QString& state, const QString& search,
                                 std::function<void(std::vector<review_item_t>, QString)> handler)
{
    QStringList args;
    const e_review_host host = m_host;
    if (host == e_review_host::github)
    {
        args = { QStringLiteral("pr"),
                 QStringLiteral("list"),
                 QStringLiteral("--state"),
                 state,
                 QStringLiteral("--limit"),
                 QStringLiteral("100"),
                 QStringLiteral("--json"),
                 QStringLiteral("number,title,state,isDraft,author,createdAt,headRefName,baseRefName,url,labels") };
        if (!search.isEmpty())
        {
            args << QStringLiteral("--search") << search;
        }
    }
    else
    {
        args = { QStringLiteral("mr"),   QStringLiteral("list"),       QStringLiteral("--output"),
                 QStringLiteral("json"), QStringLiteral("--per-page"), QStringLiteral("100") };
        if (state == QLatin1String("closed"))
        {
            args << QStringLiteral("--closed");
        }
        else if (state == QLatin1String("merged"))
        {
            args << QStringLiteral("--merged");
        }
        else if (state == QLatin1String("all"))
        {
            args << QStringLiteral("--all");
        }
        if (!search.isEmpty())
        {
            args << QStringLiteral("--search") << search;
        }
    }
    args << repo_args();
    run(args,
        [host, handler](int code, const QByteArray& out, const QString& err)
        {
            if (code != 0)
            {
                handler({}, err.isEmpty() ? tr("Can't load pull requests") : err);
                return;
            }
            handler(parse_list(host, out), {});
        });
}

std::vector<review_item_t> c_review_service::parse_list(e_review_host host, const QByteArray& json)
{
    std::vector<review_item_t> items;
    for (const QJsonValue& v : QJsonDocument::fromJson(json).array())
    {
        items.push_back(host == e_review_host::github ? github_item(v.toObject()) : gitlab_item(v.toObject()));
    }
    return items;
}

review_details_t c_review_service::parse_github_details(const QByteArray& json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    review_details_t details;
    details.item = github_item(o);
    for (const QJsonValue& v : o.value(QStringLiteral("commits")).toArray())
    {
        const QJsonObject c = v.toObject();
        const QJsonArray authors = c.value(QStringLiteral("authors")).toArray();
        details.commits.push_back(
            { c.value(QStringLiteral("oid")).toString(), c.value(QStringLiteral("messageHeadline")).toString(),
              authors.isEmpty() ? QString() : authors.first().toObject().value(QStringLiteral("name")).toString(),
              c.value(QStringLiteral("committedDate")).toString() });
    }
    for (const QJsonValue& v : o.value(QStringLiteral("files")).toArray())
    {
        const QJsonObject f = v.toObject();
        details.files.push_back({ f.value(QStringLiteral("path")).toString(),
                                  f.value(QStringLiteral("additions")).toInt(),
                                  f.value(QStringLiteral("deletions")).toInt() });
    }
    for (const QJsonValue& v : o.value(QStringLiteral("comments")).toArray())
    {
        const QJsonObject c = v.toObject();
        details.comments.push_back(
            { c.value(QStringLiteral("author")).toObject().value(QStringLiteral("login")).toString(),
              c.value(QStringLiteral("body")).toString(),
              c.value(QStringLiteral("createdAt")).toString(),
              {} });
    }
    for (const QJsonValue& v : o.value(QStringLiteral("reviews")).toArray())
    {
        const QJsonObject c = v.toObject();
        details.comments.push_back(
            { c.value(QStringLiteral("author")).toObject().value(QStringLiteral("login")).toString(),
              c.value(QStringLiteral("body")).toString(), c.value(QStringLiteral("submittedAt")).toString(),
              c.value(QStringLiteral("state")).toString() });
    }
    std::stable_sort(details.comments.begin(), details.comments.end(),
                     [](const review_comment_t& a, const review_comment_t& b) { return a.created < b.created; });
    return details;
}

void c_review_service::load_details(int number, std::function<void(review_details_t, QString)> handler)
{
    const QString n = QString::number(number);
    if (m_host == e_review_host::github)
    {
        run(QStringList { QStringLiteral("pr"), QStringLiteral("view"), n, QStringLiteral("--json"),
                          QStringLiteral("number,title,state,isDraft,author,createdAt,headRefName,baseRefName,url,"
                                         "labels,body,commits,files,comments,reviews") }
                << repo_args(),
            [handler](int code, const QByteArray& out, const QString& err)
            {
                if (code != 0)
                {
                    handler({}, err);
                    return;
                }
                handler(parse_github_details(out), {});
            });
        return;
    }
    const QString project = QString::fromLatin1(QUrl::toPercentEncoding(m_repository));
    const QString base = QStringLiteral("projects/%1/merge_requests/%2").arg(project, n);
    auto details = std::make_shared<review_details_t>();
    QPointer<c_review_service> self(this);
    run(QStringList { QStringLiteral("mr"), QStringLiteral("view"), n, QStringLiteral("--output"),
                      QStringLiteral("json") }
            << repo_args(),
        [self, details, base, handler](int code, const QByteArray& out, const QString& err)
        {
            if (code != 0 || !self)
            {
                handler({}, err);
                return;
            }
            details->item = gitlab_item(QJsonDocument::fromJson(out).object());
            self->run(
                { QStringLiteral("api"), base + QStringLiteral("/commits") },
                [self, details, base, handler](int, const QByteArray& commits, const QString&)
                {
                    for (const QJsonValue& v : QJsonDocument::fromJson(commits).array())
                    {
                        const QJsonObject c = v.toObject();
                        details->commits.push_back({ c.value(QStringLiteral("id")).toString(),
                                                     c.value(QStringLiteral("title")).toString(),
                                                     c.value(QStringLiteral("author_name")).toString(),
                                                     c.value(QStringLiteral("created_at")).toString() });
                    }
                    if (!self)
                    {
                        return;
                    }
                    self->run(
                        { QStringLiteral("api"), base + QStringLiteral("/changes") },
                        [self, details, base, handler](int, const QByteArray& changes, const QString&)
                        {
                            const QJsonArray list =
                                QJsonDocument::fromJson(changes).object().value(QStringLiteral("changes")).toArray();
                            for (const QJsonValue& v : list)
                            {
                                const QJsonObject f = v.toObject();
                                const QString diff = f.value(QStringLiteral("diff")).toString();
                                review_file_t file { f.value(QStringLiteral("new_path")).toString(), 0, 0 };
                                for (const QStringView line : QStringView(diff).split(QLatin1Char('\n')))
                                {
                                    file.additions += line.startsWith(QLatin1Char('+')) ? 1 : 0;
                                    file.deletions += line.startsWith(QLatin1Char('-')) ? 1 : 0;
                                }
                                details->files.push_back(file);
                            }
                            if (!self)
                            {
                                return;
                            }
                            self->run({ QStringLiteral("api"), base + QStringLiteral("/notes?sort=asc") },
                                      [details, handler](int, const QByteArray& notes, const QString&)
                                      {
                                          for (const QJsonValue& v : QJsonDocument::fromJson(notes).array())
                                          {
                                              const QJsonObject c = v.toObject();
                                              if (c.value(QStringLiteral("system")).toBool())
                                              {
                                                  continue;
                                              }
                                              details->comments.push_back(
                                                  { c.value(QStringLiteral("author"))
                                                        .toObject()
                                                        .value(QStringLiteral("username"))
                                                        .toString(),
                                                    c.value(QStringLiteral("body")).toString(),
                                                    c.value(QStringLiteral("created_at")).toString(),
                                                    {} });
                                          }
                                          handler(*details, {});
                                      });
                        });
                });
        });
}

void c_review_service::load_diff(int number, std::function<void(QString, QString)> handler)
{
    const QString kind = m_host == e_review_host::github ? QStringLiteral("pr") : QStringLiteral("mr");
    run(QStringList { kind, QStringLiteral("diff"), QString::number(number) } << repo_args(),
        [handler](int code, const QByteArray& out, const QString& err)
        { handler(code == 0 ? QString::fromUtf8(out) : QString(), code == 0 ? QString() : err); });
}

void c_review_service::checkout(int number, std::function<void(QString)> handler)
{
    const QString kind = m_host == e_review_host::github ? QStringLiteral("pr") : QStringLiteral("mr");
    run(QStringList { kind, QStringLiteral("checkout"), QString::number(number) } << repo_args(),
        [handler](int code, const QByteArray&, const QString& err)
        { handler(code == 0 ? QString() : (err.isEmpty() ? tr("Branch checkout failed") : err)); });
}

void c_review_service::set_state(int number, const QString& action, std::function<void(QString)> handler)
{
    QStringList args;
    if (m_host == e_review_host::github)
    {
        args = { QStringLiteral("pr"), action, QString::number(number) };
    }
    else if (action == QLatin1String("ready"))
    {
        args = { QStringLiteral("mr"), QStringLiteral("update"), QString::number(number), QStringLiteral("--ready") };
    }
    else
    {
        args = { QStringLiteral("mr"), QStringLiteral("reopen"), QString::number(number) };
    }
    run(args << repo_args(), [handler](int code, const QByteArray&, const QString& err)
        { handler(code == 0 ? QString() : (err.isEmpty() ? tr("The review state could not be changed") : err)); });
}

void c_review_service::merge(int number, const QString& method, const QString& message, bool delete_branch,
                             std::function<void(QString)> handler)
{
    QStringList args;
    if (m_host == e_review_host::github)
    {
        args = { QStringLiteral("pr"), QStringLiteral("merge"), QString::number(number),
                 QStringLiteral("--") + method };
        if (!message.isEmpty())
        {
            args << QStringLiteral("--subject") << message.section(QLatin1Char('\n'), 0, 0) << QStringLiteral("--body")
                 << message.section(QLatin1Char('\n'), 1).trimmed();
        }
        if (delete_branch)
        {
            args << QStringLiteral("--delete-branch");
        }
    }
    else
    {
        args = { QStringLiteral("mr"), QStringLiteral("merge"), QString::number(number), QStringLiteral("--yes") };
        if (method == QLatin1String("squash"))
        {
            args << QStringLiteral("--squash");
            if (!message.isEmpty())
            {
                args << QStringLiteral("--squash-message") << message;
            }
        }
        else if (method == QLatin1String("rebase"))
        {
            args << QStringLiteral("--rebase");
        }
        else if (!message.isEmpty())
        {
            args << QStringLiteral("--message") << message;
        }
        if (delete_branch)
        {
            args << QStringLiteral("--remove-source-branch");
        }
    }
    run(args << repo_args(),
        [handler](int code, const QByteArray&, const QString& err) { handler(code == 0 ? QString() : err); });
}

std::vector<std::pair<QString, QString>> c_review_service::split_diff(const QString& diff)
{
    std::vector<std::pair<QString, QString>> sections;
    static const QRegularExpression header(QStringLiteral("^diff --git a/(.*) b/(.*)$"));
    for (const QString& line : diff.split(QLatin1Char('\n')))
    {
        if (const QRegularExpressionMatch m = header.match(line); m.hasMatch())
        {
            sections.emplace_back(m.captured(2), QString());
        }
        if (!sections.empty())
        {
            sections.back().second += line + QLatin1Char('\n');
        }
    }
    return sections;
}

} // namespace ts_ide
