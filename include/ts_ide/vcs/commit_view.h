/**
 * @file ts_ide/vcs/commit_view.h
 * @brief "Commit" tool window content: changed files, commit message, commit / push actions.
 */
#pragma once

#include <QWidget>

class QCheckBox;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_git_service;

/**
 * @brief Shows a unified diff in a coloured, modal viewer.
 * @param parent Parent widget.
 * @param title  Window title (usually the file name).
 * @param diff   Unified diff text.
 */
void show_diff_dialog(QWidget* parent, const QString& title, const QString& diff);

/**
 * @brief Commit panel mirroring IntelliJ's non-modal commit tool window.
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
     * @brief Shows the diff of the selected file.
     */
    void show_selected_diff();

    /**
     * @brief Discards the changes of all checked files (after confirmation).
     */
    void rollback_checked();

signals:
    /**
     * @brief Double click on a file that should be opened in the editor.
     * @param path Absolute path.
     */
    void open_file_requested(const QString& path);

private:
    /**
     * @brief Collects the repository-relative paths of all checked files.
     * @return Checked paths.
     */
    QStringList checked_files() const;

    /**
     * @brief Performs the commit.
     * @param push True to push afterwards.
     */
    void do_commit(bool push);

    c_git_service* m_git;                 ///< Git service.
    QStackedWidget* m_stack = nullptr;    ///< Page 0 = no repository, 1 = changes.
    QTreeWidget* m_tree = nullptr;        ///< Change list.
    QPlainTextEdit* m_message = nullptr;  ///< Commit message.
    QCheckBox* m_amend = nullptr;         ///< Amend toggle.
    QPushButton* m_commit = nullptr;      ///< "Commit" button.
    QPushButton* m_commit_push = nullptr; ///< "Commit and Push…" button.
};

} // namespace ts_ide
