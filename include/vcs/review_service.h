/**
 * @file vcs/review_service.h
 * @brief Read access to GitHub pull requests and GitLab merge requests through the `gh` and `glab` CLIs.
 */
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace ts_ide
{

/**
 * @brief Code review hosting service.
 */
enum class e_review_host
{
    github, ///< GitHub pull requests through `gh`.
    gitlab  ///< GitLab merge requests through `glab`.
};

/**
 * @brief Account state of the CLI.
 */
enum class e_review_auth
{
    unknown,     ///< Not checked yet.
    cli_missing, ///< The CLI is not installed.
    logged_out,  ///< The CLI is installed but has no account for the host.
    logged_in    ///< The CLI is authenticated.
};

/**
 * @brief Label of a review.
 */
struct review_label_t
{
    QString name;  ///< Label text.
    QString color; ///< Hex colour without '#', may be empty.
};

/**
 * @brief One pull / merge request of the list.
 */
struct review_item_t
{
    int number = 0;                     ///< Pull request number or merge request IID.
    QString title;                      ///< Title.
    QString state;                      ///< "OPEN", "CLOSED" or "MERGED".
    bool draft = false;                 ///< True for drafts.
    QString author;                     ///< Author login.
    QString created;                    ///< ISO 8601 creation time.
    QString head;                       ///< Source branch.
    QString base;                       ///< Target branch.
    QString url;                        ///< Web URL.
    QString body;                       ///< Description (Markdown).
    std::vector<review_label_t> labels; ///< Labels.
};

/**
 * @brief Commit of a review.
 */
struct review_commit_t
{
    QString oid;      ///< Commit hash.
    QString headline; ///< First message line.
    QString author;   ///< Author name.
    QString date;     ///< ISO 8601 date.
};

/**
 * @brief Changed file of a review.
 */
struct review_file_t
{
    QString path;      ///< Repository-relative path.
    int additions = 0; ///< Added lines.
    int deletions = 0; ///< Deleted lines.
};

/**
 * @brief Comment or review of a review.
 */
struct review_comment_t
{
    QString author;  ///< Author login.
    QString body;    ///< Markdown text.
    QString created; ///< ISO 8601 time.
    QString state;   ///< Review state ("APPROVED", "CHANGES_REQUESTED", ...) or empty for plain comments.
};

/**
 * @brief Everything shown by the details page.
 */
struct review_details_t
{
    review_item_t item;                     ///< List data plus description.
    std::vector<review_commit_t> commits;   ///< Commits.
    std::vector<review_file_t> files;       ///< Changed files.
    std::vector<review_comment_t> comments; ///< Comments and reviews, oldest first.
};

/**
 * @brief Runs the review CLIs asynchronously. Only read-only queries run without an explicit user action.
 */
class c_review_service : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the service.
     * @param host   Hosting service.
     * @param parent Owning object.
     */
    explicit c_review_service(e_review_host host, QObject* parent = nullptr);

    /** @return Hosting service. */
    e_review_host host() const { return m_host; }

    /** @return CLI program name ("gh" or "glab"). */
    QString program() const;

    /**
     * @brief Sets the project and detects the repository from its Git remotes.
     * @param root Project root.
     */
    void set_project(const QString& root);

    /** @return Project root. */
    QString project() const { return m_root; }

    /** @return "owner/name" of the detected repository, or empty. */
    QString repository() const { return m_repository; }

    /** @return Host name of the detected remote (e.g. "github.com"), or empty. */
    QString remote_host() const { return m_remote_host; }

    /**
     * @brief Checks the CLI login state.
     * @param handler Receives the state.
     */
    void check_auth(std::function<void(e_review_auth)> handler);

    /**
     * @brief Loads the review list.
     * @param state   "open", "closed", "merged" or "all".
     * @param search  Free search text (may be empty).
     * @param handler Receives the items, or an error text.
     */
    void load_list(const QString& state, const QString& search,
                   std::function<void(std::vector<review_item_t>, QString)> handler);

    /**
     * @brief Loads the details of a review.
     * @param number  Number / IID.
     * @param handler Receives the details, or an error text.
     */
    void load_details(int number, std::function<void(review_details_t, QString)> handler);

    /**
     * @brief Loads the unified diff of a review.
     * @param number  Number / IID.
     * @param handler Receives the diff text, or an error text.
     */
    void load_diff(int number, std::function<void(QString, QString)> handler);

    /**
     * @brief Checks out the review branch locally ("gh pr checkout" / "glab mr checkout").
     * @param number  Number / IID.
     * @param handler Receives the error text (empty on success).
     */
    void checkout(int number, std::function<void(QString)> handler);

    /**
     * @brief Merges the review on the server. Only called after the user confirmed the merge dialog.
     * @param number  Number / IID.
     * @param method        "merge", "squash" or "rebase".
     * @param message       Commit message (empty = server default).
     * @param delete_branch True to delete the source branch after merging.
     * @param handler       Receives the error text (empty on success).
     */
    void merge(int number, const QString& method, const QString& message, bool delete_branch,
               std::function<void(QString)> handler);

    /**
     * @brief Changes the review state on the server, like the reference "Ready for Review" and "Reopen" actions.
     * @param number  Number / IID.
     * @param action  "ready" to mark a draft ready for review, "reopen" to reopen a closed review.
     * @param handler Receives the error text (empty on success).
     */
    void set_state(int number, const QString& action, std::function<void(QString)> handler);

    /**
     * @brief Parses a remote URL into host and "owner/name".
     * @param url        Remote URL (ssh, scp-like or https).
     * @param host       Receives the host name.
     * @param repository Receives "owner/name" (GitLab subgroups are kept).
     * @return True if the URL could be parsed.
     */
    static bool parse_remote(const QString& url, QString* host, QString* repository);

    /**
     * @brief Parses the JSON list output of the CLI.
     * @param host Hosting service.
     * @param json CLI output.
     * @return Items.
     */
    static std::vector<review_item_t> parse_list(e_review_host host, const QByteArray& json);

    /**
     * @brief Parses the JSON details output of `gh pr view --json ...`.
     * @param json CLI output.
     * @return Details.
     */
    static review_details_t parse_github_details(const QByteArray& json);

    /**
     * @brief Splits a unified diff into per-file sections.
     * @param diff Unified diff.
     * @return Pairs of (path, section text) in diff order.
     */
    static std::vector<std::pair<QString, QString>> split_diff(const QString& diff);

private:
    /**
     * @brief Runs the CLI.
     * @param args    Arguments.
     * @param handler Receives exit code, stdout and stderr.
     */
    void run(const QStringList& args, std::function<void(int, QByteArray, QString)> handler);

    /** @return "--repo" arguments for the detected repository (empty if none). */
    QStringList repo_args() const;

    e_review_host m_host;  ///< Hosting service.
    QString m_root;        ///< Project root.
    QString m_repository;  ///< "owner/name".
    QString m_remote_host; ///< Remote host name.
};

} // namespace ts_ide
