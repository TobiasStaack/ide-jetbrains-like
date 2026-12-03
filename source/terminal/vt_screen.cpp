/**
 * @file terminal/vt_screen.cpp
 * @brief Implementation of c_vt_screen.
 */
#include "terminal/vt_screen.h"

#include <QUrl>

#include <cwchar>

namespace ts_ide
{

namespace
{

/**
 * @brief Maps DEC special graphics characters (line drawing) to Unicode.
 * @param c ASCII character.
 * @return Mapped character.
 */
char32_t dec_graphics(char32_t c)
{
    static const char32_t table[] = { U'◆', U'▒', U'␉', U'␌', U'␍', U'␊', U'°', U'±', U'␤', U'␋', U'┘',
                                      U'┐', U'┌', U'└', U'┼', U'⎺', U'⎻', U'─', U'⎼', U'⎽', U'├', U'┤',
                                      U'┴', U'┬', U'│', U'≤', U'≥', U'π', U'≠', U'£', U'·' };
    if (c >= 0x60 && c <= 0x7e)
    {
        return table[c - 0x60];
    }
    return c;
}

/**
 * @brief Display width of a code point (0 for combining marks, 2 for wide characters).
 * @param c Code point.
 * @return Width.
 */
int char_width(char32_t c)
{
    if (c < 0x300)
    {
        return 1;
    }
#ifdef _WIN32
    // No wcwidth() on Windows: classify combining marks and East Asian wide ranges by hand.
    if ((c >= 0x300 && c <= 0x36f) || (c >= 0x200b && c <= 0x200f) || (c >= 0xfe00 && c <= 0xfe0f) ||
        (c >= 0x20d0 && c <= 0x20ff))
    {
        return 0;
    }
    if ((c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) || (c >= 0xac00 && c <= 0xd7a3) ||
        (c >= 0xf900 && c <= 0xfaff) || (c >= 0xfe30 && c <= 0xfe4f) || (c >= 0xff00 && c <= 0xff60) ||
        (c >= 0xffe0 && c <= 0xffe6) || (c >= 0x20000 && c <= 0x3fffd))
    {
        return 2;
    }
#else
    const int w = ::wcwidth(static_cast<wchar_t>(c));
    if (w >= 0)
    {
        return w;
    }
#endif
    // Unknown to the C library (e.g. new emoji): emoji ranges are wide, everything else narrow.
    return (c >= 0x1f300 && c <= 0x1faff) ? 2 : 1;
}

} // namespace

c_vt_screen::c_vt_screen(int columns, int rows) : m_columns(qMax(columns, 2)), m_rows(qMax(rows, 2))
{
    reset();
}

void c_vt_screen::reset()
{
    m_attr = cell_t();
    m_screen = QVector<line_t>(m_rows, blank_line());
    m_saved_screen.clear();
    m_alternate = false;
    m_cursor_x = 0;
    m_cursor_y = 0;
    m_top = 0;
    m_bottom = m_rows - 1;
    m_tabs = QVector<bool>(m_columns, false);
    for (int i = 8; i < m_columns; i += 8)
    {
        m_tabs[i] = true;
    }
    m_autowrap = true;
    m_origin = false;
    m_insert = false;
    m_newline_mode = false;
    m_cursor_visible = true;
    m_app_cursor = false;
    m_bracketed_paste = false;
    m_reverse_video = false;
    m_mouse_mode = 0;
    m_sgr_mouse = false;
    m_g0_graphics = false;
    m_g1_graphics = false;
    m_shift_out = false;
    m_saved = saved_cursor_t();
    m_saved_alt = saved_cursor_t();
}

cell_t c_vt_screen::blank() const
{
    cell_t cell;
    cell.bg = m_attr.bg;
    return cell;
}

line_t c_vt_screen::blank_line() const
{
    line_t line;
    line.cells = QVector<cell_t>(m_columns, blank());
    return line;
}

int c_vt_screen::scrollback_size() const
{
    return static_cast<int>(m_scrollback.size());
}

const line_t& c_vt_screen::line(int index) const
{
    const int history = scrollback_size();
    if (index < history)
    {
        return m_scrollback[static_cast<size_t>(index)];
    }
    return m_screen[qBound(0, index - history, m_rows - 1)];
}

QByteArray c_vt_screen::take_replies()
{
    QByteArray replies;
    replies.swap(m_replies);
    return replies;
}

void c_vt_screen::feed(const QByteArray& data)
{
    const QString text = m_decoder.decode(data);
    for (char32_t c : text.toUcs4())
    {
        process(c);
    }
}

void c_vt_screen::process(char32_t c)
{
    switch (m_state)
    {
    case e_state::ground:
        if (c < 0x20 || c == 0x7f)
        {
            control(c);
        }
        else
        {
            print(c);
        }
        return;

    case e_state::escape:
        if (c < 0x20)
        {
            control(c);
            return;
        }
        escape(c);
        return;

    case e_state::charset:
        if (m_charset_target == 0)
        {
            m_g0_graphics = c == U'0';
        }
        else
        {
            m_g1_graphics = c == U'0';
        }
        m_state = e_state::ground;
        return;

    case e_state::escape_skip:
        m_state = e_state::ground;
        return;

    case e_state::csi:
        if (c == 0x1b)
        {
            m_state = e_state::escape;
            return;
        }
        if (c < 0x20)
        {
            control(c); // C0 controls execute inside CSI
            return;
        }
        if (c >= 0x40 && c <= 0x7e)
        {
            // Parse "?1;2:3" → private marker, flattened parameters.
            m_params.clear();
            m_private = QChar();
            m_intermediate.clear();
            QString number;
            bool have_number = false;
            for (QChar ch : std::as_const(m_sequence))
            {
                if (ch.isDigit())
                {
                    number += ch;
                    have_number = true;
                }
                else if (ch == QLatin1Char(';') || ch == QLatin1Char(':'))
                {
                    m_params << (have_number ? number.toInt() : -1);
                    number.clear();
                    have_number = false;
                }
                else if (ch == QLatin1Char('?') || ch == QLatin1Char('>') || ch == QLatin1Char('=') ||
                         ch == QLatin1Char('<'))
                {
                    m_private = ch;
                }
                else
                {
                    m_intermediate += ch;
                }
            }
            if (have_number || !m_params.isEmpty())
            {
                m_params << (have_number ? number.toInt() : -1);
            }
            m_state = e_state::ground;
            csi(c);
            return;
        }
        m_sequence += QString::fromUcs4(&c, 1);
        if (m_sequence.size() > 256)
        {
            m_state = e_state::ground; // runaway sequence
        }
        return;

    case e_state::osc:
        if (c == 0x07)
        {
            osc();
            m_state = e_state::ground;
        }
        else if (c == 0x1b)
        {
            m_state = e_state::osc_escape;
        }
        else if (m_sequence.size() < 4096)
        {
            m_sequence += QString::fromUcs4(&c, 1);
        }
        return;

    case e_state::osc_escape:
        osc();
        m_state = e_state::ground;
        if (c != U'\\')
        {
            process(c);
        }
        return;

    case e_state::dcs:
        if (c == 0x1b)
        {
            m_state = e_state::dcs_escape;
        }
        else if (c == 0x07)
        {
            m_state = e_state::ground;
        }
        return;

    case e_state::dcs_escape:
        m_state = c == U'\\' ? e_state::ground : e_state::dcs;
        return;
    }
}

void c_vt_screen::control(char32_t c)
{
    switch (c)
    {
    case 0x07:
        break; // BEL
    case 0x08: // BS
        if (m_cursor_x >= m_columns)
        {
            m_cursor_x = m_columns - 1;
        }
        if (m_cursor_x > 0)
        {
            --m_cursor_x;
        }
        break;
    case 0x09: // HT
    {
        int x = qMin(m_cursor_x, m_columns - 1) + 1;
        while (x < m_columns - 1 && !m_tabs[x])
        {
            ++x;
        }
        m_cursor_x = qMin(x, m_columns - 1);
        break;
    }
    case 0x0a:
    case 0x0b:
    case 0x0c: // LF / VT / FF
        index();
        if (m_newline_mode)
        {
            m_cursor_x = 0;
        }
        break;
    case 0x0d:
        m_cursor_x = 0;
        break; // CR
    case 0x0e:
        m_shift_out = true;
        break;
    case 0x0f:
        m_shift_out = false;
        break;
    case 0x18:
    case 0x1a:
        m_state = e_state::ground;
        break; // CAN / SUB
    case 0x1b:
        m_state = e_state::escape;
        m_sequence.clear();
        break;
    default:
        break;
    }
}

void c_vt_screen::print(char32_t c)
{
    if ((m_shift_out ? m_g1_graphics : m_g0_graphics))
    {
        c = dec_graphics(c);
    }
    const int width = char_width(c);
    if (width == 0)
    {
        return; // combining marks are not rendered separately
    }
    m_last_char = c;

    if (m_cursor_x + width > m_columns)
    {
        if (m_autowrap)
        {
            current_line().wrapped = true;
            index();
            m_cursor_x = 0;
        }
        else
        {
            m_cursor_x = m_columns - width;
        }
    }

    QVector<cell_t>& cells = current_line().cells;
    if (m_insert)
    {
        for (int x = m_columns - 1; x >= m_cursor_x + width; --x)
        {
            cells[x] = cells[x - width];
        }
    }
    // Overwriting half of a wide character clears its other half.
    if (cells[m_cursor_x].width == 0 && m_cursor_x > 0)
    {
        cells[m_cursor_x - 1] = blank();
    }
    if (cells[m_cursor_x].width == 2 && m_cursor_x + 1 < m_columns)
    {
        cells[m_cursor_x + 1] = blank();
    }

    cell_t cell = m_attr;
    cell.ch = c;
    cell.width = static_cast<quint8>(width);
    cells[m_cursor_x] = cell;
    if (width == 2 && m_cursor_x + 1 < m_columns)
    {
        cell_t right = m_attr;
        right.ch = 0;
        right.width = 0;
        cells[m_cursor_x + 1] = right;
    }
    m_cursor_x += width; // may become m_columns: wrap is pending until the next character
}

void c_vt_screen::escape(char32_t c)
{
    m_state = e_state::ground;
    switch (c)
    {
    case U'[':
        m_state = e_state::csi;
        m_sequence.clear();
        break;
    case U']':
        m_state = e_state::osc;
        m_sequence.clear();
        break;
    case U'P':
    case U'X':
    case U'^':
    case U'_':
        m_state = e_state::dcs;
        break;
    case U'(':
    case U')':
    case U'*':
    case U'+':
        m_charset_target = c == U'(' ? 0 : 1;
        m_state = e_state::charset;
        break;
    case U'#':
    case U'%':
    case U' ':
        m_state = e_state::escape_skip;
        break;
    case U'7':
        m_saved = { m_cursor_x, m_cursor_y, m_attr, m_origin, m_g0_graphics };
        break;
    case U'8':
        m_cursor_x = qMin(m_saved.x, m_columns - 1);
        m_cursor_y = qMin(m_saved.y, m_rows - 1);
        m_attr = m_saved.attr;
        m_origin = m_saved.origin;
        m_g0_graphics = m_saved.g0_graphics;
        break;
    case U'D':
        index();
        break;
    case U'E':
        index();
        m_cursor_x = 0;
        break;
    case U'H':
        if (m_cursor_x < m_columns)
        {
            m_tabs[m_cursor_x] = true;
        }
        break;
    case U'M':
        reverse_index();
        break;
    case U'c':
        reset();
        break;
    case U'=':
    case U'>':
    case U'\\':
        break;
    default:
        break;
    }
}

int c_vt_screen::param(int index, int fallback, bool zero_is_default) const
{
    if (index >= m_params.size() || m_params[index] < 0)
    {
        return fallback;
    }
    if (zero_is_default && m_params[index] == 0)
    {
        return fallback;
    }
    return m_params[index];
}

void c_vt_screen::csi(char32_t final)
{
    const int x = qMin(m_cursor_x, m_columns - 1);
    if (m_private == QLatin1Char('?') && (final == U'h' || final == U'l'))
    {
        for (int i = 0; i < qMax<qsizetype>(1, m_params.size()); ++i)
        {
            set_mode(param(i, 0, false), true, final == U'h');
        }
        return;
    }
    if (m_private == QLatin1Char('>') || m_private == QLatin1Char('='))
    {
        if (final == U'c' && m_private == QLatin1Char('>'))
        {
            m_replies += "\x1b[>0;276;0c"; // secondary device attributes
        }
        return; // XTMODKEYS etc. ignored
    }
    if (!m_intermediate.isEmpty())
    {
        if (m_intermediate == QLatin1String("!") && final == U'p')
        {
            // DECSTR soft reset
            m_attr = cell_t();
            m_insert = false;
            m_origin = false;
            m_autowrap = true;
            m_cursor_visible = true;
            m_app_cursor = false;
            m_top = 0;
            m_bottom = m_rows - 1;
        }
        return; // DECSCUSR (cursor style) and friends ignored
    }

    switch (final)
    {
    case U'@': // ICH
    {
        const int n = qMin(param(0, 1), m_columns - x);
        QVector<cell_t>& cells = current_line().cells;
        for (int i = m_columns - 1; i >= x + n; --i)
        {
            cells[i] = cells[i - n];
        }
        for (int i = x; i < x + n; ++i)
        {
            cells[i] = blank();
        }
        break;
    }
    case U'A':
        m_cursor_y = qMax(m_cursor_y >= m_top ? m_top : 0, m_cursor_y - param(0, 1));
        m_cursor_x = x;
        break;
    case U'B':
    case U'e':
        m_cursor_y = qMin(m_cursor_y <= m_bottom ? m_bottom : m_rows - 1, m_cursor_y + param(0, 1));
        m_cursor_x = x;
        break;
    case U'C':
    case U'a':
        m_cursor_x = qMin(m_columns - 1, x + param(0, 1));
        break;
    case U'D':
        m_cursor_x = qMax(0, x - param(0, 1));
        break;
    case U'E':
        m_cursor_y = qMin(m_bottom, m_cursor_y + param(0, 1));
        m_cursor_x = 0;
        break;
    case U'F':
        m_cursor_y = qMax(m_top, m_cursor_y - param(0, 1));
        m_cursor_x = 0;
        break;
    case U'G':
    case U'`':
        m_cursor_x = qBound(0, param(0, 1) - 1, m_columns - 1);
        break;
    case U'H':
    case U'f':
    {
        const int base = m_origin ? m_top : 0;
        m_cursor_y = qBound(base, base + param(0, 1) - 1, m_origin ? m_bottom : m_rows - 1);
        m_cursor_x = qBound(0, param(1, 1) - 1, m_columns - 1);
        break;
    }
    case U'I':
        for (int i = 0; i < param(0, 1); ++i)
        {
            control(0x09);
        }
        break;
    case U'J': // ED
    {
        const int mode = param(0, 0, false);
        if (mode == 0)
        {
            erase(m_cursor_y, x, m_columns);
            for (int r = m_cursor_y + 1; r < m_rows; ++r)
            {
                erase(r, 0, m_columns);
            }
        }
        else if (mode == 1)
        {
            for (int r = 0; r < m_cursor_y; ++r)
            {
                erase(r, 0, m_columns);
            }
            erase(m_cursor_y, 0, x + 1);
        }
        else if (mode == 2)
        {
            for (int r = 0; r < m_rows; ++r)
            {
                erase(r, 0, m_columns);
            }
        }
        else if (mode == 3 && !m_alternate)
        {
            m_scrollback.clear();
        }
        break;
    }
    case U'K': // EL
    {
        const int mode = param(0, 0, false);
        if (mode == 0)
        {
            erase(m_cursor_y, x, m_columns);
        }
        else if (mode == 1)
        {
            erase(m_cursor_y, 0, x + 1);
        }
        else
        {
            erase(m_cursor_y, 0, m_columns);
        }
        if (mode != 1)
        {
            current_line().wrapped = false;
        }
        break;
    }
    case U'L': // IL
        if (m_cursor_y >= m_top && m_cursor_y <= m_bottom)
        {
            const int saved_top = m_top;
            m_top = m_cursor_y;
            scroll_down(param(0, 1));
            m_top = saved_top;
            m_cursor_x = 0;
        }
        break;
    case U'M': // DL
        if (m_cursor_y >= m_top && m_cursor_y <= m_bottom)
        {
            const int saved_top = m_top;
            m_top = m_cursor_y;
            const int n = qMin(param(0, 1), m_bottom - m_top + 1);
            for (int i = 0; i < n; ++i)
            {
                m_screen.remove(m_top);
                m_screen.insert(m_bottom, blank_line());
            }
            m_top = saved_top;
            m_cursor_x = 0;
        }
        break;
    case U'P': // DCH
    {
        const int n = qMin(param(0, 1), m_columns - x);
        QVector<cell_t>& cells = current_line().cells;
        for (int i = x; i < m_columns - n; ++i)
        {
            cells[i] = cells[i + n];
        }
        for (int i = m_columns - n; i < m_columns; ++i)
        {
            cells[i] = blank();
        }
        break;
    }
    case U'S':
        scroll_up(param(0, 1));
        break;
    case U'T':
        scroll_down(param(0, 1));
        break;
    case U'X':
        erase(m_cursor_y, x, qMin(m_columns, x + param(0, 1)));
        break;
    case U'Z': // CBT
        for (int i = 0; i < param(0, 1); ++i)
        {
            int col = x - 1;
            while (col > 0 && !m_tabs[col])
            {
                --col;
            }
            m_cursor_x = qMax(0, col);
        }
        break;
    case U'b': // REP
        for (int i = 0; i < qMin(param(0, 1), 65535); ++i)
        {
            print(m_last_char);
        }
        break;
    case U'c':
        m_replies += "\x1b[?62;22c";
        break; // primary device attributes (VT220 + ANSI colour)
    case U'd':
        m_cursor_y = qBound(0, param(0, 1) - 1, m_rows - 1);
        m_cursor_x = x;
        break;
    case U'g':
        if (param(0, 0, false) == 3)
        {
            m_tabs.fill(false);
        }
        else if (x < m_columns)
        {
            m_tabs[x] = false;
        }
        break;
    case U'h':
    case U'l':
        for (int i = 0; i < m_params.size(); ++i)
        {
            set_mode(param(i, 0, false), false, final == U'h');
        }
        break;
    case U'm':
        sgr(m_params.isEmpty() ? QVector<int> { 0 } : m_params);
        break;
    case U'n':
        if (param(0, 0, false) == 5)
        {
            m_replies += "\x1b[0n";
        }
        else if (param(0, 0, false) == 6)
        {
            m_replies += QStringLiteral("\x1b[%1;%2R").arg(m_cursor_y + 1).arg(x + 1).toLatin1();
        }
        break;
    case U'r': // DECSTBM
    {
        const int top = param(0, 1) - 1;
        const int bottom = param(1, m_rows) - 1;
        if (top < bottom && bottom < m_rows)
        {
            m_top = top;
            m_bottom = bottom;
            m_cursor_x = 0;
            m_cursor_y = m_origin ? m_top : 0;
        }
        break;
    }
    case U's':
        m_saved = { m_cursor_x, m_cursor_y, m_attr, m_origin, m_g0_graphics };
        break;
    case U'u':
        m_cursor_x = qMin(m_saved.x, m_columns - 1);
        m_cursor_y = qMin(m_saved.y, m_rows - 1);
        m_attr = m_saved.attr;
        break;
    case U't':
        if (param(0, 0, false) == 18)
        {
            m_replies += QStringLiteral("\x1b[8;%1;%2t").arg(m_rows).arg(m_columns).toLatin1();
        }
        break;
    default:
        break;
    }
}

void c_vt_screen::set_mode(int mode, bool priv, bool enabled)
{
    if (!priv)
    {
        if (mode == 4)
        {
            m_insert = enabled;
        }
        else if (mode == 20)
        {
            m_newline_mode = enabled;
        }
        return;
    }
    switch (mode)
    {
    case 1:
        m_app_cursor = enabled;
        break;
    case 5:
        m_reverse_video = enabled;
        break;
    case 6:
        m_origin = enabled;
        m_cursor_x = 0;
        m_cursor_y = enabled ? m_top : 0;
        break;
    case 7:
        m_autowrap = enabled;
        break;
    case 25:
        m_cursor_visible = enabled;
        break;
    case 47:
    case 1047:
        switch_screen(enabled, mode == 1047);
        break;
    case 1048:
        if (enabled)
        {
            m_saved = { m_cursor_x, m_cursor_y, m_attr, m_origin, m_g0_graphics };
        }
        else
        {
            m_cursor_x = qMin(m_saved.x, m_columns - 1);
            m_cursor_y = qMin(m_saved.y, m_rows - 1);
            m_attr = m_saved.attr;
        }
        break;
    case 1049:
        if (enabled)
        {
            m_saved = { m_cursor_x, m_cursor_y, m_attr, m_origin, m_g0_graphics };
            switch_screen(true, true);
        }
        else
        {
            switch_screen(false, false);
            m_cursor_x = qMin(m_saved.x, m_columns - 1);
            m_cursor_y = qMin(m_saved.y, m_rows - 1);
            m_attr = m_saved.attr;
        }
        break;
    case 9:
    case 1000:
    case 1002:
    case 1003:
        m_mouse_mode = enabled ? (mode == 9 ? 1000 : mode) : 0;
        break;
    case 1006:
        m_sgr_mouse = enabled;
        break;
    case 2004:
        m_bracketed_paste = enabled;
        break;
    default:
        break;
    }
}

void c_vt_screen::switch_screen(bool enabled, bool clear)
{
    if (enabled == m_alternate)
    {
        if (enabled && clear)
        {
            for (int r = 0; r < m_rows; ++r)
            {
                erase(r, 0, m_columns);
            }
        }
        return;
    }
    m_alternate = enabled;
    if (enabled)
    {
        m_saved_screen = m_screen;
        m_screen = QVector<line_t>(m_rows, blank_line());
    }
    else
    {
        m_screen = m_saved_screen;
        m_saved_screen.clear();
        m_screen.resize(m_rows);
        for (line_t& line : m_screen)
        {
            line.cells.resize(m_columns);
        }
    }
    m_top = 0;
    m_bottom = m_rows - 1;
}

void c_vt_screen::sgr(const QVector<int>& params)
{
    auto color = [&params](int& i, quint32& target)
    {
        // 38;5;n / 38;2;r;g;b (also 38:2::r:g:b, flattened with -1 for the empty colour space id)
        if (i + 1 >= params.size())
        {
            return;
        }
        const int kind = params[i + 1];
        if (kind == 5 && i + 2 < params.size())
        {
            target = 0x1000000u | static_cast<quint32>(qBound(0, params[i + 2], 255));
            i += 2;
        }
        else if (kind == 2)
        {
            int base = i + 2;
            if (params.size() - base >= 4 && params[base] < 0)
            {
                ++base; // colour space id
            }
            if (base + 2 < params.size())
            {
                const quint32 r = static_cast<quint32>(qBound(0, params[base], 255));
                const quint32 g = static_cast<quint32>(qBound(0, params[base + 1], 255));
                const quint32 b = static_cast<quint32>(qBound(0, params[base + 2], 255));
                target = 0x2000000u | (r << 16) | (g << 8) | b;
            }
            i = base + 2;
        }
    };

    for (int i = 0; i < params.size(); ++i)
    {
        const int p = params[i] < 0 ? 0 : params[i];
        if (p == 0)
        {
            const quint8 keep = 0;
            m_attr.flags = keep;
            m_attr.fg = 0;
            m_attr.bg = 0;
        }
        else if (p == 1)
        {
            m_attr.flags |= cell_bold;
        }
        else if (p == 2)
        {
            m_attr.flags |= cell_dim;
        }
        else if (p == 3)
        {
            m_attr.flags |= cell_italic;
        }
        else if (p == 4)
        {
            m_attr.flags |= cell_underline;
        }
        else if (p == 7)
        {
            m_attr.flags |= cell_inverse;
        }
        else if (p == 8)
        {
            m_attr.flags |= cell_hidden;
        }
        else if (p == 9)
        {
            m_attr.flags |= cell_strike;
        }
        else if (p == 21 || p == 22)
        {
            m_attr.flags &= static_cast<quint8>(~(cell_bold | cell_dim));
        }
        else if (p == 23)
        {
            m_attr.flags &= static_cast<quint8>(~cell_italic);
        }
        else if (p == 24)
        {
            m_attr.flags &= static_cast<quint8>(~cell_underline);
        }
        else if (p == 27)
        {
            m_attr.flags &= static_cast<quint8>(~cell_inverse);
        }
        else if (p == 28)
        {
            m_attr.flags &= static_cast<quint8>(~cell_hidden);
        }
        else if (p == 29)
        {
            m_attr.flags &= static_cast<quint8>(~cell_strike);
        }
        else if (p >= 30 && p <= 37)
        {
            m_attr.fg = 0x1000000u | static_cast<quint32>(p - 30);
        }
        else if (p == 38)
        {
            color(i, m_attr.fg);
        }
        else if (p == 39)
        {
            m_attr.fg = 0;
        }
        else if (p >= 40 && p <= 47)
        {
            m_attr.bg = 0x1000000u | static_cast<quint32>(p - 40);
        }
        else if (p == 48)
        {
            color(i, m_attr.bg);
        }
        else if (p == 49)
        {
            m_attr.bg = 0;
        }
        else if (p == 58)
        {
            quint32 ignored = 0;
            color(i, ignored); // underline colour
        }
        else if (p >= 90 && p <= 97)
        {
            m_attr.fg = 0x1000000u | static_cast<quint32>(p - 90 + 8);
        }
        else if (p >= 100 && p <= 107)
        {
            m_attr.bg = 0x1000000u | static_cast<quint32>(p - 100 + 8);
        }
    }
}

void c_vt_screen::osc()
{
    const qsizetype semicolon = m_sequence.indexOf(QLatin1Char(';'));
    const int code = m_sequence.left(semicolon).toInt();
    const QString value = semicolon >= 0 ? m_sequence.mid(semicolon + 1) : QString();
    if (code == 0 || code == 2)
    {
        m_title = value;
    }
    else if (code == 7)
    {
        // file://host/path
        const QUrl url(value);
        if (url.isLocalFile() || url.scheme() == QLatin1String("file"))
        {
            m_directory = url.path();
        }
    }
    m_sequence.clear();
}

void c_vt_screen::index()
{
    if (m_cursor_y == m_bottom)
    {
        scroll_up(1);
    }
    else if (m_cursor_y < m_rows - 1)
    {
        ++m_cursor_y;
    }
}

void c_vt_screen::reverse_index()
{
    if (m_cursor_y == m_top)
    {
        scroll_down(1);
    }
    else if (m_cursor_y > 0)
    {
        --m_cursor_y;
    }
}

void c_vt_screen::scroll_up(int count)
{
    count = qMin(count, m_bottom - m_top + 1);
    for (int i = 0; i < count; ++i)
    {
        // Only full-screen scrolling of the normal screen feeds the history.
        if (m_top == 0 && !m_alternate)
        {
            m_scrollback.push_back(m_screen[0]);
            if (static_cast<int>(m_scrollback.size()) > m_scrollback_limit)
            {
                m_scrollback.pop_front();
            }
        }
        m_screen.remove(m_top);
        m_screen.insert(m_bottom, blank_line());
    }
}

void c_vt_screen::scroll_down(int count)
{
    count = qMin(count, m_bottom - m_top + 1);
    for (int i = 0; i < count; ++i)
    {
        m_screen.remove(m_bottom);
        m_screen.insert(m_top, blank_line());
    }
}

void c_vt_screen::erase(int row, int from, int to)
{
    if (row < 0 || row >= m_rows)
    {
        return;
    }
    QVector<cell_t>& cells = m_screen[row].cells;
    const cell_t empty = blank();
    for (int x = qMax(0, from); x < qMin(to, m_columns); ++x)
    {
        cells[x] = empty;
    }
}

void c_vt_screen::resize(int columns, int rows)
{
    columns = qMax(columns, 2);
    rows = qMax(rows, 2);
    if (columns == m_columns && rows == m_rows)
    {
        return;
    }

    auto fit = [columns](line_t& line)
    {
        line.cells.resize(columns);
        if (columns > 0 && line.cells[columns - 1].width == 2)
        {
            line.cells[columns - 1] = cell_t();
        }
    };

    // Height: shrinking pushes lines above the cursor into the history, growing pulls them back.
    if (rows < m_rows)
    {
        int excess = m_rows - rows;
        // First drop empty lines below the cursor.
        while (excess > 0 && m_screen.size() - 1 > m_cursor_y)
        {
            const line_t& last = m_screen.last();
            const bool empty = std::all_of(last.cells.begin(), last.cells.end(),
                                           [](const cell_t& c) { return c.ch == U' ' && c.bg == 0; });
            if (!empty)
            {
                break;
            }
            m_screen.removeLast();
            --excess;
        }
        for (int i = 0; i < excess; ++i)
        {
            if (!m_alternate)
            {
                m_scrollback.push_back(m_screen.first());
            }
            m_screen.removeFirst();
            --m_cursor_y;
        }
    }
    else if (rows > m_rows)
    {
        int missing = rows - m_rows;
        while (missing > 0 && !m_alternate && !m_scrollback.empty() && m_screen.size() == m_rows)
        {
            m_screen.prepend(m_scrollback.back());
            m_scrollback.pop_back();
            ++m_cursor_y;
            --missing;
        }
    }
    m_columns = columns;
    m_rows = rows;
    while (m_screen.size() < rows)
    {
        m_screen.append(blank_line());
    }
    m_screen.resize(rows);
    for (line_t& line : m_screen)
    {
        fit(line);
    }
    for (line_t& line : m_saved_screen)
    {
        fit(line);
    }
    m_saved_screen.resize(m_alternate ? rows : 0);
    for (line_t& line : m_saved_screen)
    {
        if (line.cells.size() != columns)
        {
            line.cells = QVector<cell_t>(columns);
        }
    }

    m_cursor_y = qBound(0, m_cursor_y, rows - 1);
    m_cursor_x = qBound(0, m_cursor_x, columns - 1);
    m_saved.x = qMin(m_saved.x, columns - 1);
    m_saved.y = qMin(m_saved.y, rows - 1);
    m_top = 0;
    m_bottom = rows - 1;
    m_tabs = QVector<bool>(columns, false);
    for (int i = 8; i < columns; i += 8)
    {
        m_tabs[i] = true;
    }
}

void c_vt_screen::clear_buffer()
{
    if (m_alternate)
    {
        return;
    }
    m_scrollback.clear();
    const line_t keep = m_screen[m_cursor_y];
    m_screen = QVector<line_t>(m_rows, blank_line());
    m_screen[0] = keep;
    m_cursor_y = 0;
}

QString c_vt_screen::text(int first_line, int first_col, int last_line, int last_col) const
{
    QString result;
    const int total = scrollback_size() + m_rows;
    for (int l = qMax(0, first_line); l <= qMin(last_line, total - 1); ++l)
    {
        const line_t& ln = line(l);
        const int from = l == first_line ? first_col : 0;
        const int to = l == last_line ? qMin(last_col, m_columns - 1) : m_columns - 1;
        QString row;
        for (int x = qMax(0, from); x <= to && x < ln.cells.size(); ++x)
        {
            const char32_t ch = ln.cells[x].ch;
            if (ch != 0)
            {
                row += QString::fromUcs4(&ch, 1);
            }
        }
        if (!ln.wrapped || l == last_line)
        {
            while (row.endsWith(QLatin1Char(' ')))
            {
                row.chop(1);
            }
        }
        result += row;
        if (l != last_line && !ln.wrapped)
        {
            result += QLatin1Char('\n');
        }
    }
    return result;
}

} // namespace ts_ide
