/**
 * @file editor/folding_model.cpp
 * @brief Implementation of c_folding_model.
 */
#include "editor/folding_model.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/editor_options.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSet>
#include <QTextBlock>
#include <QTimer>

namespace ts_ide
{

namespace
{

/// Reference INDENT_GUIDE (Islands Dark).
const QColor c_indent_guide { 0x32, 0x34, 0x38 };
/// Reference SELECTED_INDENT_GUIDE (Islands Dark).
const QColor c_selected_indent_guide { 0x4e, 0x51, 0x57 };
/// Reference RIGHT_MARGIN_COLOR (Islands Dark).
const QColor c_right_margin { 0x32, 0x34, 0x38 };
/// Reference FOLDED_TEXT_ATTRIBUTES foreground (Islands Dark).
const QColor c_folded_text { 0x86, 0x89, 0x91 };
/// Reference FOLDED_TEXT_ATTRIBUTES background (Islands Dark).
const QColor c_folded_background { 0x39, 0x3b, 0x40 };
/// Reference fold anchor icon size (expui/gutter/fold.svg).
constexpr int c_anchor_size = 9;
/// Reference EditorPainter.getIndentGuideShift: half of the 5 px tab gap, to the left.
constexpr int c_indent_guide_shift = 2;

/**
 * @brief Returns the visual indentation column of a line.
 * @param text      Line text.
 * @param tab_width Tab width in columns.
 * @return Column of the first non-blank character (text length for blank lines).
 */
int indent_of(const QString& text, int tab_width)
{
    int column = 0;
    for (const QChar ch : text)
    {
        if (ch == QLatin1Char(' '))
        {
            ++column;
        }
        else if (ch == QLatin1Char('\t'))
        {
            column += tab_width - column % qMax(1, tab_width);
        }
        else
        {
            break;
        }
    }
    return column;
}

/**
 * @brief Geometry of one visible row in viewport coordinates.
 */
struct row_t
{
    int top = 0;    ///< Top of the block.
    int height = 0; ///< Height of the block.
    int left = 0;   ///< X of column 0.
};

/**
 * @brief Returns the viewport geometry of a block through the public editor API.
 * @param editor Editor.
 * @param block  Visible block.
 * @return Geometry.
 */
row_t row_of(const QPlainTextEdit* editor, const QTextBlock& block)
{
    QTextCursor cursor(block);
    const QRect rect = editor->cursorRect(cursor);
    const QTextLayout* layout = block.layout();
    const int line_y = layout != nullptr && layout->lineCount() > 0 ? qRound(layout->lineAt(0).y()) : 0;
    const int height = qRound(editor->document()->documentLayout()->blockBoundingRect(block).height() -
                              (block.next().isValid() ? 0.0 : editor->document()->documentMargin()));
    return { rect.top() - line_y, qMax(1, height), rect.left() };
}

} // namespace

c_folding_model::c_folding_model(QPlainTextEdit* editor) : QObject(editor), m_editor(editor)
{
    setObjectName(QStringLiteral("folding_model"));
    connect(editor->document(), &QTextDocument::contentsChange, this,
            [this](int, int removed, int added)
            {
                if (removed == 0 && added == 0)
                {
                    return;
                }
                if (!m_dirty)
                {
                    m_dirty = true;
                    // Visibility changes must not happen inside the edit, so the scan runs after it.
                    QTimer::singleShot(0, this,
                                       [this]()
                                       {
                                           if (m_dirty)
                                           {
                                               rebuild();
                                           }
                                       });
                }
            });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this,
            [this]()
            {
                reveal_caret();
                m_editor->viewport()->update();
            });
}

c_folding_model* c_folding_model::for_editor(QPlainTextEdit* editor)
{
    auto* model = editor->findChild<c_folding_model*>(QStringLiteral("folding_model"), Qt::FindDirectChildrenOnly);
    return model != nullptr ? model : new c_folding_model(editor);
}

int c_folding_model::area_width()
{
    // Reference getFoldingAreaWidth (new UI): the anchor icon width plus 2 px.
    return c_anchor_size + 2;
}

const QVector<fold_region_t>& c_folding_model::regions()
{
    if (m_dirty)
    {
        rebuild();
    }
    return m_regions;
}

void c_folding_model::rebuild()
{
    m_dirty = false;
    QSet<int> collapsed;
    for (const fold_region_t& region : std::as_const(m_regions))
    {
        if (region.collapsed)
        {
            collapsed.insert(region.start_block);
        }
    }
    m_regions.clear();

    const QString text = m_editor->document()->toPlainText();
    const int tab_width = editor_options_t::current().tab_width;
    QVector<int> line_starts { 0 };
    for (int i = 0; i < text.size(); ++i)
    {
        if (text.at(i) == QLatin1Char('\n'))
        {
            line_starts.append(i + 1);
        }
    }
    const auto indent_of_line = [&](int line)
    {
        const int start = line_starts.value(line);
        const int end = line + 1 < line_starts.size() ? line_starts.at(line + 1) - 1 : static_cast<int>(text.size());
        return indent_of(text.mid(start, end - start), tab_width);
    };

    enum class e_scan
    {
        code,
        line_comment,
        block_comment,
        string,
    };
    e_scan state = e_scan::code;
    QChar quote;
    int line = 0;
    int comment_start = 0;
    QVector<int> open_braces;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar ch = text.at(i);
        const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
        if (ch == QLatin1Char('\n'))
        {
            ++line;
            if (state == e_scan::line_comment || state == e_scan::string)
            {
                state = e_scan::code;
            }
            continue;
        }
        switch (state)
        {
        case e_scan::code:
            if (ch == QLatin1Char('/') && next == QLatin1Char('/'))
            {
                state = e_scan::line_comment;
            }
            else if (ch == QLatin1Char('/') && next == QLatin1Char('*'))
            {
                state = e_scan::block_comment;
                comment_start = line;
                ++i;
            }
            else if (ch == QLatin1Char('"') || ch == QLatin1Char('\''))
            {
                state = e_scan::string;
                quote = ch;
            }
            else if (ch == QLatin1Char('{'))
            {
                open_braces.append(line);
            }
            else if (ch == QLatin1Char('}') && !open_braces.isEmpty())
            {
                const int start = open_braces.takeLast();
                if (line > start)
                {
                    m_regions.append({ start, line, indent_of_line(start), false, collapsed.contains(start) });
                }
            }
            break;
        case e_scan::line_comment:
            break;
        case e_scan::block_comment:
            if (ch == QLatin1Char('*') && next == QLatin1Char('/'))
            {
                state = e_scan::code;
                ++i;
                if (line > comment_start)
                {
                    m_regions.append({ comment_start, line, indent_of_line(comment_start), true,
                                       collapsed.contains(comment_start) });
                }
            }
            break;
        case e_scan::string:
            if (ch == QLatin1Char('\\'))
            {
                ++i;
            }
            else if (ch == quote)
            {
                state = e_scan::code;
            }
            break;
        }
    }
    std::sort(m_regions.begin(), m_regions.end(), [](const fold_region_t& a, const fold_region_t& b)
              { return a.start_block != b.start_block ? a.start_block < b.start_block : a.end_block > b.end_block; });
    // Only one region may start on a line, as in the reference (the outermost one wins).
    for (int i = 1; i < m_regions.size();)
    {
        if (m_regions.at(i).start_block == m_regions.at(i - 1).start_block)
        {
            m_regions.remove(i);
        }
        else
        {
            ++i;
        }
    }
    apply_visibility();
}

void c_folding_model::apply_visibility()
{
    QTextDocument* document = m_editor->document();
    QVector<bool> visible(document->blockCount(), true);
    for (const fold_region_t& region : std::as_const(m_regions))
    {
        if (region.collapsed)
        {
            for (int b = region.start_block + 1; b <= region.end_block && b < visible.size(); ++b)
            {
                visible[b] = false;
            }
        }
    }
    bool changed = false;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next())
    {
        const bool want = visible.value(block.blockNumber(), true);
        if (block.isVisible() != want)
        {
            block.setVisible(want);
            changed = true;
        }
    }
    if (changed)
    {
        document->markContentsDirty(0, document->characterCount());
        // The gutter repaints with the viewport through updateRequest.
        m_editor->viewport()->update();
    }
}

void c_folding_model::reveal_caret()
{
    const int caret = m_editor->textCursor().blockNumber();
    bool changed = false;
    for (fold_region_t& region : m_regions)
    {
        if (region.collapsed && caret > region.start_block && caret <= region.end_block)
        {
            region.collapsed = false;
            changed = true;
        }
    }
    if (changed)
    {
        apply_visibility();
    }
}

int c_folding_model::caret_region() const
{
    const int caret = m_editor->textCursor().blockNumber();
    int best = -1;
    for (int i = 0; i < m_regions.size(); ++i)
    {
        const fold_region_t& region = m_regions.at(i);
        if (!region.comment && !region.collapsed && caret > region.start_block && caret < region.end_block)
        {
            best = i; // Later regions with a greater start are nested deeper.
        }
    }
    return best;
}

bool c_folding_model::toggle_at(int block)
{
    regions();
    for (fold_region_t& region : m_regions)
    {
        if (region.start_block == block || (!region.collapsed && region.end_block == block))
        {
            region.collapsed = !region.collapsed;
            if (region.collapsed)
            {
                // The reference moves a caret out of a folded region to the region start.
                const int caret = m_editor->textCursor().blockNumber();
                if (caret > region.start_block && caret <= region.end_block)
                {
                    QTextCursor cursor(m_editor->document()->findBlockByNumber(region.start_block));
                    cursor.movePosition(QTextCursor::EndOfBlock);
                    m_editor->setTextCursor(cursor);
                }
            }
            apply_visibility();
            return true;
        }
    }
    return false;
}

void c_folding_model::set_all_collapsed(bool collapsed)
{
    regions();
    for (fold_region_t& region : m_regions)
    {
        region.collapsed = collapsed;
    }
    if (collapsed)
    {
        reveal_caret();
    }
    apply_visibility();
}

void c_folding_model::set_region_collapsed(int index, bool collapsed)
{
    regions();
    if (index >= 0 && index < m_regions.size())
    {
        m_regions[index].collapsed = collapsed;
    }
}

void c_folding_model::commit()
{
    // Like toggle_at(), a caret inside a folded region moves to the end of the outermost folded start line.
    const int caret = m_editor->textCursor().blockNumber();
    for (const fold_region_t& region : m_regions)
    {
        if (region.collapsed && caret > region.start_block && caret <= region.end_block)
        {
            QTextCursor cursor(m_editor->document()->findBlockByNumber(region.start_block));
            cursor.movePosition(QTextCursor::EndOfBlock);
            m_editor->setTextCursor(cursor);
            break;
        }
    }
    apply_visibility();
}

void c_folding_model::set_gutter_hovered(bool hovered)
{
    m_hovered = hovered;
}

void c_folding_model::paint_gutter_row(QPainter& painter, int x, int top, int height, int block)
{
    const QVector<fold_region_t>& all = regions();
    QString icon;
    for (const fold_region_t& region : all)
    {
        if (region.start_block == block)
        {
            // Collapsed anchors are always shown, expanded ones only while the mouse is over the gutter.
            icon = region.collapsed ? QStringLiteral("gutter_unfold")
                   : m_hovered      ? QStringLiteral("gutter_fold")
                                    : QString();
            break;
        }
        if (region.end_block == block && !region.collapsed && m_hovered)
        {
            icon = QStringLiteral("gutter_fold_bottom");
        }
    }
    if (icon.isEmpty())
    {
        return;
    }
    const qreal y = top + (height - c_anchor_size) / 2.0;
    c_icon_painter::draw_svg(painter, QRectF(x + 1, y, c_anchor_size, c_anchor_size), icon);
}

void c_folding_model::paint_viewport(QPainter& painter, const QRect& clip)
{
    const editor_options_t& options = editor_options_t::current();
    const QVector<fold_region_t>& all = regions();
    const QFontMetricsF metrics(m_editor->font());
    const qreal space = metrics.horizontalAdvance(QLatin1Char(' '));
    QTextBlock block = m_editor->cursorForPosition(QPoint(0, clip.top())).block();
    while (block.isValid() && !block.isVisible())
    {
        block = block.next();
    }
    if (!block.isValid())
    {
        return;
    }
    const int left = row_of(m_editor, block).left;

    if (options.hard_wrap_guide && options.hard_wrap_at > 0)
    {
        const int x = left + qRound(options.hard_wrap_at * space);
        painter.setPen(c_right_margin);
        painter.drawLine(x, clip.top(), x, clip.bottom());
    }

    // Rows of the visible blocks.
    QHash<int, row_t> rows;
    int first = block.blockNumber();
    int last = first;
    for (QTextBlock b = block; b.isValid(); b = b.next())
    {
        if (!b.isVisible())
        {
            continue;
        }
        const row_t row = row_of(m_editor, b);
        if (row.top > clip.bottom())
        {
            break;
        }
        rows.insert(b.blockNumber(), row);
        last = b.blockNumber();
    }

    if (options.indent_guides)
    {
        const int selected = caret_region();
        for (int i = 0; i < all.size(); ++i)
        {
            const fold_region_t& region = all.at(i);
            // Reference IndentGuideRenderer: no guide at column 0 or for folded / single-body regions.
            if (region.comment || region.collapsed || region.indent_column == 0 ||
                region.end_block - region.start_block < 2 || region.end_block <= first || region.start_block >= last)
            {
                continue;
            }
            int y1 = -1;
            int y2 = -1;
            for (int b = qMax(first, region.start_block + 1); b < region.end_block && b <= last; ++b)
            {
                const auto it = rows.constFind(b);
                if (it == rows.cend())
                {
                    continue;
                }
                if (y1 < 0)
                {
                    y1 = it->top;
                }
                y2 = it->top + it->height;
            }
            if (y1 < 0)
            {
                continue;
            }
            const int x = left + qRound(region.indent_column * space) - c_indent_guide_shift;
            painter.fillRect(QRect(x, y1, 1, y2 - y1), i == selected ? c_selected_indent_guide : c_indent_guide);
        }
    }

    // Folded placeholders: a "..." box after the start line, then the trimmed closing line.
    painter.setFont(m_editor->font());
    for (const fold_region_t& region : all)
    {
        if (!region.collapsed || !rows.contains(region.start_block))
        {
            continue;
        }
        const row_t row = rows.value(region.start_block);
        const QTextBlock start = m_editor->document()->findBlockByNumber(region.start_block);
        const QString head = start.text();
        int x = left + qRound(metrics.horizontalAdvance(head));
        if (head.endsWith(QLatin1Char(' ')) || region.comment)
        {
            x += qRound(space);
        }
        const QString dots = QStringLiteral("...");
        const int box_width = qRound(metrics.horizontalAdvance(dots)) + 2;
        const int line_height = qRound(metrics.height());
        const QRect box(x, row.top + (row.height - line_height) / 2, box_width, line_height);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(c_folded_background);
        painter.drawRoundedRect(box, 3, 3);
        painter.setPen(c_folded_text);
        painter.drawText(box, Qt::AlignCenter, dots);
        const QString tail = m_editor->document()->findBlockByNumber(region.end_block).text().trimmed();
        if (!region.comment && !tail.isEmpty())
        {
            painter.setPen(get_palette().editor_text);
            painter.drawText(QRect(box.right() + 1, row.top, 2000, row.height), Qt::AlignVCenter | Qt::AlignLeft, tail);
        }
    }
}

} // namespace ts_ide
