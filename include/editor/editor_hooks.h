/**
 * @file editor/editor_hooks.h
 * @brief Extension points of the code editor used by other subsystems (the debugger's breakpoints, execution point
 *        and inline values) without the editor depending on them.
 */
#pragma once

#include <QList>
#include <QRect>
#include <QPair>
#include <QTextBlock>
#include <QTextEdit>
#include <functional>

class QPainter;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief Optional callbacks installed once at start-up.
 */
struct editor_hooks_t
{
    /**
     * @brief Paints line markers into the line number area of the gutter.
     *
     * Returns true if the line number of that line must not be painted (the reference draws breakpoints over the
     * line numbers).
     */
    static std::function<bool(const c_code_editor* editor, QPainter& painter, const QRect& area, int line)>
        paint_gutter_line;

    /** @brief Handles a click into the line number area; returns true if consumed. */
    static std::function<bool(c_code_editor* editor, int line)> gutter_line_clicked;

    /** @brief Adds extra selections (line backgrounds) to the editor's overlays. */
    static std::function<void(const c_code_editor* editor, QList<QTextEdit::ExtraSelection>& selections)>
        extra_selections;

    /** @brief Paints over the text viewport after the text (inline values). */
    static std::function<void(const c_code_editor* editor, QPainter& painter, const QRect& rect)> paint_viewport;

    /**
     * @brief Inline hint layer: returns the gaps (column, width in pixels) to reserve in a block for inline hints
     *        (parameter and type hints). The gap is added after the character before the column.
     */
    static std::function<QList<QPair<int, int>>(const QTextDocument* document, const QTextBlock& block)>
        inline_hint_gaps;

    /** @brief Inline hint layer: paints the hints into the reserved gaps. */
    static std::function<void(const c_code_editor* editor, QPainter& painter, const QRect& rect)> paint_inline_hints;
};

} // namespace ts_ide
