/**
 * @file vcs/git_operations.h
 * @brief Dialog driven Git operations of the reference (Pull, Merge, New Tag, Reset HEAD, Stash, Unstash, the VCS
 *        Operations popup and the commit editing rebases of the log).
 */
#pragma once

#include <QObject>
#include <QPoint>
#include <QStringList>
#include <functional>
#include <vector>

class QWidget;

namespace ts_ide
{

class c_git_service;

/**
 * @brief One line of an interactive rebase plan.
 */
struct rebase_entry_t
{
    QString action;  ///< "pick", "reword", "edit", "squash", "fixup" or "drop".
    QString hash;    ///< Full commit hash.
    QString subject; ///< Commit subject shown in the editor.
    QString author;  ///< Author name.
    QString message; ///< New full message for "reword" (and for the result of a squash); empty keeps it.
};

/**
 * @brief Runs the reference Git dialogs and flows on top of c_git_service.
 */
class c_git_operations : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the operations helper.
     * @param git    Git service.
     * @param parent Widget used as dialog parent (also the QObject parent).
     */
    c_git_operations(c_git_service* git, QWidget* parent);

    /**
     * @brief Shows the reference "Pull to <branch>" dialog (GitPullDialog) and pulls.
     */
    void pull();

    /**
     * @brief Shows the reference "Merge into <branch>" dialog (GitMergeDialog) and merges.
     */
    void merge();

    /**
     * @brief Shows the reference "Create New Tag" dialog (GitTagDialog).
     * @param revision Commit to tag (empty = HEAD).
     */
    void new_tag(const QString& revision = {});

    /**
     * @brief Shows the reference "Reset Head" dialog (GitResetDialog) and resets.
     */
    void reset_head();

    /**
     * @brief Shows the reference GitRebaseDialog and rebases (interactively through the rebase editor).
     */
    void rebase();

    /**
     * @brief Shows the reference "Stash" dialog (GitStashDialog) and creates a stash.
     */
    void stash();

    /**
     * @brief Shows the reference "Unstash Changes" dialog (GitUnstashDialog).
     */
    void unstash();

    /**
     * @brief Shows the reference VCS Operations quick list popup (Vcs.QuickListPopupAction, Alt+`).
     * @param global_pos Screen position.
     * @param dispatch   Receives the action id of the chosen entry.
     * @param enabled    Returns whether an action id is currently enabled.
     */
    void show_operations_popup(const QPoint& global_pos, const std::function<void(const QString&)>& dispatch,
                               const std::function<bool(const QString&)>& enabled);

    /**
     * @brief Opens the interactive rebase editor (GitInteractiveRebaseDialog) for the commits from @p hash to HEAD.
     * @param hash Oldest commit to edit.
     */
    void interactive_rebase(const QString& hash);

    /**
     * @brief Drops commits through a rebase (GitDropAction).
     * @param hashes Commits to drop.
     */
    void drop_commits(const QStringList& hashes);

    /**
     * @brief Squashes commits through a rebase after asking for the message (GitSquashAction).
     * @param hashes Commits to squash (at least two).
     */
    void squash_commits(const QStringList& hashes);

    /**
     * @brief Edits the message of a commit; HEAD is amended, older commits are reworded through a rebase.
     * @param hash Commit to reword.
     */
    void reword(const QString& hash);

    /**
     * @brief Returns the first protected remote branch that contains a commit (the reference
     *        GitProtectedBranchesKt.findProtectedRemoteBranch with the patterns of Settings › Version Control › Git).
     * @param hash Commit hash.
     * @return Remote branch name, or empty if no protected branch contains the commit.
     */
    QString protected_branch_containing(const QString& hash) const;

    /**
     * @brief Runs a rebase of HEAD onto the parent of the oldest planned commit with a scripted plan.
     * @param base    Commit hash the plan starts after (empty = root).
     * @param entries Plan, oldest commit first.
     */
    void run_rebase(const QString& base, const std::vector<rebase_entry_t>& entries);

private:
    /**
     * @brief Loads the commits from @p oldest to HEAD and calls @p handler with the rebase base and the plan.
     * @param oldest  Oldest commit of the plan.
     * @param handler Receives the base (empty = root), the plan (oldest first) or an error text.
     */
    void load_plan(
        const QString& oldest,
        std::function<void(const QString& base, std::vector<rebase_entry_t> plan, const QString& error)> handler);

    /**
     * @brief Shows an error notification of the git service.
     * @param text Error text.
     */
    void report(const QString& text);

    c_git_service* m_git; ///< Git service.
    QWidget* m_parent;    ///< Dialog parent.
};

} // namespace ts_ide
