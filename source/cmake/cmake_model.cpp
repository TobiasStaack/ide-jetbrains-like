/**
 * @file cmake/cmake_model.cpp
 * @brief Implementation of the CMake project model.
 */
#include "cmake/cmake_model.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

namespace ts_ide
{

namespace
{

QHash<QString, QString>& version_cache()
{
    static QHash<QString, QString> cache;
    return cache;
}

QHash<QString, QProcessEnvironment>& environment_cache()
{
    static QHash<QString, QProcessEnvironment> cache;
    return cache;
}

QString exe(const QString& name)
{
#ifdef _WIN32
    return name + QStringLiteral(".exe");
#else
    return name;
#endif
}

QString existing(const QStringList& candidates)
{
    for (const QString& path : candidates)
    {
        if (!path.isEmpty() && QFileInfo(path).isFile())
        {
            return QDir::cleanPath(path);
        }
    }
    return {};
}

/** @brief Runs a program and returns its stdout (empty on failure). */
QString run_capture(const QString& program, const QStringList& arguments, int timeout_ms = 5000)
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(timeout_ms))
    {
        process.kill();
        return {};
    }
    return QString::fromLocal8Bit(process.readAllStandardOutput() + process.readAllStandardError());
}

/** @brief the reference IDE's own bundled tools (when reference IDE is installed), used like the reference IDE's
 * "Bundled" entries. */
QString bundled_tools_directory()
{
#ifdef _WIN32
    const QStringList roots = { qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs/CLion"),
                                qEnvironmentVariable("ProgramFiles") + QStringLiteral("/JetBrains/CLion") };
    for (const QString& root : roots)
    {
        if (QFileInfo::exists(root + QStringLiteral("/bin")))
        {
            return root;
        }
    }
    QDir vendor(qEnvironmentVariable("ProgramFiles") + QStringLiteral("/JetBrains"));
    const QStringList entries = vendor.entryList({ QStringLiteral("CLion*") }, QDir::Dirs, QDir::Name);
    if (!entries.isEmpty())
    {
        return vendor.filePath(entries.last());
    }
#endif
    return {};
}

QString vs_cmake_dir(const QString& vs)
{
    return vs + QStringLiteral("/Common7/IDE/CommonExtensions/Microsoft/CMake");
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// toolchain_t

QString toolchain_t::kind_name(e_toolchain_kind kind)
{
    switch (kind)
    {
    case e_toolchain_kind::mingw:
        return QStringLiteral("MinGW");
    case e_toolchain_kind::cygwin:
        return QStringLiteral("Cygwin");
    case e_toolchain_kind::visual_studio:
        return QStringLiteral("Visual Studio");
    case e_toolchain_kind::wsl:
        return QStringLiteral("WSL");
    case e_toolchain_kind::system:
        return QStringLiteral("System");
    case e_toolchain_kind::remote_host:
        return QStringLiteral("Remote Host");
    case e_toolchain_kind::docker:
        return QStringLiteral("Docker");
    }
    return {};
}

QString toolchain_t::kind_id(e_toolchain_kind kind)
{
    switch (kind)
    {
    case e_toolchain_kind::mingw:
        return QStringLiteral("mingw");
    case e_toolchain_kind::cygwin:
        return QStringLiteral("cygwin");
    case e_toolchain_kind::visual_studio:
        return QStringLiteral("visual_studio");
    case e_toolchain_kind::wsl:
        return QStringLiteral("wsl");
    case e_toolchain_kind::system:
        return QStringLiteral("system");
    case e_toolchain_kind::remote_host:
        return QStringLiteral("remote_host");
    case e_toolchain_kind::docker:
        return QStringLiteral("docker");
    }
    return {};
}

e_toolchain_kind toolchain_t::kind_from_id(const QString& id)
{
    for (e_toolchain_kind kind : all_kinds())
    {
        if (kind_id(kind) == id)
        {
            return kind;
        }
    }
    return e_toolchain_kind::system;
}

QString toolchain_t::kind_icon(e_toolchain_kind kind)
{
    switch (kind)
    {
    case e_toolchain_kind::visual_studio:
        return QStringLiteral("ft_cpp");
    case e_toolchain_kind::wsl:
    case e_toolchain_kind::system:
        return QStringLiteral("ft_shell");
    default:
        return QStringLiteral("ft_cpp");
    }
}

bool toolchain_t::kind_supported(e_toolchain_kind kind)
{
    return kind != e_toolchain_kind::remote_host && kind != e_toolchain_kind::docker;
}

std::vector<e_toolchain_kind> toolchain_t::all_kinds()
{
#ifdef _WIN32
    return { e_toolchain_kind::mingw, e_toolchain_kind::cygwin, e_toolchain_kind::visual_studio,
             e_toolchain_kind::wsl,   e_toolchain_kind::system, e_toolchain_kind::remote_host,
             e_toolchain_kind::docker };
#else
    return { e_toolchain_kind::system, e_toolchain_kind::remote_host, e_toolchain_kind::docker };
#endif
}

// ---------------------------------------------------------------------------------------------------------------
// c_toolchains

static QJsonObject to_json(const toolchain_t& t)
{
    return QJsonObject { { "name", t.name },
                         { "kind", toolchain_t::kind_id(t.kind) },
                         { "toolset", t.toolset },
                         { "architecture", t.architecture },
                         { "platform", t.platform },
                         { "sdk_version", t.sdk_version },
                         { "cmake", t.cmake },
                         { "build_tool", t.build_tool },
                         { "c_compiler", t.c_compiler },
                         { "cxx_compiler", t.cxx_compiler },
                         { "debugger", t.debugger },
                         { "environment_file", t.environment_file } };
}

static toolchain_t toolchain_from_json(const QJsonObject& o)
{
    toolchain_t t;
    t.name = o.value("name").toString();
    t.kind = toolchain_t::kind_from_id(o.value("kind").toString());
    t.toolset = o.value("toolset").toString();
    t.architecture = o.value("architecture").toString(QStringLiteral("amd64"));
    t.platform = o.value("platform").toString();
    t.sdk_version = o.value("sdk_version").toString();
    t.cmake = o.value("cmake").toString();
    t.build_tool = o.value("build_tool").toString();
    t.c_compiler = o.value("c_compiler").toString();
    t.cxx_compiler = o.value("cxx_compiler").toString();
    t.debugger = o.value("debugger").toString();
    t.environment_file = o.value("environment_file").toString();
    return t;
}

std::vector<toolchain_t> c_toolchains::load()
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    const QByteArray json = store.value(QStringLiteral("toolchains/list")).toByteArray();
    std::vector<toolchain_t> list;
    if (!json.isEmpty())
    {
        for (const QJsonValue& v : QJsonDocument::fromJson(json).array())
        {
            list.push_back(toolchain_from_json(v.toObject()));
        }
        return list;
    }
    list = detect();
    save(list);
    return list;
}

void c_toolchains::save(const std::vector<toolchain_t>& toolchains)
{
    QJsonArray array;
    for (const toolchain_t& t : toolchains)
    {
        array.append(to_json(t));
    }
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.setValue(QStringLiteral("toolchains/list"), QJsonDocument(array).toJson(QJsonDocument::Compact));
    clear_cache();
}

QStringList c_toolchains::visual_studio_installations()
{
    QStringList result;
#ifdef _WIN32
    const QString vswhere = existing(
        { qEnvironmentVariable("ProgramFiles(x86)") + QStringLiteral("/Microsoft Visual Studio/Installer/vswhere.exe"),
          qEnvironmentVariable("ProgramFiles") + QStringLiteral("/Microsoft Visual Studio/Installer/vswhere.exe") });
    if (!vswhere.isEmpty())
    {
        const QString out =
            run_capture(vswhere, { QStringLiteral("-all"), QStringLiteral("-prerelease"), QStringLiteral("-products"),
                                   QStringLiteral("*"), QStringLiteral("-requires"),
                                   QStringLiteral("Microsoft.VisualStudio.Component.VC.Tools.x86.x64"),
                                   QStringLiteral("-property"), QStringLiteral("installationPath") });
        for (const QString& line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        {
            const QString path = QDir::fromNativeSeparators(line.trimmed());
            if (QFileInfo::exists(path + QStringLiteral("/VC/Auxiliary/Build/vcvarsall.bat")))
            {
                result << path;
            }
        }
    }
#endif
    return result;
}

static QString find_mingw()
{
#ifdef _WIN32
    const QString gxx = QStandardPaths::findExecutable(QStringLiteral("g++"));
    QStringList candidates;
    if (!gxx.isEmpty())
    {
        candidates << QFileInfo(gxx).dir().absolutePath() + QStringLiteral("/..");
    }
    const QString bundled = bundled_tools_directory();
    if (!bundled.isEmpty())
    {
        candidates << bundled + QStringLiteral("/bin/mingw");
    }
    candidates << QStringLiteral("C:/msys64/ucrt64") << QStringLiteral("C:/msys64/mingw64")
               << QStringLiteral("C:/mingw64") << QStringLiteral("C:/MinGW");
    for (const QString& dir : candidates)
    {
        if (QFileInfo::exists(dir + QStringLiteral("/bin/g++.exe")))
        {
            return QDir::cleanPath(dir);
        }
    }
#endif
    return {};
}

toolchain_t c_toolchains::create(e_toolchain_kind kind)
{
    toolchain_t t;
    t.kind = kind;
    t.name = toolchain_t::kind_name(kind);
    switch (kind)
    {
    case e_toolchain_kind::visual_studio:
    {
        const QStringList vs = visual_studio_installations();
        t.toolset = vs.isEmpty() ? QString() : vs.last();
        break;
    }
    case e_toolchain_kind::mingw:
        t.toolset = find_mingw();
        break;
    case e_toolchain_kind::cygwin:
        t.toolset = QFileInfo::exists(QStringLiteral("C:/cygwin64")) ? QStringLiteral("C:/cygwin64") : QString();
        break;
    case e_toolchain_kind::wsl:
        t.toolset = QStringLiteral("Ubuntu");
        break;
    default:
        break;
    }
    return t;
}

std::vector<toolchain_t> c_toolchains::detect()
{
    std::vector<toolchain_t> list;
#ifdef _WIN32
    // the reference IDE's order: MinGW is the default when available, then Visual Studio.
    if (!find_mingw().isEmpty())
    {
        list.push_back(create(e_toolchain_kind::mingw));
    }
    if (!visual_studio_installations().isEmpty())
    {
        list.push_back(create(e_toolchain_kind::visual_studio));
    }
    if (list.empty())
    {
        list.push_back(create(e_toolchain_kind::system));
    }
#else
    list.push_back(create(e_toolchain_kind::system));
    list.back().name = QStringLiteral("Default");
#endif
    return list;
}

const toolchain_t* c_toolchains::find(const std::vector<toolchain_t>& toolchains, const QString& name)
{
    for (const toolchain_t& t : toolchains)
    {
        if (!name.isEmpty() && t.name == name)
        {
            return &t;
        }
    }
    return toolchains.empty() ? nullptr : &toolchains.front();
}

QString c_toolchains::cmake_program(const toolchain_t& t)
{
    if (!t.cmake.isEmpty() && t.cmake != QLatin1String("Bundled"))
    {
        return t.cmake;
    }
    QStringList candidates;
    const QString bundled = bundled_tools_directory();
    if (t.kind == e_toolchain_kind::visual_studio && !t.toolset.isEmpty())
    {
        candidates << vs_cmake_dir(t.toolset) + QStringLiteral("/CMake/bin/cmake.exe");
    }
    if (!bundled.isEmpty())
    {
        candidates << bundled + QStringLiteral("/bin/cmake/win/x64/bin/cmake.exe");
    }
    candidates << QStandardPaths::findExecutable(QStringLiteral("cmake"));
#ifdef _WIN32
    candidates << qEnvironmentVariable("ProgramFiles") + QStringLiteral("/CMake/bin/cmake.exe");
#endif
    const QString found = existing(candidates);
    return found.isEmpty() ? QStringLiteral("cmake") : found;
}

QString c_toolchains::build_tool(const toolchain_t& t)
{
    if (!t.build_tool.isEmpty())
    {
        return t.build_tool;
    }
    QStringList candidates;
    if (t.kind == e_toolchain_kind::visual_studio && !t.toolset.isEmpty())
    {
        candidates << vs_cmake_dir(t.toolset) + QStringLiteral("/Ninja/ninja.exe");
    }
    const QString bundled = bundled_tools_directory();
    if (!bundled.isEmpty())
    {
        candidates << bundled + QStringLiteral("/bin/ninja/win/x64/ninja.exe");
    }
    candidates << QStandardPaths::findExecutable(QStringLiteral("ninja"));
    if (t.kind == e_toolchain_kind::mingw && !t.toolset.isEmpty())
    {
        candidates << t.toolset + QStringLiteral("/bin/mingw32-make.exe");
    }
    if (t.kind == e_toolchain_kind::cygwin && !t.toolset.isEmpty())
    {
        candidates << t.toolset + QStringLiteral("/bin/make.exe");
    }
    candidates << QStandardPaths::findExecutable(QStringLiteral("make"));
    return existing(candidates);
}

QString c_toolchains::c_compiler(const toolchain_t& t)
{
    if (!t.c_compiler.isEmpty())
    {
        return t.c_compiler;
    }
    switch (t.kind)
    {
    case e_toolchain_kind::visual_studio:
        return QStringLiteral("cl.exe");
    case e_toolchain_kind::mingw:
    case e_toolchain_kind::cygwin:
        return existing({ t.toolset + QStringLiteral("/bin/gcc.exe") });
    default:
        return existing({ QStandardPaths::findExecutable(QStringLiteral("cc")),
                          QStandardPaths::findExecutable(QStringLiteral("gcc")),
                          QStandardPaths::findExecutable(QStringLiteral("clang")) });
    }
}

QString c_toolchains::cxx_compiler(const toolchain_t& t)
{
    if (!t.cxx_compiler.isEmpty())
    {
        return t.cxx_compiler;
    }
    switch (t.kind)
    {
    case e_toolchain_kind::visual_studio:
        return QStringLiteral("cl.exe");
    case e_toolchain_kind::mingw:
    case e_toolchain_kind::cygwin:
        return existing({ t.toolset + QStringLiteral("/bin/g++.exe") });
    default:
        return existing({ QStandardPaths::findExecutable(QStringLiteral("c++")),
                          QStandardPaths::findExecutable(QStringLiteral("g++")),
                          QStandardPaths::findExecutable(QStringLiteral("clang++")) });
    }
}

QString c_toolchains::debugger_name(const toolchain_t& t)
{
    if (!t.debugger.isEmpty())
    {
        return t.debugger;
    }
    return t.kind == e_toolchain_kind::visual_studio ? QStringLiteral("Bundled LLDB") : QStringLiteral("Bundled GDB");
}

QString c_toolchains::debugger_program(const toolchain_t& t)
{
    const QString name = debugger_name(t);
    if (name == QLatin1String("Bundled GDB"))
    {
        return QStandardPaths::findExecutable(QStringLiteral("gdb"));
    }
    if (name == QLatin1String("Bundled LLDB"))
    {
        return QStandardPaths::findExecutable(QStringLiteral("lldb"));
    }
    return QFileInfo(name).isAbsolute() ? existing({ name }) : QStandardPaths::findExecutable(name);
}

QString c_toolchains::tool_version(const QString& program)
{
    if (program.isEmpty())
    {
        return {};
    }
    auto it = version_cache().find(program);
    if (it != version_cache().end())
    {
        return *it;
    }
    static const QRegularExpression number(QStringLiteral(R"((\d+\.\d+(?:\.\d+)?))"));
    const QString out = run_capture(program, { QStringLiteral("--version") });
    const QString version = number.match(out).captured(1);
    version_cache().insert(program, version);
    return version;
}

QString c_toolchains::toolset_version(const toolchain_t& t)
{
    if (t.toolset.isEmpty())
    {
        return {};
    }
    if (t.kind == e_toolchain_kind::visual_studio)
    {
        // "...\Microsoft Visual Studio\18\Community" -> 18.0
        static const QRegularExpression major(QStringLiteral(R"([/\\](\d{2,4})[/\\])"));
        const QString m = major.match(t.toolset).captured(1);
        if (m.size() == 4)
        {
            static const QHash<QString, QString> years = { { "2017", "15.0" }, { "2019", "16.0" }, { "2022", "17.0" } };
            return years.value(m, m);
        }
        return m.isEmpty() ? QString() : m + QStringLiteral(".0");
    }
    if (t.kind == e_toolchain_kind::mingw || t.kind == e_toolchain_kind::cygwin)
    {
        const QString gxx = cxx_compiler(t);
        const QString v = tool_version(gxx);
        const bool w64 =
            t.kind == e_toolchain_kind::mingw && QFileInfo::exists(t.toolset + QStringLiteral("/x86_64-w64-mingw32"));
        return v.isEmpty() ? QString() : v.section(QLatin1Char('.'), 0, 1) + (w64 ? QStringLiteral(" w64") : QString());
    }
    return {};
}

QProcessEnvironment c_toolchains::environment(const toolchain_t& t)
{
    const QString key = toolchain_t::kind_id(t.kind) + QLatin1Char('|') + t.toolset + QLatin1Char('|') +
                        t.architecture + QLatin1Char('|') + t.platform + QLatin1Char('|') + t.sdk_version +
                        QLatin1Char('|') + t.environment_file;
    auto it = environment_cache().find(key);
    if (it != environment_cache().end())
    {
        return *it;
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifdef _WIN32
    auto capture_cmd = [&env](const QString& script)
    {
        QProcess process;
        process.setProgram(QStringLiteral("cmd.exe"));
        process.setNativeArguments(QStringLiteral("/d /s /c \"%1 >nul 2>&1 && set\"").arg(script));
        process.start();
        if (!process.waitForFinished(60000))
        {
            process.kill();
            return;
        }
        const QString out = QString::fromLocal8Bit(process.readAllStandardOutput());
        if (process.exitCode() != 0)
        {
            return;
        }
        QProcessEnvironment captured;
        for (const QString& line : out.split(QStringLiteral("\r\n"), Qt::SkipEmptyParts))
        {
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq > 0)
            {
                captured.insert(line.left(eq), line.mid(eq + 1));
            }
        }
        if (!captured.isEmpty())
        {
            env = captured;
        }
    };
    if (t.kind == e_toolchain_kind::visual_studio && !t.toolset.isEmpty())
    {
        QString args = t.architecture.isEmpty() ? QStringLiteral("amd64") : t.architecture;
        if (!t.platform.isEmpty())
        {
            args += QLatin1Char(' ') + t.platform;
        }
        if (!t.sdk_version.isEmpty())
        {
            args += QLatin1Char(' ') + t.sdk_version;
        }
        capture_cmd(
            QStringLiteral("call \"%1\" %2")
                .arg(QDir::toNativeSeparators(t.toolset + QStringLiteral("/VC/Auxiliary/Build/vcvarsall.bat")), args));
    }
    else if ((t.kind == e_toolchain_kind::mingw || t.kind == e_toolchain_kind::cygwin) && !t.toolset.isEmpty())
    {
        env.insert(QStringLiteral("PATH"), QDir::toNativeSeparators(t.toolset + QStringLiteral("/bin")) +
                                               QLatin1Char(';') + env.value(QStringLiteral("PATH")));
    }
    if (!t.environment_file.isEmpty())
    {
        capture_cmd(QStringLiteral("call \"%1\"").arg(QDir::toNativeSeparators(t.environment_file)));
    }
#else
    if (!t.environment_file.isEmpty())
    {
        QProcess process;
        process.start(QStringLiteral("bash"),
                      { QStringLiteral("-c"), QStringLiteral(". \"$1\" >/dev/null 2>&1; env -0"),
                        QStringLiteral("bash"), t.environment_file });
        if (process.waitForFinished(30000) && process.exitCode() == 0)
        {
            QProcessEnvironment captured;
            for (const QByteArray& entry : process.readAllStandardOutput().split('\0'))
            {
                const int eq = entry.indexOf('=');
                if (eq > 0)
                {
                    captured.insert(QString::fromLocal8Bit(entry.left(eq)), QString::fromLocal8Bit(entry.mid(eq + 1)));
                }
            }
            if (!captured.isEmpty())
            {
                env = captured;
            }
        }
    }
#endif
    environment_cache().insert(key, env);
    return env;
}

void c_toolchains::clear_cache()
{
    environment_cache().clear();
    version_cache().clear();
}

// ---------------------------------------------------------------------------------------------------------------
// cmake_profile_t / cmake_project_t

QString cmake_profile_t::default_build_directory(const QString& name)
{
    // As the reference: drop brackets and file-name-unsafe characters, whitespace becomes '-', lower case.
    QString n = name.trimmed().toLower();
    n.remove(QRegularExpression(QStringLiteral("[()\\[\\]{}<>:\"/\\\\|?*]")));
    n.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral("-"));
    return QStringLiteral("cmake-build-") + (n.isEmpty() ? QStringLiteral("default") : n);
}

QString cmake_profile_t::default_build_options()
{
    return QStringLiteral("-j %1").arg(qMax(1, QThread::idealThreadCount()));
}

QString cmake_profile_t::build_path(const QString& project_root) const
{
    QString dir = build_directory.trimmed().isEmpty() ? default_build_directory(name) : build_directory.trimmed();
    // The reference macros of the build directory field.
    dir.replace(QStringLiteral("$PROJECT_DIR$"), project_root);
    dir.replace(QStringLiteral("$PROJECT_NAME$"), QFileInfo(project_root).fileName());
    dir.replace(QStringLiteral("$USER_HOME$"), QDir::homePath());
    return QDir::cleanPath(QDir(project_root).absoluteFilePath(dir));
}

static QJsonObject to_json(const cmake_profile_t& p)
{
    return QJsonObject { { "enabled", p.enabled },
                         { "name", p.name },
                         { "build_type", p.build_type },
                         { "toolchain", p.toolchain },
                         { "generator", p.generator },
                         { "options", p.options },
                         { "build_directory", p.build_directory },
                         { "build_options", p.build_options },
                         { "environment", p.environment } };
}

static cmake_profile_t profile_from_json(const QJsonObject& o, bool shared)
{
    cmake_profile_t p;
    p.enabled = o.value("enabled").toBool(true);
    p.name = o.value("name").toString(QStringLiteral("Debug"));
    p.shared = shared;
    p.build_type = o.value("build_type").toString(QStringLiteral("Debug"));
    p.toolchain = o.value("toolchain").toString();
    p.generator = o.value("generator").toString();
    p.options = o.value("options").toString();
    p.build_directory = o.value("build_directory").toString();
    p.build_options = o.value("build_options").toString();
    p.environment = o.value("environment").toString();
    return p;
}

static QJsonObject read_json(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

static void write_json(const QString& path, const QJsonObject& object)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly))
    {
        file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
        file.commit();
    }
}

cmake_project_t cmake_project_t::load(const QString& project_root)
{
    cmake_project_t project;
    if (project_root.isEmpty())
    {
        project.profiles.push_back({});
        return project;
    }
    const QJsonObject shared = read_json(project_root + QStringLiteral("/.tside/cmake.json"));
    const QJsonObject local = read_json(project_root + QStringLiteral("/.tside/workspace_cmake.json"));
    // Order is kept in the workspace file ("order"); shared profiles not listed there go first.
    QMap<QString, cmake_profile_t> by_name;
    QStringList order;
    for (const QJsonValue& v : shared.value("profiles").toArray())
    {
        cmake_profile_t p = profile_from_json(v.toObject(), true);
        order << p.name;
        by_name.insert(p.name, p);
    }
    for (const QJsonValue& v : local.value("profiles").toArray())
    {
        cmake_profile_t p = profile_from_json(v.toObject(), false);
        if (!by_name.contains(p.name))
        {
            order << p.name;
        }
        by_name.insert(p.name, p);
    }
    QStringList saved_order;
    for (const QJsonValue& v : local.value("order").toArray())
    {
        saved_order << v.toString();
    }
    QStringList final_order;
    for (const QString& n : saved_order)
    {
        if (by_name.contains(n))
        {
            final_order << n;
        }
    }
    for (const QString& n : order)
    {
        if (!final_order.contains(n))
        {
            final_order << n;
        }
    }
    for (const QString& n : final_order)
    {
        project.profiles.push_back(by_name.value(n));
    }
    // The reference creates the "Debug" profile only for a project without stored settings; removing every
    // profile is allowed and stays empty ("No profiles added.").
    if (project.profiles.empty() && !local.contains(QStringLiteral("order")))
    {
        project.profiles.push_back({});
    }
    project.reload_on_edit = local.value("reload_on_edit").toBool(false);
    project.selected = local.value("selected").toString();
    return project;
}

void cmake_project_t::save(const QString& project_root) const
{
    if (project_root.isEmpty())
    {
        return;
    }
    QJsonArray shared_profiles;
    QJsonArray local_profiles;
    QJsonArray order;
    for (const cmake_profile_t& p : profiles)
    {
        (p.shared ? shared_profiles : local_profiles).append(to_json(p));
        order.append(p.name);
    }
    const QString shared_path = project_root + QStringLiteral("/.tside/cmake.json");
    if (!shared_profiles.isEmpty() || QFileInfo::exists(shared_path))
    {
        write_json(shared_path, QJsonObject { { "profiles", shared_profiles } });
    }
    write_json(project_root + QStringLiteral("/.tside/workspace_cmake.json"),
               QJsonObject { { "profiles", local_profiles },
                             { "order", order },
                             { "selected", selected },
                             { "reload_on_edit", reload_on_edit } });
}

const cmake_profile_t* cmake_project_t::active() const
{
    const cmake_profile_t* first = nullptr;
    for (const cmake_profile_t& p : profiles)
    {
        if (!p.enabled)
        {
            continue;
        }
        if (p.name == selected)
        {
            return &p;
        }
        if (!first)
        {
            first = &p;
        }
    }
    return first;
}

std::vector<const cmake_profile_t*> cmake_project_t::enabled() const
{
    std::vector<const cmake_profile_t*> list;
    for (const cmake_profile_t& p : profiles)
    {
        if (p.enabled)
        {
            list.push_back(&p);
        }
    }
    return list;
}

// ---------------------------------------------------------------------------------------------------------------
// c_cmake

QString c_cmake::default_generator(const toolchain_t& toolchain)
{
    const QString tool = QFileInfo(c_toolchains::build_tool(toolchain)).baseName().toLower();
    if (tool == QLatin1String("ninja"))
    {
        return QStringLiteral("Ninja");
    }
    if (toolchain.kind == e_toolchain_kind::mingw)
    {
        return QStringLiteral("MinGW Makefiles");
    }
    if (toolchain.kind == e_toolchain_kind::visual_studio)
    {
        return QStringLiteral("NMake Makefiles");
    }
    return QStringLiteral("Unix Makefiles");
}

QStringList c_cmake::generators()
{
    // the reference IDE's "Supported generators" section.
    return {
        QStringLiteral("Ninja"),
        QStringLiteral("Ninja Multi-Config"),
        QStringLiteral("Unix Makefiles"),
#ifdef _WIN32
        QStringLiteral("Borland Makefiles"),
        QStringLiteral("NMake Makefiles"),
        QStringLiteral("NMake Makefiles JOM"),
        QStringLiteral("MSYS Makefiles"),
        QStringLiteral("MinGW Makefiles"),
        QStringLiteral("Watcom WMake"),
        QStringLiteral("Visual Studio 18 2026"),
        QStringLiteral("Visual Studio 17 2022"),
        QStringLiteral("Visual Studio 16 2019"),
        QStringLiteral("Visual Studio 15 2017"),
#endif
    };
}

static bool is_multi_config(const QString& generator)
{
    return generator.startsWith(QLatin1String("Visual Studio")) || generator == QLatin1String("Ninja Multi-Config") ||
           generator == QLatin1String("Xcode");
}

QStringList c_cmake::configure_arguments(const cmake_profile_t& profile, const toolchain_t& toolchain,
                                         const QString& project_root)
{
    const bool let_cmake_decide = profile.generator == QLatin1String(k_let_cmake_decide);
    const QString generator = let_cmake_decide              ? QString()
                              : profile.generator.isEmpty() ? default_generator(toolchain)
                                                            : profile.generator;
    QStringList args;
    args << QStringLiteral("-S") << QDir::toNativeSeparators(project_root) << QStringLiteral("-B")
         << QDir::toNativeSeparators(profile.build_path(project_root));
    if (!generator.isEmpty())
    {
        args << QStringLiteral("-G") << generator;
    }
    if (generator.startsWith(QLatin1String("Visual Studio")))
    {
        static const QHash<QString, QString> platforms = { { "amd64", "x64" },         { "x86", "Win32" },
                                                           { "arm64", "ARM64" },       { "amd64_x86", "Win32" },
                                                           { "amd64_arm64", "ARM64" }, { "x86_amd64", "x64" } };
        args << QStringLiteral("-A") << platforms.value(toolchain.architecture, QStringLiteral("x64"));
    }
    else
    {
        if (!is_multi_config(generator))
        {
            args << QStringLiteral("-DCMAKE_BUILD_TYPE=") + profile.build_type;
        }
        // As the reference: CMAKE_MAKE_PROGRAM unless the options set it, and compilers only when the toolchain
        // specifies custom ones ("Detect automatically" lets CMake pick them, which avoids unused-cli warnings).
        const QString tool = c_toolchains::build_tool(toolchain);
        if (!tool.isEmpty() && !profile.options.contains(QLatin1String("CMAKE_MAKE_PROGRAM")))
        {
            args << QStringLiteral("-DCMAKE_MAKE_PROGRAM=") + QDir::fromNativeSeparators(tool);
        }
        if (!toolchain.c_compiler.isEmpty())
        {
            args << QStringLiteral("-DCMAKE_C_COMPILER=") + QDir::fromNativeSeparators(toolchain.c_compiler);
        }
        if (!toolchain.cxx_compiler.isEmpty())
        {
            args << QStringLiteral("-DCMAKE_CXX_COMPILER=") + QDir::fromNativeSeparators(toolchain.cxx_compiler);
        }
    }
    args << QStringLiteral("-DCMAKE_EXPORT_COMPILE_COMMANDS=ON");
    args << split_arguments(profile.options);
    return args;
}

QStringList c_cmake::build_arguments(const cmake_profile_t& profile, const QString& project_root, const QString& target)
{
    QStringList args { QStringLiteral("--build"), QDir::toNativeSeparators(profile.build_path(project_root)) };
    if (!target.isEmpty())
    {
        args << QStringLiteral("--target") << target;
    }
    if (is_multi_config(profile.generator))
    {
        args << QStringLiteral("--config") << profile.build_type;
    }
    args << split_arguments(profile.build_options.trimmed().isEmpty() ? cmake_profile_t::default_build_options()
                                                                      : profile.build_options);
    return args;
}

QProcessEnvironment c_cmake::environment(const cmake_profile_t& profile, const toolchain_t& toolchain)
{
    QProcessEnvironment env = c_toolchains::environment(toolchain);
    const QMap<QString, QString> extra = parse_environment(profile.environment);
    for (auto it = extra.begin(); it != extra.end(); ++it)
    {
        env.insert(it.key(), it.value());
    }
    return env;
}

void c_cmake::write_file_api_query(const QString& build_directory)
{
    const QString dir = build_directory + QStringLiteral("/.cmake/api/v1/query");
    QDir().mkpath(dir);
    QFile file(dir + QStringLiteral("/codemodel-v2"));
    if (!file.exists() && file.open(QIODevice::WriteOnly))
    {
        file.close();
    }
}

std::vector<cmake_target_t> c_cmake::targets(const QString& build_directory)
{
    std::vector<cmake_target_t> result;
    const QDir reply(build_directory + QStringLiteral("/.cmake/api/v1/reply"));
    const QStringList indexes = reply.entryList({ QStringLiteral("index-*.json") }, QDir::Files, QDir::Name);
    if (indexes.isEmpty())
    {
        return result;
    }
    const QJsonObject index = read_json(reply.filePath(indexes.last()));
    QString codemodel_file;
    for (const QJsonValue& v : index.value("objects").toArray())
    {
        if (v.toObject().value("kind").toString() == QLatin1String("codemodel"))
        {
            codemodel_file = v.toObject().value("jsonFile").toString();
        }
    }
    if (codemodel_file.isEmpty())
    {
        return result;
    }
    const QJsonObject codemodel = read_json(reply.filePath(codemodel_file));
    const QJsonArray configurations = codemodel.value("configurations").toArray();
    if (configurations.isEmpty())
    {
        return result;
    }
    const QString build_root = codemodel.value("paths").toObject().value("build").toString(build_directory);
    for (const QJsonValue& tv : configurations.first().toObject().value("targets").toArray())
    {
        const QJsonObject target = read_json(reply.filePath(tv.toObject().value("jsonFile").toString()));
        cmake_target_t t;
        t.name = target.value("name").toString(tv.toObject().value("name").toString());
        t.type = target.value("type").toString();
        const QJsonArray artifacts = target.value("artifacts").toArray();
        if (!artifacts.isEmpty())
        {
            const QString path = artifacts.first().toObject().value("path").toString();
            t.artifact = QDir::cleanPath(QDir(build_root).absoluteFilePath(path));
        }
        result.push_back(t);
    }
    std::sort(result.begin(), result.end(),
              [](const cmake_target_t& a, const cmake_target_t& b) { return a.name < b.name; });
    return result;
}

std::vector<cmake_cache_entry_t> c_cmake::cache(const QString& build_directory)
{
    std::vector<cmake_cache_entry_t> entries;
    QFile file(build_directory + QStringLiteral("/CMakeCache.txt"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return entries;
    }
    static const QRegularExpression line_re(QStringLiteral(R"(^([^:=#/][^:=]*):([A-Z]+)=(.*)$)"));
    QStringList advanced;
    QString help;
    for (const QString& line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n')))
    {
        if (line.startsWith(QLatin1String("//")))
        {
            help += (help.isEmpty() ? QString() : QStringLiteral(" ")) + line.mid(2);
            continue;
        }
        const QRegularExpressionMatch m = line_re.match(line.trimmed());
        if (!m.hasMatch())
        {
            help.clear();
            continue;
        }
        QString name = m.captured(1);
        const QString type = m.captured(2);
        if (name.endsWith(QLatin1String("-ADVANCED")))
        {
            advanced << name.chopped(9);
        }
        if (type != QLatin1String("INTERNAL") && type != QLatin1String("STATIC"))
        {
            if (name.startsWith(QLatin1Char('"')))
            {
                name = name.mid(1).chopped(1);
            }
            entries.push_back({ name, type, m.captured(3), help, false });
        }
        help.clear();
    }
    for (cmake_cache_entry_t& e : entries)
    {
        e.advanced = advanced.contains(e.name);
    }
    std::sort(entries.begin(), entries.end(),
              [](const cmake_cache_entry_t& a, const cmake_cache_entry_t& b) { return a.name < b.name; });
    return entries;
}

QStringList c_cmake::split_arguments(const QString& text)
{
    QStringList args;
    QString current;
    bool in_quotes = false;
    bool has = false;
    for (QChar c : text)
    {
        if (c == QLatin1Char('"'))
        {
            in_quotes = !in_quotes;
            has = true;
        }
        else if (c.isSpace() && !in_quotes)
        {
            if (has)
            {
                args << current;
                current.clear();
                has = false;
            }
        }
        else
        {
            current += c;
            has = true;
        }
    }
    if (has)
    {
        args << current;
    }
    return args;
}

QMap<QString, QString> c_cmake::parse_environment(const QString& text)
{
    QMap<QString, QString> map;
    for (const QString& part : text.split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        if (part.startsWith(QLatin1Char('@')))
        {
            // "Load variables from file": KEY=VALUE lines (# comments allowed).
            QFile file(part.mid(1));
            if (file.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                for (const QString& line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n')))
                {
                    const QString l = line.trimmed();
                    const int e = l.indexOf(QLatin1Char('='));
                    if (!l.startsWith(QLatin1Char('#')) && e > 0)
                    {
                        map.insert(l.left(e).trimmed(), l.mid(e + 1));
                    }
                }
            }
            continue;
        }
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq > 0)
        {
            map.insert(part.left(eq).trimmed(), part.mid(eq + 1));
        }
    }
    return map;
}

} // namespace ts_ide
