/**
 * @file widgets/diff_viewer.cpp
 * @brief Implementation of the diff viewer.
 */
#include "widgets/diff_viewer.h"
#include "core/theme.h"

#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBlock>
#include <QToolButton>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief One step of an edit script.
 */
enum class e_edit
{
    keep,   ///< Element on both sides.
    remove, ///< Element only on the left.
    add     ///< Element only on the right.
};

/**
 * @brief Myers' O((N+M)D) shortest edit script.
 * @param a Left sequence.
 * @param b Right sequence.
 * @return Edit steps in order.
 */
std::vector<e_edit> myers(const QStringList& a, const QStringList& b)
{
    const int n = static_cast<int>(a.size());
    const int m = static_cast<int>(b.size());
    const int max = n + m;
    const int offset = max + 1;
    std::vector<int> v(2 * max + 3, 0);
    std::vector<std::vector<int>> trace;
    int found_d = -1;
    for (int d = 0; d <= max && found_d < 0; ++d)
    {
        trace.push_back(v);
        for (int k = -d; k <= d; k += 2)
        {
            int x = (k == -d || (k != d && v[offset + k - 1] < v[offset + k + 1])) ? v[offset + k + 1]
                                                                                   : v[offset + k - 1] + 1;
            int y = x - k;
            while (x < n && y < m && a.at(x) == b.at(y))
            {
                ++x;
                ++y;
            }
            v[offset + k] = x;
            if (x >= n && y >= m)
            {
                found_d = d;
                break;
            }
        }
    }
    trace.push_back(v);
    // Backtrack from the end through the saved frontiers.
    std::vector<e_edit> script;
    int x = n;
    int y = m;
    for (int d = found_d; d > 0; --d)
    {
        const std::vector<int>& previous = trace[d];
        const int k = x - y;
        const bool down = k == -d || (k != d && previous[offset + k - 1] < previous[offset + k + 1]);
        const int prev_k = down ? k + 1 : k - 1;
        const int prev_x = previous[offset + prev_k];
        const int prev_y = prev_x - prev_k;
        while (x > prev_x && y > prev_y)
        {
            script.push_back(e_edit::keep);
            --x;
            --y;
        }
        script.push_back(down ? e_edit::add : e_edit::remove);
        x = prev_x;
        y = prev_y;
    }
    while (x > 0 && y > 0)
    {
        script.push_back(e_edit::keep);
        --x;
        --y;
    }
    std::reverse(script.begin(), script.end());
    return script;
}

/**
 * @brief Splits a text into word, whitespace and punctuation tokens for inner fragments.
 * @param text Text.
 * @return Tokens.
 */
QStringList tokens(const QString& text)
{
    static const QRegularExpression c_token(QStringLiteral(R"(\w+|\s+|.)"),
                                            QRegularExpression::DotMatchesEverythingOption);
    QStringList out;
    QRegularExpressionMatchIterator it = c_token.globalMatch(text);
    while (it.hasNext())
    {
        out << it.next().captured();
    }
    return out;
}

/**
 * @brief Blends two colours.
 * @param a     First colour.
 * @param b     Second colour.
 * @param ratio Share of b.
 * @return Mixed colour.
 */
QColor mix(const QColor& a, const QColor& b, double ratio)
{
    return QColor::fromRgbF(static_cast<float>(a.redF() * (1 - ratio) + b.redF() * ratio),
                            static_cast<float>(a.greenF() * (1 - ratio) + b.greenF() * ratio),
                            static_cast<float>(a.blueF() * (1 - ratio) + b.blueF() * ratio));
}

/**
 * @brief Background of a chunk kind (the reference DIFF_INSERTED / DIFF_DELETED / DIFF_MODIFIED).
 * @param kind Chunk kind.
 * @return Colour.
 */
QColor kind_color(e_diff_kind kind)
{
    const palette_t& pal = get_palette();
    switch (kind)
    {
    case e_diff_kind::inserted:
        return pal.diff_added_bg;
    case e_diff_kind::deleted:
        return pal.diff_deleted_bg;
    case e_diff_kind::modified:
        return mix(pal.editor_bg, QColor(0x43, 0x6e, 0xb8), 0.35);
    default:
        return QColor();
    }
}

/**
 * @brief Strip between the two sides painting the connectors of each chunk.
 */
class c_diff_divider : public QWidget
{
public:
    /**
     * @brief Creates the strip.
     * @param left   Left view.
     * @param right  Right view.
     * @param chunks Chunks.
     * @param parent Parent.
     */
    c_diff_divider(QPlainTextEdit* left, QPlainTextEdit* right, const QVector<diff_chunk_t>* chunks, QWidget* parent)
        : QWidget(parent), m_left(left), m_right(right), m_chunks(chunks)
    {
        setFixedWidth(30);
    }

protected:
    /**
     * @brief Paints the connectors.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), get_palette().editor_bg);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto line_y = [](QPlainTextEdit* view, int line, QWidget* to)
        {
            QTextBlock block = view->document()->findBlockByNumber(line);
            const bool past_end = !block.isValid();
            if (past_end)
            {
                block = view->document()->lastBlock();
            }
            QTextCursor cursor(block);
            QRect r = view->cursorRect(cursor);
            const int y = past_end ? r.bottom() + 1 : r.top();
            return view->viewport()->mapTo(to->window(), QPoint(0, y)).y() - to->mapTo(to->window(), QPoint(0, 0)).y();
        };
        for (const diff_chunk_t& chunk : *m_chunks)
        {
            if (chunk.kind == e_diff_kind::equal)
            {
                continue;
            }
            const int lt = line_y(m_left, chunk.left_start, this);
            const int lb = line_y(m_left, chunk.left_start + chunk.left_count, this);
            const int rt = line_y(m_right, chunk.right_start, this);
            const int rb = line_y(m_right, chunk.right_start + chunk.right_count, this);
            QPainterPath path;
            path.moveTo(0, lt);
            path.cubicTo(width() / 2.0, lt, width() / 2.0, rt, width(), rt);
            path.lineTo(width(), qMax(rb, rt + 1));
            path.cubicTo(width() / 2.0, qMax(rb, rt + 1), width() / 2.0, qMax(lb, lt + 1), 0, qMax(lb, lt + 1));
            path.closeSubpath();
            painter.fillPath(path, kind_color(chunk.kind));
        }
    }

private:
    QPlainTextEdit* m_left;                ///< Left view.
    QPlainTextEdit* m_right;               ///< Right view.
    const QVector<diff_chunk_t>* m_chunks; ///< Chunks of the viewer.
};

/**
 * @brief Creates a read-only editor for one side.
 * @param parent Parent.
 * @return Editor.
 */
QPlainTextEdit* make_side(QWidget* parent)
{
    auto* view = new QPlainTextEdit(parent);
    view->setReadOnly(true);
    view->setLineWrapMode(QPlainTextEdit::NoWrap);
    view->setFont(editor_font());
    view->setFrameShape(QFrame::NoFrame);
    view->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    on_theme_changed(view,
                     [view]()
                     {
                         const palette_t& pal = get_palette();
                         view->setStyleSheet(QStringLiteral("QPlainTextEdit { background: %1; color: %2; }")
                                                 .arg(pal.editor_bg.name(), pal.editor_text.name()));
                     });
    return view;
}

/**
 * @brief Maps a line of one side to the other side through the chunks.
 * @param chunks Chunks.
 * @param line   Line on the source side.
 * @param left   True if the source is the left side.
 * @return Line on the other side.
 */
int map_line(const QVector<diff_chunk_t>& chunks, int line, bool left)
{
    for (const diff_chunk_t& chunk : chunks)
    {
        const int start = left ? chunk.left_start : chunk.right_start;
        const int count = left ? chunk.left_count : chunk.right_count;
        const int other_start = left ? chunk.right_start : chunk.left_start;
        const int other_count = left ? chunk.right_count : chunk.left_count;
        if (line < start + qMax(count, 1))
        {
            return other_start + qMin(qMax(0, line - start), qMax(0, other_count - 1));
        }
    }
    return line;
}

} // namespace

QVector<diff_chunk_t> compute_line_diff(const QStringList& left, const QStringList& right)
{
    QVector<diff_chunk_t> chunks;
    int li = 0;
    int ri = 0;
    const auto push = [&chunks](e_diff_kind kind, int ls, int lc, int rs, int rc)
    {
        if (!chunks.isEmpty())
        {
            diff_chunk_t& last = chunks.last();
            const bool same = last.kind == kind || (last.kind != e_diff_kind::equal && kind != e_diff_kind::equal);
            if (same)
            {
                last.left_count += lc;
                last.right_count += rc;
                if (last.kind != kind)
                {
                    last.kind = e_diff_kind::modified;
                }
                return;
            }
        }
        chunks.append(diff_chunk_t { kind, ls, lc, rs, rc });
    };
    for (const e_edit edit : myers(left, right))
    {
        switch (edit)
        {
        case e_edit::keep:
            push(e_diff_kind::equal, li++, 1, ri++, 1);
            break;
        case e_edit::remove:
            push(e_diff_kind::deleted, li++, 1, ri, 0);
            break;
        case e_edit::add:
            push(e_diff_kind::inserted, li, 0, ri++, 1);
            break;
        }
    }
    return chunks;
}

c_diff_viewer::c_diff_viewer(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);

    // Toolbar: Previous / Next Difference, the viewer selector and the difference count.
    auto* toolbar = new QHBoxLayout();
    auto* previous = new QToolButton(this);
    previous->setText(QStringLiteral("↑"));
    previous->setToolTip(tr("Previous Difference (Shift+F7)"));
    previous->setAutoRaise(true);
    auto* next = new QToolButton(this);
    next->setText(QStringLiteral("↓"));
    next->setToolTip(tr("Next Difference (F7)"));
    next->setAutoRaise(true);
    toolbar->addWidget(previous);
    toolbar->addWidget(next);
    m_mode = new QComboBox(this);
    m_mode->addItems({ tr("Side-by-side viewer"), tr("Unified viewer") });
    toolbar->addWidget(m_mode);
    toolbar->addStretch(1);
    m_status = new QLabel(this);
    toolbar->addWidget(m_status);
    root->addLayout(toolbar);
    connect(previous, &QToolButton::clicked, this, [this]() { go_to_difference(false); });
    connect(next, &QToolButton::clicked, this, [this]() { go_to_difference(true); });
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this](int index) { set_unified(index == 1); });

    m_stack = new QStackedWidget(this);
    auto* side_page = new QWidget(m_stack);
    auto* side_layout = new QGridLayout(side_page);
    side_layout->setContentsMargins(0, 0, 0, 0);
    side_layout->setSpacing(0);
    m_left_title = new QLabel(side_page);
    m_right_title = new QLabel(side_page);
    m_left_view = make_side(side_page);
    m_right_view = make_side(side_page);
    m_divider = new c_diff_divider(m_left_view, m_right_view, &m_chunks, side_page);
    side_layout->addWidget(m_left_title, 0, 0);
    side_layout->addWidget(m_right_title, 0, 2);
    side_layout->addWidget(m_left_view, 1, 0);
    side_layout->addWidget(m_divider, 1, 1);
    side_layout->addWidget(m_right_view, 1, 2);
    m_stack->addWidget(side_page);
    m_unified = make_side(m_stack);
    m_stack->addWidget(m_unified);
    root->addWidget(m_stack, 1);

    // Synchronized scrolling through the chunk mapping, like the reference SyncScrollSupport.
    const auto sync = [this](QPlainTextEdit* from, QPlainTextEdit* to, bool left)
    {
        connect(from->verticalScrollBar(), &QScrollBar::valueChanged, this,
                [this, to, left](int value)
                {
                    if (m_syncing)
                    {
                        return;
                    }
                    m_syncing = true;
                    to->verticalScrollBar()->setValue(map_line(m_chunks, value, left));
                    m_syncing = false;
                    m_divider->update();
                });
    };
    sync(m_left_view, m_right_view, true);
    sync(m_right_view, m_left_view, false);
    for (QWidget* view :
         { static_cast<QWidget*>(m_left_view), static_cast<QWidget*>(m_right_view), static_cast<QWidget*>(m_unified) })
    {
        view->installEventFilter(this);
    }
}

void c_diff_viewer::set_texts(const QString& left_title, const QString& left, const QString& right_title,
                              const QString& right)
{
    m_left = left.split(QLatin1Char('\n'));
    m_right = right.split(QLatin1Char('\n'));
    m_chunks = compute_line_diff(m_left, m_right);
    m_left_title->setText(left_title);
    m_right_title->setText(right_title);
    m_current = -1;
    rebuild();
}

void c_diff_viewer::rebuild()
{
    m_left_view->setPlainText(m_left.join(QLatin1Char('\n')));
    m_right_view->setPlainText(m_right.join(QLatin1Char('\n')));
    highlight_side(m_left_view, true);
    highlight_side(m_right_view, false);
    build_unified();
    update_status();
    m_divider->update();
}

void c_diff_viewer::highlight_side(QPlainTextEdit* view, bool left)
{
    QList<QTextEdit::ExtraSelection> selections;
    for (const diff_chunk_t& chunk : m_chunks)
    {
        const int start = left ? chunk.left_start : chunk.right_start;
        const int count = left ? chunk.left_count : chunk.right_count;
        if (chunk.kind == e_diff_kind::equal || count == 0)
        {
            continue;
        }
        const QColor background = kind_color(chunk.kind);
        for (int line = start; line < start + count; ++line)
        {
            QTextEdit::ExtraSelection selection;
            selection.cursor = QTextCursor(view->document()->findBlockByNumber(line));
            selection.format.setBackground(background);
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
            selections << selection;
        }
        if (chunk.kind != e_diff_kind::modified)
        {
            continue;
        }
        // Inner fragments: the changed words of a modified chunk get a stronger background.
        const QString old_text = m_left.mid(chunk.left_start, chunk.left_count).join(QLatin1Char('\n'));
        const QString new_text = m_right.mid(chunk.right_start, chunk.right_count).join(QLatin1Char('\n'));
        const QStringList a = tokens(old_text);
        const QStringList b = tokens(new_text);
        const QTextBlock first = view->document()->findBlockByNumber(start);
        int ai = 0;
        int bi = 0;
        int offset = first.position();
        const QColor strong = mix(background, left ? QColor(0xc7, 0x5d, 0x5d) : QColor(0x5d, 0xa8, 0x6b), 0.45);
        for (const e_edit edit : myers(a, b))
        {
            if (edit == e_edit::keep)
            {
                offset += static_cast<int>((left ? a.at(ai) : b.at(bi)).size());
                ++ai;
                ++bi;
                continue;
            }
            const bool mine = left ? edit == e_edit::remove : edit == e_edit::add;
            const QString token = edit == e_edit::remove ? a.at(ai++) : b.at(bi++);
            if (!mine)
            {
                continue;
            }
            if (!token.trimmed().isEmpty())
            {
                QTextEdit::ExtraSelection selection;
                selection.cursor = QTextCursor(view->document());
                selection.cursor.setPosition(offset);
                selection.cursor.setPosition(offset + static_cast<int>(token.size()), QTextCursor::KeepAnchor);
                selection.format.setBackground(strong);
                selections << selection;
            }
            offset += static_cast<int>(token.size());
        }
    }
    view->setExtraSelections(selections);
}

void c_diff_viewer::build_unified()
{
    // The unified viewer interleaves the deleted (left) lines above the inserted (right) lines of each chunk.
    QStringList lines;
    QList<QPair<int, QColor>> backgrounds;
    m_unified_rows.clear();
    for (const diff_chunk_t& chunk : m_chunks)
    {
        m_unified_rows << static_cast<int>(lines.size());
        if (chunk.kind == e_diff_kind::equal)
        {
            lines << m_right.mid(chunk.right_start, chunk.right_count);
            continue;
        }
        for (int i = 0; i < chunk.left_count; ++i)
        {
            backgrounds.append({ static_cast<int>(lines.size()), get_palette().diff_deleted_bg });
            lines << m_left.at(chunk.left_start + i);
        }
        for (int i = 0; i < chunk.right_count; ++i)
        {
            backgrounds.append({ static_cast<int>(lines.size()), get_palette().diff_added_bg });
            lines << m_right.at(chunk.right_start + i);
        }
    }
    m_unified->setPlainText(lines.join(QLatin1Char('\n')));
    QList<QTextEdit::ExtraSelection> selections;
    for (const auto& [row, color] : backgrounds)
    {
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(m_unified->document()->findBlockByNumber(row));
        selection.format.setBackground(color);
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selections << selection;
    }
    m_unified->setExtraSelections(selections);
}

void c_diff_viewer::set_unified(bool unified)
{
    m_stack->setCurrentIndex(unified ? 1 : 0);
    if (m_mode->currentIndex() != (unified ? 1 : 0))
    {
        m_mode->setCurrentIndex(unified ? 1 : 0);
    }
}

int c_diff_viewer::difference_count() const
{
    return static_cast<int>(std::count_if(m_chunks.begin(), m_chunks.end(),
                                          [](const diff_chunk_t& chunk) { return chunk.kind != e_diff_kind::equal; }));
}

bool c_diff_viewer::go_to_difference(bool forward)
{
    QVector<int> differences;
    for (int i = 0; i < m_chunks.size(); ++i)
    {
        if (m_chunks.at(i).kind != e_diff_kind::equal)
        {
            differences << i;
        }
    }
    const int position = static_cast<int>(differences.indexOf(m_current));
    const int target = forward ? position + 1 : (position < 0 ? -1 : position - 1);
    if (target < 0 || target >= differences.size())
    {
        return false;
    }
    m_current = differences.at(target);
    const diff_chunk_t& chunk = m_chunks.at(m_current);
    const auto place = [](QPlainTextEdit* view, int line)
    {
        QTextCursor cursor(view->document()->findBlockByNumber(line));
        view->setTextCursor(cursor);
        view->centerCursor();
    };
    if (m_stack->currentIndex() == 0)
    {
        m_syncing = true;
        place(m_left_view, chunk.left_start);
        place(m_right_view, chunk.right_start);
        m_syncing = false;
        m_divider->update();
    }
    else
    {
        place(m_unified, m_unified_rows.value(m_current));
    }
    update_status();
    return true;
}

void c_diff_viewer::update_status()
{
    const int count = difference_count();
    m_status->setText(count == 0 ? tr("Contents are identical")
                                 : (count == 1 ? tr("1 difference") : tr("%1 differences").arg(count)));
}

bool c_diff_viewer::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress)
    {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_F7)
        {
            go_to_difference(!(key->modifiers() & Qt::ShiftModifier));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void show_text_diff_dialog(QWidget* parent, const QString& title, const QString& left_title, const QString& left,
                           const QString& right_title, const QString& right)
{
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(title);
    dialog->resize(1200, 760);
    auto* layout = new QVBoxLayout(dialog);
    auto* viewer = new c_diff_viewer(dialog);
    viewer->set_texts(left_title, left, right_title, right);
    layout->addWidget(viewer);
    on_theme_changed(
        dialog, [dialog]()
        { dialog->setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(get_palette().window_bg.name())); });
    dialog->show();
    viewer->go_to_difference(true);
}

void show_unified_diff_dialog(QWidget* parent, const QString& title, const QString& diff)
{
    // Split the unified diff into files, and each file's hunks into an old and a new side.
    struct file_t
    {
        QString name;
        QStringList left;
        QStringList right;
    };
    QList<file_t> files;
    for (const QString& line : diff.split(QLatin1Char('\n')))
    {
        if (line.startsWith(QLatin1String("diff ")) || files.isEmpty())
        {
            files.append(file_t { line.section(QLatin1String(" b/"), -1), {}, {} });
            if (line.startsWith(QLatin1String("diff ")))
            {
                continue;
            }
        }
        file_t& file = files.last();
        if (line.startsWith(QLatin1String("+++ ")) || line.startsWith(QLatin1String("--- ")) ||
            line.startsWith(QLatin1String("index ")) || line.startsWith(QLatin1String("new file")) ||
            line.startsWith(QLatin1String("deleted file")) || line.startsWith(QLatin1String("similarity")) ||
            line.startsWith(QLatin1String("\\ ")))
        {
            if (line.startsWith(QLatin1String("+++ b/")))
            {
                file.name = line.mid(6);
            }
            continue;
        }
        if (line.startsWith(QLatin1String("@@")))
        {
            // Hunk separators show as the reference's collapsed "unchanged lines" marker on both sides.
            if (!file.left.isEmpty() || !file.right.isEmpty())
            {
                file.left << QStringLiteral("⋯");
                file.right << QStringLiteral("⋯");
            }
            continue;
        }
        if (line.startsWith(QLatin1Char('-')))
        {
            file.left << line.mid(1);
        }
        else if (line.startsWith(QLatin1Char('+')))
        {
            file.right << line.mid(1);
        }
        else
        {
            file.left << line.mid(1);
            file.right << line.mid(1);
        }
    }
    files.erase(std::remove_if(files.begin(), files.end(),
                               [](const file_t& f) { return f.left.isEmpty() && f.right.isEmpty(); }),
                files.end());

    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QObject::tr("Diff: %1").arg(title));
    dialog->resize(1300, 780);
    auto* layout = new QHBoxLayout(dialog);
    auto* viewer = new c_diff_viewer(dialog);
    if (files.size() > 1)
    {
        auto* splitter = new QSplitter(dialog);
        auto* list = new QListWidget(splitter);
        for (const file_t& file : files)
        {
            list->addItem(file.name);
        }
        splitter->addWidget(viewer);
        splitter->setSizes({ 260, 1040 });
        layout->addWidget(splitter);
        QObject::connect(list, &QListWidget::currentRowChanged, viewer,
                         [viewer, files](int row)
                         {
                             if (row >= 0 && row < files.size())
                             {
                                 viewer->set_texts(files.at(row).name, files.at(row).left.join(QLatin1Char('\n')),
                                                   files.at(row).name, files.at(row).right.join(QLatin1Char('\n')));
                                 viewer->go_to_difference(true);
                             }
                         });
        list->setCurrentRow(0);
    }
    else
    {
        layout->addWidget(viewer);
        const file_t file = files.value(0);
        viewer->set_texts(file.name, file.left.join(QLatin1Char('\n')), file.name, file.right.join(QLatin1Char('\n')));
        viewer->go_to_difference(true);
    }
    on_theme_changed(
        dialog, [dialog]()
        { dialog->setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(get_palette().window_bg.name())); });
    dialog->show();
}

} // namespace ts_ide
