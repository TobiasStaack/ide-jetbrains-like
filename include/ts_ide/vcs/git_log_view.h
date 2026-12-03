/**
 * @file ts_ide/vcs/git_log_view.h
 * @brief "Git" bottom tool window content: commit log and git console.
 */
#pragma once

#include <QWidget>

class QStackedWidget;
class QTreeWidget;
class QLineEdit;

namespace ts_ide
{

class c_console_view;
class c_git_service;

/**
 * @brief Shows "git log --all" with refs and a console with every executed git command.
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
     * @brief Reloads the commit list.
     */
    void reload();

private:
    c_git_service* m_git;                ///< Git service.
    QStackedWidget* m_stack = nullptr;   ///< Log / console pages.
    QTreeWidget* m_log = nullptr;        ///< Commit list.
    QLineEdit* m_filter = nullptr;       ///< Text filter for the log.
    c_console_view* m_console = nullptr; ///< Git console.
};

} // namespace ts_ide
