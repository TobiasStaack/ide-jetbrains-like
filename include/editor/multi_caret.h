/**
 * @file editor/multi_caret.h
 * @brief Multiple carets and column (block) selection for an editor, following the reference: Add Selection for
 *        Next Occurrence (Alt+J), Unselect Occurrence (Alt+Shift+J), Select All Occurrences (Ctrl+Alt+Shift+J),
 *        Add Carets to Ends of Selected Lines (Alt+Shift+G), Clone Caret Above/Below, Alt+Shift+Click, Alt+drag
 *        and Column Selection Mode (Alt+Shift+Insert).
 */
#pragma once

#include <QList>
#include <QObject>
#include <QPoint>
#include <QTextCursor>

#include <functional>

class QPlainTextEdit;
class QWidget;

namespace ts_ide
{

/**
 * @brief Extra carets of one editor; the editor's own text cursor is the primary caret.
 */
class c_multi_caret : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Returns the multi caret support of an editor, creating it on first use.
     * @param editor Editor.
     * @return Support object (owned by the editor).
     */
    static c_multi_caret* for_editor(QPlainTextEdit* editor);

    /**
     * @brief Returns all carets, primary first.
     * @return Cursors.
     */
    QList<QTextCursor> carets() const;

    /** @brief Removes the extra carets. */
    void clear();

    /**
     * @brief Adds a caret (ignored if one already sits at the position).
     * @param cursor Cursor with optional selection.
     */
    void add_caret(const QTextCursor& cursor);

    /** @brief Alt+J: selects the word at the caret, or adds the next occurrence of the selection. */
    void add_next_occurrence();

    /** @brief Alt+Shift+J: removes the last added occurrence. */
    void unselect_occurrence();

    /** @brief Ctrl+Alt+Shift+J: selects every occurrence of the selection (or of the word at the caret). */
    void select_all_occurrences();

    /** @brief Alt+Shift+G: a caret at the end of every line of the selection. */
    void add_carets_to_line_ends();

    /**
     * @brief Clone Caret Above / Below.
     * @param below True for below.
     */
    void clone_caret(bool below);

    /** @brief Alt+Shift+Insert: toggles Column Selection Mode. */
    void toggle_column_mode();

    /** @return True while Column Selection Mode is on. */
    bool column_mode() const { return m_column_mode; }

    /**
     * @brief Replaces the carets by a rectangular block selection.
     * @param from_line   First line (0-based).
     * @param from_column First column.
     * @param to_line     Last line.
     * @param to_column   End column.
     */
    void select_block(int from_line, int from_column, int to_line, int to_column);

    /**
     * @brief Inserts text at every caret (replacing selections) as one undo step.
     * @param text Text.
     */
    void insert_text(const QString& text);

signals:
    /**
     * @brief Column Selection Mode was switched.
     * @param on New state.
     */
    void column_mode_changed(bool on);

protected:
    /**
     * @brief Routes keys and mouse events while extra carets exist or the column mode is on.
     * @param watched Editor or its viewport.
     * @param event   Event.
     * @return True if handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /**
     * @brief Creates the support.
     * @param editor Editor.
     */
    explicit c_multi_caret(QPlainTextEdit* editor);

    /**
     * @brief Applies a cursor operation to every caret as one undo step.
     * @param operation Operation on one cursor.
     */
    void for_each(const std::function<void(QTextCursor&)>& operation);

    /** @brief Drops duplicate carets and repaints. */
    void normalize();

    /**
     * @brief Returns the (line, column) under a viewport position, with the column past the line end allowed.
     * @param pos Viewport position.
     * @return Line and visual column.
     */
    QPoint position_at(const QPoint& pos) const;

    QPlainTextEdit* m_editor;     ///< Editor.
    QWidget* m_overlay = nullptr; ///< Paints the extra carets and selections.
    QList<QTextCursor> m_extra;   ///< Extra carets.
    bool m_column_mode = false;   ///< Column Selection Mode.
    bool m_block_drag = false;    ///< An Alt+drag block selection is in progress.
    QPoint m_drag_start;          ///< Line and column where the block drag started.
    bool m_blink = true;          ///< Caret blink phase.
};

} // namespace ts_ide
