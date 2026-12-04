/**
 * @file vcs/git_log_view.h
 * @brief "Git" bottom tool window content: the Log tab (branches, commit graph, changes, details) and the console.
 */
#pragma once

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>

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
class c_flat_button;
class c_git_service;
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
 * @brief One edge segment of the commit graph inside a row.
 *
 * Coordinates are lane indices horizontally and fractions of the row height vertically (0 = top, 0.5 = node centre,
 * 1 = bottom).
 */
struct log_graph_edge_t
{
    float from_lane;  ///< Lane at the start.
    float from_y;     ///< Vertical start (0, 0.5 or 1).
    float to_lane;    ///< Lane at the end.
    float to_y;       ///< Vertical end.
    int color_id = 0; ///< Colour of the branch fragment.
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
    QVector<log_ref_t> refs;         ///< References pointing at the commit.
    int node_lane = 0;               ///< Lane of the commit node.
    int node_color = 0;              ///< Colour of the commit node.
    int lane_count = 1;              ///< Number of lanes the row uses.
    QVector<log_graph_edge_t> edges; ///< Graph edges of the row.
    bool current_branch = false;     ///< Whether the commit is reachable from HEAD.
    bool head = false;               ///< Whether the commit is HEAD.
};

/**
 * @brief Shows the reference Log tab of the Git tool window (branches panel, filters, commit graph, changed files and
 *        commit details) and the Console tab with every executed git command.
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
     * @brief Loads the next part of the history when the table is scrolled near its end.
     * @param watched Object the event was sent to.
     * @param event   Event.
     * @return Always false.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Builds the vertical branches toolbar and the branches tree panel. */
    QWidget* build_branches_panel();
    /** @brief Builds the filter toolbar and the commit table. */
    QWidget* build_log_panel();
    /** @brief Builds the changed files tree and the commit details panel. */
    QWidget* build_changes_panel();

    /**
     * @brief Returns the arguments of "git log" for the current filters (without paging options).
     * @return Arguments after "git".
     */
    QStringList log_arguments() const;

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

    /** @brief Loads the changed files and details of the selected commits. */
    void update_selection_details();

    /**
     * @brief Fills the changes tree from "git diff --name-status" output.
     * @param output Raw output.
     */
    void show_changes(const QString& output);

    /**
     * @brief Shows the side-by-side diff of one changed file.
     * @param item Item of the changes tree.
     */
    void open_change_diff(QTreeWidgetItem* item);

    /** @brief Updates the captions of the filter buttons. */
    void update_filter_buttons();

    /**
     * @brief Selects the first commit whose hash or references match the text.
     * @param text Hash prefix, branch or tag name.
     */
    void go_to_ref(const QString& text);

    /**
     * @brief Shows or hides the branches panel.
     * @param visible True to expand the panel.
     */
    void set_branches_visible(bool visible);

    c_git_service* m_git;                ///< Git service.
    QStackedWidget* m_stack = nullptr;   ///< Log / console pages.
    c_console_view* m_console = nullptr; ///< Git console.

    QSplitter* m_main_splitter = nullptr;       ///< Branches panel | log.
    QWidget* m_branches_panel = nullptr;        ///< Branches tree with its search field.
    QWidget* m_branches_stripe = nullptr;       ///< Collapsed "Branches" stripe.
    c_action_toolbar* m_branches_bar = nullptr; ///< Vertical branches toolbar.
    QTreeWidget* m_branches = nullptr;          ///< Branches tree.
    QLineEdit* m_branch_search = nullptr;       ///< Branches search field.

    QLineEdit* m_filter = nullptr;                   ///< "Text or hash" filter.
    c_action_button* m_regex = nullptr;              ///< Regex toggle inside the filter field.
    c_action_button* m_match_case = nullptr;         ///< Match case toggle inside the filter field.
    c_flat_button* m_branch_filter_button = nullptr; ///< "Branch" filter.
    c_flat_button* m_user_filter_button = nullptr;   ///< "User" filter.
    c_flat_button* m_date_filter_button = nullptr;   ///< "Date" filter.
    c_flat_button* m_path_filter_button = nullptr;   ///< "Paths" filter.
    QTableView* m_table = nullptr;                   ///< Commit table.
    c_log_table_model* m_model = nullptr;            ///< Commit table model.
    QLabel* m_empty = nullptr;                       ///< "No commits matching filters" text.

    QTreeWidget* m_changes = nullptr;      ///< Changed files of the selection.
    QTextBrowser* m_details = nullptr;     ///< Commit details.
    QSplitter* m_right_splitter = nullptr; ///< Changes | details.

    QString m_branch_filter;          ///< Selected branch (empty = all).
    QString m_user_filter;            ///< Selected author (empty = all).
    int m_date_filter = 0;            ///< Days of the date filter (0 = all).
    QString m_path_filter;            ///< Selected path (empty = all).
    bool m_show_hash = false;         ///< Shows the Hash column.
    bool m_show_author = true;        ///< Shows the Author column.
    bool m_show_date = true;          ///< Shows the Date column.
    bool m_group_by_directory = true; ///< Groups changed files by directory.

    int m_generation = 0;          ///< Incremented per reload; stale results are dropped.
    int m_loaded = 0;              ///< Number of commits read so far.
    bool m_loading = false;        ///< A page is being read.
    bool m_complete = false;       ///< The whole history has been read.
    int m_detail_generation = 0;   ///< Incremented per selection; stale details are dropped.
    QString m_head_hash;           ///< Full hash of HEAD.
    QStringList m_authors;         ///< Authors seen in the loaded history.
    QStringList m_local_branches;  ///< Local branch names.
    QStringList m_remote_branches; ///< Remote branch names.
};

} // namespace ts_ide
