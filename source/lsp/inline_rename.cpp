/**
 * @file lsp/inline_rename.cpp
 * @brief c_inline_rename: in-place rename with mirrored occurrences.
 */
#include "lsp/inline_rename.h"
#include "core/theme.h"
#include "editor/code_editor.h"

#include <QKeyEvent>
#include <QLabel>
#include <QTextDocument>

namespace ts_ide
{

c_inline_rename::c_inline_rename(c_code_editor* editor, const QList<QPair<int, int>>& ranges, const QString& old_name,
                                 commit_fn commit, dialog_fn dialog)
    : QObject(editor), m_editor(editor), m_old_name(old_name), m_commit(std::move(commit)), m_dialog(std::move(dialog))
{
    setObjectName(QStringLiteral("ts_inline_rename"));
    const int caret = editor->textCursor().position();
    for (const QPair<int, int>& range : ranges)
    {
        occurrence_t occurrence { QTextCursor(editor->document()), QTextCursor(editor->document()) };
        occurrence.start.setPosition(range.first);
        occurrence.start.setKeepPositionOnInsert(true);
        occurrence.end.setPosition(range.second);
        if (caret >= range.first && caret <= range.second)
        {
            m_occurrences.prepend(occurrence);
        }
        else
        {
            m_occurrences.append(occurrence);
        }
    }
    editor->installEventFilter(this);
    // An edit outside the name (undo, reload, another tool) ends the session without touching the text.
    connect(editor->document(), &QTextDocument::contentsChange, this,
            [this](int position, int removed, int added)
            {
                Q_UNUSED(removed);
                if (m_syncing || m_done || m_occurrences.isEmpty())
                {
                    return;
                }
                // The signal comes after the change: the edited range must lie inside the primary occurrence.
                if (position < m_occurrences.first().start.position() ||
                    position + added > m_occurrences.first().end.position())
                {
                    m_outside_edit = true;
                }
            });
    connect(editor->document(), &QTextDocument::contentsChanged, this,
            [this]()
            {
                if (m_outside_edit && !m_done)
                {
                    end();
                    return;
                }
                sync();
            });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this,
            [this]()
            {
                // Moving the caret out of the name commits, like the reference.
                if (m_syncing || m_done || m_occurrences.isEmpty())
                {
                    return;
                }
                const int caret = m_editor->textCursor().position();
                if (caret < m_occurrences.first().start.position() || caret > m_occurrences.first().end.position())
                {
                    finish();
                }
            });
    // Select the name like the reference does when the rename starts.
    QTextCursor select = editor->textCursor();
    select.setPosition(m_occurrences.first().start.position());
    select.setPosition(m_occurrences.first().end.position(), QTextCursor::KeepAnchor);
    m_syncing = true;
    editor->setTextCursor(select);
    m_syncing = false;
    // The hint under the name.
    m_hint = new QLabel(tr("Press Shift+F6 to show dialog with more options"), editor->viewport());
    on_theme_changed(m_hint,
                     [hint = m_hint]()
                     {
                         const palette_t& pal = get_palette();
                         hint->setStyleSheet(
                             QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; "
                                            "border-radius: 4px; padding: 3px 8px; }")
                                 .arg(pal.tooltip_bg.name(), pal.text_muted.name(), pal.tooltip_border.name()));
                     });
    m_hint->adjustSize();
    m_hint->move(editor->cursorRect().bottomLeft() + QPoint(0, 4));
    m_hint->show();
    sync();
}

c_inline_rename* c_inline_rename::active(c_code_editor* editor)
{
    for (QObject* child : editor->children())
    {
        if (auto* session = qobject_cast<c_inline_rename*>(child); session && !session->m_done)
        {
            return session;
        }
    }
    return nullptr;
}

QString c_inline_rename::current_name() const
{
    if (m_occurrences.isEmpty())
    {
        return {};
    }
    QTextCursor cursor(m_editor->document());
    cursor.setPosition(m_occurrences.first().start.position());
    cursor.setPosition(m_occurrences.first().end.position(), QTextCursor::KeepAnchor);
    return cursor.selectedText();
}

void c_inline_rename::set_all(const QString& text)
{
    m_syncing = true;
    QTextCursor edit(m_editor->document());
    edit.beginEditBlock();
    for (occurrence_t& occurrence : m_occurrences)
    {
        edit.setPosition(occurrence.start.position());
        edit.setPosition(occurrence.end.position(), QTextCursor::KeepAnchor);
        if (edit.selectedText() != text)
        {
            edit.insertText(text);
        }
    }
    edit.endEditBlock();
    m_syncing = false;
}

void c_inline_rename::sync()
{
    if (m_syncing || m_done)
    {
        return;
    }
    const QString name = current_name();
    m_syncing = true;
    QTextCursor edit(m_editor->document());
    edit.joinPreviousEditBlock();
    for (int i = 1; i < m_occurrences.size(); ++i)
    {
        edit.setPosition(m_occurrences[i].start.position());
        edit.setPosition(m_occurrences[i].end.position(), QTextCursor::KeepAnchor);
        if (edit.selectedText() != name)
        {
            edit.insertText(name);
        }
    }
    edit.endEditBlock();
    m_syncing = false;
    QList<QPair<int, int>> ranges;
    for (const occurrence_t& occurrence : std::as_const(m_occurrences))
    {
        ranges << qMakePair(occurrence.start.position(), occurrence.end.position());
    }
    m_editor->set_usage_highlights(ranges);
}

void c_inline_rename::cancel()
{
    if (m_done)
    {
        return;
    }
    set_all(m_old_name);
    end();
}

void c_inline_rename::finish()
{
    if (m_done)
    {
        return;
    }
    const QString name = current_name().trimmed();
    const int position = m_occurrences.isEmpty() ? -1 : m_occurrences.first().start.position();
    // The server renames from the original text, so the local preview is restored first.
    set_all(m_old_name);
    end();
    if (!name.isEmpty() && name != m_old_name && m_commit)
    {
        m_commit(name, position);
    }
}

void c_inline_rename::end()
{
    m_done = true;
    m_editor->removeEventFilter(this);
    m_editor->set_usage_highlights({});
    delete m_hint;
    m_hint = nullptr;
    deleteLater();
}

bool c_inline_rename::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_editor || event->type() != QEvent::KeyPress || m_done)
    {
        return false;
    }
    auto* key = static_cast<QKeyEvent*>(event);
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
    {
        finish();
        return true;
    }
    if (key->key() == Qt::Key_Escape)
    {
        cancel();
        return true;
    }
    if (key->key() == Qt::Key_F6 && key->modifiers() == Qt::ShiftModifier)
    {
        dialog_fn dialog = m_dialog;
        cancel();
        if (dialog)
        {
            dialog();
        }
        return true;
    }
    return false;
}

} // namespace ts_ide
