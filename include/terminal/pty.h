/**
 * @file terminal/pty.h
 * @brief Pseudo terminal running the user's login shell (like the reference' JediTerm / pty4j).
 */
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

class QSocketNotifier;

namespace ts_ide
{

/**
 * @brief Owns a pseudo terminal (forkpty) with an interactive shell attached to it.
 */
class c_pty : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the object (no process yet).
     * @param parent QObject parent.
     */
    explicit c_pty(QObject* parent = nullptr);

    /** @brief Hangs up the shell (SIGHUP) and closes the master side. */
    ~c_pty() override;

    /**
     * @brief Starts a program in the terminal.
     *
     * Known shells (bash, zsh, fish, sh …) are started as interactive login shells ("-l -i"), like IntelliJ;
     * any other command (e.g. "ssh host") is executed with its arguments as given.
     * @param command   Program and arguments (empty = the user's login shell from /etc/passwd).
     * @param directory Initial working directory.
     * @param columns   Initial width in cells.
     * @param rows      Initial height in cells.
     * @return True if the process was started.
     */
    bool start(const QStringList& command, const QString& directory, int columns, int rows);

    /**
     * @brief Returns the user's login shell (/etc/passwd, then $SHELL, then /bin/bash).
     * @return Absolute path.
     */
    static QString login_shell();

    /**
     * @brief Sends bytes to the shell (keyboard input).
     * @param data Raw bytes.
     */
    void write(const QByteArray& data);

    /**
     * @brief Changes the terminal size (TIOCSWINSZ, delivers SIGWINCH).
     * @param columns Width in cells.
     * @param rows    Height in cells.
     */
    void resize(int columns, int rows);

    /**
     * @brief Returns the current working directory of the shell (from /proc).
     * @return Directory or empty.
     */
    QString current_directory() const;

    /**
     * @brief Returns whether the foreground process of the terminal is something other than the shell.
     * @return True while a command is running.
     */
    bool has_running_command() const;

    /** @return Shell process id (0 if not running). */
    qint64 pid() const;

signals:
    /**
     * @brief Output arrived from the shell.
     * @param data Raw bytes.
     */
    void received(const QByteArray& data);

    /**
     * @brief The shell exited.
     * @param exit_code Exit status.
     */
    void finished(int exit_code);

private:
    /** @brief Reads everything available on the master side. */
    void read_available();

#ifdef _WIN32
    void* m_console = nullptr;             ///< HPCON pseudo console.
    void* m_input = nullptr;               ///< Write end of the console input pipe.
    void* m_output = nullptr;              ///< Read end of the console output pipe.
    void* m_process = nullptr;             ///< Shell process handle.
    class QThread* m_reader = nullptr;     ///< Blocking output reader.
#endif
    int m_master = -1;                     ///< Master file descriptor.
    qint64 m_pid = 0;                      ///< Shell process id.
    QSocketNotifier* m_notifier = nullptr; ///< Read notifier.
};

} // namespace ts_ide
