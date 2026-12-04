/**
 * @file deployment/deployment_service.h
 * @brief Deployment servers (SFTP, FTP, local or mounted folder) and file transfers through ssh/sftp/rsync/curl.
 */
#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace ts_ide
{

/**
 * @brief Transport of a deployment server.
 */
enum class e_deploy_type
{
    sftp, ///< SFTP through OpenSSH (sftp for browsing, rsync or scp for transfers).
    ftp,  ///< FTP through curl.
    local ///< Local or mounted folder.
};

/**
 * @brief One deployment server ("Build, Execution, Deployment › Deployment").
 */
struct deploy_server_t
{
    QString name;                                  ///< Unique name.
    e_deploy_type type = e_deploy_type::sftp;      ///< Transport.
    QString host;                                  ///< Host (SFTP / FTP).
    int port = 22;                                 ///< Port.
    QString user;                                  ///< User name.
    QString key_file;                              ///< Private key file (SFTP, optional).
    QString root;                                  ///< Root path (remote) or folder (local type).
    QString web_url;                               ///< Web server URL (informational).
    QString local_path;                            ///< Mapping: local path (empty = project root).
    QString deployment_path = QStringLiteral("/"); ///< Mapping: deployment path relative to the root.
    bool is_default = false;                       ///< "Use as Default".
};

/**
 * @brief File operation on a server (Remote Host context menu).
 */
enum class e_remote_op
{
    mkdir,       ///< Create a directory.
    create_file, ///< Create an empty file.
    rename,      ///< Rename / move (argument: new absolute path).
    remove,      ///< Delete a file or a directory tree.
    chmod,       ///< Change permissions (argument: octal mode).
    copy         ///< Copy (argument: target absolute path).
};

/**
 * @brief Entry of a remote directory listing.
 */
struct remote_entry_t
{
    QString name;           ///< File name.
    bool directory = false; ///< True for directories.
    bool symlink = false;   ///< True for symbolic links.
    qint64 size = 0;        ///< Size in bytes.
    QString date;           ///< Modification date text.
    QString permissions;    ///< "rwxr-xr-x" style permissions.
};

/**
 * @brief Line of the File Transfer log.
 */
struct transfer_log_t
{
    QDateTime time; ///< Time stamp.
    QString text;   ///< Message.
    int kind = 0;   ///< 0 = info, 1 = success, 2 = error.
};

/**
 * @brief Owns the server list and runs transfers. One instance per application.
 */
class c_deployment_service : public QObject
{
    Q_OBJECT

public:
    /** @return The shared instance. */
    static c_deployment_service* instance();

    /** @return Configured servers. */
    const std::vector<deploy_server_t>& servers() const { return m_servers; }

    /**
     * @brief Replaces and persists the server list.
     * @param servers Servers.
     */
    void set_servers(const std::vector<deploy_server_t>& servers);

    /**
     * @brief Finds a server.
     * @param name Server name.
     * @return Server or nullptr.
     */
    const deploy_server_t* server(const QString& name) const;

    /** @return The default server or nullptr. */
    const deploy_server_t* default_server() const;

    /**
     * @brief Sets the project and loads its deployment configuration from .tside/deployment.json.
     * @param root Project root.
     */
    void set_project(const QString& root);

    /** @return True while "Automatic Upload" is on. */
    bool auto_upload() const { return m_auto_upload; }

    /**
     * @brief Turns "Automatic Upload" (to the default server on save) on or off and persists it.
     * @param on New state.
     */
    void set_auto_upload(bool on);

    /**
     * @brief Returns whether a remote path or one of its parents is excluded on a server.
     * @param server Server name.
     * @param remote Absolute remote path.
     * @return True if excluded.
     */
    bool is_excluded(const QString& server, const QString& remote) const;

    /**
     * @brief Adds a remote path to the excluded paths of a server, or removes it ("Exclude Path").
     * @param server   Server name.
     * @param remote   Absolute remote path.
     * @param excluded New state.
     */
    void set_excluded(const QString& server, const QString& remote, bool excluded);

    /**
     * @brief Runs a file operation on a server.
     * @param server  Server.
     * @param op      Operation.
     * @param path    Absolute remote path.
     * @param arg     Operation argument (new path, mode), may be empty.
     * @param handler Receives the error text (empty on success).
     */
    void remote_op(const deploy_server_t& server, e_remote_op op, const QString& path, const QString& arg,
                   std::function<void(QString)> handler);

    /**
     * @brief Downloads one remote file into a temporary file.
     * @param server  Server.
     * @param remote  Absolute remote path.
     * @param handler Receives the local temporary path or an error text.
     */
    void fetch(const deploy_server_t& server, const QString& remote, std::function<void(QString, QString)> handler);

    /**
     * @brief Compares a local file with its deployed version ("Compare Local File with Deployed Version").
     * @param server  Server.
     * @param local   Absolute local path.
     * @param handler Receives a unified diff (deployed → local) or an error text.
     */
    void compare_file(const deploy_server_t& server, const QString& local,
                      std::function<void(QString, QString)> handler);

    /**
     * @brief Remembers a temporary copy opened by "Edit Remote File"; saving it uploads it back.
     * @param local  Temporary local path.
     * @param server Server name.
     * @param remote Absolute remote path.
     */
    void register_remote_edit(const QString& local, const QString& server, const QString& remote);

    /**
     * @brief Handles a saved editor file: uploads remote edits, and project files while "Automatic Upload" is on.
     * @param path Absolute saved path.
     */
    void file_saved(const QString& path);

    /** @return Project root. */
    QString project() const { return m_root; }

    /**
     * @brief Lists a remote directory.
     * @param server  Server.
     * @param path    Absolute remote path.
     * @param handler Receives the entries (directories first) or an error.
     */
    void list(const deploy_server_t& server, const QString& path,
              std::function<void(std::vector<remote_entry_t>, QString)> handler);

    /**
     * @brief Uploads local files or folders.
     * @param server Server.
     * @param paths  Absolute local paths.
     */
    void upload(const deploy_server_t& server, const QStringList& paths);

    /**
     * @brief Downloads the deployed versions of local files or folders.
     * @param server Server.
     * @param paths  Absolute local paths.
     */
    void download(const deploy_server_t& server, const QStringList& paths);

    /**
     * @brief Downloads remote paths into a local folder.
     * @param server  Server.
     * @param remote  Absolute remote paths.
     * @param target  Local target folder.
     */
    void download_remote(const deploy_server_t& server, const QStringList& remote, const QString& target);

    /**
     * @brief Compares a local subtree with the deployed one (rsync dry run) and reports the differences.
     * @param server  Server.
     * @param path    Absolute local path.
     * @param handler Receives the itemized differences ("<flags> <path>" lines) or an error.
     */
    void compare(const deploy_server_t& server, const QString& path, std::function<void(QStringList, QString)> handler);

    /**
     * @brief Tests the connection by listing the root path.
     * @param server  Server.
     * @param handler Receives the error text (empty on success).
     */
    void test(const deploy_server_t& server, std::function<void(QString)> handler);

    /**
     * @brief Maps a local path to its deployment path.
     * @param server Server.
     * @param local  Absolute local path.
     * @return Absolute remote path, or empty if the path is outside the mapping.
     */
    QString remote_path(const deploy_server_t& server, const QString& local) const;

    /** @return File Transfer log. */
    const std::vector<transfer_log_t>& log() const { return m_log; }

    /** @brief Clears the File Transfer log. */
    void clear_log();

    /**
     * @brief Appends a log line.
     * @param text Message.
     * @param kind 0 = info, 1 = success, 2 = error.
     */
    void add_log(const QString& text, int kind = 0);

    /**
     * @brief Parses "ls -l" style output (sftp "ls -la", FTP LIST).
     * @param output Listing.
     * @return Entries without "." and "..".
     */
    static std::vector<remote_entry_t> parse_listing(const QString& output);

    /**
     * @brief Returns the type name shown in the settings ("SFTP", "FTP", "Local or mounted folder").
     * @param type Type.
     * @return Name.
     */
    static QString type_name(e_deploy_type type);

    /**
     * @brief Returns the connection text shown in the Remote Host combo ("sftp://user@host:22").
     * @param server Server.
     * @return Text.
     */
    static QString connection_text(const deploy_server_t& server);

signals:
    /** @brief The server list changed. */
    void servers_changed();

    /**
     * @brief A log line was added.
     * @param entry Entry.
     */
    void log_added(const transfer_log_t& entry);

    /** @brief The log was cleared. */
    void log_cleared();

    /**
     * @brief A transfer finished (Remote Host refreshes).
     * @param server Server name.
     */
    void transfer_finished(const QString& server);

private:
    /** @brief Creates the service and loads the servers. */
    c_deployment_service();

    /**
     * @brief Runs a program.
     * @param program Program.
     * @param args    Arguments.
     * @param input   Data written to stdin.
     * @param handler Receives exit code, stdout and stderr.
     */
    void run(const QString& program, const QStringList& args, const QByteArray& input,
             std::function<void(int, QString, QString)> handler);

    /**
     * @brief Returns the ssh options (port, key, batch mode, timeout).
     * @param server  Server.
     * @param port_flag "-p" for ssh/rsync, "-P" for sftp/scp.
     * @return Options.
     */
    static QStringList ssh_options(const deploy_server_t& server, const QString& port_flag);

    /**
     * @brief Transfers one pair of paths.
     * @param server   Server.
     * @param upload   True for local → remote.
     * @param local    Local path.
     * @param remote   Remote path.
     * @param handler  Receives the number of transferred items and the error text.
     */
    void transfer(const deploy_server_t& server, bool upload, const QString& local, const QString& remote,
                  std::function<void(int, QString)> handler);

    /**
     * @brief Transfers several pairs one after another and logs the result like the reference.
     * @param server Server.
     * @param upload True for uploads.
     * @param pairs  (local, remote) pairs.
     */
    void transfer_all(const deploy_server_t& server, bool upload, std::vector<std::pair<QString, QString>> pairs);

    /** @brief Persists m_servers. */
    void save() const;

    /** @return Path of the project's deployment configuration file. */
    QString config_path() const;

    /**
     * @brief Transfers explicit (local, remote) pairs.
     * @param server Server.
     * @param upload True for uploads.
     * @param pairs  Pairs.
     */
    void transfer_pairs(const deploy_server_t& server, bool upload, std::vector<std::pair<QString, QString>> pairs)
    {
        transfer_all(server, upload, std::move(pairs));
    }

public:
    /**
     * @brief Uploads one local file to an explicit remote path.
     * @param server Server.
     * @param local  Local file.
     * @param remote Remote path.
     */
    void upload_to(const deploy_server_t& server, const QString& local, const QString& remote)
    {
        transfer_pairs(server, true, { { local, remote } });
    }

private:
    std::vector<deploy_server_t> m_servers;                     ///< Servers.
    bool m_auto_upload = false;                                 ///< "Automatic Upload".
    QHash<QString, QStringList> m_excluded;                     ///< Excluded remote paths per server.
    QHash<QString, std::pair<QString, QString>> m_remote_edits; ///< Temp file → (server, remote path).
    std::vector<transfer_log_t> m_log;                          ///< File Transfer log.
    QString m_root;                                             ///< Project root.
};

} // namespace ts_ide
