/**
 * @file cmake/cmake_service.cpp
 * @brief Implementation of c_cmake_service.
 */
#include "cmake/cmake_service.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>

namespace ts_ide
{

c_cmake_service::c_cmake_service(c_run_service* runner, QObject* parent) : QObject(parent), m_runner(runner) {}

void c_cmake_service::set_root(const QString& root)
{
    stop();
    m_root = root;
    m_output.clear();
    m_failed.clear();
    m_toolchains = c_toolchains::load();
    m_project = cmake_project_t::load(root);
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    const QString key = QStringLiteral("cmake_root/") + QString(root).replace(QLatin1Char('/'), QLatin1Char('|'));
    m_source = root.isEmpty() ? QString() : store.value(key).toString();
    m_unloaded = false;
    emit profiles_changed();
    if (is_cmake_project())
    {
        // Configure the enabled profiles that were never configured, else just read the existing File API reply.
        QStringList pending;
        for (const cmake_profile_t* p : m_project.enabled())
        {
            if (!QFileInfo::exists(p->build_path(m_root) + QStringLiteral("/CMakeCache.txt")) ||
                targets(p->name).empty())
            {
                pending << p->name;
            }
        }
        // The active profile first so its targets are available as early as possible.
        const QString active = current_profile_name();
        if (pending.removeOne(active))
        {
            pending.prepend(active);
        }
        if (pending.isEmpty())
        {
            emit targets_changed();
        }
        else
        {
            configure_profiles(pending);
        }
    }
}

bool c_cmake_service::is_cmake_project() const
{
    return !m_root.isEmpty() && !m_unloaded && QFileInfo::exists(source_directory() + QStringLiteral("/CMakeLists.txt"));
}

QString c_cmake_service::source_directory() const
{
    return m_source.isEmpty() ? m_root : m_source;
}

const cmake_project_t& c_cmake_service::project() const
{
    return m_project;
}

const std::vector<toolchain_t>& c_cmake_service::toolchains() const
{
    return m_toolchains;
}

const cmake_profile_t* c_cmake_service::current_profile() const
{
    return m_project.active();
}

QString c_cmake_service::current_profile_name() const
{
    const cmake_profile_t* p = current_profile();
    return p ? p->name : QString();
}

const cmake_profile_t* c_cmake_service::profile(const QString& name) const
{
    if (name.isEmpty())
    {
        return current_profile();
    }
    for (const cmake_profile_t& p : m_project.profiles)
    {
        if (p.name == name)
        {
            return &p;
        }
    }
    return nullptr;
}

toolchain_t c_cmake_service::toolchain_for(const cmake_profile_t& p) const
{
    const toolchain_t* t = c_toolchains::find(m_toolchains, p.toolchain);
    return t ? *t : toolchain_t {};
}

std::vector<cmake_target_t> c_cmake_service::targets(const QString& name) const
{
    const cmake_profile_t* p = profile(name);
    return p ? c_cmake::targets(p->build_path(m_root)) : std::vector<cmake_target_t>();
}

cmake_target_t c_cmake_service::target(const QString& name) const
{
    for (const cmake_target_t& t : targets())
    {
        if (t.name == name)
        {
            return t;
        }
    }
    return {};
}

QString c_cmake_service::current_target() const
{
    return m_target;
}

void c_cmake_service::set_current_target(const QString& name)
{
    m_target = name;
}

QList<process_step_t> c_cmake_service::build_steps(const QString& target_name, bool clean_first) const
{
    QList<process_step_t> steps;
    const cmake_profile_t* p = current_profile();
    if (!p)
    {
        return steps;
    }
    const toolchain_t tc = toolchain_for(*p);
    const QString cmake = c_toolchains::cmake_program(tc);
    const QProcessEnvironment env = c_cmake::environment(*p, tc);
    const QString build_dir = p->build_path(m_root);
    if (!QFileInfo::exists(build_dir + QStringLiteral("/CMakeCache.txt")))
    {
        c_cmake::write_file_api_query(build_dir);
        process_step_t configure;
        configure.program = cmake;
        configure.arguments = c_cmake::configure_arguments(*p, tc, source_directory());
        configure.environment = env;
        configure.directory = m_root;
        configure.label = QFileInfo(cmake).fileName() + QLatin1Char(' ') + configure.arguments.join(QLatin1Char(' '));
        steps << configure;
    }
    process_step_t build;
    build.program = cmake;
    build.arguments = c_cmake::build_arguments(*p, m_root, target_name);
    if (clean_first)
    {
        build.arguments.insert(2, QStringLiteral("--clean-first"));
    }
    build.environment = env;
    build.directory = m_root;
    build.label = QFileInfo(cmake).fileName() + QLatin1Char(' ') + build.arguments.join(QLatin1Char(' '));
    steps << build;
    return steps;
}

bool c_cmake_service::is_configuring() const
{
    return m_process != nullptr;
}

QString c_cmake_service::output(const QString& name) const
{
    return m_output.value(name);
}

bool c_cmake_service::failed(const QString& name) const
{
    return m_failed.value(name, false);
}

void c_cmake_service::file_saved(const QString& path)
{
    if (!m_project.reload_on_edit || !is_cmake_project())
    {
        return;
    }
    const QString name = QFileInfo(path).fileName();
    if (name == QLatin1String("CMakeLists.txt") || name.endsWith(QLatin1String(".cmake")) ||
        name == QLatin1String("CMakePresets.json"))
    {
        reload_project();
    }
}

void c_cmake_service::reload_settings()
{
    const QString before = current_profile_name();
    m_toolchains = c_toolchains::load();
    m_project = cmake_project_t::load(m_root);
    emit profiles_changed();
    if (is_cmake_project() && current_profile_name() != before)
    {
        reload_project();
    }
    else if (is_cmake_project())
    {
        // Profile options may have changed: reconfigure like the reference does after Apply.
        reload_project();
    }
}

void c_cmake_service::set_current_profile(const QString& name)
{
    if (name == current_profile_name())
    {
        return;
    }
    m_project.selected = name;
    m_project.save(m_root);
    emit profiles_changed();
    const cmake_profile_t* p = current_profile();
    if (p && is_cmake_project())
    {
        if (targets(p->name).empty() && m_configuring != p->name)
        {
            // Do not interrupt a running reload of another profile: queue this one next.
            m_queue.removeAll(p->name);
            m_queue.prepend(p->name);
            configure_next();
        }
        else
        {
            emit targets_changed();
        }
    }
}

void c_cmake_service::reload_project()
{
    m_unloaded = false;
    if (!is_cmake_project())
    {
        emit notification(tr("CMakeLists.txt not found in %1").arg(source_directory()), true);
        return;
    }
    // The reference reloads every enabled profile, the active one first.
    QStringList names;
    const QString active = current_profile_name();
    if (!active.isEmpty())
    {
        names << active;
    }
    for (const cmake_profile_t* p : m_project.enabled())
    {
        if (p->name != active)
        {
            names << p->name;
        }
    }
    configure_profiles(names);
}

void c_cmake_service::configure_profiles(const QStringList& names)
{
    stop();
    m_queue = names;
    configure_next();
}

void c_cmake_service::configure_next()
{
    while (!m_queue.isEmpty() && !m_process)
    {
        const QString name = m_queue.takeFirst();
        if (profile(name))
        {
            configure(name);
        }
    }
}

void c_cmake_service::configure(const QString& profile_name)
{
    stop_process();
    const cmake_profile_t* p = profile(profile_name);
    if (!p)
    {
        return;
    }
    const toolchain_t tc = toolchain_for(*p);
    const QString build_dir = p->build_path(m_root);
    QDir().mkpath(build_dir);
    c_cmake::write_file_api_query(build_dir);

    m_configuring = p->name;
    m_output[p->name].clear();
    emit output_cleared(p->name);
    emit configure_started(p->name);

    const QString cmake = c_toolchains::cmake_program(tc);
    const QStringList args = c_cmake::configure_arguments(*p, tc, source_directory());
    auto append = [this](const QString& name, const QString& text, bool error)
    {
        m_output[name] += text;
        emit configure_output(name, text, error);
    };
    QStringList shown = args;
    for (QString& a : shown)
    {
        if (a.contains(QLatin1Char(' ')))
        {
            a = QLatin1Char('"') + a + QLatin1Char('"');
        }
    }
    append(p->name, QDir::toNativeSeparators(cmake) + QLatin1Char(' ') + shown.join(QLatin1Char(' ')) +
                        QLatin1Char('\n'),
           false);

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(build_dir);
    m_process->setProcessEnvironment(c_cmake::environment(*p, tc));
    QProcess* process = m_process;
    const QString name = p->name;
    connect(process, &QProcess::readyReadStandardOutput, this,
            [append, process, name]() { append(name, QString::fromLocal8Bit(process->readAllStandardOutput()), false); });
    connect(process, &QProcess::readyReadStandardError, this,
            [append, process, name]() { append(name, QString::fromLocal8Bit(process->readAllStandardError()), true); });
    connect(process, &QProcess::finished, this,
            [this, process, name, append](int code, QProcess::ExitStatus status)
            {
                const bool ok = status == QProcess::NormalExit && code == 0;
                append(name, ok ? QStringLiteral("\n[Finished]\n") : QStringLiteral("\n[Failed to reload]\n"), !ok);
                if (m_process == process)
                {
                    m_process = nullptr;
                    m_configuring.clear();
                }
                process->deleteLater();
                m_failed[name] = !ok;
                emit configure_finished(name, ok);
                emit targets_changed();
                configure_next();
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, name, append, cmake](QProcess::ProcessError error)
            {
                if (error != QProcess::FailedToStart)
                {
                    return;
                }
                append(name, tr("Cannot start CMake: %1\n").arg(cmake), true);
                if (m_process == process)
                {
                    m_process = nullptr;
                    m_configuring.clear();
                }
                process->deleteLater();
                m_failed[name] = true;
                emit configure_finished(name, false);
                configure_next();
            });
    process->start(cmake, args);
}

void c_cmake_service::stop()
{
    m_queue.clear();
    stop_process();
}

void c_cmake_service::stop_process()
{
    if (!m_process)
    {
        return;
    }
    QProcess* process = m_process;
    m_process = nullptr;
    process->disconnect(this);
    process->kill();
    process->waitForFinished(1000);
    process->deleteLater();
    if (!m_configuring.isEmpty())
    {
        m_output[m_configuring] += tr("\n[Reloading canceled]\n");
        emit configure_output(m_configuring, tr("\n[Reloading canceled]\n"), true);
        m_failed[m_configuring] = true;
        emit configure_finished(m_configuring, false);
    }
    m_configuring.clear();
}

void c_cmake_service::reset_cache_and_reload()
{
    stop();
    if (const cmake_profile_t* p = current_profile())
    {
        const QString dir = p->build_path(m_root);
        QFile::remove(dir + QStringLiteral("/CMakeCache.txt"));
        QDir(dir + QStringLiteral("/CMakeFiles")).removeRecursively();
    }
    reload_project();
}

void c_cmake_service::clean_build_dirs_and_reload()
{
    stop();
    for (const cmake_profile_t& p : m_project.profiles)
    {
        const QString dir = p.build_path(m_root);
        // Safety: only delete directories inside the project.
        if (dir.startsWith(m_root + QLatin1Char('/')) && dir != m_root)
        {
            QDir(dir).removeRecursively();
        }
    }
    reload_project();
}

void c_cmake_service::unload_project()
{
    stop();
    m_unloaded = true;
    emit profiles_changed();
    emit targets_changed();
    emit notification(tr("CMake project unloaded. Use Tools | CMake | Reload CMake Project to load it again."), false);
}

void c_cmake_service::change_project_root(const QString& directory)
{
    m_source = QDir(directory).absolutePath() == QDir(m_root).absolutePath() ? QString() : directory;
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.setValue(QStringLiteral("cmake_root/") + QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|')), m_source);
    reload_project();
}

void c_cmake_service::run_build(const QString& title, const QString& target_name, bool clean_first,
                                const QStringList& extra)
{
    if (!is_cmake_project() || !m_runner)
    {
        emit notification(tr("No CMake project loaded"), true);
        return;
    }
    QList<process_step_t> steps = build_steps(target_name, clean_first);
    if (steps.isEmpty())
    {
        emit notification(tr("No enabled CMake profile"), true);
        return;
    }
    if (!extra.isEmpty())
    {
        steps.last().arguments = extra;
        steps.last().label = QFileInfo(steps.last().program).fileName() + QLatin1Char(' ') + extra.join(QLatin1Char(' '));
    }
    m_runner->execute_steps(title, steps, m_root);
}

void c_cmake_service::build_project()
{
    run_build(tr("Build"), QString(), false);
}

void c_cmake_service::build_target(const QString& name)
{
    run_build(tr("Build"), name, false);
}

void c_cmake_service::rebuild_project()
{
    run_build(tr("Build"), QString(), true);
}

void c_cmake_service::rebuild_target(const QString& name)
{
    run_build(tr("Build"), name, true);
}

void c_cmake_service::clean()
{
    run_build(tr("Build"), QStringLiteral("clean"), false);
}

void c_cmake_service::install()
{
    const cmake_profile_t* p = current_profile();
    if (!p)
    {
        return;
    }
    run_build(tr("Build"), QStringLiteral("install"), false);
}

void c_cmake_service::disable_profile(const QString& name)
{
    set_profile_enabled(name, false);
}

void c_cmake_service::set_profile_enabled(const QString& name, bool enabled)
{
    bool changed = false;
    for (cmake_profile_t& p : m_project.profiles)
    {
        if (p.name == name && p.enabled != enabled)
        {
            p.enabled = enabled;
            changed = true;
        }
    }
    if (!changed)
    {
        return;
    }
    m_project.save(m_root);
    emit profiles_changed();
    // The reference loads a newly enabled profile right away.
    if (enabled && is_cmake_project() && targets(name).empty() && m_configuring != name)
    {
        m_queue.removeAll(name);
        m_queue.append(name);
        configure_next();
    }
}

} // namespace ts_ide
