/**
 * @file terminal/pty_win.cpp
 * @brief Windows implementation of c_pty on top of ConPTY.
 */
#include "terminal/pty.h"
#include "core/user_prefs.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>

namespace ts_ide
{

c_pty::c_pty(QObject* parent) : QObject(parent) {}

c_pty::~c_pty()
{
    if (m_process)
    {
        ::TerminateProcess(m_process, 1);
    }
    if (m_console)
    {
        // Closing the console breaks the output pipe, which ends the reader thread.
        ::ClosePseudoConsole(static_cast<HPCON>(m_console));
    }
    if (m_input)
    {
        ::CloseHandle(m_input);
    }
    if (m_reader)
    {
        m_reader->wait(2000);
        delete m_reader;
    }
    if (m_output)
    {
        ::CloseHandle(m_output);
    }
    if (m_process)
    {
        ::CloseHandle(m_process);
    }
}

QString c_pty::login_shell()
{
    const QString configured = terminal::shell_path();
    if (!configured.isEmpty())
    {
        const QString found = QStandardPaths::findExecutable(configured);
        return found.isEmpty() ? configured : found;
    }
    for (const QString& name : { QStringLiteral("pwsh.exe"), QStringLiteral("powershell.exe") })
    {
        const QString path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty())
        {
            return path;
        }
    }
    const QString comspec = qEnvironmentVariable("COMSPEC");
    return comspec.isEmpty() ? QStringLiteral("cmd.exe") : comspec;
}

/**
 * @brief Quotes one argument following the MSVCRT command line rules.
 */
static QString quote_argument(const QString& arg)
{
    if (!arg.isEmpty() && !arg.contains(QLatin1Char(' ')) && !arg.contains(QLatin1Char('"')) &&
        !arg.contains(QLatin1Char('\t')))
    {
        return arg;
    }
    QString out = QStringLiteral("\"");
    int slashes = 0;
    for (QChar c : arg)
    {
        if (c == QLatin1Char('\\'))
        {
            ++slashes;
            continue;
        }
        out += QString(c == QLatin1Char('"') ? slashes * 2 + 1 : slashes, QLatin1Char('\\'));
        slashes = 0;
        out += c;
    }
    out += QString(slashes * 2, QLatin1Char('\\'));
    out += QLatin1Char('"');
    return out;
}

bool c_pty::start(const QStringList& command, const QString& directory, int columns, int rows)
{
    HANDLE in_read = nullptr, in_write = nullptr, out_read = nullptr, out_write = nullptr;
    if (!::CreatePipe(&in_read, &in_write, nullptr, 0))
    {
        return false;
    }
    if (!::CreatePipe(&out_read, &out_write, nullptr, 0))
    {
        ::CloseHandle(in_read);
        ::CloseHandle(in_write);
        return false;
    }
    HPCON console = nullptr;
    const COORD size { static_cast<SHORT>(qMax(columns, 2)), static_cast<SHORT>(qMax(rows, 2)) };
    const HRESULT hr = ::CreatePseudoConsole(size, in_read, out_write, 0, &console);
    // ConPTY duplicated these; our copies must go so EOF propagates.
    ::CloseHandle(in_read);
    ::CloseHandle(out_write);
    if (FAILED(hr))
    {
        ::CloseHandle(in_write);
        ::CloseHandle(out_read);
        return false;
    }

    SIZE_T attr_size = 0;
    ::InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
    std::vector<char> attr_buffer(attr_size);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buffer.data());
    ::InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size);
    ::UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, console, sizeof(console), nullptr,
                                nullptr);

    STARTUPINFOEXW startup {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attrs;

    QStringList parts;
    parts << quote_argument(QDir::toNativeSeparators(command.isEmpty() ? login_shell() : command.first()));
    for (qsizetype i = 1; i < command.size(); ++i)
    {
        parts << quote_argument(command[i]);
    }
    std::wstring cmdline = parts.join(QLatin1Char(' ')).toStdWString();
    const std::wstring dir =
        QDir::toNativeSeparators(QDir(directory).exists() ? directory : QDir::homePath()).toStdWString();

    // Inherited environment plus the terminal identification IntelliJ sets.
    qputenv("TERM_PROGRAM", "ts-ide");
    qputenv("TERMINAL_EMULATOR", "JetBrains-JediTerm");
    qputenv("COLORTERM", "truecolor");
    // Settings › Tools › Terminal › Environment variables ("KEY=value;KEY2=value2").
    for (const QString& pair : terminal::environment().split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        const int eq = pair.indexOf(QLatin1Char('='));
        if (eq > 0)
        {
            qputenv(pair.left(eq).trimmed().toLocal8Bit(), pair.mid(eq + 1).toLocal8Bit());
        }
    }

    PROCESS_INFORMATION info {};
    const BOOL ok = ::CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT,
                                     nullptr, dir.c_str(), &startup.StartupInfo, &info);
    ::DeleteProcThreadAttributeList(attrs);
    if (!ok)
    {
        ::ClosePseudoConsole(console);
        ::CloseHandle(in_write);
        ::CloseHandle(out_read);
        return false;
    }
    ::CloseHandle(info.hThread);

    m_console = console;
    m_input = in_write;
    m_output = out_read;
    m_process = info.hProcess;
    m_pid = info.dwProcessId;

    QPointer<c_pty> self(this);
    HANDLE output = out_read;
    HANDLE process = info.hProcess;
    m_reader = QThread::create(
        [self, output, process]()
        {
            char buffer[65536];
            DWORD n = 0;
            while (::ReadFile(output, buffer, sizeof(buffer), &n, nullptr) && n > 0)
            {
                QByteArray data(buffer, static_cast<qsizetype>(n));
                QMetaObject::invokeMethod(
                    qApp,
                    [self, data]()
                    {
                        if (self)
                        {
                            emit self->received(data);
                        }
                    },
                    Qt::QueuedConnection);
            }
            DWORD code = 0;
            ::WaitForSingleObject(process, 500);
            ::GetExitCodeProcess(process, &code);
            QMetaObject::invokeMethod(
                qApp,
                [self, code]()
                {
                    if (self)
                    {
                        self->m_pid = 0;
                        emit self->finished(static_cast<int>(code));
                    }
                },
                Qt::QueuedConnection);
        });
    m_reader->start();

    // ConPTY keeps the output pipe open after the shell exits; close the console when it does.
    QThread* watcher = QThread::create([process]() { ::WaitForSingleObject(process, INFINITE); });
    connect(watcher, &QThread::finished, this,
            [this]()
            {
                if (m_console)
                {
                    ::ClosePseudoConsole(static_cast<HPCON>(m_console));
                    m_console = nullptr;
                }
            });
    connect(watcher, &QThread::finished, watcher, &QObject::deleteLater);
    watcher->start();
    return true;
}

void c_pty::read_available() {}

void c_pty::write(const QByteArray& data)
{
    if (!m_input)
    {
        return;
    }
    qsizetype offset = 0;
    while (offset < data.size())
    {
        DWORD n = 0;
        if (!::WriteFile(m_input, data.constData() + offset, static_cast<DWORD>(data.size() - offset), &n, nullptr))
        {
            break;
        }
        offset += n;
    }
}

void c_pty::resize(int columns, int rows)
{
    if (m_console)
    {
        ::ResizePseudoConsole(static_cast<HPCON>(m_console),
                              COORD { static_cast<SHORT>(qMax(columns, 2)), static_cast<SHORT>(qMax(rows, 2)) });
    }
}

QString c_pty::current_directory() const
{
    return {}; // Another process's cwd is not cheaply observable on Windows.
}

bool c_pty::has_running_command() const
{
    return false;
}

qint64 c_pty::pid() const
{
    return m_pid;
}

} // namespace ts_ide

#endif // _WIN32
