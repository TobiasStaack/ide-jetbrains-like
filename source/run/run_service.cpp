/**
 * @file run/run_service.cpp
 * @brief Implementation of c_run_service.
 */
#include "ts_ide/run/run_service.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <csignal>

namespace ts_ide
{

/**
 * @brief Removes ANSI colour / cursor escape sequences.
 * @param text Raw process output.
 * @return Clean text.
 */
static QString strip_ansi(const QString& text)
{
    static const QRegularExpression ansi(QStringLiteral(R"(\x1B(?:\[[0-?]*[ -/]*[@-~]|\][^\x07]*\x07|[@-Z\\-_]))"));
    QString clean = text;
    clean.remove(ansi);
    clean.remove(QLatin1Char('\r'));
    return clean;
}

c_run_session::c_run_session(const QString& title, const QString& command, const QString& directory, QObject* parent)
    : QObject(parent), m_title(title), m_command(command), m_directory(directory)
{
}

c_run_session::~c_run_session()
{
    if (m_process)
    {
        m_process->disconnect(this);
        const qint64 pid = m_process->processId();
        if (pid > 0)
        {
            ::kill(-static_cast<pid_t>(pid), SIGKILL);
        }
        m_process->kill();
        m_process->waitForFinished(500);
    }
}

QString c_run_session::title() const
{
    return m_title;
}

QString c_run_session::command() const
{
    return m_command;
}

QString c_run_session::directory() const
{
    return m_directory;
}

bool c_run_session::is_running() const
{
    return m_process != nullptr;
}

void c_run_session::start()
{
    if (m_process)
    {
        m_process->disconnect(this);
        const qint64 pid = m_process->processId();
        if (pid > 0)
        {
            ::kill(-static_cast<pid_t>(pid), SIGKILL);
        }
        m_process->kill();
        m_process->waitForFinished(1000);
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_partial_line.clear();

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(m_directory.isEmpty() ? QDir::homePath() : m_directory);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TERM"), QStringLiteral("dumb"));
    env.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
    env.insert(QStringLiteral("CLICOLOR_FORCE"), QStringLiteral("0"));
    m_process->setProcessEnvironment(env);

    QProcess* process = m_process;
    connect(process, &QProcess::readyReadStandardOutput, this,
            [this, process]()
            {
                const QString text = strip_ansi(QString::fromUtf8(process->readAllStandardOutput()));
                emit output(text, false);
                parse_problems(text);
            });
    connect(process, &QProcess::readyReadStandardError, this,
            [this, process]()
            {
                const QString text = strip_ansi(QString::fromUtf8(process->readAllStandardError()));
                emit output(text, true);
                parse_problems(text);
            });
    connect(process, &QProcess::finished, this,
            [this, process](int code, QProcess::ExitStatus status)
            {
                parse_problems(QStringLiteral("\n"));
                if (m_process == process)
                {
                    m_process = nullptr;
                }
                process->deleteLater();
                emit finished(status == QProcess::NormalExit ? code : -1, m_timer.elapsed());
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error)
            {
                if (error != QProcess::FailedToStart)
                {
                    return;
                }
                emit output(tr("Failed to start bash\n"), true);
                if (m_process == process)
                {
                    m_process = nullptr;
                }
                process->deleteLater();
                emit finished(-1, 0);
            });

    m_timer.start();
    emit started();
    // setsid: own process group, so stop() also terminates children (servers, compilers …).
    m_process->start(QStringLiteral("setsid"), { QStringLiteral("bash"), QStringLiteral("-lc"), m_command });
}

void c_run_session::stop()
{
    if (!m_process)
    {
        return;
    }
    const qint64 pid = m_process->processId();
    if (pid > 0)
    {
        ::kill(-static_cast<pid_t>(pid), SIGTERM);
    }
    m_process->terminate();
    QProcess* process = m_process;
    QTimer::singleShot(1500, this,
                       [this, process, pid]()
                       {
                           if (m_process == process && pid > 0)
                           {
                               ::kill(-static_cast<pid_t>(pid), SIGKILL);
                               process->kill();
                           }
                       });
}

void c_run_session::send_input(const QString& text)
{
    if (m_process)
    {
        m_process->write((text + QLatin1Char('\n')).toUtf8());
    }
}

c_run_service::c_run_service(QObject* parent) : QObject(parent) {}

void c_run_service::set_root(const QString& root)
{
    m_root = root;
    m_system = e_build_system::none;
    if (root.isEmpty())
    {
        return;
    }

    const QDir dir(root);
    auto has = [&dir](const char* name) { return dir.exists(QString::fromLatin1(name)); };
    if (has("CMakeLists.txt"))
    {
        m_system = e_build_system::cmake;
    }
    else if (has("meson.build"))
    {
        m_system = e_build_system::meson;
    }
    else if (has("Cargo.toml"))
    {
        m_system = e_build_system::cargo;
    }
    else if (has("pom.xml"))
    {
        m_system = e_build_system::maven;
    }
    else if (has("build.gradle") || has("build.gradle.kts"))
    {
        m_system = e_build_system::gradle;
    }
    else if (has("package.json"))
    {
        m_system = e_build_system::npm;
    }
    else if (has("go.mod"))
    {
        m_system = e_build_system::go;
    }
    else if (!dir.entryList({ QStringLiteral("*.csproj"), QStringLiteral("*.sln") }, QDir::Files).isEmpty())
    {
        m_system = e_build_system::dotnet;
    }
    else if (has("Makefile") || has("makefile"))
    {
        m_system = e_build_system::make;
    }
    else if (has("pyproject.toml") || has("requirements.txt") || has("setup.py") ||
             !dir.entryList({ QStringLiteral("*.py") }, QDir::Files).isEmpty())
    {
        m_system = e_build_system::python;
    }
}

e_build_system c_run_service::build_system() const
{
    return m_system;
}

QString c_run_service::build_system_name(e_build_system system)
{
    switch (system)
    {
    case e_build_system::cmake:
        return QStringLiteral("CMake");
    case e_build_system::meson:
        return QStringLiteral("Meson");
    case e_build_system::make:
        return QStringLiteral("Make");
    case e_build_system::cargo:
        return QStringLiteral("Cargo");
    case e_build_system::maven:
        return QStringLiteral("Maven");
    case e_build_system::gradle:
        return QStringLiteral("Gradle");
    case e_build_system::npm:
        return QStringLiteral("npm");
    case e_build_system::python:
        return QStringLiteral("Python");
    case e_build_system::go:
        return QStringLiteral("Go");
    case e_build_system::dotnet:
        return QStringLiteral(".NET");
    case e_build_system::none:
        break;
    }
    return {};
}

QString c_run_service::build_command() const
{
    const QDir dir(m_root);
    switch (m_system)
    {
    case e_build_system::cmake:
        return QStringLiteral("cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "
                              "&& cmake --build build -j");
    case e_build_system::meson:
        return QStringLiteral("(test -d builddir || meson setup builddir) && meson compile -C builddir");
    case e_build_system::make:
        return QStringLiteral("make -j");
    case e_build_system::cargo:
        return QStringLiteral("cargo build");
    case e_build_system::maven:
        return QStringLiteral("mvn -q -B compile");
    case e_build_system::gradle:
        return dir.exists(QStringLiteral("gradlew")) ? QStringLiteral("./gradlew build")
                                                     : QStringLiteral("gradle build");
    case e_build_system::npm:
    {
        QString cmd = QStringLiteral("(test -d node_modules || npm install)");
        cmd += QStringLiteral(" && npm run build --if-present");
        return cmd;
    }
    case e_build_system::python:
        return QStringLiteral("python3 -m compileall -q .");
    case e_build_system::go:
        return QStringLiteral("go build ./...");
    case e_build_system::dotnet:
        return QStringLiteral("dotnet build");
    case e_build_system::none:
        break;
    }
    return {};
}

c_run_session* c_run_service::execute(const QString& title, const QString& command, const QString& directory,
                                      bool allow_parallel)
{
    const QString wd = directory.isEmpty() ? m_root : directory;
    if (!allow_parallel)
    {
        for (c_run_session* session : m_sessions)
        {
            if (session->title() != title)
            {
                continue;
            }
            // Single instance: replace command and restart in the same tab.
            session->deleteLater();
            m_sessions.removeOne(session);
            auto* replacement = new c_run_session(title, command, wd, this);
            m_sessions.append(replacement);
            connect(replacement, &c_run_session::started, this, &c_run_service::running_changed);
            connect(replacement, &c_run_session::finished, this, &c_run_service::running_changed);
            emit session_created(replacement);
            replacement->start();
            return replacement;
        }
    }
    QString unique = title;
    for (int i = 2; std::any_of(m_sessions.begin(), m_sessions.end(),
                                [&unique](c_run_session* s) { return s->title() == unique; });
         ++i)
    {
        unique = QStringLiteral("%1 (%2)").arg(title).arg(i);
    }
    auto* session = new c_run_session(unique, command, wd, this);
    m_sessions.append(session);
    connect(session, &c_run_session::started, this, &c_run_service::running_changed);
    connect(session, &c_run_session::finished, this, &c_run_service::running_changed);
    emit session_created(session);
    session->start();
    return session;
}

const QList<c_run_session*>& c_run_service::sessions() const
{
    return m_sessions;
}

void c_run_service::close_session(c_run_session* session)
{
    m_sessions.removeOne(session);
    session->deleteLater();
    emit running_changed();
}

void c_run_service::stop_all()
{
    for (c_run_session* session : m_sessions)
    {
        session->stop();
    }
}

bool c_run_service::is_running() const
{
    return std::any_of(m_sessions.begin(), m_sessions.end(), [](c_run_session* s) { return s->is_running(); });
}

void c_run_session::parse_problems(const QString& text)
{
    // gcc / clang / go / javac / tsc / rustc / python style diagnostics.
    static const QRegularExpression gcc(
        QStringLiteral(R"(^(.+?):(\d+):(?:(\d+):)?\s*(fatal error|error|warning)\s*(?:\[[^\]]*\])?:\s*(.*)$)"));
    static const QRegularExpression tsc(QStringLiteral(R"(^(.+?)\((\d+),(\d+)\):\s*(error|warning)\s+\w+:\s*(.*)$)"));
    static const QRegularExpression rust(QStringLiteral(R"(^\s*-->\s*(.+?):(\d+):(\d+)\s*$)"));
    static const QRegularExpression python(QStringLiteral(R"re(^\s*File "(.+?)", line (\d+))re"));
    static const QRegularExpression go(QStringLiteral(R"(^(\S+\.go):(\d+):(\d+):\s*(.*)$)"));

    const QString combined = m_partial_line + text;
    QStringList lines = combined.split(QLatin1Char('\n'));
    m_partial_line = lines.takeLast();

    for (const QString& line : lines)
    {
        problem_t problem;
        QRegularExpressionMatch m = gcc.match(line);
        if (m.hasMatch())
        {
            problem = { m.captured(1), m.captured(2).toInt(), m.captured(3).toInt(),
                        m.captured(4) != QLatin1String("warning"), m.captured(5) };
        }
        else if ((m = tsc.match(line)).hasMatch())
        {
            problem = { m.captured(1), m.captured(2).toInt(), m.captured(3).toInt(),
                        m.captured(4) == QLatin1String("error"), m.captured(5) };
        }
        else if ((m = rust.match(line)).hasMatch())
        {
            problem = { m.captured(1), m.captured(2).toInt(), m.captured(3).toInt(), true, tr("Rust compiler error") };
        }
        else if ((m = python.match(line)).hasMatch())
        {
            problem = { m.captured(1), m.captured(2).toInt(), 0, true, tr("Python traceback") };
        }
        else if ((m = go.match(line)).hasMatch())
        {
            problem = { m.captured(1), m.captured(2).toInt(), m.captured(3).toInt(), true, m.captured(4) };
        }
        else
        {
            continue;
        }

        if (QFileInfo(problem.file).isRelative() && !m_directory.isEmpty())
        {
            problem.file = QDir(m_directory).absoluteFilePath(problem.file);
        }
        if (QFileInfo::exists(problem.file))
        {
            emit problem_found(problem);
        }
    }
}

} // namespace ts_ide
