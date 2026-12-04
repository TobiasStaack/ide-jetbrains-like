/**
 * @file vcs/git_dialogs.h
 * @brief The reference Git dialogs: Pull, Merge and Rebase with the "Modify options" chips, New Tag, Reset Head,
 *        Stash, Unstash and the interactive rebase editor.
 */
#pragma once

#include <QDialog>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTextBrowser;
class QVBoxLayout;

namespace ts_ide
{

/**
 * @brief One entry of a "Modify options" popup (the reference OptionInfo).
 */
struct git_option_t
{
    QString id;                   ///< Identifier (the flag for flag options).
    QString flag;                 ///< Flag shown on the chip and greyed in the popup ("--rebase").
    QString description;          ///< Description shown in the popup.
    bool separator_above = false; ///< Popup separator above the entry.
    bool chip = true;             ///< Whether a selected option is shown as a chip.
};

/**
 * @brief Base of the new-UI Git operation dialogs (GitPullDialog, GitMergeDialog, GitRebaseDialog): a command row,
 *        the selected options as removable chips and a "Modify options" drop-down link in the south panel.
 */
class c_git_options_dialog : public QDialog
{
    Q_OBJECT

public:
    /** @return The selected option ids. */
    const QSet<QString>& selected_options() const { return m_selected; }

    /**
     * @brief Returns whether an option is selected.
     * @param id Option id.
     * @return True if selected.
     */
    bool is_selected(const QString& id) const { return m_selected.contains(id); }

    /**
     * @brief Returns the selected flags in the order of the option list.
     * @return Flags of the selected chip options.
     */
    QStringList selected_flags() const;

    /**
     * @brief Toggles an option like a click in the popup.
     * @param id Option id.
     */
    void toggle_option(const QString& id);

protected:
    /**
     * @brief Creates the dialog frame.
     * @param title       Window title.
     * @param ok_text     Text of the OK button.
     * @param popup_title Title of the options popup.
     * @param options     All options in popup order.
     * @param parent      Parent widget.
     */
    c_git_options_dialog(const QString& title, const QString& ok_text, const QString& popup_title,
                         std::vector<git_option_t> options, QWidget* parent);

    /**
     * @brief Returns whether an option can be chosen with the current selection (the reference isOptionSuitable).
     * @param id Option id.
     * @return True if selectable.
     */
    virtual bool is_option_enabled(const QString& id) const;

    /**
     * @brief Called after the selection changed; dialogs update their fields here.
     */
    virtual void options_changed() {}

    /**
     * @brief Adds a command row (CmdLabel and flat combo boxes joined into one outlined field).
     * @return Layout of the row's segments.
     */
    QHBoxLayout* add_command_row();

    /**
     * @brief Creates the "git xxx" command label segment.
     * @param text  Command text.
     * @param width Minimum width.
     * @return Label widget.
     */
    QWidget* make_cmd_label(const QString& text, int width);

    /**
     * @brief Creates an editable flat combo box segment with a placeholder.
     * @param placeholder Placeholder text.
     * @param min_width   Minimum width.
     * @param editable    True for ComboBoxWithAutoCompletion fields.
     * @return Combo box.
     */
    QComboBox* make_flat_combo(const QString& placeholder, int min_width, bool editable = true);

    QVBoxLayout* m_center = nullptr; ///< Center panel layout (command rows, chips, extra panels).
    QPushButton* m_ok = nullptr;     ///< OK button.

private:
    /**
     * @brief Rebuilds the chips of the selected options.
     */
    void rerender_chips();

    /**
     * @brief Shows the options popup above the "Modify options" link.
     */
    void show_options_popup();

    std::vector<git_option_t> m_options; ///< All options.
    QSet<QString> m_selected;            ///< Selected option ids.
    QString m_popup_title;               ///< Popup title.
    QWidget* m_chips = nullptr;          ///< Chip panel (GitOptionsPanel).
    QPushButton* m_modify = nullptr;     ///< "Modify options" drop-down link.
};

/**
 * @brief The reference GitPullDialog ("Pull to <branch>").
 */
class c_git_pull_dialog : public c_git_options_dialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root    Repository root.
     * @param branch  Current branch.
     * @param remotes Configured remotes.
     * @param parent  Parent widget.
     */
    c_git_pull_dialog(const QString& root, const QString& branch, const QStringList& remotes, QWidget* parent);

    /** @return The git arguments of the pull. */
    QStringList arguments() const;

protected:
    bool is_option_enabled(const QString& id) const override;

private:
    /**
     * @brief Fills the branch field with the branches of the selected remote.
     */
    void update_branches();

    QString m_root;                  ///< Repository root.
    QString m_branch;                ///< Current branch.
    QComboBox* m_remote = nullptr;   ///< Remote field.
    QComboBox* m_branches = nullptr; ///< Branch field.
};

/**
 * @brief The reference GitMergeDialog ("Merge into <branch>").
 */
class c_git_merge_dialog : public c_git_options_dialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root   Repository root.
     * @param branch Current branch.
     * @param parent Parent widget.
     */
    c_git_merge_dialog(const QString& root, const QString& branch, QWidget* parent);

    /** @return The git arguments of the merge. */
    QStringList arguments() const;

protected:
    bool is_option_enabled(const QString& id) const override;
    void options_changed() override;

private:
    QComboBox* m_branch = nullptr;       ///< Branch field.
    QWidget* m_message_panel = nullptr;  ///< Commit message panel (shown for -m).
    QPlainTextEdit* m_message = nullptr; ///< Commit message.
};

/**
 * @brief The reference GitRebaseDialog.
 */
class c_git_rebase_dialog : public c_git_options_dialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root   Repository root.
     * @param branch Current branch.
     * @param parent Parent widget.
     */
    c_git_rebase_dialog(const QString& root, const QString& branch, QWidget* parent);

    /** @return The git arguments of the rebase (without -i handling of the editor). */
    QStringList arguments() const;

    /** @return Whether --interactive was chosen. */
    bool interactive() const { return is_selected(QStringLiteral("--interactive")); }

    /** @return The upstream (or old base) field text. */
    QString upstream() const;

protected:
    bool is_option_enabled(const QString& id) const override;
    void options_changed() override;

private:
    /**
     * @brief Enables OK only with an upstream (or --root) and a new base for --onto.
     */
    void update_ok();

    QComboBox* m_upstream = nullptr; ///< Upstream / old base field.
    QComboBox* m_onto = nullptr;     ///< New base field (--onto).
    QWidget* m_onto_label = nullptr; ///< "--onto" command label.
    QComboBox* m_branch = nullptr;   ///< Source branch field (switch branch).
    QHBoxLayout* m_top_row = nullptr;    ///< First command row.
    QHBoxLayout* m_bottom_row = nullptr; ///< Second command row (old base and branch with --onto).
};

/**
 * @brief The reference GitTagDialog ("Tag").
 */
class c_git_tag_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root     Repository root.
     * @param branch   Current branch.
     * @param revision Commit field value (empty = HEAD).
     * @param parent   Parent widget.
     */
    c_git_tag_dialog(const QString& root, const QString& branch, const QString& revision, QWidget* parent);

    /** @return The git arguments of the tag command. */
    QStringList arguments() const;

private:
    /**
     * @brief Validates the tag name (exists, invalid) like the reference doValidate().
     */
    void validate();

    QString m_root;                      ///< Repository root.
    QStringList m_existing;              ///< Existing tags.
    QLineEdit* m_name = nullptr;         ///< Tag name.
    QCheckBox* m_force = nullptr;        ///< Force.
    QLineEdit* m_commit = nullptr;       ///< Commit.
    QPlainTextEdit* m_message = nullptr; ///< Message.
    QLabel* m_error = nullptr;           ///< Validation message.
    QPushButton* m_ok = nullptr;         ///< "Create Tag".
};

/**
 * @brief The reference GitResetDialog ("Reset Head").
 */
class c_git_reset_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root   Repository root.
     * @param branch Current branch.
     * @param parent Parent widget.
     */
    c_git_reset_dialog(const QString& root, const QString& branch, QWidget* parent);

    /** @return The git arguments of the reset. */
    QStringList arguments() const;

private:
    QComboBox* m_type = nullptr;   ///< Reset type.
    QLineEdit* m_commit = nullptr; ///< To commit.
};

/**
 * @brief The reference GitStashDialog ("Stash").
 */
class c_git_stash_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root   Repository root.
     * @param branch Current branch.
     * @param parent Parent widget.
     */
    c_git_stash_dialog(const QString& root, const QString& branch, QWidget* parent);

    /** @return The git arguments of the stash. */
    QStringList arguments() const;

private:
    QLineEdit* m_message = nullptr;    ///< Message.
    QCheckBox* m_keep_index = nullptr; ///< Keep index.
    QCheckBox* m_untracked = nullptr;  ///< Include untracked.
};

/**
 * @brief The reference GitUnstashDialog ("Unstash Changes").
 */
class c_git_unstash_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root   Repository root.
     * @param branch Current branch.
     * @param parent Parent widget.
     */
    c_git_unstash_dialog(const QString& root, const QString& branch, QWidget* parent);

    /** @return The git arguments of the chosen unstash, or empty. */
    QStringList arguments() const;

private:
    /**
     * @brief Reloads the stash list.
     */
    void reload();

    /**
     * @brief Applies the reference updateDialogState(): buttons, OK text and enabled states.
     */
    void update_state();

    QString m_root;                   ///< Repository root.
    QListWidget* m_list = nullptr;    ///< Stashes.
    QPushButton* m_view = nullptr;    ///< View.
    QPushButton* m_drop = nullptr;    ///< Drop.
    QPushButton* m_clear = nullptr;   ///< Clear.
    QCheckBox* m_pop = nullptr;       ///< Pop stash.
    QCheckBox* m_reinstate = nullptr; ///< Reinstate index.
    QLineEdit* m_branch = nullptr;    ///< As new branch.
    QPushButton* m_ok = nullptr;      ///< Apply / Pop / Branch.
};

/**
 * @brief One commit of the interactive rebase editor.
 */
struct git_rebase_row_t
{
    QString action;  ///< "pick", "edit", "reword", "squash", "fixup" or "drop".
    QString hash;    ///< Full hash.
    QString subject; ///< Subject.
    QString author;  ///< Author.
    QString message; ///< New message for reword (empty = unchanged).
};

/**
 * @brief The reference GitInteractiveRebaseDialog ("Rebasing Commits").
 */
class c_git_interactive_rebase_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param root Repository root.
     * @param rows Commits, oldest first.
     * @param parent Parent widget.
     */
    c_git_interactive_rebase_dialog(const QString& root, std::vector<git_rebase_row_t> rows, QWidget* parent);

    /** @return The edited plan, oldest first. */
    std::vector<git_rebase_row_t> plan() const { return m_rows; }

    /**
     * @brief Sets the action of the selected rows (the reference ChangeEntryStateSimpleAction).
     * @param action Action name.
     */
    void set_action(const QString& action);

    /**
     * @brief Moves the selected row (the reference MoveTableItemRunnable).
     * @param delta -1 up, +1 down.
     */
    void move_selected(int delta);

    /**
     * @brief Selects a row.
     * @param row Row index (newest first, like the table).
     */
    void select_row(int row);

    void reject() override;

private:
    /**
     * @brief Re-renders the table and the button states.
     */
    void render();

    /**
     * @brief Shows the details of the selected commit.
     */
    void show_details();

    /** @return The row index into m_rows of the selected table row, or -1. */
    int selected_index() const;

    QString m_root;                          ///< Repository root.
    std::vector<git_rebase_row_t> m_rows;    ///< Plan, oldest first.
    std::vector<git_rebase_row_t> m_initial; ///< Initial plan for Reset.
    QTableWidget* m_table = nullptr;         ///< Commits table.
    QTextBrowser* m_details = nullptr;       ///< Commit details.
    QLabel* m_reset = nullptr;               ///< "Reset" link.
    QPushButton* m_ok = nullptr;             ///< "Start Rebasing".
    std::vector<QPushButton*> m_actions;     ///< Toolbar buttons that need a selection.
};

} // namespace ts_ide
