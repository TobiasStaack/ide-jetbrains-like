/**
 * @file vcs/review_view.h
 * @brief "Pull Requests" (GitHub) and "Merge Requests" (GitLab) tool window content.
 */
#pragma once

#include "vcs/review_service.h"

#include <QWidget>

class QLabel;
class QTabBar;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QTextBrowser;
class QTreeWidget;
class QVBoxLayout;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief Login state, review list with search and filters, and review details.
 */
class c_review_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param host   Hosting service.
     * @param parent Owning widget.
     */
    explicit c_review_view(e_review_host host, QWidget* parent = nullptr);

    /**
     * @brief Sets the project and detects its repository.
     * @param root Project root.
     */
    void set_project(const QString& root);

    /** @brief Re-checks the login state and reloads the list. */
    void refresh();

    /**
     * @brief Shows items without running the CLI (offscreen rendering and tests).
     * @param repository "owner/name" shown in texts.
     * @param items      Items.
     */
    void show_items(const QString& repository, const std::vector<review_item_t>& items);

    /**
     * @brief Shows details without running the CLI (offscreen rendering and tests).
     * @param details Details.
     */
    void show_details(const review_details_t& details);

    /** @brief Shows the login empty state (also used when the CLI is missing). */
    void show_login();

    /** @return Content tab bar for the tool window header (list tab plus one closable tab per open review). */
    QTabBar* tab_bar() const { return m_tabs; }

    /** @return Service (repository detection, CLI access). */
    c_review_service* service() const { return m_service; }

signals:
    /**
     * @brief Asks the IDE to run an interactive command in the Terminal tool window.
     * @param command Program and arguments.
     * @param title   Terminal tab title.
     */
    void terminal_requested(const QStringList& command, const QString& title);

    /**
     * @brief Reports a status message for the Notifications tool window.
     * @param text  Message.
     * @param error True for errors.
     */
    void notify(const QString& text, bool error);

private:
    /** @brief Builds the login page. */
    QWidget* build_login();

    /** @brief Builds the list page. */
    QWidget* build_list();

    /** @brief Reloads the list with the current search and state filter. */
    void reload_list();

    /** @brief Fills the list widget from m_items. */
    void fill_list();

    /**
     * @brief Opens the details of a review in its own content tab (reuses an open tab).
     * @param number Number / IID.
     */
    void open_details(int number);

    /**
     * @brief Returns the details page of a review, creating its content tab if needed.
     * @param item Review.
     * @return Page.
     */
    class c_review_details_page* details_page(const review_item_t& item);

    /**
     * @brief Shows the diff of a file of a details page.
     * @param page Details page.
     * @param path Repository-relative path.
     */
    void show_file_diff(class c_review_details_page* page, const QString& path);

    /**
     * @brief Shows the reference merge dialog and merges the review.
     * @param item   Review.
     * @param method "merge", "squash" or "rebase".
     */
    void merge_review(const review_item_t& item, const QString& method);

    /** @brief Shows the stack page of the current content tab. */
    void sync_tab();

    /** @return Noun of the host ("pull request" / "merge request"). */
    QString noun() const;

    c_review_service* m_service = nullptr;    ///< CLI access.
    QStackedWidget* m_stack = nullptr;        ///< Login / list / details pages.
    QTabBar* m_tabs = nullptr;                ///< Content tabs (list, then one per review).
    QLabel* m_login_repo = nullptr;           ///< Repository line of the login page.
    QLabel* m_login_hint = nullptr;           ///< CLI hint of the login page.
    QLineEdit* m_search = nullptr;            ///< List search field.
    c_flat_button* m_filter = nullptr;        ///< Quick filter button.
    QListWidget* m_list = nullptr;            ///< Review list.
    bool m_logged_in = false;                 ///< False while the login page is shown.
    QString m_state = QStringLiteral("open"); ///< State filter ("open", "closed", "merged", "all").
    QString m_empty_text;                     ///< Empty text of the list.
    bool m_filtered = false;                  ///< True while a search or non-default filter is active.
    std::vector<review_item_t> m_items;       ///< Loaded items.
    int m_generation = 0;                     ///< Discards stale list results.
};

} // namespace ts_ide
