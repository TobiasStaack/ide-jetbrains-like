/**
 * @file vcs/commit_view.h
 * @brief "Commit" tool window content: changed files, commit message, commit / push actions.
 */
#pragma once

#include <QStringList>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_git_service;
class c_flat_button;

/**
 * @brief Shows a unified diff in a coloured, modal viewer.
 * @param parent Parent widget.
 * @param title  Window title (usually the file name).
 * @param diff   Unified diff text.
 */
void show_diff_dialog(QWidget* parent, const QString& title, const QString& diff);

/**
 * @brief Commit panel mirroring the reference non-modal commit tool window.
 *
 * Layout of the reference (ChangesViewManager + ChangesViewCommitPanel): a horizontal "ChangesViewToolbar.Shared"
 * toolbar above the changes tree, a splitter, then the commit panel with the "ChangesView.CommitToolbar" row (Amend
 * check box, Commit Message History), the message editor and the commit actions row (Commit, Commit and Push…,
 * Show Commit Options gear on the right).
 */
class c_commit_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the panel.
     * @param git    Git service of the project.
     * @param parent Owning widget.
     */
    c_commit_view(c_git_service* git, QWidget* parent = nullptr);

    /**
     * @brief Rebuilds the change list from the git service.
     */
    void reload();

    /**
     * @brief Puts a message into the commit message field and focuses it (the reference Fixup… / Squash Into…).
     * @param message Commit message.
     */
    void set_commit_message(const QString& message);

    /**
     * @brief Shows the diff of the selected file.
     */
    void show_selected_diff();

    /**
     * @brief Discards the changes of the selected (or else the checked) files after confirmation.
     */
    void rollback_checked();

signals:
    /**
     * @brief Request to open a file in the editor (Jump to Source).
     * @param path Absolute path.
     */
    void open_file_requested(const QString& path);

protected:
    /**
     * @brief Hides the secondary commit button when the panel is too narrow for both buttons.
     * @param event Resize event.
     */
    void resizeEvent(QResizeEvent* event) override;

private:
    /**
     * @brief Collects the repository-relative paths of all checked files.
     * @return Checked paths.
     */
    QStringList checked_files() const;

    /**
     * @brief Collects the repository-relative paths of the selected files (directory nodes include their files).
     * @return Selected paths.
     */
    QStringList selected_files() const;

    /**
     * @brief Performs the commit.
     * @param push True to push afterwards.
     */
    void do_commit(bool push);

    /**
     * @brief Shows the "Group By" / "Show" view options menu below the eye button.
     */
    void show_view_options();

    /**
     * @brief Shows the commit options popup above the gear button.
     */
    void show_commit_options();

    /**
     * @brief Shows the commit message history popup below the history button.
     */
    void show_message_history();

    /**
     * @brief Shows an error in the status row above the commit buttons (empty text hides it).
     * @param text Error text.
     */
    void set_status(const QString& text);

    /**
     * @brief Opens the selected file in the editor.
     */
    void jump_to_source();

    /**
     * @brief Applies the reference update() rules to the toolbar and the commit actions.
     */
    void update_action_states();

    /**
     * @brief Shows the reference ChangesViewPopupMenu for the file tree.
     * @param pos Position in viewport coordinates.
     */
    void show_tree_menu(const QPoint& pos);

    c_git_service* m_git;                    ///< Git service.
    QStackedWidget* m_stack = nullptr;       ///< Page 0 = no repository, 1 = changes.
    QSplitter* m_splitter = nullptr;         ///< Splitter between the tree and the commit panel.
    QTreeWidget* m_tree = nullptr;           ///< Change list.
    QPlainTextEdit* m_message = nullptr;     ///< Commit message.
    QCheckBox* m_amend = nullptr;            ///< "Amend" toggle (Vcs.ToggleAmendCommitMode).
    QLabel* m_status = nullptr;              ///< Commit status / error text.
    QPushButton* m_commit = nullptr;         ///< "Commit" button (default).
    QPushButton* m_commit_push = nullptr;    ///< "Commit and Push…" button.
    c_flat_button* m_options = nullptr;      ///< Gear button (ChangesView.ShowCommitOptions).
    c_flat_button* m_view_options = nullptr; ///< Eye button (ChangesView.ViewOptions).
    c_flat_button* m_history = nullptr;      ///< Commit Message History button.
    c_flat_button* m_rollback = nullptr;     ///< Rollback toolbar button (ChangesView.Revert).
    c_flat_button* m_diff = nullptr;         ///< Show Diff toolbar button (ChangesView.Diff).
    c_flat_button* m_expand = nullptr;       ///< Expand All toolbar button.
    c_flat_button* m_collapse = nullptr;     ///< Collapse All toolbar button.
    bool m_group_directory = false;          ///< "Group By › Directory" is on.
    bool m_show_ignored = false;             ///< "Show › Ignored Files" is on.
    QStringList m_recent_messages;           ///< Messages committed in this session (newest first).
    QString m_author;                        ///< Commit options: author override (empty = default).
    bool m_sign_off = false;                 ///< Commit options: "Sign-off commit".
    bool m_run_hooks = true;                 ///< Commit options: "Run Git hooks".
};

} // namespace ts_ide
