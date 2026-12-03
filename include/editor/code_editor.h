/**
 * @file editor/code_editor.h
 * @brief Source code editor with line-number gutter, caret-line highlight and editing helpers.
 */
#pragma once

#include "editor/code_formatter.h"

#include <QPlainTextEdit>

#include <vector>

class QTimer;

namespace ts_ide
{

/**
 * @brief A diagnostic (error / warning) shown as a wavy underline, as reported by a language server.
 */
struct diagnostic_t
{
    int line = 0;         ///< 0-based start line.
    int column = 0;       ///< 0-based start column (UTF-16 code units, as in LSP).
    int end_line = 0;     ///< 0-based end line.
    int end_column = 0;   ///< 0-based end column.
    int severity = 1;     ///< 1 error, 2 warning, 3 information, 4 hint (LSP DiagnosticSeverity).
    QString message;      ///< Text.
    QString source;       ///< Producer ("clang", "pyright" …).
};

/**
 * @brief A text replacement (LSP TextEdit).
 */
struct text_edit_t
{
    int line = 0;         ///< 0-based start line.
    int column = 0;       ///< 0-based start column.
    int end_line = 0;     ///< 0-based end line.
    int end_column = 0;   ///< 0-based end column.
    QString text;         ///< Replacement text.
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
     * @brief Loads a file from disk.
     * @param path Absolute file path.
     * @return True on success.
     */
    bool load_file(const QString& path);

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

private:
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
    bool m_line_numbers = true;                    ///< Gutter numbers visible.
    int m_font_size = 13;                          ///< Current font pixel size.
    std::vector<diagnostic_t> m_diagnostics;       ///< Diagnostics shown as underlines.
    QList<QPair<int, int>> m_usages;               ///< Highlighted usages (document positions).
    QTimer* m_hover_timer = nullptr;               ///< Delay before a hover request.
    QWidget* m_inspection = nullptr;               ///< Top-right inspection widget (✓ or error / warning counts).
    QPoint m_hover_pos;                            ///< Last mouse position (viewport).
    QWidget* m_banner = nullptr;                   ///< Notification banner above the text (lazy).
};

} // namespace ts_ide
