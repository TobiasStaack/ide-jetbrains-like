/**
 * @file terminal/terminal_view.cpp
 * @brief Implementation of c_terminal_view.
 */
#include "terminal/terminal_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "terminal/pty.h"
#include "terminal/vt_screen.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>

namespace ts_ide
{

namespace
{

/// Horizontal padding inside the viewport (measured: text starts 13 px right of the island edge).
constexpr int k_padding_x = 13;
/// Vertical padding (measured: first row starts 3 px below the header).
constexpr int k_padding_y = 3;

/// IntelliJ Islands Dark terminal ANSI colours, measured from a fastfetch colour bar in the real IDE.
const QColor k_ansi[16] = { QColor(0x1e, 0x1f, 0x22), QColor(0xba, 0x3f, 0x4b), QColor(0x28, 0x87, 0x20),
                            QColor(0xa6, 0x69, 0x00), QColor(0x13, 0x4e, 0xbf), QColor(0x84, 0x3a, 0xe0),
                            QColor(0x00, 0x85, 0x76), QColor(0xce, 0xd0, 0xd6), QColor(0x4e, 0x51, 0x57),
                            QColor(0xff, 0x47, 0x5a), QColor(0x48, 0xe5, 0x39), QColor(0xff, 0xbf, 0x00),
                            QColor(0x1a, 0xaf, 0xff), QColor(0xb4, 0x59, 0xff), QColor(0x22, 0xe5, 0xcf),
                            QColor(0xff, 0xff, 0xff) };

/**
 * @brief xterm 256-colour palette entry.
 * @param index Index 0–255.
 * @return Colour.
 */
QColor xterm_color(int index)
{
    if (index < 16)
    {
        return k_ansi[index];
    }
    if (index < 232)
    {
        const int i = index - 16;
        auto level = [](int v) { return v == 0 ? 0 : 55 + v * 40; };
        return QColor(level(i / 36), level((i / 6) % 6), level(i % 6));
    }
    const int gray = 8 + (index - 232) * 10;
    return QColor(gray, gray, gray);
}

/**
 * @brief Modifier parameter for xterm key sequences (1 + shift + 2·alt + 4·ctrl).
 * @param modifiers Qt modifiers.
 * @return Parameter (1 = none).
 */
int modifier_param(Qt::KeyboardModifiers modifiers)
{
    int value = 1;
    if (modifiers & Qt::ShiftModifier)
    {
        value += 1;
    }
    if (modifiers & Qt::AltModifier)
    {
        value += 2;
    }
    if (modifiers & Qt::ControlModifier)
    {
        value += 4;
    }
    return value;
}

} // namespace

c_terminal_view::c_terminal_view(const QString& directory, const QStringList& command, QWidget* parent)
    : QAbstractScrollArea(parent), m_screen(std::make_unique<c_vt_screen>(80, 24)), m_directory(directory),
      m_command(command)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setMouseTracking(true);
    viewport()->setAutoFillBackground(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         QPalette palette = this->palette();
                         palette.setColor(QPalette::Base, pal.editor_bg);
                         palette.setColor(QPalette::Window, pal.editor_bg);
                         setPalette(palette);
                     });

    m_font = editor_font();
    m_bold_font = m_font;
    m_bold_font.setWeight(QFont::Bold);
    const QFontMetrics metrics(m_font);
    m_cell_width = metrics.horizontalAdvance(QLatin1Char('W'));
    m_cell_height = qRound(m_font.pixelSize() * 18.0 / 13.0); // 18 px rows at 13 px, measured in IntelliJ
    m_ascent = metrics.ascent() + (m_cell_height - metrics.height()) / 2;

    m_blink = new QTimer(this);
    m_blink->setInterval(530);
    connect(m_blink, &QTimer::timeout, this,
            [this]()
            {
                m_cursor_on = !m_cursor_on;
                viewport()->update();
            });

    connect(verticalScrollBar(), &QScrollBar::valueChanged, viewport(), qOverload<>(&QWidget::update));

    m_pty = new c_pty(this);
    connect(m_pty, &c_pty::received, this, &c_terminal_view::on_output);
    connect(m_pty, &c_pty::finished, this,
            [this](int code)
            {
                m_exited = true;
                viewport()->update();
                emit shell_finished(code);
            });
    // Start once the real size is known so the shell's first prompt uses the right width.
    QTimer::singleShot(0, this,
                       [this]()
                       {
                           update_size();
                           if (!m_pty->start(m_command, m_directory, m_screen->columns(), m_screen->rows()))
                           {
                               on_output(QByteArrayLiteral("\x1b[31mFailed to start the shell\x1b[0m\r\n"));
                           }
                       });
}

c_terminal_view::~c_terminal_view() = default;

void c_terminal_view::on_output(const QByteArray& data)
{
    const QString old_title = m_screen->title();
    m_screen->feed(data);
    const QByteArray replies = m_screen->take_replies();
    if (!replies.isEmpty())
    {
        m_pty->write(replies);
    }
    if (m_screen->title() != old_title)
    {
        emit title_changed(m_screen->title());
    }
    m_cursor_on = true;
    update_scrollbar();
    viewport()->update();
}

void c_terminal_view::update_size()
{
    const int columns = qMax(2, (viewport()->width() - 2 * k_padding_x) / m_cell_width);
    const int rows = qMax(2, (viewport()->height() - 2 * k_padding_y) / m_cell_height);
    if (columns == m_screen->columns() && rows == m_screen->rows())
    {
        return;
    }
    m_screen->resize(columns, rows);
    m_pty->resize(columns, rows);
    update_scrollbar();
}

void c_terminal_view::update_scrollbar()
{
    QScrollBar* bar = verticalScrollBar();
    const bool at_bottom = bar->value() >= bar->maximum();
    bar->setRange(0, m_screen->scrollback_size());
    bar->setPageStep(m_screen->rows());
    bar->setSingleStep(1);
    if (at_bottom)
    {
        bar->setValue(bar->maximum());
    }
}

void c_terminal_view::send(const QByteArray& data)
{
    if (m_exited)
    {
        return;
    }
    m_pty->write(data);
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    m_cursor_on = true;
    m_blink->start();
}

void c_terminal_view::execute(const QString& command)
{
    send(command.toUtf8() + '\r');
}

void c_terminal_view::focus_input()
{
    setFocus(Qt::OtherFocusReason);
}

void c_terminal_view::interrupt()
{
    send(QByteArrayLiteral("\x03"));
}

QString c_terminal_view::current_directory() const
{
    const QString dir = m_pty->current_directory();
    if (!dir.isEmpty())
    {
        return dir;
    }
    return m_screen->reported_directory().isEmpty() ? m_directory : m_screen->reported_directory();
}

bool c_terminal_view::has_running_command() const
{
    return m_pty->has_running_command();
}

QColor c_terminal_view::color(quint32 value, bool foreground, bool bold) const
{
    if (value == 0)
    {
        return foreground ? get_palette().editor_text : get_palette().editor_bg;
    }
    if (value & 0x2000000u)
    {
        return QColor::fromRgb(value & 0xffffffu);
    }
    int index = static_cast<int>(value & 0xffu);
    if (bold && foreground && index < 8)
    {
        index += 8; // bold palette colours are drawn bright, like xterm / JediTerm
    }
    return xterm_color(index);
}

bool c_terminal_view::is_selected(int column, int line) const
{
    if (!m_has_selection)
    {
        return false;
    }
    QPoint a = m_sel_anchor;
    QPoint b = m_sel_end;
    if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x()))
    {
        std::swap(a, b);
    }
    if (line < a.y() || line > b.y())
    {
        return false;
    }
    if (line == a.y() && column < a.x())
    {
        return false;
    }
    if (line == b.y() && column > b.x())
    {
        return false;
    }
    return true;
}

void c_terminal_view::paintEvent(QPaintEvent* /*event*/)
{
    const palette_t& pal = get_palette();
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), pal.editor_bg);

    const int first = verticalScrollBar()->value();
    const int history = m_screen->scrollback_size();
    const bool reverse = m_screen->reverse_video();
    const QColor selection(0x21, 0x42, 0x83);

    for (int row = 0; row < m_screen->rows(); ++row)
    {
        const int absolute = first + row;
        if (absolute >= history + m_screen->rows())
        {
            break;
        }
        const line_t& line = m_screen->line(absolute);
        const int y = k_padding_y + row * m_cell_height;
        const int count = qMin<int>(line.cells.size(), m_screen->columns());

        // Backgrounds (runs of equal colour).
        for (int x = 0; x < count;)
        {
            const cell_t& cell = line.cells[x];
            const bool inverse = ((cell.flags & cell_inverse) != 0) != reverse;
            QColor bg = inverse ? color(cell.fg, true, cell.flags & cell_bold) : color(cell.bg, false, false);
            if (is_selected(x, absolute))
            {
                bg = selection;
            }
            int end = x + 1;
            while (end < count)
            {
                const cell_t& next = line.cells[end];
                const bool next_inverse = ((next.flags & cell_inverse) != 0) != reverse;
                QColor next_bg =
                    next_inverse ? color(next.fg, true, next.flags & cell_bold) : color(next.bg, false, false);
                if (is_selected(end, absolute))
                {
                    next_bg = selection;
                }
                if (next_bg != bg)
                {
                    break;
                }
                ++end;
            }
            if (bg != pal.editor_bg)
            {
                painter.fillRect(QRect(k_padding_x + x * m_cell_width, y, (end - x) * m_cell_width, m_cell_height), bg);
            }
            x = end;
        }

        // Text (runs of equal attributes; wide characters drawn individually).
        for (int x = 0; x < count;)
        {
            const cell_t& cell = line.cells[x];
            if (cell.width == 0 || cell.ch == U' ' || (cell.flags & cell_hidden))
            {
                if (cell.flags & (cell_underline | cell_strike))
                {
                    // underline on blanks still has to be drawn
                }
                else
                {
                    ++x;
                    continue;
                }
            }
            const bool inverse = ((cell.flags & cell_inverse) != 0) != reverse;
            QColor fg = inverse ? color(cell.bg, false, false) : color(cell.fg, true, cell.flags & cell_bold);
            if (inverse && cell.bg == 0)
            {
                fg = pal.editor_bg;
            }
            if (cell.flags & cell_dim)
            {
                fg.setAlphaF(0.6);
            }
            QString run;
            int end = x;
            while (end < count)
            {
                const cell_t& next = line.cells[end];
                if (next.flags != cell.flags || next.fg != cell.fg || next.bg != cell.bg || next.width != 1)
                {
                    break;
                }
                const char32_t ch = next.ch;
                run += QString::fromUcs4(&ch, 1);
                ++end;
            }
            if (end == x)
            {
                // Single wide character.
                const char32_t ch = cell.ch;
                run = QString::fromUcs4(&ch, 1);
                end = x + qMax<int>(1, cell.width);
            }
            QFont font = (cell.flags & cell_bold) ? m_bold_font : m_font;
            font.setItalic(cell.flags & cell_italic);
            font.setUnderline(cell.flags & cell_underline);
            font.setStrikeOut(cell.flags & cell_strike);
            painter.setFont(font);
            painter.setPen(fg);
            const int px = k_padding_x + x * m_cell_width;
            if (cell.width == 2)
            {
                painter.drawText(QRect(px, y, 2 * m_cell_width, m_cell_height), Qt::AlignCenter, run);
            }
            else
            {
                // Draw cell by cell positioned on the grid so fallback glyphs cannot shift the columns.
                const QFontMetrics fm(font);
                const bool monospaced = fm.horizontalAdvance(run) == run.size() * m_cell_width;
                if (monospaced)
                {
                    painter.drawText(px, y + m_ascent, run);
                }
                else
                {
                    for (int i = 0; i < run.size(); ++i)
                    {
                        painter.drawText(px + i * m_cell_width, y + m_ascent, run.mid(i, 1));
                    }
                }
            }
            x = end;
        }
    }

    // Cursor: block when focused (blinking), outline when not focused — like JediTerm.
    const int cursor_line = history + m_screen->cursor_row();
    const int cursor_row = cursor_line - first;
    if (!m_exited && m_screen->cursor_visible() && cursor_row >= 0 && cursor_row < m_screen->rows())
    {
        const QRect r(k_padding_x + m_screen->cursor_column() * m_cell_width, k_padding_y + cursor_row * m_cell_height,
                      m_cell_width, m_cell_height);
        if (hasFocus())
        {
            if (m_cursor_on)
            {
                painter.fillRect(r, QColor(0xce, 0xd0, 0xd6));
                const cell_t& cell = m_screen->line(cursor_line).cells.value(m_screen->cursor_column());
                if (cell.ch != U' ' && cell.ch != 0)
                {
                    painter.setFont((cell.flags & cell_bold) ? m_bold_font : m_font);
                    painter.setPen(pal.editor_bg);
                    const char32_t ch = cell.ch;
                    painter.drawText(r.left(), r.top() + m_ascent, QString::fromUcs4(&ch, 1));
                }
            }
        }
        else
        {
            painter.setPen(QColor(0xce, 0xd0, 0xd6));
            painter.drawRect(r.adjusted(0, 0, -1, -1));
        }
    }
}

void c_terminal_view::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    update_size();
}

bool c_terminal_view::event(QEvent* event)
{
    // Like IntelliJ's "Override IDE shortcuts": keys go to the shell, except a few IDE ones.
    if (event->type() == QEvent::ShortcutOverride)
    {
        const QKeyCombination combo = static_cast<QKeyEvent*>(event)->keyCombination();
        const bool ide_key = combo == QKeyCombination(Qt::AltModifier, Qt::Key_F12) ||
                             combo == QKeyCombination(Qt::AltModifier, Qt::Key_1) ||
                             combo == QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_T);
        if (!ide_key)
        {
            event->accept();
            return true;
        }
    }
    return QAbstractScrollArea::event(event);
}

bool c_terminal_view::focusNextPrevChild(bool /*next*/)
{
    return false; // Tab belongs to the shell (completion)
}

void c_terminal_view::keyPressEvent(QKeyEvent* event)
{
    const Qt::KeyboardModifiers mods =
        event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    const int key = event->key();
    const bool ctrl = mods & Qt::ControlModifier;
    const bool shift = mods & Qt::ShiftModifier;
    const bool alt = mods & Qt::AltModifier;

    // Terminal-local shortcuts (JediTerm defaults).
    if (ctrl && shift && key == Qt::Key_C)
    {
        copy();
        return;
    }
    if ((ctrl && shift && key == Qt::Key_V) || (shift && key == Qt::Key_Insert))
    {
        paste();
        return;
    }
    if (shift && !ctrl && (key == Qt::Key_PageUp || key == Qt::Key_PageDown))
    {
        verticalScrollBar()->setValue(verticalScrollBar()->value() +
                                      (key == Qt::Key_PageUp ? -1 : 1) * m_screen->rows());
        return;
    }
    if (ctrl && !shift && key == Qt::Key_C && m_has_selection)
    {
        copy(); // Ctrl+C copies when something is selected (IntelliJ behaviour), otherwise SIGINT.
        m_has_selection = false;
        viewport()->update();
        return;
    }

    m_has_selection = false;
    const int m = modifier_param(mods);
    auto csi_key = [&](const char* final, bool app_capable) -> QByteArray
    {
        if (m > 1)
        {
            return QStringLiteral("\x1b[1;%1%2").arg(m).arg(QLatin1String(final)).toLatin1();
        }
        if (app_capable && m_screen->application_cursor())
        {
            return QByteArray("\x1bO") + final;
        }
        return QByteArray("\x1b[") + final;
    };
    auto tilde_key = [&](int code) -> QByteArray
    {
        if (m > 1)
        {
            return QStringLiteral("\x1b[%1;%2~").arg(code).arg(m).toLatin1();
        }
        return QStringLiteral("\x1b[%1~").arg(code).toLatin1();
    };

    QByteArray out;
    switch (key)
    {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        out = alt ? "\x1b\r" : "\r";
        break;
    case Qt::Key_Backspace:
        out = ctrl ? "\x08" : (alt ? "\x1b\x7f" : "\x7f");
        break;
    case Qt::Key_Tab:
        out = "\t";
        break;
    case Qt::Key_Backtab:
        out = "\x1b[Z";
        break;
    case Qt::Key_Escape:
        out = "\x1b";
        break;
    case Qt::Key_Up:
        out = csi_key("A", true);
        break;
    case Qt::Key_Down:
        out = csi_key("B", true);
        break;
    case Qt::Key_Right:
        out = csi_key("C", true);
        break;
    case Qt::Key_Left:
        out = csi_key("D", true);
        break;
    case Qt::Key_Home:
        out = csi_key("H", true);
        break;
    case Qt::Key_End:
        out = csi_key("F", true);
        break;
    case Qt::Key_Insert:
        out = tilde_key(2);
        break;
    case Qt::Key_Delete:
        out = tilde_key(3);
        break;
    case Qt::Key_PageUp:
        out = tilde_key(5);
        break;
    case Qt::Key_PageDown:
        out = tilde_key(6);
        break;
    case Qt::Key_F1:
        out = m > 1 ? csi_key("P", false) : QByteArray("\x1bOP");
        break;
    case Qt::Key_F2:
        out = m > 1 ? csi_key("Q", false) : QByteArray("\x1bOQ");
        break;
    case Qt::Key_F3:
        out = m > 1 ? csi_key("R", false) : QByteArray("\x1bOR");
        break;
    case Qt::Key_F4:
        out = m > 1 ? csi_key("S", false) : QByteArray("\x1bOS");
        break;
    case Qt::Key_F5:
        out = tilde_key(15);
        break;
    case Qt::Key_F6:
        out = tilde_key(17);
        break;
    case Qt::Key_F7:
        out = tilde_key(18);
        break;
    case Qt::Key_F8:
        out = tilde_key(19);
        break;
    case Qt::Key_F9:
        out = tilde_key(20);
        break;
    case Qt::Key_F10:
        out = tilde_key(21);
        break;
    case Qt::Key_F11:
        out = tilde_key(23);
        break;
    case Qt::Key_F12:
        out = tilde_key(24);
        break;
    default:
        if (ctrl && !shift && key >= Qt::Key_A && key <= Qt::Key_Z)
        {
            out = QByteArray(1, static_cast<char>(key - Qt::Key_A + 1));
        }
        else if (ctrl && key == Qt::Key_Space)
        {
            out = QByteArray(1, '\0');
        }
        else if (ctrl && key == Qt::Key_BracketLeft)
        {
            out = "\x1b";
        }
        else if (ctrl && key == Qt::Key_Backslash)
        {
            out = "\x1c";
        }
        else if (ctrl && key == Qt::Key_BracketRight)
        {
            out = "\x1d";
        }
        else if (ctrl && (key == Qt::Key_AsciiCircum || key == Qt::Key_6))
        {
            out = "\x1e";
        }
        else if (ctrl && (key == Qt::Key_Underscore || key == Qt::Key_Minus || key == Qt::Key_Slash))
        {
            out = "\x1f";
        }
        else if (!event->text().isEmpty())
        {
            out = event->text().toUtf8();
        }
        if (alt && !out.isEmpty() && !ctrl)
        {
            out.prepend('\x1b');
        }
        else if (alt && ctrl && !out.isEmpty())
        {
            out.prepend('\x1b');
        }
        break;
    }
    if (out.isEmpty())
    {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    send(out);
}

void c_terminal_view::inputMethodEvent(QInputMethodEvent* event)
{
    if (!event->commitString().isEmpty())
    {
        send(event->commitString().toUtf8());
    }
    event->accept();
}

QPoint c_terminal_view::cell_at(const QPoint& pos) const
{
    const int column = qBound(0, (pos.x() - k_padding_x) / m_cell_width, m_screen->columns() - 1);
    const int row = qBound(0, (pos.y() - k_padding_y) / m_cell_height, m_screen->rows() - 1);
    return { column, verticalScrollBar()->value() + row };
}

bool c_terminal_view::report_mouse(int button, const QPoint& cell, bool press, bool motion,
                                   Qt::KeyboardModifiers modifiers)
{
    if (m_screen->mouse_mode() == 0)
    {
        return false;
    }
    if (motion && m_screen->mouse_mode() == 1000)
    {
        return true; // only clicks requested; swallow motion
    }
    const int row = cell.y() - m_screen->scrollback_size();
    if (row < 0)
    {
        return true;
    }
    int code = button;
    if (motion)
    {
        code += 32;
    }
    if (modifiers & Qt::ShiftModifier)
    {
        code += 4;
    }
    if (modifiers & Qt::AltModifier)
    {
        code += 8;
    }
    if (modifiers & Qt::ControlModifier)
    {
        code += 16;
    }
    QByteArray out;
    if (m_screen->sgr_mouse())
    {
        out = QStringLiteral("\x1b[<%1;%2;%3%4")
                  .arg(code)
                  .arg(cell.x() + 1)
                  .arg(row + 1)
                  .arg(press ? QLatin1Char('M') : QLatin1Char('m'))
                  .toLatin1();
    }
    else
    {
        out = "\x1b[M";
        out += static_cast<char>(32 + (press ? code : 3 + (code & ~3)));
        out += static_cast<char>(32 + qMin(cell.x() + 1, 223));
        out += static_cast<char>(32 + qMin(row + 1, 223));
    }
    m_pty->write(out);
    return true;
}

void c_terminal_view::mousePressEvent(QMouseEvent* event)
{
    setFocus(Qt::MouseFocusReason);
    const QPoint cell = cell_at(event->position().toPoint());
    // Shift bypasses mouse reporting so text can still be selected in vim / htop.
    if (!(event->modifiers() & Qt::ShiftModifier))
    {
        const int button = event->button() == Qt::LeftButton     ? 0
                           : event->button() == Qt::MiddleButton ? 1
                           : event->button() == Qt::RightButton  ? 2
                                                                 : -1;
        if (button >= 0 && m_screen->mouse_mode() != 0)
        {
            m_mouse_button = button;
            report_mouse(button, cell, true, false, event->modifiers());
            return;
        }
    }
    if (event->button() == Qt::LeftButton)
    {
        if ((event->modifiers() & Qt::ControlModifier) && open_reference(cell))
        {
            return;
        }
        m_selecting = true;
        m_has_selection = false;
        m_sel_anchor = cell;
        m_sel_end = cell;
        viewport()->update();
    }
    else if (event->button() == Qt::MiddleButton)
    {
        const QString text = QApplication::clipboard()->text(QClipboard::Selection);
        if (!text.isEmpty())
        {
            send(text.toUtf8());
        }
    }
}

void c_terminal_view::mouseMoveEvent(QMouseEvent* event)
{
    const QPoint cell = cell_at(event->position().toPoint());
    if (m_mouse_button >= 0 || (m_screen->mouse_mode() == 1003 && !(event->modifiers() & Qt::ShiftModifier)))
    {
        report_mouse(m_mouse_button >= 0 ? m_mouse_button : 3, cell, true, true, event->modifiers());
        return;
    }
    if (m_selecting)
    {
        // Auto-scroll while dragging above / below the viewport.
        if (event->position().y() < 0)
        {
            verticalScrollBar()->setValue(verticalScrollBar()->value() - 1);
        }
        else if (event->position().y() > viewport()->height())
        {
            verticalScrollBar()->setValue(verticalScrollBar()->value() + 1);
        }
        m_sel_end = cell_at(event->position().toPoint());
        m_has_selection = m_sel_end != m_sel_anchor;
        viewport()->update();
    }
    viewport()->setCursor((event->modifiers() & Qt::ControlModifier) ? Qt::PointingHandCursor : Qt::IBeamCursor);
}

void c_terminal_view::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_mouse_button >= 0)
    {
        report_mouse(m_mouse_button, cell_at(event->position().toPoint()), false, false, event->modifiers());
        m_mouse_button = -1;
        return;
    }
    if (m_selecting && m_has_selection)
    {
        // X11 primary selection, like every Linux terminal.
        QPoint a = m_sel_anchor;
        QPoint b = m_sel_end;
        if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x()))
        {
            std::swap(a, b);
        }
        QApplication::clipboard()->setText(m_screen->text(a.y(), a.x(), b.y(), b.x()), QClipboard::Selection);
    }
    m_selecting = false;
}

void c_terminal_view::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (m_screen->mouse_mode() != 0 && !(event->modifiers() & Qt::ShiftModifier))
    {
        mousePressEvent(event);
        return;
    }
    // Select the word under the cursor (path characters count as word characters).
    const QPoint cell = cell_at(event->position().toPoint());
    const line_t& line = m_screen->line(cell.y());
    auto word_char = [&line](int x)
    {
        if (x < 0 || x >= line.cells.size())
        {
            return false;
        }
        const char32_t c = line.cells[x].ch;
        return c != U' ' && c != 0 && c != U'"' && c != U'\'' && c != U'(' && c != U')' && c != U'<' && c != U'>';
    };
    if (!word_char(cell.x()))
    {
        return;
    }
    int start = cell.x();
    int end = cell.x();
    while (word_char(start - 1))
    {
        --start;
    }
    while (word_char(end + 1))
    {
        ++end;
    }
    m_sel_anchor = QPoint(start, cell.y());
    m_sel_end = QPoint(end, cell.y());
    m_has_selection = true;
    m_selecting = false;
    viewport()->update();
}

void c_terminal_view::wheelEvent(QWheelEvent* event)
{
    const int steps = event->angleDelta().y() / 40; // three lines per notch
    if (steps == 0)
    {
        return;
    }
    const QPoint cell = cell_at(event->position().toPoint());
    if (m_screen->mouse_mode() != 0 && !(event->modifiers() & Qt::ShiftModifier))
    {
        for (int i = 0; i < qAbs(steps); ++i)
        {
            report_mouse(steps > 0 ? 64 : 65, cell, true, false, event->modifiers());
        }
        return;
    }
    if (m_screen->alternate_screen())
    {
        // xterm "alternateScroll": wheel becomes arrow keys in less / man / git log.
        const QByteArray arrow =
            m_screen->application_cursor() ? (steps > 0 ? "\x1bOA" : "\x1bOB") : (steps > 0 ? "\x1b[A" : "\x1b[B");
        for (int i = 0; i < qAbs(steps); ++i)
        {
            m_pty->write(arrow);
        }
        return;
    }
    verticalScrollBar()->setValue(verticalScrollBar()->value() - steps);
}

void c_terminal_view::focusInEvent(QFocusEvent* event)
{
    QAbstractScrollArea::focusInEvent(event);
    m_cursor_on = true;
    m_blink->start();
    viewport()->update();
}

void c_terminal_view::focusOutEvent(QFocusEvent* event)
{
    QAbstractScrollArea::focusOutEvent(event);
    m_blink->stop();
    viewport()->update();
}

void c_terminal_view::copy()
{
    if (!m_has_selection)
    {
        return;
    }
    QPoint a = m_sel_anchor;
    QPoint b = m_sel_end;
    if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x()))
    {
        std::swap(a, b);
    }
    QApplication::clipboard()->setText(m_screen->text(a.y(), a.x(), b.y(), b.x()));
}

void c_terminal_view::paste()
{
    QString text = QApplication::clipboard()->text();
    if (text.isEmpty())
    {
        return;
    }
    text.replace(QLatin1String("\r\n"), QLatin1String("\r")).replace(QLatin1Char('\n'), QLatin1Char('\r'));
    QByteArray data = text.toUtf8();
    if (m_screen->bracketed_paste())
    {
        data = "\x1b[200~" + data.replace("\x1b[201~", "") + "\x1b[201~";
    }
    send(data);
}

void c_terminal_view::clear_buffer()
{
    m_screen->clear_buffer();
    m_has_selection = false;
    update_scrollbar();
    // Let the shell redraw its prompt (Ctrl+L) — same effect as JediTerm's "Clear Buffer".
    send(QByteArrayLiteral("\x0c"));
    viewport()->update();
}

void c_terminal_view::select_all()
{
    m_sel_anchor = QPoint(0, 0);
    m_sel_end = QPoint(m_screen->columns() - 1, m_screen->scrollback_size() + m_screen->cursor_row());
    m_has_selection = true;
    viewport()->update();
}

bool c_terminal_view::open_reference(const QPoint& cell)
{
    const line_t& line = m_screen->line(cell.y());
    QString text;
    for (const cell_t& c : line.cells)
    {
        const char32_t ch = c.ch == 0 ? U' ' : c.ch;
        text += QString::fromUcs4(&ch, 1);
    }
    // URLs.
    static const QRegularExpression url_re(QStringLiteral(R"((https?|file)://[^\s'"<>]+)"));
    for (auto it = url_re.globalMatch(text); it.hasNext();)
    {
        const auto match = it.next();
        if (cell.x() >= match.capturedStart() && cell.x() < match.capturedEnd())
        {
            QDesktopServices::openUrl(QUrl(match.captured()));
            return true;
        }
    }
    // path[:line[:column]] relative to the shell's current directory.
    static const QRegularExpression path_re(QStringLiteral(R"(([~\w./\-+@]+\.?[\w\-+]*)(?::(\d+))?(?::(\d+))?)"));
    const QString base = current_directory();
    for (auto it = path_re.globalMatch(text); it.hasNext();)
    {
        const auto match = it.next();
        if (cell.x() < match.capturedStart() || cell.x() >= match.capturedEnd())
        {
            continue;
        }
        QString path = match.captured(1);
        if (path.startsWith(QLatin1Char('~')))
        {
            path = QDir::homePath() + path.mid(1);
        }
        const QFileInfo info(QDir(base).absoluteFilePath(path));
        if (info.isFile())
        {
            emit location_activated(info.absoluteFilePath(), match.captured(2).toInt(), match.captured(3).toInt());
            return true;
        }
    }
    return false;
}

void c_terminal_view::contextMenuEvent(QContextMenuEvent* event)
{
    if (m_screen->mouse_mode() != 0 && !(event->modifiers() & Qt::ShiftModifier))
    {
        return; // right click was reported to the program
    }
    // Entries as in IntelliJ's terminal popup.
    QMenu menu(this);
    menu.addAction(c_icon_painter::make_icon(e_icon::plus), tr("New Tab\tCtrl+Shift+T"), this,
                   &c_terminal_view::new_tab_requested);
    menu.addAction(tr("Close Tab"), this, &c_terminal_view::close_requested);
    menu.addSeparator();
    QAction* copy_action = menu.addAction(c_icon_painter::make_icon(e_icon::copy), tr("&Copy\tCtrl+Shift+C"), this,
                                          &c_terminal_view::copy);
    copy_action->setEnabled(m_has_selection);
    menu.addAction(c_icon_painter::make_icon(e_icon::paste), tr("&Paste\tCtrl+Shift+V"), this, &c_terminal_view::paste);
    menu.addAction(tr("Select &All"), this, &c_terminal_view::select_all);
    menu.addSeparator();
    menu.addAction(tr("Clear Buffer"), this, &c_terminal_view::clear_buffer);
    menu.exec(event->globalPos());
}

} // namespace ts_ide
