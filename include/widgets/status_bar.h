/**
 * @file widgets/status_bar.h
 * @brief Bottom status bar: navigation breadcrumb, messages and caret / file information.
 */
#pragma once

#include <QPointer>
#include <QWidget>

class QLabel;
class QTimer;
class QToolButton;

namespace ts_ide
{

class c_code_editor;
class c_nav_bar;
class c_progress_bar;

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
     * @brief Shows the line separator, encoding and indent of an editor and follows their changes.
     * @param editor Active editor (null hides nothing by itself; see set_file_info_visible()).
     */
    void set_editor(c_code_editor* editor);

    /**
     * @brief Shows a transient message next to the breadcrumb.
     * @param text    Message.
     * @param timeout Milliseconds until it disappears (0 = permanent until replaced).
     */
    void show_message(const QString& text, int timeout = 5000);

    /**
     * @brief Shows the progress of a background task (the reference's InlineProgressIndicator in the status bar).
     * @param title    Task title, shown while the task has no text.
     * @param text     Progress text (ProgressIndicator.setText).
     * @param fraction Done part between 0 and 1, or a negative value for the indeterminate bar.
     */
    void show_progress(const QString& title, const QString& text, double fraction = -1.0);

    /** @brief Removes the background task progress. */
    void hide_progress();

    /**
     * @brief Shows the current git branch.
     * @param branch Branch name (empty hides the label).
     */
    void set_branch(const QString& branch);

signals:
    /**
     * @brief A navigation bar item was activated (file: open it, directory: reveal it in the project view).
     * @param path Absolute path of the item.
     */
    void breadcrumb_clicked(const QString& path);

    /** @brief The stop button of the background task progress was clicked. */
    void progress_cancel_requested();

    /** @brief The branch label was clicked. */
    void branch_clicked();

    /** @brief The caret label was clicked ("Go to Line"). */
    void caret_clicked();

    /**
     * @brief The read-only widget changed the writable flag of the shown file.
     * @param path      File whose permissions changed.
     * @param read_only True if the file is now read-only.
     */
    void read_only_changed(const QString& path, bool read_only);

    /**
     * @brief A widget popup asked to open a Settings page ("Configure Indents for ...", "File Encodings Settings").
     * @param page Page path such as "Editor|Code Style|C/C++".
     */
    void settings_page_requested(const QString& page);

    /** @brief "Enable / Disable Indents Detection" changed the option; open editors must detect again. */
    void indent_detection_changed();

protected:
    /**
     * @brief Swaps the stop button icon on hover (Process.StopSmallHovered).
     * @param watched Watched object.
     * @param event   Event.
     * @return False; the event is not consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QWidget* m_progress = nullptr;            ///< Background task progress (InlineProgressIndicator).
    QLabel* m_progress_text = nullptr;        ///< Progress text.
    c_progress_bar* m_progress_bar = nullptr; ///< 104 px progress bar.
    QToolButton* m_progress_stop = nullptr;   ///< Stop button.
    c_nav_bar* m_nav = nullptr;       ///< Navigation bar (breadcrumbs).
    QLabel* m_message = nullptr;      ///< Transient message.
    QLabel* m_caret = nullptr;        ///< "13:1".
    QLabel* m_line_sep = nullptr;     ///< "LF".
    QLabel* m_encoding = nullptr;     ///< "UTF-8".
    QLabel* m_indent = nullptr;       ///< "4 spaces".
    QLabel* m_lock = nullptr;         ///< Read/write padlock (the reference "ReadOnlyAttribute" widget).
    QLabel* m_service = nullptr;      ///< Language service widget (the reference "LanguageServiceStatusBarWidget").
    QLabel* m_language = nullptr;     ///< Language name.
    QString m_language_name;          ///< Language name of the shown file ("C/C++").
    QPointer<c_code_editor> m_editor; ///< Editor whose format the widgets show.
    QLabel* m_branch = nullptr;       ///< Git branch.
    QLabel* m_tidy = nullptr;         ///< TS IDE's ".clang-tidy" widget (C/C++ files only).
    QString m_root;                   ///< Project root of the shown file.
    QString m_file;                   ///< Shown file.

    QTimer* m_message_timer = nullptr; ///< Clears the message.
    bool m_file_visible = false;       ///< True while the file-specific widgets are shown.

    /** @brief Shows the Clang-Tidy popup above the widget. */
    void show_tidy_menu();

    /** @brief Refreshes the padlock icon and tooltip from the shown file's writable flag. */
    void update_lock();

    /** @brief Toggles the writable flag of the shown file (the reference ToggleReadOnlyAttribute action). */
    void toggle_read_only();

    /** @brief Refreshes the language service widget for the shown file. */
    void update_service();

    /** @brief Shows the language service popup above the widget. */
    void show_service_menu();

    /** @brief Refreshes the line separator, encoding and indent widgets from the editor. */
    void update_format();

    /** @brief Shows the "Line Separator" popup (the reference ChangeLineSeparators group). */
    void show_line_separator_popup();

    /** @brief Shows the "File Encoding" popup (the reference ChangeFileEncodingAction with EncodingPanelActions). */
    void show_encoding_popup();

    /** @brief Shows the indent popup (the reference CodeStyleStatusBarWidget). */
    void show_indent_popup();

    /**
     * @brief Changes the encoding of the editor's file, asking Reload or Convert unless both are safe.
     * @param encoding Chosen encoding.
     */
    void choose_encoding(const QString& encoding);
};

} // namespace ts_ide
