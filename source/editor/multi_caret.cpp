/**
 * @file editor/multi_caret.cpp
 * @brief Implementation of c_multi_caret.
 */
#include "editor/multi_caret.h"
#include "core/theme.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTimer>

namespace ts_ide
{

namespace
{

/**
 * @brief Transparent viewport overlay painting the extra carets and their selections.
 */
class c_caret_overlay : public QWidget
{
public:
    /**
     * @brief Creates the overlay.
     * @param editor Editor.
     * @param carets Extra carets of the editor.
     * @param blink  Blink phase.
     */
    c_caret_overlay(QPlainTextEdit* editor, const QList<QTextCursor>* carets, const bool* blink)
        : QWidget(editor->viewport()), m_editor(editor), m_carets(carets), m_blink(blink)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    /**
     * @brief Paints selections and carets.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        if (m_carets->isEmpty())
        {
            return;
        }
        QPainter painter(this);
        const palette_t& pal = get_palette();
        QColor selection = pal.text_selection;
        selection.setAlpha(170);
        for (const QTextCursor& caret : *m_carets)
        {
            if (caret.hasSelection())
            {
                // One rectangle per line of the selection.
                QTextCursor from(m_editor->document());
                from.setPosition(caret.selectionStart());
                const int end = caret.selectionEnd();
                while (from.position() < end)
                {
                    QTextCursor line_end = from;
                    line_end.movePosition(QTextCursor::EndOfBlock);
                    const int stop = qMin(end, line_end.position());
                    QTextCursor to(m_editor->document());
                    to.setPosition(stop);
                    const QRect a = m_editor->cursorRect(from);
                    const QRect b = m_editor->cursorRect(to);
                    painter.fillRect(QRect(QPoint(a.left(), a.top()), QPoint(qMax(b.left(), a.left() + 3), a.bottom())),
                                     selection);
                    if (!from.movePosition(QTextCursor::NextBlock))
                    {
                        break;
                    }
                }
            }
            if (*m_blink)
            {
                const QRect r = m_editor->cursorRect(caret);
                painter.fillRect(QRect(r.left(), r.top(), 2, r.height()), pal.caret);
            }
        }
    }

private:
    QPlainTextEdit* m_editor;           ///< Editor.
    const QList<QTextCursor>* m_carets; ///< Extra carets.
    const bool* m_blink;                ///< Blink phase.
};

} // namespace

c_multi_caret* c_multi_caret::for_editor(QPlainTextEdit* editor)
{
    auto* existing = editor->findChild<c_multi_caret*>(QStringLiteral("multi_caret"), Qt::FindDirectChildrenOnly);
    return existing != nullptr ? existing : new c_multi_caret(editor);
}

c_multi_caret::c_multi_caret(QPlainTextEdit* editor) : QObject(editor), m_editor(editor)
{
    setObjectName(QStringLiteral("multi_caret"));
    m_overlay = new c_caret_overlay(editor, &m_extra, &m_blink);
    m_overlay->setGeometry(editor->viewport()->rect());
    m_overlay->show();
    editor->installEventFilter(this);
    editor->viewport()->installEventFilter(this);
    connect(editor, &QPlainTextEdit::updateRequest, m_overlay, [this]() { m_overlay->update(); });
    auto* blink = new QTimer(this);
    blink->setInterval(QApplication::cursorFlashTime() > 0 ? QApplication::cursorFlashTime() / 2 : 500);
    connect(blink, &QTimer::timeout, this,
            [this]()
            {
                if (!m_extra.isEmpty())
                {
                    m_blink = !m_blink;
                    m_overlay->update();
                }
            });
    blink->start();
}

QList<QTextCursor> c_multi_caret::carets() const
{
    QList<QTextCursor> all = { m_editor->textCursor() };
    all << m_extra;
    return all;
}

void c_multi_caret::clear()
{
    m_extra.clear();
    m_overlay->update();
}

void c_multi_caret::add_caret(const QTextCursor& cursor)
{
    m_extra << cursor;
    normalize();
}

void c_multi_caret::normalize()
{
    const QTextCursor primary = m_editor->textCursor();
    QList<QTextCursor> unique;
    for (const QTextCursor& caret : std::as_const(m_extra))
    {
        const bool duplicate = caret.position() == primary.position() ||
                               std::any_of(unique.begin(), unique.end(), [&caret](const QTextCursor& other)
                                           { return other.position() == caret.position(); });
        if (!duplicate)
        {
            unique << caret;
        }
    }
    m_extra = unique;
    m_blink = true;
    m_overlay->setGeometry(m_editor->viewport()->rect());
    m_overlay->raise();
    m_overlay->update();
}

void c_multi_caret::add_next_occurrence()
{
    QTextCursor primary = m_editor->textCursor();
    if (!primary.hasSelection())
    {
        // The first press selects the word at the caret, like the reference SelectNextOccurrence.
        primary.select(QTextCursor::WordUnderCursor);
        m_editor->setTextCursor(primary);
        return;
    }
    const QString needle = primary.selectedText();
    // Search after the last caret, wrapping around to the document start.
    int from = primary.selectionEnd();
    for (const QTextCursor& caret : std::as_const(m_extra))
    {
        from = qMax(from, caret.selectionEnd());
    }
    QTextCursor found = m_editor->document()->find(needle, from, QTextDocument::FindCaseSensitively);
    if (found.isNull())
    {
        found = m_editor->document()->find(needle, 0, QTextDocument::FindCaseSensitively);
    }
    if (found.isNull())
    {
        return;
    }
    const auto same = [&found](const QTextCursor& c) { return c.selectionStart() == found.selectionStart(); };
    if (same(primary) || std::any_of(m_extra.begin(), m_extra.end(), same))
    {
        return;
    }
    // The newest occurrence becomes the primary caret so it scrolls into view.
    m_extra << primary;
    m_editor->setTextCursor(found);
    normalize();
}

void c_multi_caret::unselect_occurrence()
{
    if (m_extra.isEmpty())
    {
        QTextCursor primary = m_editor->textCursor();
        primary.clearSelection();
        m_editor->setTextCursor(primary);
        return;
    }
    m_editor->setTextCursor(m_extra.takeLast());
    normalize();
}

void c_multi_caret::select_all_occurrences()
{
    QTextCursor primary = m_editor->textCursor();
    if (!primary.hasSelection())
    {
        primary.select(QTextCursor::WordUnderCursor);
        m_editor->setTextCursor(primary);
    }
    const QString needle = primary.selectedText();
    if (needle.isEmpty())
    {
        return;
    }
    m_extra.clear();
    QTextCursor found = m_editor->document()->find(needle, 0, QTextDocument::FindCaseSensitively);
    while (!found.isNull())
    {
        if (found.selectionStart() != primary.selectionStart())
        {
            m_extra << found;
        }
        found = m_editor->document()->find(needle, found.selectionEnd(), QTextDocument::FindCaseSensitively);
    }
    normalize();
}

void c_multi_caret::add_carets_to_line_ends()
{
    const QTextCursor primary = m_editor->textCursor();
    if (!primary.hasSelection())
    {
        return;
    }
    QTextDocument* document = m_editor->document();
    const int first = document->findBlock(primary.selectionStart()).blockNumber();
    const int last = document->findBlock(primary.selectionEnd()).blockNumber();
    m_extra.clear();
    for (int line = first; line <= last; ++line)
    {
        QTextCursor cursor(document->findBlockByNumber(line));
        cursor.movePosition(QTextCursor::EndOfBlock);
        if (line == last)
        {
            m_editor->setTextCursor(cursor);
        }
        else
        {
            m_extra << cursor;
        }
    }
    normalize();
}

void c_multi_caret::clone_caret(bool below)
{
    QTextCursor primary = m_editor->textCursor();
    const int column = primary.positionInBlock();
    const QTextBlock target = below ? primary.block().next() : primary.block().previous();
    if (!target.isValid())
    {
        return;
    }
    QTextCursor clone(target);
    clone.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, qMin(column, target.length() - 1));
    m_extra << primary;
    m_editor->setTextCursor(clone);
    normalize();
}

void c_multi_caret::toggle_column_mode()
{
    m_column_mode = !m_column_mode;
    emit column_mode_changed(m_column_mode);
}

void c_multi_caret::select_block(int from_line, int from_column, int to_line, int to_column)
{
    QTextDocument* document = m_editor->document();
    const int step = to_line >= from_line ? 1 : -1;
    m_extra.clear();
    for (int line = from_line;; line += step)
    {
        const QTextBlock block = document->findBlockByNumber(line);
        if (!block.isValid())
        {
            break;
        }
        const int length = block.length() - 1;
        QTextCursor cursor(block);
        cursor.setPosition(block.position() + qMin(from_column, length));
        cursor.setPosition(block.position() + qMin(to_column, length), QTextCursor::KeepAnchor);
        if (line == to_line)
        {
            m_editor->setTextCursor(cursor);
            break;
        }
        m_extra << cursor;
    }
    normalize();
}

void c_multi_caret::for_each(const std::function<void(QTextCursor&)>& operation)
{
    QTextCursor primary = m_editor->textCursor();
    primary.beginEditBlock();
    for (QTextCursor& caret : m_extra)
    {
        operation(caret);
    }
    operation(primary);
    primary.endEditBlock();
    m_editor->setTextCursor(primary);
    normalize();
}

void c_multi_caret::insert_text(const QString& text)
{
    for_each([&text](QTextCursor& cursor) { cursor.insertText(text); });
}

QPoint c_multi_caret::position_at(const QPoint& pos) const
{
    const QTextCursor cursor = m_editor->cursorForPosition(pos);
    return QPoint(cursor.positionInBlock(), cursor.blockNumber());
}

bool c_multi_caret::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_editor->viewport())
    {
        if (event->type() == QEvent::Resize)
        {
            m_overlay->setGeometry(m_editor->viewport()->rect());
        }
        else if (event->type() == QEvent::MouseButtonPress)
        {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const Qt::KeyboardModifiers mods = mouse->modifiers();
            if (mouse->button() == Qt::LeftButton && mods == (Qt::AltModifier | Qt::ShiftModifier))
            {
                // Alt+Shift+Click adds or removes a caret.
                const QTextCursor at = m_editor->cursorForPosition(mouse->position().toPoint());
                const auto it = std::find_if(m_extra.begin(), m_extra.end(),
                                             [&at](const QTextCursor& c) { return c.position() == at.position(); });
                if (it != m_extra.end())
                {
                    m_extra.erase(it);
                    normalize();
                }
                else
                {
                    m_extra << m_editor->textCursor();
                    m_editor->setTextCursor(at);
                    normalize();
                }
                return true;
            }
            if (mouse->button() == Qt::LeftButton &&
                (mods == Qt::AltModifier || (m_column_mode && mods == Qt::NoModifier)))
            {
                m_block_drag = true;
                m_drag_start = position_at(mouse->position().toPoint());
                select_block(m_drag_start.y(), m_drag_start.x(), m_drag_start.y(), m_drag_start.x());
                return true;
            }
            if (mouse->button() == Qt::LeftButton)
            {
                clear();
            }
        }
        else if (event->type() == QEvent::MouseMove && m_block_drag)
        {
            const QPoint at = position_at(static_cast<QMouseEvent*>(event)->position().toPoint());
            select_block(m_drag_start.y(), m_drag_start.x(), at.y(), at.x());
            return true;
        }
        else if (event->type() == QEvent::MouseButtonRelease && m_block_drag)
        {
            m_block_drag = false;
            return true;
        }
        return false;
    }
    if (watched != m_editor || event->type() != QEvent::KeyPress)
    {
        return false;
    }
    auto* key = static_cast<QKeyEvent*>(event);
    const bool shift = key->modifiers() & Qt::ShiftModifier;
    const bool ctrl = key->modifiers() & Qt::ControlModifier;
    const bool alt = key->modifiers() & Qt::AltModifier;

    // Column Selection Mode: Shift+arrows grow a rectangular block.
    if (m_column_mode && shift && !ctrl && !alt &&
        (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down || key->key() == Qt::Key_Left ||
         key->key() == Qt::Key_Right))
    {
        const QTextCursor primary = m_editor->textCursor();
        // The block anchor is the anchor of the first caret of the block (or the primary when there is none).
        QTextCursor anchor_cursor = m_extra.isEmpty() ? primary : m_extra.first();
        QTextCursor anchor_pos(m_editor->document());
        anchor_pos.setPosition(anchor_cursor.anchor());
        int anchor_line = anchor_pos.blockNumber();
        int anchor_column = anchor_pos.positionInBlock();
        int line = primary.blockNumber();
        int column = primary.positionInBlock();
        line += key->key() == Qt::Key_Down ? 1 : key->key() == Qt::Key_Up ? -1 : 0;
        column += key->key() == Qt::Key_Right ? 1 : key->key() == Qt::Key_Left ? -1 : 0;
        line = qBound(0, line, m_editor->document()->blockCount() - 1);
        select_block(anchor_line, anchor_column, line, qMax(0, column));
        return true;
    }
    if (m_extra.isEmpty())
    {
        return false;
    }
    const auto move = [shift](QTextCursor::MoveOperation op)
    {
        return [op, shift](QTextCursor& cursor)
        { cursor.movePosition(op, shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor); };
    };
    switch (key->key())
    {
    case Qt::Key_Escape:
        clear();
        return true;
    case Qt::Key_Left:
        for_each(move(ctrl ? QTextCursor::PreviousWord : QTextCursor::Left));
        return true;
    case Qt::Key_Right:
        for_each(move(ctrl ? QTextCursor::NextWord : QTextCursor::Right));
        return true;
    case Qt::Key_Up:
        for_each(move(QTextCursor::Up));
        return true;
    case Qt::Key_Down:
        for_each(move(QTextCursor::Down));
        return true;
    case Qt::Key_Home:
        for_each(move(QTextCursor::StartOfBlock));
        return true;
    case Qt::Key_End:
        for_each(move(QTextCursor::EndOfBlock));
        return true;
    case Qt::Key_Backspace:
        for_each([](QTextCursor& cursor)
                 { cursor.hasSelection() ? cursor.removeSelectedText() : cursor.deletePreviousChar(); });
        return true;
    case Qt::Key_Delete:
        for_each([](QTextCursor& cursor)
                 { cursor.hasSelection() ? cursor.removeSelectedText() : cursor.deleteChar(); });
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        insert_text(QStringLiteral("\n"));
        return true;
    default:
        break;
    }
    if (ctrl && !alt && (key->key() == Qt::Key_C || key->key() == Qt::Key_X))
    {
        // Copy joins the selections of all carets in document order with line breaks.
        QList<QTextCursor> all = carets();
        std::sort(all.begin(), all.end(),
                  [](const QTextCursor& a, const QTextCursor& b) { return a.position() < b.position(); });
        QStringList parts;
        for (const QTextCursor& caret : all)
        {
            parts << caret.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
        }
        QApplication::clipboard()->setText(parts.join(QLatin1Char('\n')));
        if (key->key() == Qt::Key_X)
        {
            for_each([](QTextCursor& cursor) { cursor.removeSelectedText(); });
        }
        return true;
    }
    if (ctrl && !alt && key->key() == Qt::Key_V)
    {
        // With as many clipboard lines as carets, each caret gets its own line (the reference behaviour).
        const QStringList lines = QApplication::clipboard()->text().split(QLatin1Char('\n'));
        QList<QTextCursor> all = carets();
        if (lines.size() == all.size())
        {
            QList<QTextCursor*> ordered;
            QTextCursor primary = m_editor->textCursor();
            ordered << &primary;
            for (QTextCursor& caret : m_extra)
            {
                ordered << &caret;
            }
            std::sort(ordered.begin(), ordered.end(),
                      [](QTextCursor* a, QTextCursor* b) { return a->position() < b->position(); });
            primary.beginEditBlock();
            for (int i = 0; i < ordered.size(); ++i)
            {
                ordered[i]->insertText(lines.at(i));
            }
            primary.endEditBlock();
            m_editor->setTextCursor(primary);
            normalize();
        }
        else
        {
            insert_text(QApplication::clipboard()->text());
        }
        return true;
    }
    if (!key->text().isEmpty() && !ctrl && !alt && key->text().at(0).isPrint())
    {
        insert_text(key->text());
        return true;
    }
    if (key->key() == Qt::Key_Tab)
    {
        insert_text(QStringLiteral("    "));
        return true;
    }
    return false;
}

} // namespace ts_ide
