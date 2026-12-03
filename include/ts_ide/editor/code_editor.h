/**
 * @file ts_ide/editor/code_editor.h
 * @brief Source code editor with line-number gutter, caret-line highlight and editing helpers.
 */
#pragma once

#include "ts_ide/editor/code_formatter.h"

#include <QPlainTextEdit>

namespace ts_ide
{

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

private:
    /**
     * @brief Applies the caret-line highlight.
     */
    void highlight_current_line();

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
};

} // namespace ts_ide
