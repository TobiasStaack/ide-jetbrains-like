/**
 * @file ts_ide/terminal/vt_screen.h
 * @brief xterm-compatible terminal state machine and screen buffer (VT100/VT220/xterm-256color subset).
 */
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringDecoder>
#include <QVector>

#include <deque>

namespace ts_ide
{

/**
 * @brief Attribute bits of a terminal cell.
 */
enum e_cell_flag : quint8
{
    cell_bold = 1,      ///< Bold / bright.
    cell_dim = 2,       ///< Faint.
    cell_italic = 4,    ///< Italic.
    cell_underline = 8, ///< Underlined.
    cell_inverse = 16,  ///< Swap foreground and background.
    cell_hidden = 32,   ///< Concealed.
    cell_strike = 64    ///< Crossed out.
};

/**
 * @brief One character cell.
 *
 * Colours: 0 = default, 0x1000000 | index for palette colours (0–255), 0x2000000 | rgb for true colour.
 */
struct cell_t
{
    char32_t ch = U' '; ///< Code point (0 for the right half of a wide character).
    quint32 fg = 0;     ///< Foreground colour.
    quint32 bg = 0;     ///< Background colour.
    quint8 flags = 0;   ///< e_cell_flag bits.
    quint8 width = 1;   ///< 1 = normal, 2 = wide (left half), 0 = right half of a wide character.
};

/**
 * @brief One screen or scrollback line.
 */
struct line_t
{
    QVector<cell_t> cells; ///< Cells (always exactly the screen width for screen lines).
    bool wrapped = false;  ///< Line continues on the next one (soft wrap; used when copying).
};

/**
 * @brief Terminal emulator core: parses the byte stream from the PTY and maintains the screen.
 */
class c_vt_screen
{
public:
    /**
     * @brief Creates a screen.
     * @param columns Width in cells.
     * @param rows    Height in cells.
     */
    c_vt_screen(int columns, int rows);

    /**
     * @brief Processes output of the program.
     * @param data Raw bytes (UTF-8).
     */
    void feed(const QByteArray& data);

    /**
     * @brief Resizes the screen (scrolls lines into / out of the scrollback to keep the cursor visible).
     * @param columns New width.
     * @param rows    New height.
     */
    void resize(int columns, int rows);

    /** @return Width in cells. */
    int columns() const { return m_columns; }
    /** @return Height in cells. */
    int rows() const { return m_rows; }
    /** @return Number of scrollback lines (always 0 on the alternate screen). */
    int scrollback_size() const;
    /**
     * @brief Returns a line by absolute index (0 = oldest scrollback line).
     * @param index Index in [0, scrollback_size() + rows()).
     * @return Line.
     */
    const line_t& line(int index) const;

    /** @return Cursor column. */
    int cursor_column() const { return qMin(m_cursor_x, m_columns - 1); }
    /** @return Cursor row (screen coordinates). */
    int cursor_row() const { return m_cursor_y; }
    /** @return True if the cursor should be drawn (DECTCEM). */
    bool cursor_visible() const { return m_cursor_visible; }
    /** @return True while the alternate screen (vim, less, htop …) is active. */
    bool alternate_screen() const { return m_alternate; }
    /** @return True in application cursor key mode (DECCKM). */
    bool application_cursor() const { return m_app_cursor; }
    /** @return True if bracketed paste was requested. */
    bool bracketed_paste() const { return m_bracketed_paste; }
    /** @return Mouse tracking mode (0 = off, 1000, 1002 or 1003). */
    int mouse_mode() const { return m_mouse_mode; }
    /** @return True if SGR mouse encoding (1006) is on. */
    bool sgr_mouse() const { return m_sgr_mouse; }
    /** @return True if the screen is in reverse video (DECSCNM). */
    bool reverse_video() const { return m_reverse_video; }
    /** @return Window title set via OSC 0/2. */
    QString title() const { return m_title; }
    /** @return Working directory reported via OSC 7 (empty if never reported). */
    QString reported_directory() const { return m_directory; }

    /**
     * @brief Takes the replies the terminal has to send back (device attributes, cursor reports).
     * @return Bytes to write to the PTY.
     */
    QByteArray take_replies();

    /** @brief Clears the scrollback and the screen except the cursor line ("Clear Buffer"). */
    void clear_buffer();

    /**
     * @brief Returns the text of a range (absolute lines; soft wraps are joined).
     * @param first_line  First line.
     * @param first_col   First column.
     * @param last_line   Last line.
     * @param last_col    Last column (inclusive).
     * @return Text.
     */
    QString text(int first_line, int first_col, int last_line, int last_col) const;

private:
    /** @brief Parser states. */
    enum class e_state
    {
        ground,      ///< Printing.
        escape,      ///< After ESC.
        charset,     ///< After ESC ( / ) / * / + (designate charset).
        escape_skip, ///< After ESC # / ESC % / ESC space (one byte to skip).
        csi,         ///< Control sequence.
        osc,         ///< Operating system command.
        osc_escape,  ///< ESC inside OSC (expecting '\\').
        dcs,         ///< Device control string (ignored).
        dcs_escape   ///< ESC inside DCS.
    };

    /**
     * @brief Handles one code point.
     * @param c Code point.
     */
    void process(char32_t c);
    /**
     * @brief Writes a printable character at the cursor.
     * @param c Code point.
     */
    void print(char32_t c);
    /**
     * @brief Executes a C0 control character.
     * @param c Control.
     */
    void control(char32_t c);
    /**
     * @brief Executes an ESC sequence.
     * @param c Final character.
     */
    void escape(char32_t c);
    /**
     * @brief Executes a complete CSI sequence.
     * @param final Final character.
     */
    void csi(char32_t final);
    /** @brief Executes a complete OSC string. */
    void osc();
    /**
     * @brief Applies SGR parameters.
     * @param params Parameters (sub-parameters flattened).
     */
    void sgr(const QVector<int>& params);
    /**
     * @brief Sets / resets a mode.
     * @param mode    Mode number.
     * @param priv    True for DEC private modes ('?').
     * @param enabled New state.
     */
    void set_mode(int mode, bool priv, bool enabled);

    /** @brief Line feed: moves down, scrolling the region if needed. */
    void index();
    /** @brief Reverse line feed. */
    void reverse_index();
    /**
     * @brief Scrolls the scroll region up.
     * @param count Lines.
     */
    void scroll_up(int count);
    /**
     * @brief Scrolls the scroll region down.
     * @param count Lines.
     */
    void scroll_down(int count);
    /**
     * @brief Erases cells of a screen line with the current background.
     * @param row  Screen row.
     * @param from First column.
     * @param to   One past the last column.
     */
    void erase(int row, int from, int to);
    /** @return A blank cell in the current background colour. */
    cell_t blank() const;
    /** @return An empty screen line. */
    line_t blank_line() const;
    /**
     * @brief Switches between normal and alternate screen.
     * @param enabled True for the alternate screen.
     * @param clear   Clear the alternate screen when entering.
     */
    void switch_screen(bool enabled, bool clear);
    /** @brief Resets to the initial state (RIS). */
    void reset();
    /**
     * @brief Returns a parameter with a default.
     * @param index    Parameter index.
     * @param fallback Default (also used for 0 when @p zero_is_default).
     * @param zero_is_default Treat 0 as missing.
     * @return Value.
     */
    int param(int index, int fallback, bool zero_is_default = true) const;
    /** @return Screen line of the cursor. */
    line_t& current_line() { return m_screen[m_cursor_y]; }

    int m_columns;                   ///< Width.
    int m_rows;                      ///< Height.
    QVector<line_t> m_screen;        ///< Visible lines.
    QVector<line_t> m_saved_screen;  ///< Normal screen while the alternate one is shown.
    std::deque<line_t> m_scrollback; ///< History (normal screen only).
    int m_scrollback_limit = 10000;  ///< Maximum history lines.
    QVector<bool> m_tabs;            ///< Tab stops.

    int m_cursor_x = 0;         ///< Cursor column (may equal m_columns = pending wrap).
    int m_cursor_y = 0;         ///< Cursor row.
    cell_t m_attr;              ///< Current attributes (ch unused).
    int m_top = 0;              ///< Scroll region top.
    int m_bottom = 0;           ///< Scroll region bottom (inclusive).
    bool m_g0_graphics = false; ///< G0 is the DEC special graphics set.
    bool m_g1_graphics = false; ///< G1 is the DEC special graphics set.
    bool m_shift_out = false;   ///< G1 active (SO).
    int m_charset_target = 0;   ///< 0 = G0, 1 = G1 for the pending designation.

    /** @brief State saved by DECSC / CSI s. */
    struct saved_cursor_t
    {
        int x = 0;                ///< Column.
        int y = 0;                ///< Row.
        cell_t attr;              ///< Attributes.
        bool origin = false;      ///< Origin mode.
        bool g0_graphics = false; ///< Charset.
    };
    saved_cursor_t m_saved;     ///< Saved cursor.
    saved_cursor_t m_saved_alt; ///< Saved cursor of the alternate screen.

    bool m_autowrap = true;         ///< DECAWM.
    bool m_origin = false;          ///< DECOM.
    bool m_insert = false;          ///< IRM.
    bool m_newline_mode = false;    ///< LNM.
    bool m_cursor_visible = true;   ///< DECTCEM.
    bool m_alternate = false;       ///< Alternate screen active.
    bool m_app_cursor = false;      ///< DECCKM.
    bool m_bracketed_paste = false; ///< Mode 2004.
    bool m_reverse_video = false;   ///< DECSCNM.
    bool m_sgr_mouse = false;       ///< Mode 1006.
    int m_mouse_mode = 0;           ///< 1000 / 1002 / 1003.
    char32_t m_last_char = U' ';    ///< For REP.

    e_state m_state = e_state::ground;                 ///< Parser state.
    QString m_sequence;                                ///< Collected CSI parameters / OSC text.
    QStringDecoder m_decoder { QStringDecoder::Utf8 }; ///< Stateful UTF-8 decoder.
    QVector<int> m_params;                             ///< Parsed CSI parameters.
    QChar m_private;                                   ///< CSI private marker ('?', '>', '=', '<' or null).
    QString m_intermediate;                            ///< CSI intermediate bytes (' ', '!', '"', '$' …).
    QByteArray m_replies;                              ///< Pending answers to the host.
    QString m_title;                                   ///< Window title.
    QString m_directory;                               ///< Directory from OSC 7.
};

} // namespace ts_ide
