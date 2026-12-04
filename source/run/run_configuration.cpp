/**
 * @file run/run_configuration.cpp
 * @brief Implementation of run_configuration_t and c_run_configuration_store.
 */
#include "run/run_configuration.h"
#include "dotnet/dotnet_solution.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

#include <functional>

namespace ts_ide
{

namespace
{

/// Directory (inside the project) that holds the TS IDE project files.
const char* const k_project_dir = ".tside";

/**
 * @brief Quotes a string for bash.
 * @param text Raw text.
 * @return Single-quoted text.
 */
QString quote(const QString& text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

/**
 * @brief Replaces $PROJECT_DIR$ / ~ macros in a path or argument string.
 * @param text Text with macros.
 * @param root Project directory.
 * @return Expanded text.
 */
QString expand(const QString& text, const QString& root)
{
    QString result = text;
    result.replace(QLatin1String("$PROJECT_DIR$"), root);
    if (result.startsWith(QLatin1String("~/")))
    {
        result = QDir::homePath() + result.mid(1);
    }
    return result;
}

/**
 * @brief Prefixes a tool with its explicit override.
 * @param override_value Value from the configuration (may be empty).
 * @param fallback       Default tool.
 * @return Tool to use.
 */
QString tool(const QString& override_value, const QString& fallback)
{
    return override_value.trimmed().isEmpty() ? fallback : override_value.trimmed();
}

/**
 * @brief Serialises a configuration.
 * @param c Configuration.
 * @return JSON object.
 */
QJsonObject to_json(const run_configuration_t& c)
{
    QJsonObject o;
    o[QStringLiteral("name")] = c.name;
    o[QStringLiteral("type")] = run_configuration_t::type_id(c.type);
    o[QStringLiteral("program")] = c.program;
    o[QStringLiteral("arguments")] = c.arguments;
    o[QStringLiteral("options")] = c.options;
    o[QStringLiteral("interpreter")] = c.interpreter;
    o[QStringLiteral("extra")] = c.extra;
    o[QStringLiteral("mode")] = c.mode;
    o[QStringLiteral("working_directory")] = c.working_directory;
    o[QStringLiteral("environment")] = c.environment;
    o[QStringLiteral("before_launch")] = QJsonArray::fromStringList(c.before_launch);
    o[QStringLiteral("compound_members")] = QJsonArray::fromStringList(c.compound_members);
    o[QStringLiteral("allow_parallel")] = c.allow_parallel;
    if (!c.folder.isEmpty())
    {
        o[QStringLiteral("folder")] = c.folder;
    }
    o[QStringLiteral("redirect_input")] = c.redirect_input;
    o[QStringLiteral("input_file")] = c.input_file;
    o[QStringLiteral("run_as_admin")] = c.run_as_admin;
    o[QStringLiteral("external_console")] = c.external_console;
    o[QStringLiteral("emulate_terminal")] = c.emulate_terminal;
    o[QStringLiteral("show_page")] = c.show_page;
    o[QStringLiteral("activate_tool_window")] = c.activate_tool_window;
    o[QStringLiteral("focus_tool_window")] = c.focus_tool_window;
    return o;
}

/**
 * @brief Deserialises a configuration.
 * @param o      JSON object.
 * @param shared Whether it came from the shared file.
 * @return Configuration.
 */
run_configuration_t from_json(const QJsonObject& o, bool shared)
{
    run_configuration_t c;
    auto list = [&o](const char* key)
    {
        QStringList items;
        for (const QJsonValue& v : o.value(QLatin1String(key)).toArray())
        {
            items << v.toString();
        }
        return items;
    };
    c.name = o.value(QStringLiteral("name")).toString();
    c.type = run_configuration_t::type_from_id(o.value(QStringLiteral("type")).toString());
    c.program = o.value(QStringLiteral("program")).toString();
    c.arguments = o.value(QStringLiteral("arguments")).toString();
    c.options = o.value(QStringLiteral("options")).toString();
    c.interpreter = o.value(QStringLiteral("interpreter")).toString();
    c.extra = o.value(QStringLiteral("extra")).toString();
    c.mode = o.value(QStringLiteral("mode")).toString();
    c.working_directory = o.value(QStringLiteral("working_directory")).toString();
    c.environment = o.value(QStringLiteral("environment")).toString();
    c.before_launch = list("before_launch");
    c.compound_members = list("compound_members");
    c.allow_parallel = o.value(QStringLiteral("allow_parallel")).toBool();
    c.folder = o.value(QStringLiteral("folder")).toString();
    c.redirect_input = o.value(QStringLiteral("redirect_input")).toBool();
    c.input_file = o.value(QStringLiteral("input_file")).toString();
    c.run_as_admin = o.value(QStringLiteral("run_as_admin")).toBool();
    c.external_console = o.value(QStringLiteral("external_console")).toBool();
    c.emulate_terminal = o.value(QStringLiteral("emulate_terminal")).toBool();
    c.show_page = o.value(QStringLiteral("show_page")).toBool();
    c.activate_tool_window = o.value(QStringLiteral("activate_tool_window")).toBool(true);
    c.focus_tool_window = o.value(QStringLiteral("focus_tool_window")).toBool();
    c.shared = shared;
    return c;
}

/**
 * @brief Writes a JSON document atomically.
 * @param path     Target file.
 * @param document JSON.
 */
void write_json(const QString& path, const QJsonDocument& document)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly))
    {
        file.write(document.toJson(QJsonDocument::Indented));
        file.commit();
    }
}

/**
 * @brief Reads a JSON object from a file.
 * @param path File.
 * @return Object (empty if missing / invalid).
 */
QJsonObject read_json(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

} // namespace

// ---------------------------------------------------------------------------------------------
// run_configuration_t
// ---------------------------------------------------------------------------------------------

QString run_configuration_t::type_name(e_config_type type)
{
    switch (type)
    {
    case e_config_type::application:
        return QStringLiteral("Application");
    case e_config_type::cmake_application:
        return QStringLiteral("CMake Application");
    case e_config_type::python:
        return QStringLiteral("Python");
    case e_config_type::node:
        return QStringLiteral("Node.js");
    case e_config_type::npm:
        return QStringLiteral("npm");
    case e_config_type::java:
        return QStringLiteral("Java Application");
    case e_config_type::maven:
        return QStringLiteral("Maven");
    case e_config_type::gradle:
        return QStringLiteral("Gradle");
    case e_config_type::cargo:
        return QStringLiteral("Cargo");
    case e_config_type::go:
        return QStringLiteral("Go");
    case e_config_type::dotnet:
        return QStringLiteral(".NET Project");
    case e_config_type::dotnet_launch_profile:
        return QStringLiteral(".NET Launch Settings Profile");
    case e_config_type::shell_script:
        return QStringLiteral("Shell Script");
    case e_config_type::make:
        return QStringLiteral("Makefile");
    case e_config_type::compound:
        return QStringLiteral("Compound");
    case e_config_type::google_test:
        return QStringLiteral("Google Test");
    case e_config_type::catch_test:
        return QStringLiteral("Catch");
    case e_config_type::doctest:
        return QStringLiteral("Doctest");
    case e_config_type::ctest:
        return QStringLiteral("CTest Application");
    case e_config_type::custom_build:
        return QStringLiteral("Custom Build Application");
    }
    return {};
}

QString run_configuration_t::type_id(e_config_type type)
{
    switch (type)
    {
    case e_config_type::application:
        return QStringLiteral("application");
    case e_config_type::cmake_application:
        return QStringLiteral("cmake_application");
    case e_config_type::python:
        return QStringLiteral("python");
    case e_config_type::node:
        return QStringLiteral("node");
    case e_config_type::npm:
        return QStringLiteral("npm");
    case e_config_type::java:
        return QStringLiteral("java");
    case e_config_type::maven:
        return QStringLiteral("maven");
    case e_config_type::gradle:
        return QStringLiteral("gradle");
    case e_config_type::cargo:
        return QStringLiteral("cargo");
    case e_config_type::go:
        return QStringLiteral("go");
    case e_config_type::dotnet:
        return QStringLiteral("dotnet");
    case e_config_type::dotnet_launch_profile:
        return QStringLiteral("dotnet_launch_profile");
    case e_config_type::shell_script:
        return QStringLiteral("shell_script");
    case e_config_type::make:
        return QStringLiteral("make");
    case e_config_type::compound:
        return QStringLiteral("compound");
    case e_config_type::google_test:
        return QStringLiteral("google_test");
    case e_config_type::catch_test:
        return QStringLiteral("catch_test");
    case e_config_type::doctest:
        return QStringLiteral("doctest");
    case e_config_type::ctest:
        return QStringLiteral("ctest");
    case e_config_type::custom_build:
        return QStringLiteral("custom_build");
    }
    return {};
}

e_config_type run_configuration_t::type_from_id(const QString& id)
{
    for (e_config_type type : all_types())
    {
        if (type_id(type) == id)
        {
            return type;
        }
    }
    return e_config_type::application;
}

QString run_configuration_t::type_icon(e_config_type type)
{
    switch (type)
    {
    case e_config_type::application:
        return QStringLiteral("run");
    case e_config_type::cmake_application:
        return QStringLiteral("ft_cmake");
    case e_config_type::python:
        return QStringLiteral("ft_python");
    case e_config_type::node:
        return QStringLiteral("ft_javascript");
    case e_config_type::npm:
        return QStringLiteral("ft_json");
    case e_config_type::java:
        return QStringLiteral("ft_java");
    case e_config_type::maven:
        return QStringLiteral("ft_maven");
    case e_config_type::gradle:
        return QStringLiteral("ft_gradle");
    case e_config_type::cargo:
        return QStringLiteral("ft_rust");
    case e_config_type::go:
        return QStringLiteral("ft_go");
    case e_config_type::dotnet:
    case e_config_type::dotnet_launch_profile:
        return QStringLiteral("ft_csharp");
    case e_config_type::shell_script:
        return QStringLiteral("ft_shell");
    case e_config_type::make:
        return QStringLiteral("ft_config");
    case e_config_type::compound:
        return QStringLiteral("run_tool");
    case e_config_type::google_test:
        return QStringLiteral("run_google_test");
    case e_config_type::catch_test:
        return QStringLiteral("run_catch_test");
    case e_config_type::doctest:
        return QStringLiteral("run_doctest");
    case e_config_type::ctest:
        return QStringLiteral("run_ctest");
    case e_config_type::custom_build:
        return QStringLiteral("ft_cmake");
    }
    return QStringLiteral("run");
}

std::vector<e_config_type> run_configuration_t::all_types()
{
    return { e_config_type::application, e_config_type::cmake_application,
             e_config_type::python,      e_config_type::node,
             e_config_type::npm,         e_config_type::java,
             e_config_type::maven,       e_config_type::gradle,
             e_config_type::cargo,       e_config_type::go,
             e_config_type::dotnet,      e_config_type::dotnet_launch_profile,
             e_config_type::shell_script,
             e_config_type::make,        e_config_type::compound,
             e_config_type::google_test, e_config_type::catch_test,
             e_config_type::doctest,     e_config_type::ctest,
             e_config_type::custom_build };
}

run_configuration_t run_configuration_t::create(e_config_type type, const QString& name)
{
    run_configuration_t c;
    c.type = type;
    c.name = name;
    switch (type)
    {
    case e_config_type::cmake_application:
        c.mode = QStringLiteral("Debug");
        c.before_launch = { QStringLiteral("build") };
        break;
    case e_config_type::google_test:
    case e_config_type::catch_test:
    case e_config_type::doctest:
        c.mode = QStringLiteral("All in target");
        c.before_launch = { QStringLiteral("build") };
        break;
    case e_config_type::ctest:
        c.extra = QStringLiteral("All CTest");
        c.before_launch = { QStringLiteral("build") };
        break;
    case e_config_type::custom_build:
        c.before_launch = { QStringLiteral("build") };
        break;
    case e_config_type::python:
        c.mode = QStringLiteral("script");
        break;
    case e_config_type::npm:
        c.mode = QStringLiteral("run");
        break;
    case e_config_type::maven:
        c.extra = QStringLiteral("compile exec:java");
        break;
    case e_config_type::gradle:
        c.extra = QStringLiteral("run");
        break;
    case e_config_type::cargo:
        c.extra = QStringLiteral("run");
        break;
    case e_config_type::go:
        c.mode = QStringLiteral("run");
        c.program = QStringLiteral(".");
        break;
    case e_config_type::dotnet:
        c.extra = QStringLiteral("run");
        break;
    case e_config_type::shell_script:
        c.mode = QStringLiteral("file");
        break;
    default:
        break;
    }
    return c;
}

// ---------------------------------------------------------------------------------------------
// c_run_configuration_store
// ---------------------------------------------------------------------------------------------

void c_run_configuration_store::load(const QString& project_root)
{
    m_root = project_root;
    m_items.clear();
    m_selected.clear();
    if (project_root.isEmpty())
    {
        return;
    }

    const QDir dir(QDir(project_root).filePath(QString::fromLatin1(k_project_dir)));
    const QString shared_path = dir.filePath(QStringLiteral("run_configurations.json"));
    const QJsonObject workspace = read_json(dir.filePath(QStringLiteral("workspace.json")));

    if (QFileInfo::exists(shared_path))
    {
        for (const QJsonValue& v : read_json(shared_path).value(QStringLiteral("configurations")).toArray())
        {
            m_items.push_back(from_json(v.toObject(), true));
        }
    }
    else
    {
        // First open: import configurations from the build files, like IntelliJ does for CMake / npm.
        m_items = detect(project_root);
    }
    for (const QJsonValue& v : workspace.value(QStringLiteral("local_configurations")).toArray())
    {
        m_items.push_back(from_json(v.toObject(), false));
    }

    m_known_targets.clear();
    for (const QJsonValue& v : workspace.value(QStringLiteral("known_cmake_targets")).toArray())
    {
        m_known_targets << v.toString();
    }
    for (const run_configuration_t& c : m_items)
    {
        if (c.type == e_config_type::cmake_application && !c.extra.isEmpty() && !m_known_targets.contains(c.extra))
        {
            m_known_targets << c.extra;
        }
    }
    m_selected = workspace.contains(QStringLiteral("selected")) ? workspace.value(QStringLiteral("selected")).toString()
                                                                : (m_items.empty() ? QString() : m_items.front().name);
    if (!m_selected.isEmpty() && !find(m_selected))
    {
        m_selected.clear();
    }
    save();
}

void c_run_configuration_store::save() const
{
    if (m_root.isEmpty())
    {
        return;
    }
    const QDir dir(QDir(m_root).filePath(QString::fromLatin1(k_project_dir)));
    QJsonArray shared;
    QJsonArray local;
    for (const run_configuration_t& c : m_items)
    {
        if (c.temporary)
        {
            continue;
        }
        (c.shared ? shared : local).append(to_json(c));
    }
    QJsonObject shared_doc;
    shared_doc[QStringLiteral("version")] = 1;
    shared_doc[QStringLiteral("configurations")] = shared;
    write_json(dir.filePath(QStringLiteral("run_configurations.json")), QJsonDocument(shared_doc));

    // Keep keys written by other components (for example the selected execution target).
    QJsonObject workspace = read_json(dir.filePath(QStringLiteral("workspace.json")));
    workspace[QStringLiteral("selected")] = m_selected;
    workspace[QStringLiteral("known_cmake_targets")] = QJsonArray::fromStringList(m_known_targets);
    workspace[QStringLiteral("local_configurations")] = local;
    write_json(dir.filePath(QStringLiteral("workspace.json")), QJsonDocument(workspace));

    // The workspace file is personal; keep it out of git like IntelliJ's workspace.xml.
    const QString ignore = dir.filePath(QStringLiteral(".gitignore"));
    if (!QFileInfo::exists(ignore))
    {
        QFile file(ignore);
        if (file.open(QIODevice::WriteOnly))
        {
            file.write("workspace.json\n");
        }
    }
}

bool c_run_configuration_store::ensure_all_ctest()
{
    // The reference creates "All CTest" once per project, the first time tests are found.
    const QString all = QStringLiteral("All CTest");
    if (m_root.isEmpty() || m_known_targets.contains(all))
    {
        return false;
    }
    m_known_targets << all;
    const bool exists =
        std::any_of(m_items.begin(), m_items.end(), [&all](const run_configuration_t& c)
                    { return c.type == e_config_type::ctest && (c.extra.isEmpty() || c.extra == all); });
    if (!exists && !find(all))
    {
        run_configuration_t c = from_template(m_root, e_config_type::ctest, all);
        c.extra = all;
        m_items.push_back(c);
    }
    save();
    return !exists;
}

bool c_run_configuration_store::sync_cmake_targets(const QStringList& targets)
{
    if (m_root.isEmpty())
    {
        return false;
    }
    bool changed = false;
    // Like the reference, configurations generated for targets that no longer exist are removed.
    if (!targets.isEmpty())
    {
        for (int k = m_known_targets.size() - 1; k >= 0; --k)
        {
            const QString gone = m_known_targets[k];
            if (targets.contains(gone) || gone == QLatin1String("All CTest"))
            {
                continue;
            }
            m_known_targets.removeAt(k);
            const auto before = m_items.size();
            m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [&gone](const run_configuration_t& c)
                                         { return c.type == e_config_type::cmake_application && c.extra == gone; }),
                          m_items.end());
            if (m_items.size() != before)
            {
                changed = true;
                if (!find(m_selected))
                {
                    m_selected = m_items.empty() ? QString() : m_items.front().name;
                }
            }
        }
    }
    for (const QString& target : targets)
    {
        // A target seen before keeps its state: a configuration the user deleted is not created again.
        if (m_known_targets.contains(target))
        {
            continue;
        }
        m_known_targets << target;
        const bool exists = std::any_of(m_items.begin(), m_items.end(), [&target](const run_configuration_t& c)
                                        { return c.type == e_config_type::cmake_application && c.extra == target; });
        if (exists || find(target))
        {
            continue;
        }
        run_configuration_t c = from_template(m_root, e_config_type::cmake_application, target);
        c.extra = target;
        m_items.push_back(c);
        if (m_selected.isEmpty())
        {
            m_selected = target;
        }
        changed = true;
    }
    save();
    return changed;
}

const std::vector<run_configuration_t>& c_run_configuration_store::configurations() const
{
    return m_items;
}

void c_run_configuration_store::set_configurations(const std::vector<run_configuration_t>& configurations)
{
    m_items = configurations;
    if (!m_selected.isEmpty() && !find(m_selected))
    {
        m_selected = m_items.empty() ? QString() : m_items.front().name;
    }
    save();
}

const run_configuration_t* c_run_configuration_store::find(const QString& name) const
{
    for (const run_configuration_t& c : m_items)
    {
        if (c.name == name)
        {
            return &c;
        }
    }
    return nullptr;
}

void c_run_configuration_store::set_temporary(run_configuration_t configuration)
{
    configuration.temporary = true;
    configuration.shared = false;
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [&configuration](const run_configuration_t& c)
                                 { return c.temporary || c.name == configuration.name; }),
                  m_items.end());
    m_items.push_back(configuration);
    m_selected = configuration.name;
    save();
}

QString c_run_configuration_store::selected() const
{
    return m_selected;
}

void c_run_configuration_store::set_selected(const QString& name)
{
    m_selected = name;
    save();
}

static std::function<QStringList()>& cmake_target_provider()
{
    static std::function<QStringList()> provider;
    return provider;
}

void c_run_configuration_store::set_cmake_target_provider(std::function<QStringList()> provider)
{
    cmake_target_provider() = std::move(provider);
}

QStringList c_run_configuration_store::cmake_targets(const QString& project_root)
{
    if (cmake_target_provider())
    {
        const QStringList provided = cmake_target_provider()();
        if (!provided.isEmpty())
        {
            return provided;
        }
    }
    QStringList targets;
    static const QRegularExpression re(QStringLiteral(R"(add_executable\s*\(\s*([A-Za-z0-9_.+${}-]+))"),
                                       QRegularExpression::CaseInsensitiveOption);
    QStringList pending = { project_root };
    while (!pending.isEmpty())
    {
        const QDir dir(pending.takeLast());
        QFile file(dir.filePath(QStringLiteral("CMakeLists.txt")));
        if (file.open(QIODevice::ReadOnly))
        {
            auto it = re.globalMatch(QString::fromUtf8(file.readAll()));
            while (it.hasNext())
            {
                QString target = it.next().captured(1);
                if (target.contains(QLatin1String("${PROJECT_NAME}")))
                {
                    target.clear();
                }
                if (!target.isEmpty() && !targets.contains(target))
                {
                    targets << target;
                }
            }
        }
        for (const QFileInfo& child : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        {
            const QString name = child.fileName();
            if (!name.startsWith(QLatin1Char('.')) && name != QLatin1String("build") &&
                name != QLatin1String("node_modules") && name != QLatin1String("third_party") &&
                QFileInfo::exists(child.absoluteFilePath() + QStringLiteral("/CMakeLists.txt")))
            {
                pending << child.absoluteFilePath();
            }
        }
    }
    // project(<name>) + add_executable(${PROJECT_NAME} …) → use the project name.
    QFile root_file(QDir(project_root).filePath(QStringLiteral("CMakeLists.txt")));
    if (root_file.open(QIODevice::ReadOnly))
    {
        const QString text = QString::fromUtf8(root_file.readAll());
        if (text.contains(QRegularExpression(QStringLiteral(R"(add_executable\s*\(\s*\$\{PROJECT_NAME\})"))))
        {
            const QRegularExpressionMatch m = QRegularExpression(QStringLiteral(R"(project\s*\(\s*([A-Za-z0-9_.+-]+))"),
                                                                 QRegularExpression::CaseInsensitiveOption)
                                                  .match(text);
            if (m.hasMatch() && !targets.contains(m.captured(1)))
            {
                targets.prepend(m.captured(1));
            }
        }
    }
    return targets;
}

QStringList c_run_configuration_store::npm_scripts(const QString& directory)
{
    QFile file(QDir(directory).filePath(QStringLiteral("package.json")));
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("scripts")).toObject().keys();
}

std::vector<run_configuration_t> c_run_configuration_store::detect(const QString& project_root)
{
    std::vector<run_configuration_t> result;
    const QDir dir(project_root);
    auto has = [&dir](const char* name) { return dir.exists(QString::fromLatin1(name)); };

    for (const QString& target : cmake_targets(project_root))
    {
        run_configuration_t c = run_configuration_t::create(e_config_type::cmake_application, target);
        c.extra = target;
        result.push_back(c);
    }
    if (has("package.json"))
    {
        const QStringList scripts = npm_scripts(project_root);
        for (const char* preferred : { "start", "dev", "build", "test" })
        {
            if (scripts.contains(QString::fromLatin1(preferred)))
            {
                run_configuration_t c = run_configuration_t::create(e_config_type::npm, QString::fromLatin1(preferred));
                c.program = QStringLiteral("$PROJECT_DIR$");
                c.extra = QString::fromLatin1(preferred);
                result.push_back(c);
            }
        }
    }
    if (has("Cargo.toml"))
    {
        result.push_back(run_configuration_t::create(e_config_type::cargo, QStringLiteral("Run")));
        run_configuration_t test = run_configuration_t::create(e_config_type::cargo, QStringLiteral("Test"));
        test.extra = QStringLiteral("test");
        result.push_back(test);
    }
    if (has("pom.xml"))
    {
        result.push_back(run_configuration_t::create(e_config_type::maven, QStringLiteral("Maven Run")));
    }
    if (has("build.gradle") || has("build.gradle.kts"))
    {
        run_configuration_t c = run_configuration_t::create(e_config_type::gradle, QStringLiteral("Gradle Run"));
        if (has("gradlew"))
        {
            c.interpreter = QStringLiteral("./gradlew");
        }
        result.push_back(c);
    }
    if (has("go.mod"))
    {
        result.push_back(run_configuration_t::create(e_config_type::go, QStringLiteral("go run .")));
    }
    // One ".NET Project" configuration per executable project of the solution (see dotnet/dotnet_solution.h).
    for (run_configuration_t& c : dotnet_run_configurations(project_root))
    {
        result.push_back(std::move(c));
    }
    for (const char* entry : { "main.py", "app.py", "manage.py", "run.py" })
    {
        if (has(entry))
        {
            run_configuration_t c = run_configuration_t::create(e_config_type::python, QString::fromLatin1(entry));
            c.program = QStringLiteral("$PROJECT_DIR$/") + QString::fromLatin1(entry);
            if (has(".venv/bin/python"))
            {
                c.interpreter = QStringLiteral("$PROJECT_DIR$/.venv/bin/python");
            }
            result.push_back(c);
            break;
        }
    }
    if (result.empty() && (has("Makefile") || has("makefile")))
    {
        run_configuration_t c = run_configuration_t::create(e_config_type::make, QStringLiteral("make"));
        c.program = QStringLiteral("$PROJECT_DIR$/Makefile");
        result.push_back(c);
    }
    return result;
}

QString c_run_configuration_store::working_directory(const run_configuration_t& configuration,
                                                     const QString& project_root)
{
    const QString wd = expand(configuration.working_directory, project_root);
    if (wd.isEmpty())
    {
        return project_root.isEmpty() ? QDir::homePath() : project_root;
    }
    return QDir(project_root).absoluteFilePath(wd);
}

std::vector<run_configuration_t> c_run_configuration_store::load_templates(const QString& project_root)
{
    std::vector<run_configuration_t> out;
    const QJsonArray stored =
        project_root.isEmpty()
            ? QJsonArray()
            : read_json(QDir(QDir(project_root).filePath(QString::fromLatin1(k_project_dir)))
                            .filePath(QStringLiteral("run_templates.json")))
                  .value(QStringLiteral("templates"))
                  .toArray();
    for (e_config_type type : run_configuration_t::all_types())
    {
        run_configuration_t t = run_configuration_t::create(type, run_configuration_t::type_name(type));
        t.working_directory = QStringLiteral("$PROJECT_DIR$");
        if (type == e_config_type::npm)
        {
            t.program = QStringLiteral("$PROJECT_DIR$");
        }
        for (const QJsonValue& v : stored)
        {
            const QJsonObject o = v.toObject();
            run_configuration_t c = from_json(o, o.value(QStringLiteral("shared")).toBool(true));
            if (c.type == type)
            {
                t = c;
                t.name = run_configuration_t::type_name(type);
            }
        }
        t.temporary = false;
        out.push_back(t);
    }
    return out;
}

void c_run_configuration_store::save_templates(const QString& project_root,
                                               const std::vector<run_configuration_t>& templates)
{
    if (project_root.isEmpty())
    {
        return;
    }
    QJsonArray array;
    for (const run_configuration_t& t : templates)
    {
        QJsonObject o = to_json(t);
        o[QStringLiteral("shared")] = t.shared;
        array.append(o);
    }
    QJsonObject doc;
    doc[QStringLiteral("version")] = 1;
    doc[QStringLiteral("templates")] = array;
    const QDir dir(QDir(project_root).filePath(QString::fromLatin1(k_project_dir)));
    write_json(dir.filePath(QStringLiteral("run_templates.json")), QJsonDocument(doc));
}

run_configuration_t c_run_configuration_store::from_template(const QString& project_root, e_config_type type,
                                                             const QString& name)
{
    for (run_configuration_t t : load_templates(project_root))
    {
        if (t.type == type)
        {
            t.name = name;
            return t;
        }
    }
    return run_configuration_t::create(type, name);
}

run_configuration_t c_run_configuration_store::for_file(const QString& file_path, const QString& project_root)
{
    const QFileInfo info(file_path);
    const QString suffix = info.suffix().toLower();
    const QString file = info.absoluteFilePath();
    run_configuration_t c;
    auto make = [&](e_config_type type)
    {
        c = run_configuration_t::create(type, info.fileName());
        c.program = file;
    };
    if (suffix == QLatin1String("py"))
    {
        make(e_config_type::python);
        if (QFileInfo::exists(project_root + QStringLiteral("/.venv/bin/python")))
        {
            c.interpreter = QStringLiteral("$PROJECT_DIR$/.venv/bin/python");
        }
    }
    else if (suffix == QLatin1String("js") || suffix == QLatin1String("mjs") || suffix == QLatin1String("cjs") ||
             suffix == QLatin1String("ts") || suffix == QLatin1String("tsx"))
    {
        make(e_config_type::node);
    }
    else if (suffix == QLatin1String("java") || suffix == QLatin1String("jar"))
    {
        make(e_config_type::java);
    }
    else if (suffix == QLatin1String("go"))
    {
        make(e_config_type::go);
    }
    else if (suffix == QLatin1String("sh") || suffix == QLatin1String("bash") || suffix == QLatin1String("zsh"))
    {
        make(e_config_type::shell_script);
    }
    else if (suffix == QLatin1String("c") || suffix == QLatin1String("cpp") || suffix == QLatin1String("cc") ||
             suffix == QLatin1String("cxx") || suffix == QLatin1String("rs") || suffix == QLatin1String("kt") ||
             suffix == QLatin1String("rb") || suffix == QLatin1String("php") || suffix == QLatin1String("lua") ||
             suffix == QLatin1String("pl") || suffix == QLatin1String("swift") || suffix == QLatin1String("cs") ||
             suffix == QLatin1String("dart"))
    {
        // Single-file compile & run: an "Application" whose before-launch step compiles the file.
        const QString out = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                .filePath(QStringLiteral("ts_ide_") + info.completeBaseName());
        c = run_configuration_t::create(e_config_type::application, info.fileName());
        const QString q = quote(file);
        if (suffix == QLatin1String("c"))
        {
            c.before_launch = { QStringLiteral("cmd:gcc -std=c17 -Wall -Wextra -g %1 -o %2 -lm").arg(q, quote(out)) };
            c.program = out;
        }
        else if (suffix == QLatin1String("rs"))
        {
            c.before_launch = { QStringLiteral("cmd:rustc -g %1 -o %2").arg(q, quote(out)) };
            c.program = out;
        }
        else if (suffix == QLatin1String("kt"))
        {
            c = run_configuration_t::create(e_config_type::java, info.fileName());
            c.before_launch = { QStringLiteral("cmd:kotlinc %1 -include-runtime -d %2.jar").arg(q, quote(out)) };
            c.program = out + QStringLiteral(".jar");
        }
        else if (suffix == QLatin1String("rb") || suffix == QLatin1String("php") || suffix == QLatin1String("lua") ||
                 suffix == QLatin1String("pl") || suffix == QLatin1String("swift"))
        {
            const QString interpreter = suffix == QLatin1String("rb")   ? QStringLiteral("ruby")
                                        : suffix == QLatin1String("pl") ? QStringLiteral("perl")
                                                                        : suffix;
            c = run_configuration_t::create(e_config_type::shell_script, info.fileName());
            c.interpreter = interpreter;
            c.program = file;
        }
        else if (suffix == QLatin1String("cs") || suffix == QLatin1String("dart"))
        {
            c = run_configuration_t::create(e_config_type::shell_script, info.fileName());
            c.interpreter = suffix == QLatin1String("cs") ? QStringLiteral("dotnet run") : QStringLiteral("dart run");
            c.program = file;
        }
        else
        {
            c.before_launch = { QStringLiteral("cmd:g++ -std=c++17 -Wall -Wextra -g %1 -o %2").arg(q, quote(out)) };
            c.program = out;
        }
    }
    if (!c.name.isEmpty())
    {
        c.working_directory = project_root.isEmpty() ? info.absolutePath() : QStringLiteral("$PROJECT_DIR$");
    }
    return c;
}

QString c_run_configuration_store::main_command(const run_configuration_t& c, const QString& root, QString& error) const
{
    const QString program = expand(c.program, root);
    const QString args = expand(c.arguments, root);
    const QString options = expand(c.options, root);
    auto join = [](const QStringList& parts)
    {
        QStringList filtered;
        for (const QString& p : parts)
        {
            if (!p.trimmed().isEmpty())
            {
                filtered << p.trimmed();
            }
        }
        return filtered.join(QLatin1Char(' '));
    };
    auto require = [&error, &c](const QString& value, const QString& what)
    {
        if (value.trimmed().isEmpty())
        {
            error = QObject::tr("Configuration '%1': %2 is not specified").arg(c.name, what);
        }
        return !value.trimmed().isEmpty();
    };

    switch (c.type)
    {
    case e_config_type::application:
        if (!require(program, QObject::tr("executable")))
        {
            return {};
        }
        return join({ quote(program), args });
    case e_config_type::cmake_application:
    {
        if (!require(c.extra, QObject::tr("target")))
        {
            return {};
        }
        const QString build_dir = QStringLiteral("build");
        const QString exe = program.isEmpty()
                                ? QStringLiteral("\"$(find %1 -type f \\( -name %2 -o -name %3 \\) -perm -u+x 2>/dev/null | head -n1)\"")
                                      .arg(quote(QDir(root).filePath(build_dir)), quote(c.extra),
                                           quote(c.extra + QStringLiteral(".exe")))
                                : quote(program);
        return join({ exe, args });
    }
    case e_config_type::python:
    {
        const QString python = expand(tool(c.interpreter, QStringLiteral("python3")), root);
        if (!require(program,
                     c.mode == QLatin1String("module") ? QObject::tr("module name") : QObject::tr("script path")))
        {
            return {};
        }
        return join({ quote(python), QStringLiteral("-u"), options,
                      c.mode == QLatin1String("module") ? QStringLiteral("-m ") + program : quote(program), args });
    }
    case e_config_type::node:
    {
        if (!require(program, QObject::tr("JavaScript file")))
        {
            return {};
        }
        const bool typescript = program.endsWith(QLatin1String(".ts")) || program.endsWith(QLatin1String(".tsx"));
        const QString node =
            expand(tool(c.interpreter, typescript ? QStringLiteral("npx --yes tsx") : QStringLiteral("node")), root);
        return join({ node, options, quote(program), args });
    }
    case e_config_type::npm:
    {
        const QString manager = tool(c.interpreter, QStringLiteral("npm"));
        const QString command = tool(c.mode, QStringLiteral("run"));
        const QString dir = program.isEmpty() ? root : QDir(root).absoluteFilePath(program);
        QString cmd = QStringLiteral("cd %1 && ").arg(quote(dir));
        if (!QFileInfo::exists(dir + QStringLiteral("/node_modules")) && command != QLatin1String("install"))
        {
            cmd += manager + QStringLiteral(" install && ");
        }
        cmd += join({ manager, command, command == QLatin1String("run") ? c.extra : QString(),
                      args.isEmpty() ? QString() : QStringLiteral("-- ") + args });
        return cmd;
    }
    case e_config_type::java:
    {
        if (!require(program, QObject::tr("main class or file")))
        {
            return {};
        }
        const QString java = expand(tool(c.interpreter, QStringLiteral("java")), root);
        const QString classpath = expand(c.extra, root);
        if (program.endsWith(QLatin1String(".jar")))
        {
            return join({ quote(java), options, QStringLiteral("-jar"), quote(program), args });
        }
        if (program.endsWith(QLatin1String(".java")))
        {
            return join({ quote(java), options,
                          classpath.isEmpty() ? QString() : QStringLiteral("-cp ") + quote(classpath), quote(program),
                          args });
        }
        return join(
            { quote(java), options,
              QStringLiteral("-cp ") +
                  quote(classpath.isEmpty() ? QStringLiteral("target/classes:build/classes/java/main:out") : classpath),
              program, args });
    }
    case e_config_type::maven:
        return join({ tool(c.interpreter, QStringLiteral("mvn")), QStringLiteral("-B"), c.extra, args });
    case e_config_type::gradle:
        return join(
            { tool(c.interpreter, QFileInfo::exists(root + QStringLiteral("/gradlew")) ? QStringLiteral("./gradlew")
                                                                                       : QStringLiteral("gradle")),
              c.extra, args });
    case e_config_type::cargo:
        return join({ tool(c.interpreter, QStringLiteral("cargo")), tool(c.extra, QStringLiteral("run")), options,
                      args.isEmpty() ? QString() : QStringLiteral("-- ") + args });
    case e_config_type::go:
        return join({ tool(c.interpreter, QStringLiteral("go")), tool(c.mode, QStringLiteral("run")), options,
                      quote(program.isEmpty() ? QStringLiteral(".") : program), args });
    case e_config_type::dotnet:
    {
        // "dotnet run" takes the project with --project and passes "-- args" to the program; build, test and
        // publish take the project as the first argument. The target framework is kept in "mode".
        const QString verb = tool(c.extra, QStringLiteral("run"));
        const QString framework = c.mode.trimmed().isEmpty() ? QString() : QStringLiteral("--framework ") + quote(c.mode.trimmed());
        if (verb == QLatin1String("run"))
        {
            return join({ tool(c.interpreter, QStringLiteral("dotnet")), verb,
                          program.isEmpty() ? QString() : QStringLiteral("--project ") + quote(program), framework,
                          args.isEmpty() ? QString() : QStringLiteral("-- ") + args });
        }
        return join({ tool(c.interpreter, QStringLiteral("dotnet")), verb,
                      program.isEmpty() ? QString() : quote(program), framework, args });
    }
    case e_config_type::dotnet_launch_profile:
        return join({ tool(c.interpreter, QStringLiteral("dotnet")), QStringLiteral("run"),
                      program.isEmpty() ? QString() : QStringLiteral("--project ") + quote(program),
                      c.extra.trimmed().isEmpty() ? QString()
                                                  : QStringLiteral("--launch-profile ") + quote(c.extra.trimmed()),
                      args.isEmpty() ? QString() : QStringLiteral("-- ") + args });
    case e_config_type::shell_script:
    {
        const QString shell = tool(c.interpreter, QStringLiteral("bash"));
        if (c.mode == QLatin1String("text"))
        {
            if (!require(c.extra, QObject::tr("script text")))
            {
                return {};
            }
            return join({ shell, options, QStringLiteral("-c"), quote(c.extra), QStringLiteral("ts-ide"), args });
        }
        if (!require(program, QObject::tr("script path")))
        {
            return {};
        }
        return join({ shell, options, quote(program), args });
    }
    case e_config_type::make:
        return join({ tool(c.interpreter, QStringLiteral("make")),
                      program.isEmpty() ? QString() : QStringLiteral("-f ") + quote(program), options, c.extra, args });
    case e_config_type::compound:
        error = QObject::tr("Compound configurations start their members instead of a command");
        return {};
    case e_config_type::custom_build:
        if (!require(program, QObject::tr("executable")))
        {
            return {};
        }
        return join({ quote(program), args });
    case e_config_type::google_test:
    case e_config_type::catch_test:
    case e_config_type::doctest:
    case e_config_type::ctest:
        error = QObject::tr("Configuration '%1' needs a CMake project").arg(c.name);
        return {};
    }
    return {};
}

QString c_run_configuration_store::command_line(const run_configuration_t& c, const QString& root,
                                                const QString& build_command, QString& error) const
{
    QStringList steps;
    QStringList visited = { c.name };

    // Before-launch steps (recursive for "run another configuration").
    std::function<bool(const run_configuration_t&)> add_before = [&](const run_configuration_t& current)
    {
        for (const QString& step : current.before_launch)
        {
            if (step == QLatin1String("build"))
            {
                QString build = build_command;
                if (current.type == e_config_type::custom_build)
                {
                    // The Build step of a Custom Build Application runs its own build command.
                    build = expand(current.extra, root);
                }
                else if (current.type == e_config_type::cmake_application)
                {
                    build =
                        QStringLiteral("cmake -S %1 -B %2 -DCMAKE_BUILD_TYPE=%3 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON %4 "
                                       "&& cmake --build %2 -j --target %5")
                            .arg(quote(root), quote(root + QStringLiteral("/build")),
                                 tool(current.mode, QStringLiteral("Debug")), expand(current.options, root),
                                 quote(current.extra));
                }
                if (build.isEmpty())
                {
                    error = QObject::tr("'%1': no build system for the 'Build' step").arg(current.name);
                    return false;
                }
                steps << QStringLiteral("(%1)").arg(build);
            }
            else if (step.startsWith(QLatin1String("cmd:")))
            {
                steps << QStringLiteral("(%1)").arg(expand(step.mid(4), root));
            }
            else if (step.startsWith(QLatin1String("config:")))
            {
                const QString name = step.mid(7);
                const run_configuration_t* other = find(name);
                if (!other || visited.contains(name))
                {
                    error = QObject::tr("'%1': before-launch configuration '%2' is missing or recursive")
                                .arg(current.name, name);
                    return false;
                }
                visited << name;
                if (!add_before(*other))
                {
                    return false;
                }
                const QString command = main_command(*other, root, error);
                if (command.isEmpty())
                {
                    return false;
                }
                steps << QStringLiteral("(cd %1 && %2)").arg(quote(working_directory(*other, root)), command);
            }
        }
        return true;
    };
    if (!add_before(c))
    {
        return {};
    }

    const QString command = main_command(c, root, error);
    if (command.isEmpty())
    {
        return {};
    }

    // Environment variables: "A=1;B=two words".
    QString env;
    for (const QString& pair : c.environment.split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        const int eq = static_cast<int>(pair.indexOf(QLatin1Char('=')));
        if (eq > 0)
        {
            env += QStringLiteral("export %1=%2; ").arg(pair.left(eq).trimmed(), quote(expand(pair.mid(eq + 1), root)));
        }
    }
    steps << QStringLiteral("cd %1 && %2%3").arg(quote(working_directory(c, root)), env, command);
    return steps.join(QStringLiteral(" && "));
}

} // namespace ts_ide
