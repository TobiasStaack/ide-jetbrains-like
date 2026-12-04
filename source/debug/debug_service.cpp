/**
 * @file debug/debug_service.cpp
 * @brief Debug sessions over the Debug Adapter Protocol and the project's line breakpoints.
 */
#include "debug/debug_service.h"
#include "debug/dap_client.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Converts a DAP variable or evaluation body to a debug_variable_t.
 * @param object JSON object.
 * @param name   Name to use when the object has none.
 * @return Variable.
 */
debug_variable_t to_variable(const QJsonObject& object, const QString& name = QString())
{
    debug_variable_t v;
    v.name = object.contains(QStringLiteral("name")) ? object.value(QStringLiteral("name")).toString() : name;
    v.value = object.contains(QStringLiteral("value")) ? object.value(QStringLiteral("value")).toString()
                                                       : object.value(QStringLiteral("result")).toString();
    v.type = object.value(QStringLiteral("type")).toString();
    v.reference = object.value(QStringLiteral("variablesReference")).toInt();
    return v;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// c_debug_session
// ---------------------------------------------------------------------------------------------------------------

c_debug_session::c_debug_session(const debug_launch_t& launch, const debug_adapter_t& adapter, QObject* parent)
    : QObject(parent), m_launch(launch), m_adapter(adapter)
{
}

c_debug_session::~c_debug_session()
{
    if (m_client)
    {
        m_client->disconnect(this);
        m_client->kill();
    }
}

void c_debug_session::start()
{
    if (m_client)
    {
        m_client->disconnect(this);
        m_client->kill();
        m_client->deleteLater();
    }
    m_threads.clear();
    m_frames.clear();
    m_scopes.clear();
    m_frame = -1;
    m_configured = false;
    m_temp_file.clear();
    m_client = new c_dap_client(this);
    connect(m_client, &c_dap_client::event_received, this, &c_debug_session::on_event);
    connect(m_client, &c_dap_client::stderr_text, this, &c_debug_session::debugger_output);
    connect(m_client, &c_dap_client::adapter_exited, this, [this]() { set_state(e_debug_state::terminated); });
    set_state(e_debug_state::starting);
    if (!m_client->start(m_adapter.program, m_adapter.arguments, m_launch.directory))
    {
        emit debugger_output(tr("Cannot start %1 (%2)\n").arg(m_adapter.name, m_adapter.program));
        set_state(e_debug_state::terminated);
        return;
    }
    emit debugger_output(QStringLiteral("%1 %2\n").arg(m_adapter.program, m_adapter.arguments.join(QLatin1Char(' '))));

    const QJsonObject init { { QStringLiteral("clientID"), QStringLiteral("ts-ide") },
                             { QStringLiteral("clientName"), QStringLiteral("TS IDE") },
                             { QStringLiteral("adapterID"), m_adapter.id },
                             { QStringLiteral("linesStartAt1"), true },
                             { QStringLiteral("columnsStartAt1"), true },
                             { QStringLiteral("pathFormat"), QStringLiteral("path") },
                             { QStringLiteral("supportsVariableType"), true } };
    m_client->request(
        QStringLiteral("initialize"), init,
        [this](bool ok, const QJsonObject& body)
        {
            if (!ok)
            {
                emit debugger_output(body.value(QStringLiteral("message")).toString() + QLatin1Char('\n'));
                stop();
                return;
            }
            QJsonObject args { { QStringLiteral("program"), m_launch.program },
                               { QStringLiteral("cwd"), m_launch.directory },
                               { QStringLiteral("args"), QJsonArray::fromStringList(m_launch.arguments) } };
            if (m_adapter.id == QLatin1String("debugpy"))
            {
                args.insert(QStringLiteral("console"), QStringLiteral("internalConsole"));
                args.insert(QStringLiteral("justMyCode"), true);
            }
            if (!m_launch.environment.isEmpty())
            {
                if (m_adapter.id == QLatin1String("lldb-dap"))
                {
                    args.insert(QStringLiteral("env"), QJsonArray::fromStringList(m_launch.environment.toStringList()));
                }
                else
                {
                    QJsonObject env;
                    for (const QString& key : m_launch.environment.keys())
                    {
                        env.insert(key, m_launch.environment.value(key));
                    }
                    args.insert(QStringLiteral("env"), env);
                }
            }
            m_client->request(QStringLiteral("launch"), args,
                              [this](bool launched, const QJsonObject& result)
                              {
                                  if (!launched)
                                  {
                                      emit debugger_output(result.value(QStringLiteral("message")).toString() +
                                                           QLatin1Char('\n'));
                                      stop();
                                  }
                              });
        });
}

void c_debug_session::configure()
{
    if (m_configured)
    {
        return;
    }
    m_configured = true;
    c_debug_service* service = c_debug_service::instance();
    const QMap<QString, QList<int>> all = service->all_breakpoints();
    for (auto it = all.begin(); it != all.end(); ++it)
    {
        set_breakpoints(it.key(), service->muted() ? QList<int>() : it.value());
    }
    m_client->request(QStringLiteral("configurationDone"));
    set_state(e_debug_state::running);
}

void c_debug_session::on_event(const QString& event, const QJsonObject& body)
{
    if (event == QLatin1String("initialized"))
    {
        configure();
    }
    else if (event == QLatin1String("output"))
    {
        const QString category = body.value(QStringLiteral("category")).toString();
        const QString text = body.value(QStringLiteral("output")).toString();
        // gdb reports its own messages as "stdout" too, but marks them with a leading symbol; program output is
        // everything else on stdout / stderr.
        if (category == QLatin1String("console") || category == QLatin1String("important") ||
            category == QLatin1String("telemetry"))
        {
            if (category != QLatin1String("telemetry"))
            {
                emit debugger_output(text);
            }
        }
        else
        {
            emit program_output(text, category == QLatin1String("stderr"));
        }
    }
    else if (event == QLatin1String("stopped"))
    {
        if (!m_temp_file.isEmpty())
        {
            const QString file = m_temp_file;
            m_temp_file.clear();
            const c_debug_service* service = c_debug_service::instance();
            set_breakpoints(file, service->muted() ? QList<int>() : service->breakpoints(file));
        }
        const int thread = body.value(QStringLiteral("threadId")).toInt();
        set_state(e_debug_state::suspended);
        m_client->request(QStringLiteral("threads"), {},
                          [this, thread](bool ok, const QJsonObject& result)
                          {
                              m_threads.clear();
                              if (ok)
                              {
                                  for (const QJsonValue& t : result.value(QStringLiteral("threads")).toArray())
                                  {
                                      m_threads.append(
                                          { t[QStringLiteral("id")].toInt(), t[QStringLiteral("name")].toString() });
                                  }
                              }
                              select_thread(thread > 0 ? thread : (m_threads.isEmpty() ? 1 : m_threads.first().id));
                          });
    }
    else if (event == QLatin1String("continued"))
    {
        set_state(e_debug_state::running);
    }
    else if (event == QLatin1String("exited"))
    {
        const int code = body.value(QStringLiteral("exitCode")).toInt();
        emit exited(code);
    }
    else if (event == QLatin1String("terminated"))
    {
        set_state(e_debug_state::terminated);
        if (m_client)
        {
            m_client->request(QStringLiteral("disconnect"), {});
            QPointer<c_dap_client> client = m_client;
            QTimer::singleShot(1000, this,
                               [client]()
                               {
                                   if (client)
                                   {
                                       client->kill();
                                   }
                               });
        }
    }
}

void c_debug_session::set_state(e_debug_state state)
{
    if (state != e_debug_state::suspended)
    {
        m_frames.clear();
        m_scopes.clear();
        m_frame = -1;
    }
    if (state == m_state && state != e_debug_state::running)
    {
        return;
    }
    m_state = state;
    emit state_changed();
    if (state != e_debug_state::suspended)
    {
        emit frames_changed();
        emit frame_selected();
    }
}

void c_debug_session::stop()
{
    if (!m_client || !m_client->is_running())
    {
        set_state(e_debug_state::terminated);
        return;
    }
    QPointer<c_dap_client> client = m_client;
    m_client->request(QStringLiteral("disconnect"), { { QStringLiteral("terminateDebuggee"), true } },
                      [client](bool, const QJsonObject&)
                      {
                          if (client)
                          {
                              client->kill();
                          }
                      });
    // Some adapters never answer once the debuggee is gone.
    QTimer::singleShot(1500, this,
                       [this, client]()
                       {
                           if (client)
                           {
                               client->kill();
                           }
                           set_state(e_debug_state::terminated);
                       });
}

void c_debug_session::step(const QString& command, const QJsonObject& arguments)
{
    if (!m_client || m_state != e_debug_state::suspended)
    {
        return;
    }
    QJsonObject args = arguments;
    args.insert(QStringLiteral("threadId"), m_thread);
    m_client->request(command, args);
    set_state(e_debug_state::running);
}

void c_debug_session::resume()
{
    step(QStringLiteral("continue"));
}

void c_debug_session::pause()
{
    if (m_client && m_state == e_debug_state::running)
    {
        m_client->request(QStringLiteral("pause"),
                          { { QStringLiteral("threadId"), m_thread > 0          ? m_thread
                                                          : m_threads.isEmpty() ? 1
                                                                                : m_threads.first().id } });
    }
}

void c_debug_session::step_over()
{
    step(QStringLiteral("next"));
}

void c_debug_session::step_into()
{
    step(QStringLiteral("stepIn"));
}

void c_debug_session::force_step_into()
{
    // The adapters have no "force" flavour; instruction granularity enters functions without line information.
    step(QStringLiteral("stepIn"), { { QStringLiteral("granularity"), QStringLiteral("instruction") } });
}

void c_debug_session::step_out()
{
    step(QStringLiteral("stepOut"));
}

void c_debug_session::run_to_cursor(const QString& file, int line)
{
    if (!m_client || m_state != e_debug_state::suspended)
    {
        return;
    }
    QList<int> lines =
        c_debug_service::instance()->muted() ? QList<int>() : c_debug_service::instance()->breakpoints(file);
    if (!lines.contains(line))
    {
        lines.append(line);
    }
    set_breakpoints(file, lines);
    m_temp_file = file;
    resume();
}

void c_debug_session::select_thread(int id)
{
    m_thread = id;
    if (!m_client || m_state != e_debug_state::suspended)
    {
        return;
    }
    m_client->request(QStringLiteral("stackTrace"),
                      { { QStringLiteral("threadId"), id }, { QStringLiteral("levels"), 200 } },
                      [this](bool ok, const QJsonObject& result)
                      {
                          m_frames.clear();
                          if (ok)
                          {
                              for (const QJsonValue& f : result.value(QStringLiteral("stackFrames")).toArray())
                              {
                                  debug_frame_t frame;
                                  frame.id = f[QStringLiteral("id")].toInt();
                                  frame.name = f[QStringLiteral("name")].toString();
                                  frame.file = f[QStringLiteral("source")][QStringLiteral("path")].toString();
                                  frame.line = f[QStringLiteral("line")].toInt();
                                  m_frames.append(frame);
                              }
                          }
                          emit frames_changed();
                          // The reference selects the topmost frame that has sources.
                          int index = 0;
                          for (int i = 0; i < m_frames.size(); ++i)
                          {
                              if (!m_frames[i].file.isEmpty() && QFileInfo::exists(m_frames[i].file))
                              {
                                  index = i;
                                  break;
                              }
                          }
                          select_frame(m_frames.isEmpty() ? -1 : index);
                      });
}

void c_debug_session::select_frame(int index)
{
    m_frame = index;
    m_scopes.clear();
    if (!m_client || index < 0 || index >= m_frames.size())
    {
        emit frame_selected();
        return;
    }
    m_client->request(QStringLiteral("scopes"), { { QStringLiteral("frameId"), m_frames[index].id } },
                      [this, index](bool ok, const QJsonObject& result)
                      {
                          if (index != m_frame)
                          {
                              return;
                          }
                          if (ok)
                          {
                              for (const QJsonValue& s : result.value(QStringLiteral("scopes")).toArray())
                              {
                                  m_scopes.append({ s[QStringLiteral("name")].toString(),
                                                    s[QStringLiteral("variablesReference")].toInt() });
                              }
                          }
                          emit frame_selected();
                      });
}

void c_debug_session::variables(int reference, const std::function<void(const QList<debug_variable_t>&)>& callback)
{
    if (!m_client || reference <= 0)
    {
        callback({});
        return;
    }
    m_client->request(QStringLiteral("variables"), { { QStringLiteral("variablesReference"), reference } },
                      [callback](bool ok, const QJsonObject& result)
                      {
                          QList<debug_variable_t> list;
                          if (ok)
                          {
                              for (const QJsonValue& v : result.value(QStringLiteral("variables")).toArray())
                              {
                                  list.append(to_variable(v.toObject()));
                              }
                          }
                          callback(list);
                      });
}

void c_debug_session::evaluate(const QString& expression, const QString& context,
                               const std::function<void(const debug_variable_t&)>& callback)
{
    if (!m_client || !m_client->is_running())
    {
        debug_variable_t v;
        v.name = expression;
        v.value = tr("The debugger is not running");
        v.error = true;
        callback(v);
        return;
    }
    QJsonObject args { { QStringLiteral("expression"), expression }, { QStringLiteral("context"), context } };
    if (m_frame >= 0 && m_frame < m_frames.size())
    {
        args.insert(QStringLiteral("frameId"), m_frames[m_frame].id);
    }
    m_client->request(QStringLiteral("evaluate"), args,
                      [expression, callback](bool ok, const QJsonObject& result)
                      {
                          debug_variable_t v = to_variable(result, expression);
                          v.name = expression;
                          if (!ok)
                          {
                              v.value = result.value(QStringLiteral("message")).toString();
                              v.error = true;
                          }
                          callback(v);
                      });
}

void c_debug_session::set_breakpoints(const QString& file, const QList<int>& lines)
{
    if (!m_client || !m_configured)
    {
        return;
    }
    QJsonArray array;
    for (int line : lines)
    {
        array.append(QJsonObject { { QStringLiteral("line"), line } });
    }
    m_client->request(
        QStringLiteral("setBreakpoints"),
        { { QStringLiteral("source"),
            QJsonObject { { QStringLiteral("path"), file }, { QStringLiteral("name"), QFileInfo(file).fileName() } } },
          { QStringLiteral("breakpoints"), array } });
}

const debug_launch_t& c_debug_session::launch() const
{
    return m_launch;
}

const debug_adapter_t& c_debug_session::adapter() const
{
    return m_adapter;
}

e_debug_state c_debug_session::state() const
{
    return m_state;
}

const QList<debug_thread_t>& c_debug_session::threads() const
{
    return m_threads;
}

int c_debug_session::current_thread() const
{
    return m_thread;
}

const QList<debug_frame_t>& c_debug_session::frames() const
{
    return m_frames;
}

int c_debug_session::current_frame() const
{
    return m_frame;
}

const QList<QPair<QString, int>>& c_debug_session::scopes() const
{
    return m_scopes;
}

// ---------------------------------------------------------------------------------------------------------------
// c_debug_service
// ---------------------------------------------------------------------------------------------------------------

c_debug_service::c_debug_service(QObject* parent) : QObject(parent) {}

c_debug_service* c_debug_service::instance()
{
    static c_debug_service* service = new c_debug_service();
    return service;
}

void c_debug_service::set_root(const QString& root)
{
    m_root = root;
    m_breakpoints.clear();
    QSettings settings;
    settings.beginGroup(QStringLiteral("debugger"));
    const QStringList entries =
        settings.value(QStringLiteral("breakpoints/") + QString(root).replace('/', '|')).toStringList();
    m_muted = settings.value(QStringLiteral("muted/") + QString(root).replace('/', '|'), false).toBool();
    for (const QString& entry : entries)
    {
        const int colon = entry.lastIndexOf(QLatin1Char(':'));
        if (colon > 0)
        {
            m_breakpoints[entry.left(colon)].insert(entry.mid(colon + 1).toInt());
        }
    }
    emit breakpoints_changed();
}

void c_debug_service::save() const
{
    if (m_root.isEmpty())
    {
        return;
    }
    QStringList entries;
    for (auto it = m_breakpoints.begin(); it != m_breakpoints.end(); ++it)
    {
        for (int line : it.value())
        {
            entries << it.key() + QLatin1Char(':') + QString::number(line);
        }
    }
    QSettings settings;
    settings.beginGroup(QStringLiteral("debugger"));
    settings.setValue(QStringLiteral("breakpoints/") + QString(m_root).replace('/', '|'), entries);
    settings.setValue(QStringLiteral("muted/") + QString(m_root).replace('/', '|'), m_muted);
}

QList<int> c_debug_service::breakpoints(const QString& file) const
{
    QList<int> lines = m_breakpoints.value(file).values();
    std::sort(lines.begin(), lines.end());
    return lines;
}

QMap<QString, QList<int>> c_debug_service::all_breakpoints() const
{
    QMap<QString, QList<int>> all;
    for (auto it = m_breakpoints.begin(); it != m_breakpoints.end(); ++it)
    {
        if (!it.value().isEmpty())
        {
            all.insert(it.key(), breakpoints(it.key()));
        }
    }
    return all;
}

void c_debug_service::toggle_breakpoint(const QString& file, int line)
{
    QSet<int>& lines = m_breakpoints[file];
    if (!lines.remove(line))
    {
        lines.insert(line);
    }
    save();
    push(file);
    emit breakpoints_changed();
}

void c_debug_service::remove_breakpoint(const QString& file, int line)
{
    if (m_breakpoints[file].remove(line))
    {
        save();
        push(file);
        emit breakpoints_changed();
    }
}

bool c_debug_service::muted() const
{
    return m_muted;
}

void c_debug_service::set_muted(bool muted)
{
    m_muted = muted;
    save();
    for (auto it = m_breakpoints.begin(); it != m_breakpoints.end(); ++it)
    {
        push(it.key());
    }
    emit breakpoints_changed();
}

void c_debug_service::push(const QString& file)
{
    for (c_debug_session* session : std::as_const(m_sessions))
    {
        session->set_breakpoints(file, m_muted ? QList<int>() : breakpoints(file));
    }
}

bool c_debug_service::find_adapter(const QString& language, debug_adapter_t& adapter, QString& error)
{
    if (language == QLatin1String("python"))
    {
        for (const QString& python : { QStringLiteral("python3"), QStringLiteral("python") })
        {
            const QString exe = QStandardPaths::findExecutable(python);
            if (exe.isEmpty())
            {
                continue;
            }
            QProcess probe;
            probe.start(exe, { QStringLiteral("-c"), QStringLiteral("import debugpy") });
            if (probe.waitForFinished(5000) && probe.exitCode() == 0)
            {
                adapter = { QStringLiteral("debugpy"),
                            exe,
                            { QStringLiteral("-m"), QStringLiteral("debugpy.adapter") },
                            QStringLiteral("debugpy") };
                return true;
            }
        }
        error = tr("Python debugger is not available: install debugpy (pip install debugpy)");
        return false;
    }

    // Native code: GDB 14+ speaks DAP itself, otherwise LLDB's DAP server.
    static int gdb_major = -1;
    const QString gdb = QStandardPaths::findExecutable(QStringLiteral("gdb"));
    if (!gdb.isEmpty() && gdb_major < 0)
    {
        QProcess probe;
        probe.start(gdb, { QStringLiteral("--version") });
        probe.waitForFinished(5000);
        const QRegularExpressionMatch m = QRegularExpression(QStringLiteral(R"((\d+)\.\d+)"))
                                              .match(QString::fromLocal8Bit(probe.readAllStandardOutput()));
        gdb_major = m.hasMatch() ? m.captured(1).toInt() : 0;
    }
    if (!gdb.isEmpty() && gdb_major >= 14)
    {
        adapter = { QStringLiteral("GDB"),
                    gdb,
                    { QStringLiteral("--interpreter=dap"), QStringLiteral("-q") },
                    QStringLiteral("gdb") };
        return true;
    }
    for (const QString& name : { QStringLiteral("lldb-dap"), QStringLiteral("lldb-vscode") })
    {
        const QString exe = QStandardPaths::findExecutable(name);
        if (!exe.isEmpty())
        {
            adapter = { QStringLiteral("LLDB"), exe, {}, QStringLiteral("lldb-dap") };
            return true;
        }
    }
    error = tr("No debugger found: install GDB 14 or newer, or LLDB (lldb-dap)");
    return false;
}

c_debug_session* c_debug_service::start_session(const debug_launch_t& launch, const debug_adapter_t& adapter)
{
    // Like the run sessions, a session with the same title is reused (Rerun).
    for (c_debug_session* existing : std::as_const(m_sessions))
    {
        if (existing->launch().name == launch.name && existing->state() == e_debug_state::terminated)
        {
            close_session(existing);
            break;
        }
    }
    auto* session = new c_debug_session(launch, adapter, this);
    m_sessions.append(session);
    connect(session, &c_debug_session::frame_selected, this,
            [this, session]()
            {
                if (session == m_current)
                {
                    update_inline_values();
                }
            });
    connect(session, &c_debug_session::state_changed, this,
            [this, session]()
            {
                if (session == m_current)
                {
                    update_inline_values();
                }
            });
    m_current = session;
    emit session_created(session);
    session->start();
    return session;
}

const QList<c_debug_session*>& c_debug_service::sessions() const
{
    return m_sessions;
}

void c_debug_service::close_session(c_debug_session* session)
{
    if (!m_sessions.removeOne(session))
    {
        return;
    }
    emit session_closing(session);
    if (m_current == session)
    {
        m_current = m_sessions.isEmpty() ? nullptr : m_sessions.last();
    }
    session->stop();
    session->deleteLater();
    update_inline_values();
}

c_debug_session* c_debug_service::current_session() const
{
    return m_current;
}

void c_debug_service::set_current_session(c_debug_session* session)
{
    if (m_current != session)
    {
        m_current = session;
        update_inline_values();
    }
}

bool c_debug_service::execution_point(QString& file, int& line, bool* top) const
{
    if (!m_current || m_current->state() != e_debug_state::suspended)
    {
        return false;
    }
    const int index = m_current->current_frame();
    if (index < 0 || index >= m_current->frames().size())
    {
        return false;
    }
    const debug_frame_t& frame = m_current->frames()[index];
    if (frame.file.isEmpty())
    {
        return false;
    }
    file = frame.file;
    line = frame.line;
    if (top)
    {
        *top = index == 0;
    }
    return true;
}

QMap<int, QString> c_debug_service::inline_values(const QString& file) const
{
    return file == m_inline_file ? m_inline : QMap<int, QString>();
}

void c_debug_service::update_inline_values()
{
    m_inline.clear();
    m_inline_file.clear();
    QString file;
    int line = 0;
    if (!execution_point(file, line) || m_current->scopes().isEmpty())
    {
        emit execution_point_changed();
        return;
    }
    emit execution_point_changed();
    QPointer<c_debug_session> session = m_current;
    const int frame = session->current_frame();
    // Arguments and locals (not registers or globals) are collected one scope after another.
    QList<int> references;
    for (const QPair<QString, int>& scope : session->scopes())
    {
        if (!scope.first.contains(QLatin1String("Register")) && !scope.first.contains(QLatin1String("Global")))
        {
            references << scope.second;
        }
    }
    auto collected = std::make_shared<QList<debug_variable_t>>();
    auto fetch = std::make_shared<std::function<void(int)>>();
    const std::function<void(const QList<debug_variable_t>&)> apply =
        [this, session, frame, file, line](const QList<debug_variable_t>& vars)
    {
        if (!session || session != m_current || session->current_frame() != frame)
        {
            return;
        }
        QFile source(file);
        if (!source.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            return;
        }
        const QStringList lines = QTextStream(&source).readAll().split(QLatin1Char('\n'));
        // Walk up from the execution line to the start of the function (a line starting in column 0
        // with something that is not a brace or a preprocessor line), like the reference limits
        // values to the visible scope.
        int first = line;
        while (first > 1)
        {
            const QString text = lines.value(first - 2);
            if (!text.isEmpty() && !text.at(0).isSpace() && text.at(0) != QLatin1Char('{') &&
                text.at(0) != QLatin1Char('}') && text.at(0) != QLatin1Char('#'))
            {
                --first;
                break;
            }
            --first;
        }
        QMap<int, QStringList> parts;
        for (const debug_variable_t& v : vars)
        {
            const QRegularExpression word(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(v.name)));
            for (int l = first; l <= line; ++l)
            {
                if (word.match(lines.value(l - 1)).hasMatch())
                {
                    const QString value = v.value.isEmpty() ? QStringLiteral("{...}") : v.value;
                    parts[l] << v.name + QStringLiteral(": ") + value.left(80);
                    break;
                }
            }
        }
        m_inline_file = file;
        for (auto it = parts.begin(); it != parts.end(); ++it)
        {
            m_inline.insert(it.key(), it.value().join(QStringLiteral("   ")));
        }
        emit execution_point_changed();
    };
    *fetch = [session, references, collected, fetch, apply](int index)
    {
        if (!session)
        {
            return;
        }
        if (index >= references.size())
        {
            apply(*collected);
            *fetch = nullptr; // Breaks the self-reference.
            return;
        }
        session->variables(references[index],
                           [collected, fetch, index](const QList<debug_variable_t>& vars)
                           {
                               *collected += vars;
                               if (*fetch)
                               {
                                   (*fetch)(index + 1);
                               }
                           });
    };
    (*fetch)(0);
}

} // namespace ts_ide
