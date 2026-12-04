/**
 * @file debug/debug_editor.cpp
 * @brief Editor integration of the debugger: breakpoint gutter icons, the execution point and inline values.
 */
#include "core/icon_painter.h"
#include "core/theme.h"
#include "debug/debug_service.h"
#include "debug/debug_view.h"
#include "editor/code_editor.h"
#include "editor/editor_hooks.h"

#include <QApplication>
#include <QPainter>
#include <QTextBlock>

namespace ts_ide
{

namespace
{

/**
 * @brief Repaints every open editor after a debugger change.
 */
void refresh_editors()
{
    for (QWidget* widget : QApplication::allWidgets())
    {
        if (auto* editor = qobject_cast<c_code_editor*>(widget))
        {
            editor->refresh_overlays();
            editor->viewport()->update();
            for (QWidget* child : editor->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            {
                child->update();
            }
        }
    }
}

/**
 * @brief Islands colour scheme BREAKPOINT_ATTRIBUTES background.
 * @return Colour.
 */
QColor breakpoint_background()
{
    return get_palette().dark ? QColor(0x40, 0x25, 0x2b) : QColor(0xfa, 0xea, 0xe6);
}

/**
 * @brief Islands colour scheme EXECUTIONPOINT_ATTRIBUTES background.
 * @return Colour.
 */
QColor execution_background()
{
    return get_palette().dark ? QColor(0x2a, 0x50, 0x91) : QColor(0xc5, 0xd7, 0xf5);
}

} // namespace

void install_debug_editor_hooks()
{
    static bool installed = false;
    if (installed)
    {
        return;
    }
    installed = true;
    c_debug_service* service = c_debug_service::instance();
    QObject::connect(service, &c_debug_service::breakpoints_changed, service, refresh_editors);
    QObject::connect(service, &c_debug_service::execution_point_changed, service, refresh_editors);

    editor_hooks_t::paint_gutter_line = [](const c_code_editor* editor, QPainter& painter, const QRect& area, int line)
    {
        const QString file = editor->file_path();
        if (file.isEmpty())
        {
            return false;
        }
        c_debug_service* s = c_debug_service::instance();
        const int size = 16;
        const QRectF icon(area.right() - size - 2, area.top() + (area.height() - size) / 2.0, size, size);
        bool painted = false;
        if (s->breakpoints(file).contains(line + 1))
        {
            bool live = false;
            for (c_debug_session* session : s->sessions())
            {
                live = live || session->state() != e_debug_state::terminated;
            }
            c_icon_painter::draw_svg(painter, icon,
                                     s->muted() ? QStringLiteral("dbg_breakpoint_muted")
                                     : live     ? QStringLiteral("dbg_breakpoint_valid")
                                                : QStringLiteral("dbg_breakpoint"));
            painted = true;
        }
        QString exec_file;
        int exec_line = 0;
        if (s->execution_point(exec_file, exec_line) && exec_file == file && exec_line == line + 1)
        {
            c_icon_painter::draw_svg(painter, icon, QStringLiteral("dbg_next_statement"));
            painted = true;
        }
        return painted;
    };

    editor_hooks_t::gutter_line_clicked = [](c_code_editor* editor, int line)
    {
        if (editor->file_path().isEmpty())
        {
            return false;
        }
        c_debug_service::instance()->toggle_breakpoint(editor->file_path(), line + 1);
        return true;
    };

    editor_hooks_t::extra_selections = [](const c_code_editor* editor, QList<QTextEdit::ExtraSelection>& selections)
    {
        const QString file = editor->file_path();
        if (file.isEmpty())
        {
            return;
        }
        c_debug_service* s = c_debug_service::instance();
        const auto add_line = [&](int line, const QColor& color)
        {
            const QTextBlock block = editor->document()->findBlockByNumber(line - 1);
            if (!block.isValid())
            {
                return;
            }
            QTextEdit::ExtraSelection selection;
            selection.format.setBackground(color);
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
            selection.cursor = QTextCursor(block);
            selections << selection;
        };
        if (!s->muted())
        {
            for (int line : s->breakpoints(file))
            {
                add_line(line, breakpoint_background());
            }
        }
        QString exec_file;
        int exec_line = 0;
        if (s->execution_point(exec_file, exec_line) && exec_file == file)
        {
            add_line(exec_line, execution_background());
        }
    };

    editor_hooks_t::paint_viewport = [](const c_code_editor* editor, QPainter& painter, const QRect& rect)
    {
        const QString file = editor->file_path();
        if (file.isEmpty())
        {
            return;
        }
        c_debug_service* s = c_debug_service::instance();
        const QMap<int, QString> values = s->inline_values(file);
        if (values.isEmpty())
        {
            return;
        }
        QString exec_file;
        int exec_line = 0;
        s->execution_point(exec_file, exec_line);
        // DEBUGGER_INLINED_VALUES: italic, grey; on the execution line the Islands scheme uses #849FBF.
        QFont font = editor->font();
        font.setItalic(true);
        painter.setFont(font);
        const QFontMetrics metrics(font);
        auto* edit = const_cast<c_code_editor*>(editor);
        for (auto it = values.begin(); it != values.end(); ++it)
        {
            const QTextBlock block = editor->document()->findBlockByNumber(it.key() - 1);
            if (!block.isValid() || !block.isVisible() || !block.layout() || block.layout()->lineCount() == 0)
            {
                continue;
            }
            QTextCursor end(block);
            end.movePosition(QTextCursor::EndOfBlock);
            const QRect caret = edit->cursorRect(end);
            if (caret.bottom() < rect.top() || caret.top() > rect.bottom())
            {
                continue;
            }
            const bool current = it.key() == exec_line;
            painter.setPen(current && get_palette().dark ? QColor(0x84, 0x9f, 0xbf) : get_palette().text_muted);
            painter.drawText(QRect(caret.right() + metrics.horizontalAdvance(QLatin1Char(' ')) * 3, caret.top(),
                                   metrics.horizontalAdvance(it.value()) + 4, caret.height()),
                             Qt::AlignLeft | Qt::AlignVCenter, it.value());
        }
    };
}

} // namespace ts_ide
