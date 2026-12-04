/**
 * @file editor/editor_hooks.cpp
 * @brief Storage of the code editor extension points.
 */
#include "editor/editor_hooks.h"

namespace ts_ide
{

std::function<bool(const c_code_editor*, QPainter&, const QRect&, int)> editor_hooks_t::paint_gutter_line;
std::function<bool(c_code_editor*, int)> editor_hooks_t::gutter_line_clicked;
std::function<void(const c_code_editor*, QList<QTextEdit::ExtraSelection>&)> editor_hooks_t::extra_selections;
std::function<void(const c_code_editor*, QPainter&, const QRect&)> editor_hooks_t::paint_viewport;
std::function<QList<QPair<int, int>>(const QTextDocument*, const QTextBlock&)> editor_hooks_t::inline_hint_gaps;
std::function<void(const c_code_editor*, QPainter&, const QRect&)> editor_hooks_t::paint_inline_hints;

} // namespace ts_ide
