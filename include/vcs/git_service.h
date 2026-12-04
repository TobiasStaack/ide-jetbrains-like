/**
 * @file vcs/git_service.h
 * @brief Thin asynchronous wrapper around the git command line client.
 */
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <functional>
#include <vector>

namespace ts_ide
{

/**
 * @brief Kind of change of a file in the working tree / index.
 */
enum class e_change_kind
{
    modified,  ///< Content changed.
    added,     ///< Newly added to the index.
    deleted,   ///< Removed.
    renamed,   ///< Renamed / moved.
    untracked, ///< Not yet tracked by git.
    conflicted ///< Merge conflict.
};

/**
 * @brief State of the repository, like the reference Repository.State.
 */
enum class e_repo_state
{
    normal,         ///< On a branch, no operation in progress.
    detached,       ///< Detached HEAD.
    merging,        ///< A merge is in progress (MERGE_HEAD).
    rebasing,       ///< A rebase is in progress (rebase-merge / rebase-apply).
    cherry_picking, ///< A cherry-pick is in progress (CHERRY_PICK_HEAD), the reference GRAFTING.
    reverting       ///< A revert is in progress (REVERT_HEAD).
};

/**
 * @brief One entry of "git status".
 */
struct git_change_t
{
    QString path;        ///< Path relative to the repository root.
    e_change_kind kind;  ///< Kind of change.
    bool staged = false; ///< True if the change is (partially) staged.
};

/**
 * @brief One commit of "git log".
 */
struct git_commit_t
{
    QString hash;    ///< Abbreviated commit hash.
    QString subject; ///< First line of the commit message.
    QString author;  ///< Author name.
    QString date;    ///< Relative date ("2 hours ago").
    QString refs;    ///< Decorations (branches, tags).
};

/**
 * @brief Runs git commands for one repository and caches status information.
 */
class c_git_service : public QObject
{
    Q_OBJECT

public:
    /// Callback receiving exit code and combined output of a git command.
    using result_handler_t = std::function<void(int exit_code, const QString& output)>;

    /**
     * @brief Creates the service.
     * @param parent QObject parent.
     */
    explicit c_git_service(QObject* parent = nullptr);

    /**
     * @brief Sets the working directory (project root) and refreshes the state.
     * @param root Absolute project directory.
     */
    void set_root(const QString& root);

    /**
     * @brief Returns whether the project directory is inside a git work tree.
     * @return True for git repositories.
     */
    bool is_repository() const;

    /**
     * @brief Returns the currently checked out branch.
     * @return Branch name (empty if not a repository).
     */
    QString current_branch() const;

    /** @return Repository root (project directory). */
    QString root() const { return m_root; }

    /**
     * @brief Returns the cached working tree changes.
     * @return Changes from the last refresh.
     */
    const std::vector<git_change_t>& changes() const;

    /**
     * @brief Returns the ignored paths (directories end with '/'), relative to the root.
     * @return Ignored paths, as reported by "git status --ignored".
     */
    const QStringList& ignored() const;

    /**
     * @brief Returns the operation in progress, read from the git directory on every refresh.
     * @return The repository state.
     */
    e_repo_state repo_state() const { return m_state; }

    /**
     * @brief Returns whether the repository has no commits yet (the reference Repository.isFresh()).
     * @return True for a fresh repository.
     */
    bool is_fresh() const { return m_fresh; }

    /**
     * @brief Returns the configured remotes.
     * @return Remote names from the repository configuration.
     */
    const QStringList& remotes() const { return m_remotes; }

    /**
     * @brief Returns whether a local branch has a tracking (upstream) branch configured.
     * @param branch Local branch name.
     * @return True if "branch.<name>.merge" is set.
     */
    bool has_upstream(const QString& branch) const { return m_upstreams.contains(branch); }

    /**
     * @brief Returns whether there are unmerged (conflicted) paths.
     * @return True with conflicts.
     */
    bool has_conflicts() const;

    /**
     * @brief Returns whether there are changes of tracked files (what the reference rollback works on).
     * @return True if any change is not an untracked file.
     */
    bool has_tracked_changes() const;

    /**
     * @brief Returns whether a fetch started by fetch() is still running.
     * @return True while fetching.
     */
    bool is_fetch_running() const { return m_fetching; }

    /**
     * @brief Returns whether a commit started by commit() is still running.
     * @return True while committing.
     */
    bool is_commit_running() const { return m_committing; }

    /**
     * @brief Re-reads branch and status asynchronously; emits state_changed() afterwards.
     */
    void refresh();

    /**
     * @brief Runs an arbitrary git command asynchronously.
     * @param args    Arguments after "git".
     * @param handler Optional completion callback.
     * @param log     True to echo the command and its output to the console log.
     */
    void run(const QStringList& args, result_handler_t handler = {}, bool log = true);

    /**
     * @brief Runs a git command asynchronously with additional environment variables (e.g. GIT_SEQUENCE_EDITOR).
     * @param args    Arguments after "git".
     * @param env     Additional environment variables.
     * @param handler Optional completion callback.
     * @param log     True to echo the command and its output to the console log.
     */
    void run_with_env(const QStringList& args, const QHash<QString, QString>& env, result_handler_t handler = {},
                      bool log = true);

    /**
     * @brief Initialises a new repository in the project root.
     */
    void init();

    /**
     * @brief Stages the given files and commits them.
     * @param files   Paths relative to the repository root.
     * @param message Commit message.
     * @param amend   True to amend the previous commit.
     * @param push    True to push after a successful commit.
     * @param extra   Additional "git commit" options (e.g. "--signoff", "--no-verify", "--author=...").
     */
    void commit(const QStringList& files, const QString& message, bool amend, bool push, const QStringList& extra = {});

    /** @brief Pushes the current branch (sets upstream if missing). */
    void push();
    /** @brief Pulls (rebase) the current branch. */
    void pull();
    /** @brief Fetches all remotes. */
    void fetch();

    /**
     * @brief Checks out an existing branch.
     * @param branch Branch name.
     */
    void checkout(const QString& branch);

    /**
     * @brief Creates and checks out a new branch.
     * @param branch New branch name.
     */
    void create_branch(const QString& branch);

    /**
     * @brief Discards working tree changes of the given files.
     * @param files Paths relative to the repository root.
     */
    void rollback(const QStringList& files);

    /**
     * @brief Lists local and remote branches.
     * @param handler Receives local and remote branch names.
     */
    void list_branches(std::function<void(const QStringList& local, const QStringList& remote)> handler);

    /**
     * @brief Reads the commit log.
     * @param handler Receives the commits (newest first).
     * @param limit   Maximum number of commits.
     */
    void log(std::function<void(const std::vector<git_commit_t>&)> handler, int limit = 300);

    /**
     * @brief Returns the diff of a file against HEAD.
     * @param file    Path relative to the repository root.
     * @param handler Receives the unified diff text.
     */
    void diff(const QString& file, std::function<void(const QString&)> handler);

    /**
     * @brief Reads the committed (HEAD) content of a file synchronously.
     * @param file Absolute path of the file.
     * @param text Receives the content at HEAD.
     * @return True if the file exists at HEAD.
     */
    bool head_text(const QString& file, QString& text) const;

    /**
     * @brief Returns whether a file lies in the repository and is tracked (neither untracked nor ignored).
     * @param file Absolute path of the file.
     * @return True for a tracked file.
     */
    bool is_tracked(const QString& file) const;

    /**
     * @brief Returns whether a file or any file below a directory has uncommitted changes (untracked files do not
     *        count, like the reference's change list).
     * @param path Absolute path of a file or directory.
     * @return True if there are changes.
     */
    bool has_changes(const QString& path) const;

    /**
     * @brief Clones a repository (static helper usable without a project).
     * @param url       Repository URL.
     * @param directory Target directory.
     * @param parent    Object that owns the process.
     * @param handler   Completion callback.
     */
    static void clone(const QString& url, const QString& directory, QObject* parent, result_handler_t handler);

signals:
    /// Emitted after branch / status information was refreshed.
    void state_changed();
    /**
     * @brief Emitted with console output (commands and their results).
     * @param text Text to append to the Git console.
     */
    void console_output(const QString& text);
    /**
     * @brief Emitted with a short user notification (success / failure of an operation).
     * @param text Notification text.
     * @param error True if the operation failed.
     */
    void notification(const QString& text, bool error);

private:
    QString m_root;                      ///< Project root.
    QString m_branch;                    ///< Current branch.
    bool m_repository = false;           ///< Inside a work tree.
    QStringList m_ignored;               ///< Ignored paths (IntelliJ shows them orange).
    std::vector<git_change_t> m_changes; ///< Cached status.
    QString m_git_dir;                   ///< Absolute git directory of the work tree (empty until resolved).
    QString m_common_dir;                ///< Absolute common git directory (holds the configuration).
    e_repo_state m_state = e_repo_state::normal; ///< Operation in progress.
    bool m_fresh = false;                        ///< No commits yet.
    QStringList m_remotes;                       ///< Configured remotes.
    QSet<QString> m_upstreams;                   ///< Local branches with a configured upstream.
    bool m_fetching = false;                     ///< fetch() is running.
    bool m_committing = false;                   ///< commit() is running.

    /**
     * @brief Reads the repository state, remotes and upstreams from the git directory.
     */
    void read_git_dir();
};

} // namespace ts_ide
