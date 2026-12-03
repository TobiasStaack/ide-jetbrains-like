/**
 * @file ts_ide/terminal/terminal_view.h
 * @brief Real terminal (PTY + xterm emulation) as in IntelliJ's Terminal tool window.
 */
#pragma once

#include <QAbstractScrollArea>
#include <QPoint>

#include <memory>

class QTimer;

namespace ts_ide
{

class c_pty;
class c_vt_screen;

/**
 * @brief Terminal widget: runs the user's login shell in a pseudo terminal and renders it like JediTerm.
 *
 * Supports full-screen programs (vim, htop, less, mc), 256 / true colours, mouse reporting, bracketed paste,
 * scrollback, selection, and Ctrl+click on file:line references and URLs.
 */
class c_terminal_view : public QAbstractScrollArea
{
    Q_OBJECT

public:
    /**
     * @brief Creates the terminal and starts the shell.
     * @param directory Initial working directory.
     * @param command   Program and arguments (empty = login shell).
     * @param parent    Parent widget.
     */
    explicit c_terminal_view(const QString& directory, const QStringList& command = {}, QWidget* parent = nullptr);

    /** @brief Hangs up the shell. */
    ~c_terminal_view() override;

    /**
     * @brief Types a command into the shell and presses Enter.
     * @param command Command line.
     */
    void execute(const QString& command);

    /** @brief Gives the terminal keyboard focus. */
    void focus_input();

    /** @brief Sends Ctrl+C. */
    void interrupt();

    /** @brief Copies the selection to the clipboard. */
    void copy();

    /** @brief Pastes the clipboard (bracketed if the program asked for it). */
    void paste();

    /** @brief Clears scrollback and screen ("Clear Buffer"). */
    void clear_buffer();

    /** @brief Selects all text. */
    void select_all();

    /** @return Current working directory of the shell. */
    QString current_directory() const;

    /** @return True if a command (not just the idle shell) is running. */
    bool has_running_command() const;

signals:
    /**
     * @brief A file reference was Ctrl+clicked.
     * @param path   Absolute path.
     * @param line   1-based line (0 if none).
     * @param column 1-based column (0 if none).
     */
    void location_activated(const QString& path, int line, int column);

    /**
     * @brief The shell exited (IntelliJ closes the tab).
     * @param exit_code Exit status.
     */
    void shell_finished(int exit_code);

    /**
     * @brief The window title (OSC 0/2) changed.
     * @param title New title.
     */
    void title_changed(const QString& title);

    /** @brief "New Tab" was chosen in the context menu. */
    void new_tab_requested();

    /** @brief "Close Tab" was chosen in the context menu. */
    void close_requested();

protected:
    /** @copydoc QWidget::event */
    bool event(QEvent* event) override;
    /** @copydoc QAbstractScrollArea::paintEvent */
    void paintEvent(QPaintEvent* event) override;
    /** @copydoc QAbstractScrollArea::resizeEvent */
    void resizeEvent(QResizeEvent* event) override;
    /** @copydoc QWidget::keyPressEvent */
    void keyPressEvent(QKeyEvent* event) override;
    /** @copydoc QWidget::inputMethodEvent */
    void inputMethodEvent(QInputMethodEvent* event) override;
    /** @copydoc QAbstractScrollArea::mousePressEvent */
    void mousePressEvent(QMouseEvent* event) override;
    /** @copydoc QAbstractScrollArea::mouseMoveEvent */
    void mouseMoveEvent(QMouseEvent* event) override;
    /** @copydoc QAbstractScrollArea::mouseReleaseEvent */
    void mouseReleaseEvent(QMouseEvent* event) override;
    /** @copydoc QAbstractScrollArea::mouseDoubleClickEvent */
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    /** @copydoc QAbstractScrollArea::wheelEvent */
    void wheelEvent(QWheelEvent* event) override;
    /** @copydoc QWidget::focusInEvent */
    void focusInEvent(QFocusEvent* event) override;
    /** @copydoc QWidget::focusOutEvent */
    void focusOutEvent(QFocusEvent* event) override;
    /** @copydoc QAbstractScrollArea::contextMenuEvent */
    void contextMenuEvent(QContextMenuEvent* event) override;
    /** @copydoc QWidget::focusNextPrevChild */
    bool focusNextPrevChild(bool next) override;

private:
    /**
     * @brief Handles bytes from the shell.
     * @param data Output.
     */
    void on_output(const QByteArray& data);
    /** @brief Recomputes columns / rows from the viewport size and informs the PTY. */
    void update_size();
    /** @brief Updates the scrollbar range (keeps the view at the bottom if it was there). */
    void update_scrollbar();
    /**
     * @brief Sends bytes to the shell and scrolls to the bottom.
     * @param data Bytes.
     */
    void send(const QByteArray& data);
    /**
     * @brief Converts a viewport position to an absolute cell (line in buffer, column).
     * @param pos Viewport position.
     * @return (column, absolute line).
     */
    QPoint cell_at(const QPoint& pos) const;
    /**
     * @brief Sends a mouse report if the program requested mouse tracking.
     * @param button  0–2 buttons, 64/65 wheel, 3 release.
     * @param cell    Cell (column, absolute line).
     * @param press   Press (true) or release.
     * @param motion  Motion event.
     * @param modifiers Keyboard modifiers.
     * @return True if a report was sent.
     */
    bool report_mouse(int button, const QPoint& cell, bool press, bool motion, Qt::KeyboardModifiers modifiers);
    /**
     * @brief Resolves a Ctrl+click: file references and URLs.
     * @param cell Cell (column, absolute line).
     * @return True if something was opened.
     */
    bool open_reference(const QPoint& cell);
    /**
     * @brief Maps a palette / true colour value to a QColor.
     * @param value      Encoded colour (see cell_t).
     * @param foreground True for the foreground default.
     * @param bold       Bright variant for bold palette colours 0–7.
     * @return Colour.
     */
    QColor color(quint32 value, bool foreground, bool bold) const;
    /** @return True if the given absolute cell is selected. */
    bool is_selected(int column, int line) const;

    std::unique_ptr<c_vt_screen> m_screen; ///< Emulator state.
    c_pty* m_pty = nullptr;                ///< Shell process.
    QString m_directory;                   ///< Initial directory.
    QStringList m_command;                 ///< Program to run (empty = login shell).
    QFont m_font;                          ///< Regular font.
    QFont m_bold_font;                     ///< Bold font.
    int m_cell_width = 8;                  ///< Cell width in pixels.
    int m_cell_height = 17;                ///< Cell height in pixels.
    int m_ascent = 13;                     ///< Baseline offset.
    QTimer* m_blink = nullptr;             ///< Cursor blink timer.
    bool m_cursor_on = true;               ///< Blink phase.
    bool m_selecting = false;              ///< Mouse selection in progress.
    bool m_has_selection = false;          ///< A selection exists.
    QPoint m_sel_anchor;                   ///< Selection start (column, absolute line).
    QPoint m_sel_end;                      ///< Selection end (column, absolute line).
    int m_mouse_button = -1;               ///< Button reported as pressed to the program.
    bool m_exited = false;                 ///< Shell has exited.
};

} // namespace ts_ide
