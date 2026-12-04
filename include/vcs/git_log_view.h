/**
 * @file vcs/git_log_view.h
 * @brief "Git" bottom tool window content: the Log tab (branches, commit graph, changes, details) and the console.
 */
#pragma once

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>

#include "vcs/git_log_graph.h"

class QItemSelection;
class QLabel;
class QLineEdit;
class QModelIndex;
class QSplitter;
class QStackedWidget;
class QTableView;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_action_button;
class c_action_toolbar;
class c_console_view;
class c_diff_viewer;
class c_flat_button;
class c_git_service;
class c_git_operations;
class c_log_table_model;

/**
 * @brief Kind of a reference shown as a label in the log and in the branches tree.
 */
enum class e_log_ref_kind
{
    head,   ///< The symbolic HEAD (current branch or detached HEAD).
    local,  ///< Local branch.
    remote, ///< Remote-tracking branch.
    tag     ///< Tag.
};

/**
 * @brief One reference pointing at a commit.
 */
struct log_ref_t
{
    QString name;        ///< Short name ("master", "origin/master", "v1.0", "HEAD").
    e_log_ref_kind kind; ///< Kind of reference.
};

/**
 * @brief One row of the log: commit metadata and its part of the graph.
 */
struct log_commit_t
{
    QString hash;                    ///< Full commit hash.
    QStringList parents;             ///< Full parent hashes.
    QString subject;                 ///< First line of the message.
    QString author;                  ///< Author name.
    QString email;                   ///< Author e-mail.
    qint64 time = 0;                 ///< Author time (seconds since the epoch).
    qint64 commit_time = 0;          ///< Commit time (seconds since the epoch).
    QVector<log_ref_t> refs;         ///< References pointing at the commit.
    int node_lane = 0;               ///< Position of the commit node.
    int node_color = 0;              ///< Colour id of the commit node.
    float max_index = 0;             ///< Rightmost graph position of the row.
    std::vector<log_print_element_t> elements; ///< Graph print elements of the row.
    bool current_branch = false;               ///< Whether the commit is reachable from HEAD.
    bool head = false;                         ///< Whether the commit is HEAD.
};

/**
 * @brief Shows the reference Log tab of the Git tool window (branches panel, filters, commit graph, changed files,
 *        commit details and diff preview) and the Console tab with every executed git command.
 */
class c_git_log_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param git    Git service.
     * @param parent Owning widget.
     */
    c_git_log_view(c_git_service* git, QWidget* parent = nullptr);

    /**
     * @brief Switches between the Log (0) and Console (1) page.
     * @param page Page index.
     */
    void show_page(int page);

    /**
     * @brief Reloads branches and the first part of the history.
     */
    void reload();

protected:
    /**
     * @brief Tracks the hovered row, resizes columns at the invisible header and places the inline filter buttons.
     * @param watched Object the event was sent to.
     * @param event   Event.
     * @return True if the event was consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    /**
     * @brief Requests the commit tool window with a prepared message (the reference Fixup… and Squash Into…).
     * @param message Commit message.
     */
    void commit_message_requested(const QString& message);

private:
    /** @brief Builds the vertical branches toolbar and the branches tree panel. */
    QWidget* build_branches_panel();
    /** @brief Builds the filter toolbar and the commit table. */
    QWidget* build_log_panel();
    /** @brief Builds the changed files tree and the commit details panel. */
    QWidget* build_changes_panel();
    /** @brief Builds the Console page (console toolbar and console). */
    QWidget* build_console_page();

    /** @brief Reads the persisted Log settings of the project. */
    void load_settings();
    /** @brief Writes the persisted Log settings of the project. */
    void save_settings() const;

    /**
     * @brief Returns the arguments of "git log" for the current filters (without paging options).
     * @return Arguments after "git".
     */
    QStringList log_arguments() const;

    /** @brief Returns whether a filter other than the branch filter hides commits of the history. */
    bool is_filtered() const;

    /** @brief Starts loading the history from the beginning. */
    void reload_log();
    /** @brief Loads the next page of commits if more are available. */
    void load_more();

    /**
     * @brief Parses one page of "git log" output and appends it to the table.
     * @param output Raw output.
     */
    void append_commits(const QString& output);

    /** @brief Reads the branches with their tracking state and fills the branches tree. */
    void reload_branches();
    /** @brief Fills the branches tree from the last read references. */
    void fill_branches();

    /**
     * @brief Shows the context menu of the branches tree.
     * @param pos Viewport position.
     */
    void show_branch_menu(const QPoint& pos);

    /**
     * @brief Shows the context menu of the commit table.
     * @param pos Viewport position.
     */
    void show_commit_menu(const QPoint& pos);

    /** @brief Shows the View Options popup of the log toolbar (Vcs.Log.PresentationSettings). */
    void show_view_options();

    /**
     * @brief Shows the popup of one filter (Branch, User, Date or Paths).
     * @param kind 0 = Branch, 1 = User, 2 = Date, 3 = Paths.
     */
    void show_filter_popup(int kind);

    /**
     * @brief Applies a new value of a multi-value filter and records it as recent.
     * @param kind   0 = Branch, 1 = User, 3 = Paths.
     * @param values New values (empty = all).
     */
    void set_filter_values(int kind, const QStringList& values);

    /** @brief Loads the changed files and details of the selected commits. */
    void update_selection_details();

    /** @brief Renders the details of the selected commit from the cached data. */
    void render_details();

    /**
     * @brief Fills the changes tree from "git diff --name-status" output.
     * @param output Raw output.
     */
    void show_changes(const QString& output);

    /**
     * @brief Loads both revisions of a changed file.
     * @param item    Item of the changes tree.
     * @param handler Receives the title, the left and right titles and texts.
     */
    void load_change_texts(
        QTreeWidgetItem* item,
        std::function<void(const QString&, const QString&, const QString&, const QString&, const QString&)> handler);

    /**
     * @brief Shows the side-by-side diff of one changed file in a dialog.
     * @param item Item of the changes tree.
     */
    void open_change_diff(QTreeWidgetItem* item);

    /** @brief Shows the selected changed file in the diff preview pane. */
    void update_diff_preview();

    /** @brief Places the diff preview pane according to the layout options. */
    void update_layout();

    /** @brief Updates the captions and clear buttons of the filter buttons. */
    void update_filter_buttons();

    /**
     * @brief Selects the first commit whose hash or references match the text.
     * @param text Hash prefix, branch or tag name.
     * @return True if a commit was found.
     */
    bool go_to_ref(const QString& text);

    /**
     * @brief Shows or hides the branches panel.
     * @param visible True to expand the panel.
     */
    void set_branches_visible(bool visible);

    /**
     * @brief Returns the selected rows in table order.
     * @return Rows.
     */
    QList<int> selected_rows() const;

    /**
     * @brief Returns the reference name of the selected branches tree item.
     * @return Branch, remote branch or tag name (empty for groups).
     */
    QString selected_branch() const;

    /**
     * @brief Runs a git command that changes the repository and refreshes afterwards.
     * @param args Arguments after "git".
     */
    void run_and_refresh(const QStringList& args);

    c_git_service* m_git;                ///< Git service.
    c_git_operations* m_operations;      ///< Dialog driven operations (rebase editing, protected branches).
    QStackedWidget* m_stack = nullptr;   ///< Log / console pages.
    c_console_view* m_console = nullptr; ///< Git console.
    bool m_console_scroll = true;        ///< Console scrolls to the end on new output.

    QSplitter* m_main_splitter = nullptr;       ///< Branches panel | log.
    QSplitter* m_frame = nullptr;               ///< Table | changes (the reference changes browser splitter).
    QSplitter* m_preview_splitter = nullptr;    ///< Frame | diff preview (the reference FrameDiffPreview).
    QWidget* m_branches_panel = nullptr;        ///< Branches tree with its search field.
    QWidget* m_branches_stripe = nullptr;       ///< Collapsed "Branches" stripe.
    QWidget* m_branches_line = nullptr;         ///< Line right of the branches toolbar.
    c_action_toolbar* m_branches_bar = nullptr; ///< Vertical branches toolbar.
    c_action_button* m_mine_button = nullptr;   ///< "Show My Branches" toggle.
    QTreeWidget* m_branches = nullptr;          ///< Branches tree.
    QLineEdit* m_branch_search = nullptr;       ///< Branches search field.

    QLineEdit* m_filter = nullptr;           ///< "Text or hash" filter.
    c_action_button* m_regex = nullptr;      ///< Regex toggle inside the filter field.
    c_action_button* m_match_case = nullptr; ///< Match case toggle inside the filter field.
    c_flat_button* m_filter_buttons[4] = {}; ///< Branch, User, Date and Paths filter buttons.
    c_action_button* m_filter_clear[4] = {}; ///< Clear buttons of the filters.
    QTableView* m_table = nullptr;           ///< Commit table.
    c_log_table_model* m_model = nullptr;    ///< Commit table model.
    QLabel* m_empty = nullptr;               ///< "No commits matching filters" text.
    int m_resize_column = -1;                ///< Column being resized at the invisible header (-1 = none).
    int m_resize_start_x = 0;                ///< Mouse x when the resize started.
    int m_resize_start_width = 0;            ///< Column width when the resize started.

    QWidget* m_changes_panel = nullptr;    ///< Changes toolbar and tree.
    QTreeWidget* m_changes = nullptr;      ///< Changed files of the selection.
    QTextBrowser* m_details = nullptr;     ///< Commit details.
    QSplitter* m_right_splitter = nullptr; ///< Changes | details.
    c_diff_viewer* m_preview = nullptr;    ///< Diff preview pane.
    QString m_details_hash;                ///< Commit shown in the details.
    QString m_details_raw;                 ///< "git show" output of the commit shown in the details.
    QStringList m_details_branches;        ///< Branches containing the commit shown in the details.
    bool m_details_all_branches = false;   ///< "Show all" of the containing branches was clicked.

    QStringList m_branch_filter;    ///< Selected branches (empty = all).
    QStringList m_user_filter;      ///< Selected authors ("*" = me; empty = all).
    QDate m_date_after;             ///< Date filter: since (invalid = open).
    QDate m_date_before;            ///< Date filter: until (invalid = open).
    QStringList m_path_filter;      ///< Selected paths relative to the root (empty = all).
    QList<QStringList> m_recent[4]; ///< Recently used values of the multi-value filters.

    bool m_show_hash = false;             ///< Shows the Hash column.
    bool m_show_author = true;            ///< Shows the Author column.
    bool m_show_date = true;              ///< Shows the Date column.
    bool m_compact_refs = true;           ///< Compact References View.
    bool m_tag_names = false;             ///< Tag Names.
    bool m_long_edges = false;            ///< Long Edges.
    bool m_commit_date = false;           ///< Commit Timestamp.
    bool m_labels_left = false;           ///< References on the Left.
    bool m_highlight_mine = true;         ///< Highlight: My Commits.
    bool m_highlight_merges = true;       ///< Highlight: Merge Commits.
    bool m_highlight_current = true;      ///< Highlight: Current Branch.
    bool m_show_details = true;           ///< Layout: Show Details.
    bool m_diff_preview = false;          ///< Layout: Show Diff Preview.
    bool m_diff_preview_right = true;     ///< Diff preview on the right (otherwise at the bottom).
    bool m_group_by_directory = true;     ///< Groups changed files by directory.
    bool m_branches_visible = true;       ///< Branches panel expanded.
    bool m_branches_by_directory = true;  ///< Branches pane: Group by Directory.
    bool m_show_tags = true;              ///< Branches pane: Show Tags.
    bool m_filter_on_selection = false;   ///< Branches pane: Update Branch Filter on single click.
    bool m_navigate_on_selection = false; ///< Branches pane: Navigate Log to Branch Head on single click.
    bool m_show_my_branches = false;      ///< Branches pane: Show My Branches.
    QStringList m_favorites;              ///< Favorite branches.
    QStringList m_not_favorites;          ///< Default favorites the user unmarked.

    int m_generation = 0;          ///< Incremented per reload; stale results are dropped.
    int m_loaded = 0;              ///< Number of commits read so far.
    bool m_loading = false;        ///< A page is being read.
    bool m_complete = false;       ///< The whole history has been read.
    int m_detail_generation = 0;   ///< Incremented per selection; stale details are dropped.
    QString m_head_hash;           ///< Full hash of HEAD.
    QString m_me_name;             ///< user.name of the repository.
    QString m_me_email;            ///< user.email of the repository.
    QStringList m_authors;         ///< Authors seen in the loaded history.
    QHash<QString, QStringList> m_full_parents; ///< Parents of the whole history (filtered logs only).
    QString m_refs_output;                      ///< Last "git for-each-ref" output.
    QSet<QString> m_my_branches;                ///< Branches whose head commit is authored by the current user.
    QStringList m_local_branches;  ///< Local branch names.
    QStringList m_remote_branches; ///< Remote branch names.
    QStringList m_tags;            ///< Tag names.
};

} // namespace ts_ide
