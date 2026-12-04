/**
 * @file editor/code_editor.h
 * @brief Source code editor with line-number gutter, caret-line highlight and editing helpers.
 */
#pragma once

#include "editor/code_formatter.h"

#include <QHash>
#include <QPlainTextEdit>

class QLabel;

#include <functional>
#include <vector>

class QMimeData;
class QTimer;

namespace ts_ide
{

/**
 * @brief A diagnostic (error / warning) shown as a wavy underline, as reported by a language server.
 */
struct diagnostic_t
{
    int line = 0;       ///< 0-based start line.
    int column = 0;     ///< 0-based start column (UTF-16 code units, as in LSP).
    int end_line = 0;   ///< 0-based end line.
    int end_column = 0; ///< 0-based end column.
    int severity = 1;   ///< 1 error, 2 warning, 3 information, 4 hint (LSP DiagnosticSeverity).
    QString message;    ///< Text.
    QString source;     ///< Producer ("clang", "pyright" …).
};

/**
 * @brief A text replacement (LSP TextEdit).
 */
struct text_edit_t
{
    int line = 0;       ///< 0-based start line.
    int column = 0;     ///< 0-based start column.
    int end_line = 0;   ///< 0-based end line.
    int end_column = 0; ///< 0-based end column.
    QString text;       ///< Replacement text.
};

class c_syntax_highlighter;

/**
 * @brief QPlainTextEdit specialisation that behaves like IntelliJ's editor component.
 */
class c_code_editor : public QPlainTextEdit
{
    Q_OBJECT

public:
    /**
     * @brief Creates an editor.
     * @param parent Owning widget.
     */
    explicit c_code_editor(QWidget* parent = nullptr);

    /**
     * @brief Safety of an encoding change (the reference EncodingUtil.Magic8).
     */
    enum class e_encoding_safety
    {
        absolutely,         ///< Nothing changes, neither the text nor the bytes on disk.
        well_if_you_insist, ///< The change is lossless but changes the text or the bytes on disk.
        no_way              ///< The change loses or garbles characters.
    };

    /**
     * @brief Loads a file from disk.
     *
     * Detects the encoding (a BOM wins, otherwise @p encoding, otherwise the encoding the file was loaded with,
     * otherwise UTF-8) and the line separator (the first one in the file), and stores the text with "\n" lines.
     * @param path     Absolute file path.
     * @param encoding Encoding to load the file in (empty = detect).
     * @return True on success.
     */
    bool load_file(const QString& path, const QString& encoding = QString());

    /**
     * @brief Returns the line separator the file is saved with.
     * @return "\n", "\r\n" or "\r".
     */
    QString line_separator() const;

    /**
     * @brief Changes the line separator and saves the file with it (the reference ConvertTo*LineSeparators actions).
     * @param separator "\n", "\r\n" or "\r".
     */
    void set_line_separator(const QString& separator);

    /**
     * @brief Returns the encoding the file is loaded and saved in.
     * @return Encoding name such as "UTF-8".
     */
    QString encoding() const;

    /**
     * @brief Tells whether the file starts with a byte order mark.
     * @return True if a BOM is written on save.
     */
    bool has_bom() const;

    /**
     * @brief Adds or removes the byte order mark and saves the file (the reference AddBom / RemoveBom actions).
     * @param bom True to write a BOM.
     */
    void set_bom(bool bom);

    /**
     * @brief Checks whether reloading the file from disk in another encoding is safe (EncodingUtil.isSafeToReloadIn).
     * @param encoding Encoding name.
     * @return Safety.
     */
    e_encoding_safety safe_to_reload_in(const QString& encoding) const;

    /**
     * @brief Checks whether saving the text in another encoding is safe (EncodingUtil.isSafeToConvertTo).
     * @param encoding Encoding name.
     * @return Safety.
     */
    e_encoding_safety safe_to_convert_to(const QString& encoding) const;

    /**
     * @brief Reloads the file from disk in another encoding, discarding unsaved changes.
     * @param encoding Encoding name.
     * @return True on success.
     */
    bool reload_in_encoding(const QString& encoding);

    /**
     * @brief Keeps the text and saves the file in another encoding.
     * @param encoding Encoding name.
     * @return True on success.
     */
    bool convert_to_encoding(const QString& encoding);

    /**
     * @brief Returns the effective indent of this editor (detected or from the code style).
     * @return True if indenting with tab characters.
     */
    bool indent_uses_tabs() const;

    /**
     * @brief Returns the effective indent size of this editor.
     * @return Number of columns of one indent step.
     */
    int indent_size() const;

    /**
     * @brief Tells whether the effective indent was detected from the file and differs from the code style.
     * @return True if detected (the reference "Detected" hint).
     */
    bool indent_detected() const;

    /**
     * @brief Tells whether detected indents were rejected for this file and can be applied again.
     * @return True if discarded options are stored.
     */
    bool indent_discarded() const;

    /**
     * @brief Returns the discarded detected indent as status bar text ("2 spaces", "Tab").
     * @return Text (empty if nothing was discarded).
     */
    QString discarded_indent_info() const;

    /**
     * @brief Returns one indent step as text.
     * @return Spaces or a tab.
     */
    QString indent_unit() const;

    /**
     * @brief Detects the indent from the text if "Detect and use existing file indents" is enabled.
     */
    void detect_indent();

    /**
     * @brief Uses the code style indent for this file (the reference "Indent New Lines with ..." action).
     */
    void reject_detected_indent();

    /**
     * @brief Uses the discarded detected indent again (the reference "Indent New Lines with ... detected" action).
     */
    void apply_discarded_indent();

    /**
     * @brief Reindents the file with the code style indent and stops using the detected one.
     */
    void reindent_with_code_style();

    /**
     * @brief Writes the current text back to disk.
     * @return True on success (or if the document is unmodified).
     */
    bool save();

    /**
     * @brief Returns the absolute path of the edited file.
     * @return File path (empty for untitled buffers).
     */
    QString file_path() const;

    /**
     * @brief Assigns a path to an untitled buffer (used by "Save As").
     * @param path New absolute path.
     */
    void set_file_path(const QString& path);

    /**
     * @brief Shows the document of another editor, so both views edit the same buffer (editor splits).
     * @param other Editor that keeps its document and highlighter.
     */
    void share_document(const c_code_editor* other);

    /**
     * @brief Width the line-number gutter needs for the current line count.
     * @return Width in pixels.
     */
    int gutter_width() const;

    /**
     * @brief Applies IntelliJ's line height (22 px for 13 px JetBrains Mono, i.e. line spacing 1.2 + leading)
     *        to every block. New blocks inherit the format of the block they are split from.
     */
    void apply_line_height();

    /**
     * @brief Paints the gutter; called by the gutter child widget.
     * @param event Paint event of the gutter.
     */
    void paint_gutter(QPaintEvent* event);

    /**
     * @brief Handles a click in the gutter (run markers).
     * @param y Y position in gutter coordinates.
     */
    void gutter_clicked(int y);

    /**
     * @brief Returns the line of the run marker that was clicked last.
     * @return 0-based line, or -1.
     */
    int run_marker_line() const { return m_run_marker_line; }

    /**
     * @brief Returns whether a line is a program entry point (main function, __main__ guard, shebang).
     * @param block_number 0-based line.
     * @return True if a run marker is shown on that line.
     */
    bool is_entry_point(int block_number) const;

    /**
     * @brief Applies Settings › Editor options (font, line height, whitespace, caret, soft wrap, tab width).
     */
    void apply_options();

    /**
     * @brief Shows or hides line numbers.
     * @param visible True to show the gutter numbers.
     */
    void set_line_numbers_visible(bool visible);

    /**
     * @brief Changes the font size by a delta (zoom).
     * @param delta Pixel delta; 0 resets to the default size.
     */
    void zoom(int delta);

    /** @brief Toggles a "//" comment on every selected line. */
    void toggle_line_comment();
    /** @brief Wraps the selection in a block comment or removes it. */
    void toggle_block_comment();
    /** @brief Duplicates the current line or the selection. */
    void duplicate_line_or_selection();
    /**
     * @brief Moves the selected lines up or down by one line.
     * @param down True to move down, false to move up.
     */
    void move_lines(bool down);
    /** @brief Toggles the case of the selection (lower ↔ upper). */
    void toggle_case();
    /** @brief Joins the current line with the next one. */
    void join_lines();
    /**
     * @brief Sorts or reverses the selected lines.
     * @param reverse True to reverse instead of sort.
     */
    void sort_lines(bool reverse);
    /**
     * @brief Indents or unindents the selected lines by four spaces.
     * @param indent True to indent, false to unindent.
     */
    void indent_lines(bool indent);
    /**
     * @brief Reformats the whole file with the language's formatter (undoable, keeps the caret line).
     * @return Formatter result (tool used, error).
     */
    format_result_t reformat();
    /**
     * @brief Reformats the file with the options of the Reformat File dialog (one undoable step, keeps the caret
     *        line).
     * @param request       Line ranges and options.
     * @param changed_lines Receives the number of changed lines (may be null).
     * @return Formatter result (tools used, error).
     */
    format_result_t reformat(const format_request_t& request, int* changed_lines = nullptr);
    /**
     * @brief Replaces the text with a formatter result in one undoable step, keeping the caret line.
     *
     * Nothing changes if the document no longer holds the text that was formatted.
     * @param original  Text the formatter received.
     * @param formatted Formatter output.
     * @return Number of changed lines.
     */
    int apply_formatted_text(const QString& original, const QString& formatted);
    /**
     * @brief Returns the lines touched by the selection (a selection ending at a line start excludes that line).
     * @return Range, or an empty vector without a selection.
     */
    std::vector<line_range_t> selected_lines() const;
    /**
     * @brief Shows an information hint below the caret (or at the bottom of the visible area when the caret is
     *        scrolled out), hidden by any key, text change or scrolling, like the reference's editor hints.
     * @param html    Rich text; its links call on_link.
     * @param on_link Called when a link is clicked.
     */
    void show_information_hint(const QString& html, const std::function<void()>& on_link);
    /** @brief Hides the information hint. */
    void hide_information_hint();
    /** @brief Expands the selection to the current word, then the line, then everything. */
    void extend_selection();
    /**
     * @brief Moves the caret to a line / column.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void go_to(int line, int column);

    /**
     * @brief Shows diagnostics as wavy underlines (errors red, warnings yellow) with tooltips.
     * @param diagnostics Diagnostics of this file.
     */
    void set_diagnostics(const std::vector<diagnostic_t>& diagnostics);

    /**
     * @brief Shows line coverage as stripes in the gutter (the reference coverage line markers).
     * @param lines 0-based line → 0 (not covered), 1 (partially covered) or 2 (fully covered); empty clears.
     */
    void set_coverage(const QHash<int, int>& lines);

    /** @return Highlighted usages (document positions start, end), shown as error stripe marks. */
    const QList<QPair<int, int>>& usage_highlights() const;

    /** @return Diagnostics currently shown. */
    const std::vector<diagnostic_t>& diagnostics() const;

    /**
     * @brief Returns the caret position in LSP coordinates.
     * @param line   Receives the 0-based line.
     * @param column Receives the 0-based UTF-16 column.
     */
    void caret_position(int& line, int& column) const;

    /**
     * @brief Converts an LSP position to a document position.
     * @param line   0-based line.
     * @param column 0-based column.
     * @return Character position in the document (clamped).
     */
    int document_position(int line, int column) const;

    /**
     * @brief Applies text edits as one undo step (edits are applied from the end so ranges stay valid).
     * @param edits Edits in LSP coordinates.
     */
    void apply_text_edits(std::vector<text_edit_t> edits);

    /**
     * @brief Returns the identifier under / before the caret.
     * @param start Receives the document position where the word starts.
     * @return Word (may be empty).
     */
    QString word_before_caret(int* start = nullptr) const;

    /**
     * @brief Returns the identifier at a document position.
     * @param position Document position.
     * @return Word (may be empty).
     */
    QString word_at(int position) const;

    /** @brief Re-applies caret-line, diagnostic and other overlays. */
    void refresh_overlays();

    /**
     * @brief Additional highlighted ranges (e.g. usages of the symbol under the caret).
     * @param ranges Document positions (start, end).
     */
    void set_usage_highlights(const QList<QPair<int, int>>& ranges);

signals:
    /**
     * @brief Emitted when the caret moves.
     * @param line   1-based caret line.
     * @param column 1-based caret column.
     */
    void caret_moved(int line, int column);

    /**
     * @brief Emitted on right click so the owner can show the shared context menu.
     * @param global_pos Global mouse position.
     */
    void context_menu_requested(const QPoint& global_pos);

    /**
     * @brief The ▶ run marker in the gutter was clicked.
     * @param global_pos Global position (for the "Run / Edit" popup).
     */
    void run_marker_clicked(const QPoint& global_pos);

    /**
     * @brief The mouse rested over the text (quick documentation on hover).
     * @param line       0-based line.
     * @param column     0-based column.
     * @param global_pos Mouse position.
     */
    void hover_requested(int line, int column, const QPoint& global_pos);

    /**
     * @brief Ctrl+click on the text (go to declaration).
     * @param line   0-based line.
     * @param column 0-based column.
     */
    void ctrl_clicked(int line, int column);

    /**
     * @brief Text was typed (drives automatic completion popup).
     * @param text Typed characters.
     */
    void typed(const QString& text);

    /** @brief The inspection widget was clicked (opens the Problems tool window). */
    void inspection_clicked();

    /** @brief The action link of the editor banner ("Fix...") was clicked. */
    void banner_action_clicked();

    /** @brief The line separator, encoding, BOM or effective indent changed. */
    void file_format_changed();

public:
    /**
     * @brief Shows a notification banner above the text (the reference yellow "This file does not belong..." bar).
     * @param text   Message (empty hides the banner).
     * @param action Link text on the right (e.g. "Fix..."); empty = none.
     */
    void set_banner(const QString& text, const QString& action = QString());

    /** @return Height of the visible banner (0 when hidden). */
    int banner_height() const;

protected:
    /**
     * @brief Keeps the gutter geometry in sync.
     * @param event Resize event.
     */
    void resizeEvent(QResizeEvent* event) override;

    /**
     * @brief Implements auto-indent, Tab-as-spaces and bracket helpers.
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override;

    /**
     * @brief Ctrl + wheel zooms the font.
     * @param event Wheel event.
     */
    void wheelEvent(QWheelEvent* event) override;

    /**
     * @brief Shows the IntelliJ editor context menu.
     * @param event Context menu event.
     */
    void contextMenuEvent(QContextMenuEvent* event) override;

    /**
     * @brief Starts the hover timer / shows diagnostic tooltips.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

    /**
     * @brief Ctrl+click navigation.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Paints the text and, during a drag, the drop caret at the drop position.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Accepts text drags; file drags (text/uri-list) are ignored so they reach the editor area.
     * @param event Drag enter event.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;

    /**
     * @brief Moves the drop caret with the mouse; Ctrl switches between move and copy.
     * @param event Drag move event.
     */
    void dragMoveEvent(QDragMoveEvent* event) override;

    /**
     * @brief Hides the drop caret.
     * @param event Drag leave event.
     */
    void dragLeaveEvent(QDragLeaveEvent* event) override;

    /**
     * @brief Inserts dropped text (moving an own selection as a single undo step).
     * @param event Drop event.
     */
    void dropEvent(QDropEvent* event) override;

private:
    /**
     * @brief Tells whether a drag carries files and must be left to the parent widgets.
     * @param mime Mime data of the drag.
     * @return True for local file URLs.
     */
    static bool is_file_drag(const QMimeData* mime);

    /**
     * @brief Tells whether an own-selection drag is allowed by "Move code fragments with drag-and-drop".
     * @return True when the option is enabled (the reference default).
     */
    static bool drag_and_drop_enabled();

    /**
     * @brief Moves the drop caret, repainting the old and new spots.
     *
     * The drop caret stands in for the real caret during a drag: the real caret is hidden, and every move shows the
     * drop caret fully and holds its blink off for one blink period.
     * @param position Document position, or -1 to hide the drop caret and restore the real caret.
     */
    void set_drop_position(int position);

    /**
     * @brief Scrolls the minimum needed so the drop caret is fully visible.
     */
    void ensure_drop_caret_visible();

    /**
     * @brief Tells whether a drop at a viewport point lands inside the own dragged selection.
     * @param event Drop or drag move event.
     * @return True when the drop would be a no-op.
     */
    bool drop_inside_own_selection(const QDropEvent* event) const;

    /**
     * @brief Applies the caret-line highlight.
     */
    void highlight_current_line();

    /** @brief Positions the inspection widget in the top-right corner. */
    void place_inspection_widget();

    /**
     * @brief Selects whole lines covering the current selection.
     * @return Cursor spanning complete lines.
     */
    QTextCursor select_full_lines() const;

    QWidget* m_gutter = nullptr;                   ///< Line number area.
    c_syntax_highlighter* m_highlighter = nullptr; ///< Active highlighter.
    QString m_path;                                ///< File path.
    int m_run_marker_line = -1;                    ///< Line of the last clicked run marker.
    bool m_line_numbers = true;                    ///< Gutter numbers visible.
    int m_font_size = 13;                          ///< Current font pixel size.
    std::vector<diagnostic_t> m_diagnostics;       ///< Diagnostics shown as underlines.
    QHash<int, int> m_coverage;                    ///< 0-based line → coverage state painted in the gutter.
    QList<QPair<int, int>> m_usages;               ///< Highlighted usages (document positions).
    QTimer* m_hover_timer = nullptr;               ///< Delay before a hover request.
    QWidget* m_inspection = nullptr;               ///< Top-right inspection widget (✓ or error / warning counts).
    QPoint m_hover_pos;                            ///< Last mouse position (viewport).
    QWidget* m_banner = nullptr;                   ///< Notification banner above the text (lazy).
    QLabel* m_hint = nullptr;                      ///< Information hint after Reformat Code (lazy).
    int m_drop_position = -1;                      ///< Document position of the drop caret (-1 = no drag).
    int m_drop_saved_cursor_width = 2;             ///< Real caret width, restored when the drag ends.
    bool m_drop_caret_on = true;                   ///< Blink phase of the drop caret.
    QTimer* m_drop_blink_timer = nullptr;          ///< Blink timer of the drop caret.
    QString m_line_separator = QStringLiteral("\n"); ///< Line separator written on save.
    QString m_encoding = QStringLiteral("UTF-8");    ///< Encoding the file is read and written in.
    bool m_bom = false;                              ///< True if the file starts with a byte order mark.
    bool m_indent_detected = false;                  ///< True while a detected indent overrides the code style.
    bool m_indent_tabs = false;                      ///< Detected indent uses tabs.
    int m_indent_size = 4;                           ///< Detected indent size.
    bool m_indent_discarded = false;                 ///< True if the user rejected the detected indent.
};

} // namespace ts_ide
