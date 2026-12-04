/**
 * @file deployment/deployment_service.cpp
 * @brief Implementation of c_deployment_service.
 */
#include "deployment/deployment_service.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Joins remote path segments with single slashes.
 * @param a First part.
 * @param b Second part.
 * @return Joined path.
 */
QString join(const QString& a, const QString& b)
{
    if (b.isEmpty() || b == QLatin1String("/"))
    {
        return a.isEmpty() ? QStringLiteral("/") : a;
    }
    QString left = a;
    while (left.endsWith(QLatin1Char('/')))
    {
        left.chop(1);
    }
    QString right = b;
    while (right.startsWith(QLatin1Char('/')))
    {
        right.remove(0, 1);
    }
    return left + QLatin1Char('/') + right;
}

/**
 * @brief Formats a duration like the reference StringUtil.formatDuration ("1 s 250 ms").
 * @param ms Milliseconds.
 * @return Text.
 */
QString format_duration(qint64 ms)
{
    if (ms < 1000)
    {
        return QStringLiteral("%1 ms").arg(ms);
    }
    if (ms < 60000)
    {
        return QStringLiteral("%1 s %2 ms").arg(ms / 1000).arg(ms % 1000);
    }
    return QStringLiteral("%1 m %2 s").arg(ms / 60000).arg((ms / 1000) % 60);
}

/**
 * @brief Quotes a path for sftp batch commands.
 * @param path Path.
 * @return Quoted path.
 */
QString sftp_quote(const QString& path)
{
    QString quoted = path;
    quoted.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('"'), QLatin1String("\\\""));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

/**
 * @brief Builds the curl URL of an FTP path.
 * @param s    Server.
 * @param path Remote path.
 * @return URL.
 */
QString ftp_url(const deploy_server_t& s, const QString& path)
{
    const QString user = s.user.isEmpty() ? QString() : s.user + QLatin1Char('@');
    return QStringLiteral("ftp://%1%2:%3%4")
        .arg(user, s.host)
        .arg(s.port)
        .arg(path.startsWith('/') ? path : '/' + path);
}

} // namespace

c_deployment_service* c_deployment_service::instance()
{
    static QPointer<c_deployment_service> service;
    if (!service)
    {
        service = new c_deployment_service;
        service->setParent(QCoreApplication::instance());
    }
    return service;
}

c_deployment_service::c_deployment_service() = default;

QString c_deployment_service::config_path() const
{
    return m_root.isEmpty() ? QString() : m_root + QStringLiteral("/.tside/deployment.json");
}

void c_deployment_service::set_project(const QString& root)
{
    if (root == m_root && !root.isEmpty())
    {
        return;
    }
    // Deployment configuration is project-level, like the reference .idea/deployment.xml.
    m_root = root;
    m_servers.clear();
    m_excluded.clear();
    m_auto_upload = false;
    QFile file(config_path());
    if (!config_path().isEmpty() && file.open(QIODevice::ReadOnly))
    {
        const QJsonObject doc = QJsonDocument::fromJson(file.readAll()).object();
        m_auto_upload = doc.value(QStringLiteral("auto_upload")).toBool();
        for (const QJsonValue& v : doc.value(QStringLiteral("servers")).toArray())
        {
            const QJsonObject o = v.toObject();
            deploy_server_t s;
            s.name = o.value(QStringLiteral("name")).toString();
            const QString type = o.value(QStringLiteral("type")).toString();
            s.type = type == QLatin1String("ftp")     ? e_deploy_type::ftp
                     : type == QLatin1String("local") ? e_deploy_type::local
                                                      : e_deploy_type::sftp;
            s.host = o.value(QStringLiteral("host")).toString();
            s.port = o.value(QStringLiteral("port")).toInt(s.type == e_deploy_type::ftp ? 21 : 22);
            s.user = o.value(QStringLiteral("user")).toString();
            s.key_file = o.value(QStringLiteral("key_file")).toString();
            s.root = o.value(QStringLiteral("root")).toString();
            s.web_url = o.value(QStringLiteral("web_url")).toString();
            s.local_path = o.value(QStringLiteral("local_path")).toString();
            s.deployment_path = o.value(QStringLiteral("deployment_path")).toString(QStringLiteral("/"));
            s.is_default = o.value(QStringLiteral("default")).toBool();
            QStringList excluded;
            for (const QJsonValue& e : o.value(QStringLiteral("excluded")).toArray())
            {
                excluded << e.toString();
            }
            if (!s.name.isEmpty())
            {
                m_excluded.insert(s.name, excluded);
                m_servers.push_back(s);
            }
        }
    }
    emit servers_changed();
}

void c_deployment_service::save() const
{
    if (config_path().isEmpty())
    {
        return;
    }
    QJsonArray array;
    for (const deploy_server_t& s : m_servers)
    {
        QJsonObject o;
        o[QStringLiteral("name")] = s.name;
        o[QStringLiteral("type")] = s.type == e_deploy_type::ftp     ? QStringLiteral("ftp")
                                    : s.type == e_deploy_type::local ? QStringLiteral("local")
                                                                     : QStringLiteral("sftp");
        o[QStringLiteral("host")] = s.host;
        o[QStringLiteral("port")] = s.port;
        o[QStringLiteral("user")] = s.user;
        o[QStringLiteral("key_file")] = s.key_file;
        o[QStringLiteral("root")] = s.root;
        o[QStringLiteral("web_url")] = s.web_url;
        o[QStringLiteral("local_path")] = s.local_path;
        o[QStringLiteral("deployment_path")] = s.deployment_path;
        o[QStringLiteral("default")] = s.is_default;
        o[QStringLiteral("excluded")] = QJsonArray::fromStringList(m_excluded.value(s.name));
        array.append(o);
    }
    QJsonObject doc;
    doc[QStringLiteral("servers")] = array;
    doc[QStringLiteral("auto_upload")] = m_auto_upload;
    QDir().mkpath(QFileInfo(config_path()).absolutePath());
    QFile file(config_path());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(QJsonDocument(doc).toJson(QJsonDocument::Indented));
    }
}

void c_deployment_service::set_auto_upload(bool on)
{
    m_auto_upload = on;
    save();
}

bool c_deployment_service::is_excluded(const QString& server, const QString& remote) const
{
    const QString clean = QDir::cleanPath(remote);
    for (const QString& e : m_excluded.value(server))
    {
        if (clean == e || clean.startsWith(e + QLatin1Char('/')))
        {
            return true;
        }
    }
    return false;
}

void c_deployment_service::set_excluded(const QString& server, const QString& remote, bool excluded)
{
    QStringList& list = m_excluded[server];
    const QString clean = QDir::cleanPath(remote);
    list.removeAll(clean);
    if (excluded)
    {
        list << clean;
    }
    save();
}

void c_deployment_service::remote_op(const deploy_server_t& s, e_remote_op op, const QString& path, const QString& arg,
                                     std::function<void(QString)> handler)
{
    const auto done = [handler](int code, const QString&, const QString& err)
    { handler(code == 0 ? QString() : (err.isEmpty() ? tr("Operation failed") : err)); };
    if (s.type == e_deploy_type::local)
    {
        bool ok = false;
        switch (op)
        {
        case e_remote_op::mkdir:
            ok = QDir().mkpath(path);
            break;
        case e_remote_op::create_file:
        {
            QFile f(path);
            ok = !f.exists() && f.open(QIODevice::WriteOnly);
            break;
        }
        case e_remote_op::rename:
            ok = QDir().rename(path, arg);
            break;
        case e_remote_op::remove:
            ok = QFileInfo(path).isDir() ? QDir(path).removeRecursively() : QFile::remove(path);
            break;
        case e_remote_op::chmod:
        {
            const uint mode = arg.toUInt(nullptr, 8);
            QFile::Permissions p;
            const QFile::Permission bits[] = { QFile::ExeOther, QFile::WriteOther, QFile::ReadOther,
                                               QFile::ExeGroup, QFile::WriteGroup, QFile::ReadGroup,
                                               QFile::ExeOwner, QFile::WriteOwner, QFile::ReadOwner };
            for (int i = 0; i < 9; ++i)
            {
                if (mode & (1u << i))
                {
                    p |= bits[i];
                }
            }
            if (p & QFile::ReadOwner)
            {
                p |= QFile::ReadUser;
            }
            if (p & QFile::WriteOwner)
            {
                p |= QFile::WriteUser;
            }
            if (p & QFile::ExeOwner)
            {
                p |= QFile::ExeUser;
            }
            ok = QFile::setPermissions(path, p);
            break;
        }
        case e_remote_op::copy:
            run(QStringLiteral("cp"), { QStringLiteral("-r"), path, arg }, {}, done);
            return;
        }
        handler(ok ? QString() : tr("Operation failed"));
        return;
    }
    if (s.type == e_deploy_type::ftp)
    {
        // Raw FTP commands through curl -Q.
        QStringList quote;
        const QString parent = path.section(QLatin1Char('/'), 0, -2) + QLatin1Char('/');
        switch (op)
        {
        case e_remote_op::mkdir:
            quote << QStringLiteral("MKD ") + path;
            break;
        case e_remote_op::create_file:
            run(QStringLiteral("curl"),
                { QStringLiteral("-sS"), QStringLiteral("--netrc-optional"), QStringLiteral("-T"),
                  QStringLiteral("/dev/null"), ftp_url(s, path) },
                {}, done);
            return;
        case e_remote_op::rename:
            quote << QStringLiteral("RNFR ") + path << QStringLiteral("RNTO ") + arg;
            break;
        case e_remote_op::remove:
            quote << QStringLiteral("DELE ") + path;
            break;
        case e_remote_op::chmod:
            quote << QStringLiteral("SITE CHMOD %1 %2").arg(arg, path);
            break;
        case e_remote_op::copy:
            handler(tr("Copying is not supported over FTP"));
            return;
        }
        QStringList args = { QStringLiteral("-sS"), QStringLiteral("--netrc-optional") };
        for (const QString& q : quote)
        {
            args << QStringLiteral("-Q") << q;
        }
        args << ftp_url(s, parent);
        run(QStringLiteral("curl"), args, {}, done);
        return;
    }
    // SFTP: shell commands over ssh (sftp has no recursive delete or copy).
    const auto q = [](const QString& p)
    {
        QString quoted = p;
        quoted.replace(QLatin1Char('\''), QLatin1String("'\\''"));
        return QLatin1Char('\'') + quoted + QLatin1Char('\'');
    };
    QString command;
    switch (op)
    {
    case e_remote_op::mkdir:
        command = QStringLiteral("mkdir -p -- ") + q(path);
        break;
    case e_remote_op::create_file:
        command = QStringLiteral("touch -- ") + q(path);
        break;
    case e_remote_op::rename:
        command = QStringLiteral("mv -- %1 %2").arg(q(path), q(arg));
        break;
    case e_remote_op::remove:
        command = QStringLiteral("rm -rf -- ") + q(path);
        break;
    case e_remote_op::chmod:
        command = QStringLiteral("chmod %1 -- %2").arg(arg, q(path));
        break;
    case e_remote_op::copy:
        command = QStringLiteral("cp -r -- %1 %2").arg(q(path), q(arg));
        break;
    }
    QStringList args = ssh_options(s, QStringLiteral("-p"));
    args << (s.user.isEmpty() ? s.host : s.user + QLatin1Char('@') + s.host) << command;
    run(QStringLiteral("ssh"), args, {}, done);
}

void c_deployment_service::fetch(const deploy_server_t& s, const QString& remote,
                                 std::function<void(QString, QString)> handler)
{
    const QString dir = QDir::tempPath() +
                        QStringLiteral("/ts-ide-remote-%1/").arg(QCoreApplication::applicationPid()) + s.name +
                        QLatin1Char('/');
    const QString local = QDir::cleanPath(dir + remote);
    QDir().mkpath(QFileInfo(local).absolutePath());
    QFile::remove(local);
    transfer(s, false, local, remote,
             [handler, local](int, const QString& error)
             {
                 handler(error.isEmpty() && QFileInfo::exists(local) ? local : QString(),
                         error.isEmpty() && !QFileInfo::exists(local) ? tr("No such file") : error);
             });
}

void c_deployment_service::compare_file(const deploy_server_t& s, const QString& local,
                                        std::function<void(QString, QString)> handler)
{
    const QString remote = remote_path(s, local);
    if (remote.isEmpty())
    {
        handler({}, tr("'%1' is not under the mapped local path").arg(local));
        return;
    }
    QPointer<c_deployment_service> self(this);
    fetch(s, remote,
          [self, local, remote, handler](const QString& copy, const QString& error)
          {
              if (!self)
              {
                  return;
              }
              if (!error.isEmpty())
              {
                  handler({}, error);
                  return;
              }
              self->run(QStringLiteral("diff"),
                        { QStringLiteral("-u"), QStringLiteral("--label"), remote, QStringLiteral("--label"), local,
                          copy, local },
                        {}, [handler](int code, const QString& out, const QString& err)
                        { handler(out, code > 1 ? err : QString()); });
          });
}

void c_deployment_service::register_remote_edit(const QString& local, const QString& server, const QString& remote)
{
    m_remote_edits.insert(QDir::cleanPath(local), { server, remote });
}

void c_deployment_service::file_saved(const QString& path)
{
    const QString clean = QDir::cleanPath(path);
    if (m_remote_edits.contains(clean))
    {
        const auto [server, remote] = m_remote_edits.value(clean);
        if (const deploy_server_t* s = this->server(server))
        {
            upload_to(*s, clean, remote);
        }
        return;
    }
    if (!m_auto_upload)
    {
        return;
    }
    if (const deploy_server_t* s = default_server(); s && !remote_path(*s, clean).isEmpty())
    {
        upload(*s, { clean });
    }
}

void c_deployment_service::set_servers(const std::vector<deploy_server_t>& servers)
{
    m_servers = servers;
    save();
    emit servers_changed();
}

const deploy_server_t* c_deployment_service::server(const QString& name) const
{
    for (const deploy_server_t& s : m_servers)
    {
        if (s.name == name)
        {
            return &s;
        }
    }
    return nullptr;
}

const deploy_server_t* c_deployment_service::default_server() const
{
    for (const deploy_server_t& s : m_servers)
    {
        if (s.is_default)
        {
            return &s;
        }
    }
    return nullptr;
}

QString c_deployment_service::type_name(e_deploy_type type)
{
    switch (type)
    {
    case e_deploy_type::sftp:
        return QStringLiteral("SFTP");
    case e_deploy_type::ftp:
        return QStringLiteral("FTP");
    case e_deploy_type::local:
        break;
    }
    return QObject::tr("Local or mounted folder");
}

QString c_deployment_service::connection_text(const deploy_server_t& s)
{
    if (s.type == e_deploy_type::local)
    {
        return QDir::toNativeSeparators(s.root);
    }
    const QString scheme = s.type == e_deploy_type::ftp ? QStringLiteral("ftp") : QStringLiteral("sftp");
    const QString user = s.user.isEmpty() ? QString() : s.user + QLatin1Char('@');
    return QStringLiteral("%1://%2%3:%4").arg(scheme, user, s.host).arg(s.port);
}

QStringList c_deployment_service::ssh_options(const deploy_server_t& s, const QString& port_flag)
{
    QStringList options = { port_flag,
                            QString::number(s.port),
                            QStringLiteral("-o"),
                            QStringLiteral("BatchMode=yes"),
                            QStringLiteral("-o"),
                            QStringLiteral("ConnectTimeout=10") };
    if (!s.key_file.isEmpty())
    {
        options << QStringLiteral("-i") << s.key_file;
    }
    return options;
}

void c_deployment_service::run(const QString& program, const QStringList& args, const QByteArray& input,
                               std::function<void(int, QString, QString)> handler)
{
    auto* process = new QProcess(this);
    connect(process, &QProcess::finished, this,
            [process, handler](int code, QProcess::ExitStatus status)
            {
                handler(status == QProcess::NormalExit ? code : -1, QString::fromUtf8(process->readAllStandardOutput()),
                        QString::fromUtf8(process->readAllStandardError()).trimmed());
                process->deleteLater();
            });
    connect(process, &QProcess::errorOccurred, this,
            [process, handler, program](QProcess::ProcessError error)
            {
                if (error == QProcess::FailedToStart)
                {
                    handler(-1, {}, QObject::tr("Cannot run %1").arg(program));
                    process->deleteLater();
                }
            });
    process->start(program, args);
    if (!input.isEmpty())
    {
        process->write(input);
    }
    process->closeWriteChannel();
}

std::vector<remote_entry_t> c_deployment_service::parse_listing(const QString& output)
{
    // "drwxr-xr-x    2 user  group      4096 Dec  4 10:00 name" (the name may contain spaces).
    static const QRegularExpression line_re(QStringLiteral(
        "^([\\-dlcbps])([rwxsStT\\-]{9})\\S*\\s+\\d+\\s+\\S+\\s+\\S+\\s+(\\d+)\\s+(\\S+\\s+\\S+\\s+\\S+)\\s(.+)$"));
    std::vector<remote_entry_t> entries;
    for (const QString& raw : output.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        const QRegularExpressionMatch m = line_re.match(line);
        if (!m.hasMatch())
        {
            continue;
        }
        remote_entry_t e;
        e.directory = m.captured(1) == QLatin1String("d");
        e.symlink = m.captured(1) == QLatin1String("l");
        e.permissions = m.captured(2);
        e.size = m.captured(3).toLongLong();
        e.date = m.captured(4).simplified();
        e.name = m.captured(5);
        if (e.symlink)
        {
            e.name = e.name.section(QStringLiteral(" -> "), 0, 0);
        }
        if (e.name == QLatin1String(".") || e.name == QLatin1String(".."))
        {
            continue;
        }
        entries.push_back(e);
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const remote_entry_t& a, const remote_entry_t& b)
                     {
                         if (a.directory != b.directory)
                         {
                             return a.directory;
                         }
                         return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
                     });
    return entries;
}

void c_deployment_service::list(const deploy_server_t& s, const QString& path,
                                std::function<void(std::vector<remote_entry_t>, QString)> handler)
{
    if (s.type == e_deploy_type::local)
    {
        QDir dir(path);
        if (!dir.exists())
        {
            handler({}, QObject::tr("Folder '%1' not found").arg(path));
            return;
        }
        std::vector<remote_entry_t> entries;
        for (const QFileInfo& info :
             dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot | QDir::System,
                               QDir::DirsFirst | QDir::Name | QDir::IgnoreCase))
        {
            remote_entry_t e;
            e.name = info.fileName();
            e.directory = info.isDir();
            e.symlink = info.isSymLink();
            e.size = info.size();
            e.date = QLocale(QLocale::English).toString(info.lastModified(), QStringLiteral("MMM d, yyyy HH:mm"));
            const QFile::Permissions p = info.permissions();
            const std::pair<QFile::Permission, char> bits[] = { { QFile::ReadOwner, 'r' },  { QFile::WriteOwner, 'w' },
                                                                { QFile::ExeOwner, 'x' },   { QFile::ReadGroup, 'r' },
                                                                { QFile::WriteGroup, 'w' }, { QFile::ExeGroup, 'x' },
                                                                { QFile::ReadOther, 'r' },  { QFile::WriteOther, 'w' },
                                                                { QFile::ExeOther, 'x' } };
            for (const auto& [flag, c] : bits)
            {
                e.permissions += (info.permissions() & flag) ? QChar(c) : QChar('-');
            }
            entries.push_back(e);
        }
        handler(entries, {});
        return;
    }
    const QString name = s.name;
    auto done = [handler, name](int code, const QString& out, const QString& err)
    {
        if (code != 0)
        {
            handler({}, QObject::tr("Cannot connect to %1").arg(name) +
                            (err.isEmpty() ? QString() : QStringLiteral(": ") + err));
            return;
        }
        handler(parse_listing(out), {});
    };
    if (s.type == e_deploy_type::ftp)
    {
        QString dir = path.endsWith(QLatin1Char('/')) ? path : path + QLatin1Char('/');
        run(QStringLiteral("curl"),
            { QStringLiteral("-sS"), QStringLiteral("--netrc-optional"), QStringLiteral("--max-time"),
              QStringLiteral("20"), ftp_url(s, dir) },
            {}, done);
        return;
    }
    QStringList args = ssh_options(s, QStringLiteral("-P"));
    args.prepend(QStringLiteral("-"));
    args.prepend(QStringLiteral("-b"));
    args << (s.user.isEmpty() ? s.host : s.user + QLatin1Char('@') + s.host);
    run(QStringLiteral("sftp"), args, (QStringLiteral("ls -la ") + sftp_quote(path) + QLatin1Char('\n')).toUtf8(),
        done);
}

void c_deployment_service::test(const deploy_server_t& s, std::function<void(QString)> handler)
{
    const QString root = s.root.isEmpty() ? QStringLiteral("/") : s.root;
    list(s, root, [handler, s](const std::vector<remote_entry_t>&, const QString& error)
         { handler(error.isEmpty() ? QString() : QObject::tr("Connection to '%1' failed.\n%2").arg(s.name, error)); });
}

QString c_deployment_service::remote_path(const deploy_server_t& s, const QString& local) const
{
    const QString mapping_local = s.local_path.isEmpty() ? m_root : s.local_path;
    if (mapping_local.isEmpty())
    {
        return {};
    }
    const QString rel = QDir(mapping_local).relativeFilePath(local);
    if (rel.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(rel))
    {
        return {};
    }
    const QString base = join(s.root.isEmpty() ? QStringLiteral("/") : s.root, s.deployment_path);
    return rel == QLatin1String(".") ? base : join(base, rel);
}

void c_deployment_service::add_log(const QString& text, int kind)
{
    m_log.push_back({ QDateTime::currentDateTime(), text, kind });
    emit log_added(m_log.back());
}

void c_deployment_service::clear_log()
{
    m_log.clear();
    emit log_cleared();
}

void c_deployment_service::transfer(const deploy_server_t& s, bool upload, const QString& local, const QString& remote,
                                    std::function<void(int, QString)> handler)
{
    const bool dir = upload ? QFileInfo(local).isDir() : false;
    const auto count_items = [](const QString& out)
    {
        int n = 0;
        for (const QString& line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        {
            n += line.endsWith(QLatin1Char('/')) ? 0 : 1;
        }
        return n;
    };
    const bool have_rsync = !QStandardPaths::findExecutable(QStringLiteral("rsync")).isEmpty();
    if (s.type == e_deploy_type::local || s.type == e_deploy_type::sftp)
    {
        const QString remote_spec =
            s.type == e_deploy_type::local
                ? remote
                : (s.user.isEmpty() ? s.host : s.user + QLatin1Char('@') + s.host) + QLatin1Char(':') + remote;
        if (have_rsync)
        {
            QStringList args = { QStringLiteral("-a"), QStringLiteral("--mkpath"), QStringLiteral("--out-format=%n") };
            if (s.type == e_deploy_type::sftp)
            {
                args << QStringLiteral("-e")
                     << (QStringList { QStringLiteral("ssh") } + ssh_options(s, QStringLiteral("-p")))
                            .join(QLatin1Char(' '));
            }
            // A trailing slash copies the folder contents into the target folder.
            const auto with_slash = [](const QString& p)
            { return p.endsWith(QLatin1Char('/')) ? p : p + QLatin1Char('/'); };
            if (upload)
            {
                args << (dir ? with_slash(local) : local) << (dir ? with_slash(remote_spec) : remote_spec);
            }
            else
            {
                args << remote_spec << local;
            }
            run(QStringLiteral("rsync"), args, {},
                [handler, count_items](int code, const QString& out, const QString& err)
                { handler(code == 0 ? count_items(out) : 0, code == 0 ? QString() : err); });
            return;
        }
        if (s.type == e_deploy_type::local)
        {
            // Without rsync: plain file copy (folders are copied recursively).
            const QString from = upload ? local : remote;
            const QString to = upload ? remote : local;
            int n = 0;
            QString error;
            const auto copy_file = [&](const QString& a, const QString& b)
            {
                QDir().mkpath(QFileInfo(b).absolutePath());
                QFile::remove(b);
                if (QFile::copy(a, b))
                {
                    ++n;
                }
                else
                {
                    error = QObject::tr("Failed to transfer file '%1'.").arg(a);
                }
            };
            if (QFileInfo(from).isDir())
            {
                QDirIterator it(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
                while (it.hasNext())
                {
                    const QString f = it.next();
                    copy_file(f, join(to, QDir(from).relativeFilePath(f)));
                }
            }
            else
            {
                copy_file(from, to);
            }
            handler(n, error);
            return;
        }
        QStringList args = ssh_options(s, QStringLiteral("-P"));
        args << QStringLiteral("-r");
        args << (upload ? local : remote_spec) << (upload ? remote_spec : local);
        run(QStringLiteral("scp"), args, {}, [handler](int code, const QString&, const QString& err)
            { handler(code == 0 ? 1 : 0, code == 0 ? QString() : err); });
        return;
    }
    // FTP through curl, one file per request.
    if (upload)
    {
        QStringList files;
        if (dir)
        {
            QDirIterator it(local, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext())
            {
                files << it.next();
            }
        }
        else
        {
            files << local;
        }
        auto remaining = std::make_shared<QStringList>(files);
        auto count = std::make_shared<int>(0);
        auto step = std::make_shared<std::function<void()>>();
        QPointer<c_deployment_service> self(this);
        *step = [self, s, local, remote, dir, remaining, count, step, handler]()
        {
            if (!self || remaining->isEmpty())
            {
                handler(*count, {});
                *step = nullptr;
                return;
            }
            const QString file = remaining->takeFirst();
            const QString target = dir ? join(remote, QDir(local).relativeFilePath(file)) : remote;
            self->run(QStringLiteral("curl"),
                      { QStringLiteral("-sS"), QStringLiteral("--netrc-optional"), QStringLiteral("--ftp-create-dirs"),
                        QStringLiteral("-T"), file, ftp_url(s, target) },
                      {},
                      [step, count, handler](int code, const QString&, const QString& err)
                      {
                          if (code != 0)
                          {
                              handler(*count, err);
                              *step = nullptr;
                              return;
                          }
                          ++*count;
                          (*step)();
                      });
        };
        (*step)();
        return;
    }
    QDir().mkpath(QFileInfo(local).absolutePath());
    run(QStringLiteral("curl"),
        { QStringLiteral("-sS"), QStringLiteral("--netrc-optional"), QStringLiteral("-o"), local, ftp_url(s, remote) },
        {}, [handler](int code, const QString&, const QString& err)
        { handler(code == 0 ? 1 : 0, code == 0 ? QString() : err); });
}

void c_deployment_service::transfer_all(const deploy_server_t& s, bool upload,
                                        std::vector<std::pair<QString, QString>> pairs)
{
    // WDBundle "upload.to" / "download.from", "operation.finished.in", "transfer.details.transferred".
    const QString operation = (upload ? tr("Upload to %1") : tr("Download from %1")).arg(s.name);
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    auto total = std::make_shared<int>(0);
    auto failed = std::make_shared<bool>(false);
    auto queue = std::make_shared<std::vector<std::pair<QString, QString>>>(std::move(pairs));
    auto step = std::make_shared<std::function<void()>>();
    QPointer<c_deployment_service> self(this);
    const QString name = s.name;
    *step = [self, s, upload, operation, timer, total, failed, queue, step, name]()
    {
        if (!self)
        {
            return;
        }
        if (queue->empty())
        {
            if (!*failed)
            {
                const QString stats =
                    *total == 0
                        ? QString()
                        : QStringLiteral(": ") +
                              (*total == 1 ? tr("%1 file transferred") : tr("%1 files transferred")).arg(*total);
                self->add_log(tr("%1 completed in %2%3").arg(operation, format_duration(timer->elapsed()), stats), 1);
            }
            emit self->transfer_finished(name);
            *step = nullptr;
            return;
        }
        const auto [local, remote] = queue->front();
        queue->erase(queue->begin());
        if (self->is_excluded(name, remote))
        {
            // WDBundle "excluded.message".
            self->add_log(tr("Excluded path '%1'").arg(remote));
            (*step)();
            return;
        }
        self->add_log(upload ? tr("Upload file '%1' to '%2'").arg(QDir::toNativeSeparators(local), remote)
                             : tr("Download file '%1' to '%2'").arg(remote, QDir::toNativeSeparators(local)));
        self->transfer(
            s, upload, local, remote,
            [self, step, total, failed, operation, local](int n, const QString& error)
            {
                if (!self)
                {
                    return;
                }
                *total += n;
                if (!error.isEmpty())
                {
                    *failed = true;
                    self->add_log(
                        tr("%1 failed. %2")
                            .arg(operation,
                                 tr("Failed to transfer file '%1'. %2").arg(QDir::toNativeSeparators(local), error)),
                        2);
                }
                (*step)();
            });
    };
    add_log(upload ? tr("Uploading files…") : tr("Downloading files…"));
    (*step)();
}

void c_deployment_service::upload(const deploy_server_t& s, const QStringList& paths)
{
    std::vector<std::pair<QString, QString>> pairs;
    for (const QString& p : paths)
    {
        const QString remote = remote_path(s, p);
        if (remote.isEmpty())
        {
            add_log(tr("Upload to %1 failed. %2").arg(s.name, tr("'%1' is not under the mapped local path").arg(p)), 2);
            continue;
        }
        pairs.emplace_back(p, remote);
    }
    if (!pairs.empty())
    {
        transfer_all(s, true, std::move(pairs));
    }
}

void c_deployment_service::download(const deploy_server_t& s, const QStringList& paths)
{
    std::vector<std::pair<QString, QString>> pairs;
    for (const QString& p : paths)
    {
        QString remote = remote_path(s, p);
        if (remote.isEmpty())
        {
            add_log(tr("Download from %1 failed. %2").arg(s.name, tr("'%1' is not under the mapped local path").arg(p)),
                    2);
            continue;
        }
        if (QFileInfo(p).isDir())
        {
            // rsync copies the remote folder contents into the local folder.
            remote += QLatin1Char('/');
        }
        pairs.emplace_back(p, remote);
    }
    if (!pairs.empty())
    {
        transfer_all(s, false, std::move(pairs));
    }
}

void c_deployment_service::download_remote(const deploy_server_t& s, const QStringList& remote, const QString& target)
{
    std::vector<std::pair<QString, QString>> pairs;
    for (const QString& r : remote)
    {
        QString name = r;
        while (name.endsWith(QLatin1Char('/')))
        {
            name.chop(1);
        }
        pairs.emplace_back(join(target, name.section(QLatin1Char('/'), -1)), r);
    }
    transfer_all(s, false, std::move(pairs));
}

void c_deployment_service::compare(const deploy_server_t& s, const QString& path,
                                   std::function<void(QStringList, QString)> handler)
{
    if (s.type == e_deploy_type::ftp || QStandardPaths::findExecutable(QStringLiteral("rsync")).isEmpty())
    {
        handler({}, tr("Sync with deployed needs rsync and an SFTP or local server"));
        return;
    }
    QString remote = remote_path(s, path);
    if (remote.isEmpty())
    {
        handler({}, tr("'%1' is not under the mapped local path").arg(path));
        return;
    }
    QString local = path;
    if (QFileInfo(path).isDir())
    {
        local += QLatin1Char('/');
        remote += QLatin1Char('/');
    }
    QStringList args = { QStringLiteral("-rcni"), QStringLiteral("--delete") };
    if (s.type == e_deploy_type::sftp)
    {
        args << QStringLiteral("-e")
             << (QStringList { QStringLiteral("ssh") } + ssh_options(s, QStringLiteral("-p"))).join(QLatin1Char(' '));
        remote = (s.user.isEmpty() ? s.host : s.user + QLatin1Char('@') + s.host) + QLatin1Char(':') + remote;
    }
    args << local << remote;
    run(QStringLiteral("rsync"), args, {},
        [handler](int code, const QString& out, const QString& err)
        {
            QStringList lines;
            for (const QString& line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            {
                // Skip unchanged directory attribute lines (".d..t......").
                if (!line.startsWith(QLatin1String(".d")))
                {
                    lines << line;
                }
            }
            handler(lines, code == 0 ? QString() : err);
        });
}

} // namespace ts_ide
