/**
 * @file terminal/pty.cpp
 * @brief Implementation of c_pty.
 */
#include "terminal/pty.h"

#ifndef _WIN32

#include "core/user_prefs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <pty.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

namespace ts_ide
{

c_pty::c_pty(QObject* parent) : QObject(parent) {}

c_pty::~c_pty()
{
    if (m_notifier)
    {
        m_notifier->setEnabled(false);
    }
    if (m_pid > 0)
    {
        // Hang up like a closing terminal window: the shell and its jobs receive SIGHUP.
        ::kill(-static_cast<pid_t>(m_pid), SIGHUP);
        ::kill(static_cast<pid_t>(m_pid), SIGHUP);
        // Reap asynchronously; escalate to SIGKILL if the shell ignores the hang-up.
        const pid_t pid = static_cast<pid_t>(m_pid);
        QTimer::singleShot(1500, qApp,
                           [pid]()
                           {
                               int status = 0;
                               if (::waitpid(pid, &status, WNOHANG) == 0)
                               {
                                   ::kill(pid, SIGKILL);
                                   ::waitpid(pid, &status, 0);
                               }
                           });
    }
    if (m_master >= 0)
    {
        ::close(m_master);
    }
}

QString c_pty::login_shell()
{
    const QString configured = terminal::shell_path();
    if (!configured.isEmpty())
    {
        return configured;
    }
    // IntelliJ uses the account's shell, not the $SHELL inherited from whatever launched the IDE.
    if (const passwd* entry = ::getpwuid(::getuid()); entry && entry->pw_shell && *entry->pw_shell)
    {
        const QString shell = QFile::decodeName(entry->pw_shell);
        if (QFileInfo(shell).isExecutable())
        {
            return shell;
        }
    }
    const QString env = qEnvironmentVariable("SHELL");
    return !env.isEmpty() && QFileInfo(env).isExecutable() ? env : QStringLiteral("/bin/bash");
}

bool c_pty::start(const QStringList& command, const QString& directory, int columns, int rows)
{
    const QString program = command.isEmpty() ? login_shell() : command.first();
    static const QStringList shells = { QStringLiteral("bash"), QStringLiteral("zsh"),  QStringLiteral("fish"),
                                        QStringLiteral("sh"),   QStringLiteral("dash"), QStringLiteral("ksh"),
                                        QStringLiteral("tcsh"), QStringLiteral("csh") };
    QList<QByteArray> args;
    args << QFile::encodeName(QFileInfo(program).fileName());
    if (command.size() <= 1 && shells.contains(QFileInfo(program).fileName()))
    {
        args << "-l" << "-i";
    }
    for (qsizetype i = 1; i < command.size(); ++i)
    {
        args << command[i].toLocal8Bit();
    }
    const QByteArray program_bytes = QFile::encodeName(program);
    const QByteArray dir = QFile::encodeName(QDir(directory).exists() ? directory : QDir::homePath());
    // Settings › Tools › Terminal › Environment variables, applied in the child.
    std::vector<std::pair<QByteArray, QByteArray>> extra_env;
    for (const QString& pair : terminal::environment().split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        const int eq = pair.indexOf(QLatin1Char('='));
        if (eq > 0)
        {
            extra_env.emplace_back(pair.left(eq).trimmed().toLocal8Bit(), pair.mid(eq + 1).toLocal8Bit());
        }
    }

    winsize size {};
    size.ws_col = static_cast<unsigned short>(qMax(columns, 2));
    size.ws_row = static_cast<unsigned short>(qMax(rows, 2));

    int master = -1;
    const pid_t pid = ::forkpty(&master, nullptr, nullptr, &size);
    if (pid < 0)
    {
        return false;
    }
    if (pid == 0)
    {
        // Child: environment as in IntelliJ's terminal, then exec an interactive login shell.
        ::setenv("TERM", "xterm-256color", 1);
        ::setenv("COLORTERM", "truecolor", 1);
        ::setenv("TERMINAL_EMULATOR", "JetBrains-JediTerm", 1);
        ::setenv("TERM_PROGRAM", "ts-ide", 1);
        for (const auto& [key, value] : extra_env)
        {
            ::setenv(key.constData(), value.constData(), 1);
        }
        ::unsetenv("COLUMNS");
        ::unsetenv("LINES");
        if (::chdir(dir.constData()) != 0)
        {
            (void)::chdir("/");
        }
        ::setenv("PWD", dir.constData(), 1);
        for (int sig : { SIGINT, SIGQUIT, SIGTERM, SIGCHLD, SIGPIPE, SIGHUP })
        {
            ::signal(sig, SIG_DFL);
        }
        sigset_t set;
        sigemptyset(&set);
        ::sigprocmask(SIG_SETMASK, &set, nullptr);
        std::vector<char*> argv;
        for (QByteArray& arg : args)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        ::execvp(program_bytes.constData(), argv.data());
        ::execl("/bin/sh", "sh", "-i", static_cast<char*>(nullptr));
        ::_exit(127);
    }

    m_pid = pid;
    m_master = master;
    ::fcntl(m_master, F_SETFL, ::fcntl(m_master, F_GETFL) | O_NONBLOCK);
    ::fcntl(m_master, F_SETFD, FD_CLOEXEC);
    m_notifier = new QSocketNotifier(m_master, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &c_pty::read_available);
    return true;
}

void c_pty::read_available()
{
    char buffer[65536];
    QByteArray data;
    for (;;)
    {
        const ssize_t n = ::read(m_master, buffer, sizeof(buffer));
        if (n > 0)
        {
            data.append(buffer, static_cast<qsizetype>(n));
            if (data.size() > 1 << 20)
            {
                break;
            }
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR))
        {
            break;
        }
        // EOF / EIO: the shell is gone.
        if (!data.isEmpty())
        {
            emit received(data);
        }
        m_notifier->setEnabled(false);
        int status = 0;
        int code = 0;
        if (m_pid > 0 && ::waitpid(static_cast<pid_t>(m_pid), &status, 0) > 0)
        {
            code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        }
        m_pid = 0;
        emit finished(code);
        return;
    }
    if (!data.isEmpty())
    {
        emit received(data);
    }
}

void c_pty::write(const QByteArray& data)
{
    if (m_master < 0)
    {
        return;
    }
    qsizetype offset = 0;
    while (offset < data.size())
    {
        const ssize_t n = ::write(m_master, data.constData() + offset, static_cast<size_t>(data.size() - offset));
        if (n > 0)
        {
            offset += n;
        }
        else if (n < 0 && errno == EINTR)
        {
            continue;
        }
        else if (n < 0 && errno == EAGAIN)
        {
            ::usleep(1000);
        }
        else
        {
            break;
        }
    }
}

void c_pty::resize(int columns, int rows)
{
    if (m_master < 0)
    {
        return;
    }
    winsize size {};
    size.ws_col = static_cast<unsigned short>(qMax(columns, 2));
    size.ws_row = static_cast<unsigned short>(qMax(rows, 2));
    ::ioctl(m_master, TIOCSWINSZ, &size);
}

QString c_pty::current_directory() const
{
    if (m_pid <= 0)
    {
        return {};
    }
    return QFileInfo(QStringLiteral("/proc/%1/cwd").arg(m_pid)).symLinkTarget();
}

bool c_pty::has_running_command() const
{
    if (m_master < 0 || m_pid <= 0)
    {
        return false;
    }
    const pid_t foreground = ::tcgetpgrp(m_master);
    return foreground > 0 && foreground != static_cast<pid_t>(m_pid);
}

qint64 c_pty::pid() const
{
    return m_pid;
}

} // namespace ts_ide

#endif // !_WIN32
