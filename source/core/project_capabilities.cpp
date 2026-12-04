/**
 * @file core/project_capabilities.cpp
 * @brief Detection and watching of the open project's capabilities.
 */
#include "core/project_capabilities.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSet>
#include <QTimer>

namespace ts_ide
{

namespace
{

/// Directories the bounded source scan never enters.
const QSet<QString> c_skipped_dirs = {
    QStringLiteral("node_modules"), QStringLiteral(".git"),   QStringLiteral(".idea"), QStringLiteral("build"),
    QStringLiteral("out"),          QStringLiteral("target"), QStringLiteral("bin"),   QStringLiteral("obj"),
    QStringLiteral(".venv"),        QStringLiteral("venv"),   QStringLiteral("dist"),  QStringLiteral(".gradle"),
    QStringLiteral("__pycache__"),  QStringLiteral("vendor")
};

/// Directory names that mark a test source root.
const QSet<QString> c_test_dirs = { QStringLiteral("test"), QStringLiteral("tests"), QStringLiteral("__tests__"),
                                    QStringLiteral("spec"), QStringLiteral("unittests") };

/// Maximum depth of the source scan below the root.
constexpr int c_max_depth = 4;

/// Maximum number of entries the source scan visits.
constexpr int c_max_entries = 4000;

/**
 * @brief Adds the capabilities implied by one file name.
 * @param name  File name.
 * @param mask  Capability mask to extend.
 */
void classify_source(const QString& name, capability_mask_t& mask)
{
    const QString suffix = QFileInfo(name).suffix().toLower();
    if (suffix == QLatin1String("java"))
    {
        mask |= capability_bit(e_capability::java);
    }
    else if (suffix == QLatin1String("kt"))
    {
        mask |= capability_bit(e_capability::kotlin);
    }
    else if (suffix == QLatin1String("py"))
    {
        mask |= capability_bit(e_capability::python);
    }
    else if (suffix == QLatin1String("cpp") || suffix == QLatin1String("cc") || suffix == QLatin1String("cxx") ||
             suffix == QLatin1String("c") || suffix == QLatin1String("hpp") || suffix == QLatin1String("h"))
    {
        mask |= capability_bit(e_capability::cpp);
    }
    else if (suffix == QLatin1String("rs"))
    {
        mask |= capability_bit(e_capability::rust);
    }
    else if (suffix == QLatin1String("go"))
    {
        mask |= capability_bit(e_capability::go);
    }
    else if (suffix == QLatin1String("sql"))
    {
        mask |= capability_bit(e_capability::sql);
    }
    const QString lower = name.toLower();
    if (lower.contains(QLatin1String("_test.")) || lower.startsWith(QLatin1String("test_")) ||
        lower.contains(QLatin1String(".test.")) || lower.contains(QLatin1String(".spec.")) ||
        lower.endsWith(QLatin1String("test.java")) || lower.endsWith(QLatin1String("tests.cs")))
    {
        mask |= capability_bit(e_capability::tests);
    }
}

/**
 * @brief Scans the project tree breadth-first with depth and entry limits.
 * @param root Project root.
 * @param mask Capability mask to extend.
 */
void scan_sources(const QString& root, capability_mask_t& mask)
{
    QList<QPair<QString, int>> queue { { root, 0 } };
    int visited = 0;
    while (!queue.isEmpty() && visited < c_max_entries)
    {
        const auto [path, depth] = queue.takeFirst();
        const QFileInfoList entries =
            QDir(path).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
        for (const QFileInfo& entry : entries)
        {
            if (++visited >= c_max_entries)
            {
                break;
            }
            const QString name = entry.fileName();
            if (entry.isDir())
            {
                if (c_test_dirs.contains(name.toLower()))
                {
                    mask |= capability_bit(e_capability::tests);
                }
                if (depth + 1 < c_max_depth && !c_skipped_dirs.contains(name) && !entry.isSymLink())
                {
                    queue.append({ entry.filePath(), depth + 1 });
                }
                continue;
            }
            classify_source(name, mask);
        }
    }
}

} // namespace

c_project_capabilities* c_project_capabilities::instance()
{
    static c_project_capabilities* s_instance = new c_project_capabilities();
    return s_instance;
}

c_project_capabilities::c_project_capabilities(QObject* parent)
    : QObject(parent), m_watcher(new QFileSystemWatcher(this)), m_debounce(new QTimer(this))
{
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(300);
    connect(m_debounce, &QTimer::timeout, this, &c_project_capabilities::refresh);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_debounce, qOverload<>(&QTimer::start));
}

void c_project_capabilities::set_root(const QString& root)
{
    m_root = root.isEmpty() ? QString() : QDir(root).absolutePath();
    m_debounce->stop();
    refresh();
}

QString c_project_capabilities::root() const
{
    return m_root;
}

bool c_project_capabilities::has(e_capability capability) const
{
    return capability == e_capability::none || (m_mask & capability_bit(capability)) != 0;
}

bool c_project_capabilities::has_any(capability_mask_t mask) const
{
    return mask == 0 || (m_mask & mask) != 0;
}

capability_mask_t c_project_capabilities::mask() const
{
    return m_mask;
}

void c_project_capabilities::refresh()
{
    const capability_mask_t mask = detect(m_root);
    update_watch();
    if (mask != m_mask)
    {
        m_mask = mask;
        emit changed(m_mask);
    }
}

void c_project_capabilities::update_watch()
{
    if (!m_watcher->directories().isEmpty())
    {
        m_watcher->removePaths(m_watcher->directories());
    }
    if (m_root.isEmpty())
    {
        return;
    }
    QStringList paths { m_root };
    for (const char* sub : { ".idea", "src" })
    {
        const QString path = QDir(m_root).filePath(QLatin1String(sub));
        if (QFileInfo(path).isDir())
        {
            paths << path;
        }
    }
    m_watcher->addPaths(paths);
}

capability_mask_t c_project_capabilities::detect(const QString& root)
{
    capability_mask_t mask = capability_bit(e_capability::database);
    if (root.isEmpty() || !QFileInfo(root).isDir())
    {
        return mask;
    }
    mask |= capability_bit(e_capability::project);
    const QDir dir(root);
    const auto exists = [&dir](std::initializer_list<const char*> names)
    {
        for (const char* name : names)
        {
            if (dir.exists(QLatin1String(name)))
            {
                return true;
            }
        }
        return false;
    };
    const auto set_if = [&mask](bool condition, e_capability capability)
    {
        if (condition)
        {
            mask |= capability_bit(capability);
        }
    };
    set_if(exists({ "CMakeLists.txt" }), e_capability::cmake);
    set_if(exists({ "Makefile", "makefile", "GNUmakefile" }), e_capability::makefile);
    set_if(exists({ "meson.build" }), e_capability::meson);
    set_if(exists({ "build.gradle", "build.gradle.kts", "settings.gradle", "settings.gradle.kts" }),
           e_capability::gradle);
    set_if(exists({ "pom.xml" }), e_capability::maven);
    set_if(!dir.entryList({ QStringLiteral("*.sln"), QStringLiteral("*.slnx"), QStringLiteral("*.csproj"),
                            QStringLiteral("*.fsproj"), QStringLiteral("*.vbproj") },
                          QDir::Files)
                .isEmpty(),
           e_capability::dotnet);
    set_if(exists({ "package.json" }), e_capability::node);
    set_if(exists({ "tsconfig.json" }), e_capability::typescript);
    set_if(exists({ "pyproject.toml", "setup.py", "setup.cfg", "requirements.txt", "Pipfile" }), e_capability::python);
    set_if(exists({ "Cargo.toml" }), e_capability::rust);
    set_if(exists({ "go.mod" }), e_capability::go);
    set_if(exists({ ".git" }), e_capability::git);
    set_if(
        exists({ "Dockerfile", "compose.yaml", "compose.yml", "docker-compose.yml", "docker-compose.yaml" }) ||
            !dir.entryList({ QStringLiteral("*.Dockerfile"), QStringLiteral("Dockerfile.*") }, QDir::Files).isEmpty(),
        e_capability::docker);
    set_if(exists({ ".idea/dataSources.xml" }), e_capability::sql);

    scan_sources(root, mask);

    if (mask & (capability_bit(e_capability::gradle) | capability_bit(e_capability::maven) |
                capability_bit(e_capability::java) | capability_bit(e_capability::kotlin)))
    {
        mask |= capability_bit(e_capability::jvm);
    }
    if (mask & (capability_bit(e_capability::cmake) | capability_bit(e_capability::meson)))
    {
        mask |= capability_bit(e_capability::cpp);
    }
    return mask;
}

QString c_project_capabilities::name(e_capability capability)
{
    static const char* const c_names[] = { "none",       "project", "cmake",    "makefile", "meson",  "gradle",
                                           "maven",      "jvm",     "java",     "kotlin",   "dotnet", "node",
                                           "typescript", "python",  "rust",     "go",       "cpp",    "git",
                                           "docker",     "tests",   "database", "sql" };
    static_assert(sizeof(c_names) / sizeof(c_names[0]) == static_cast<size_t>(e_capability::count));
    return QLatin1String(c_names[static_cast<int>(capability)]);
}

QStringList c_project_capabilities::names(capability_mask_t mask)
{
    QStringList result;
    for (int i = 1; i < static_cast<int>(e_capability::count); ++i)
    {
        if (mask & capability_bit(static_cast<e_capability>(i)))
        {
            result << name(static_cast<e_capability>(i));
        }
    }
    return result;
}

} // namespace ts_ide
