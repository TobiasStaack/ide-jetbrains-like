/**
 * @file widgets/status_bar.h
 * @brief Bottom status bar: navigation breadcrumb, messages and caret / file information.
 */
#pragma once

#include <QWidget>

class QHBoxLayout;
class QLabel;
class QTimer;

namespace ts_ide
{

/**
 * @brief Status bar mimicking IntelliJ's ("ts-ide › src › file.h … 13:1  LF  UTF-8  4 spaces").
 */
class c_status_bar : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the status bar.
     * @param parent Owning widget.
     */
    explicit c_status_bar(QWidget* parent = nullptr);

    /**
     * @brief Shows the breadcrumb for a file inside a project.
     * @param project_root Project root (may be empty).
     * @param file_path    Active file (empty = only the project).
     */
    void set_location(const QString& project_root, const QString& file_path);

    /**
     * @brief Updates the caret position label.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void set_caret(int line, int column);

    /**
     * @brief Shows or hides the file-specific widgets (caret, encoding, …).
     * @param visible True while an editor is active.
     * @param language Language name of the active file.
     */
    void set_file_info_visible(bool visible, const QString& language = QString());

    /**
     * @brief Shows a transient message next to the breadcrumb.
     * @param text    Message.
     * @param timeout Milliseconds until it disappears (0 = permanent until replaced).
     */
    void show_message(const QString& text, int timeout = 5000);

    /**
     * @brief Shows the current git branch.
     * @param branch Branch name (empty hides the label).
     */
    void set_branch(const QString& branch);

signals:
    /**
     * @brief A breadcrumb segment was clicked.
     * @param path Absolute path of the segment.
     */
    void breadcrumb_clicked(const QString& path);

    /** @brief The branch label was clicked. */
    void branch_clicked();

    /** @brief The caret label was clicked ("Go to Line"). */
    void caret_clicked();

private:
    QHBoxLayout* m_crumbs = nullptr;   ///< Breadcrumb layout.
    QLabel* m_message = nullptr;       ///< Transient message.
    QLabel* m_caret = nullptr;         ///< "13:1".
    QLabel* m_line_sep = nullptr;      ///< "LF".
    QLabel* m_encoding = nullptr;      ///< "UTF-8".
    QLabel* m_indent = nullptr;        ///< "4 spaces".
    QLabel* m_lock = nullptr;      ///< Read/write padlock.
    QLabel* m_language = nullptr;      ///< Language name.
    QLabel* m_branch = nullptr;        ///< Git branch.
    QLabel* m_tidy = nullptr;          ///< TS IDE's ".clang-tidy" widget (C/C++ files only).
    QString m_root;                    ///< Project root of the shown file.
    QString m_file;                    ///< Shown file.

    /** @brief Shows the Clang-Tidy popup above the widget. */
    void show_tidy_menu();
    QTimer* m_message_timer = nullptr; ///< Clears the message.
};

} // namespace ts_ide
