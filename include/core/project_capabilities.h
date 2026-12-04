/**
 * @file core/project_capabilities.h
 * @brief Languages, build systems and integrations detected in the open project.
 *
 * The reference ships one IDE per language; this IDE combines them and shows only what fits the open project.
 * c_project_capabilities detects the project's capabilities from root markers (CMakeLists.txt, pom.xml, *.sln,
 * package.json, ...), re-detects them when markers appear or disappear and answers cheap has() queries.
 */
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <cstdint>

class QFileSystemWatcher;
class QTimer;

namespace ts_ide
{

/**
 * @brief One capability of the open project.
 */
enum class e_capability : std::uint8_t
{
    none,       ///< No requirement (always satisfied).
    project,    ///< A project directory is open.
    cmake,      ///< CMakeLists.txt in the root.
    makefile,   ///< Makefile / GNUmakefile / makefile in the root.
    meson,      ///< meson.build in the root.
    gradle,     ///< build.gradle(.kts) or settings.gradle(.kts) in the root.
    maven,      ///< pom.xml in the root.
    jvm,        ///< Gradle, Maven or Java / Kotlin sources.
    java,       ///< Java sources (*.java) in the project.
    kotlin,     ///< Kotlin sources (*.kt, *.kts) in the project.
    dotnet,     ///< A .sln / .slnx / .csproj / .fsproj / .vbproj in the root.
    node,       ///< package.json in the root.
    typescript, ///< tsconfig.json in the root (or *.ts sources next to package.json).
    python,     ///< pyproject.toml, setup.py, requirements.txt, Pipfile or *.py sources.
    rust,       ///< Cargo.toml in the root.
    go,         ///< go.mod in the root.
    cpp,        ///< C / C++ sources or a C/C++ build system (CMake, Makefile, Meson).
    git,        ///< A .git directory (or file) in the root.
    docker,     ///< Dockerfile, *.Dockerfile or compose.yaml / docker-compose.yml in the root.
    tests,      ///< A test directory (test, tests, src/test, __tests__) or test sources.
    database,   ///< Database support (always available, like the reference IDEA Ultimate / DataGrip).
    sql,        ///< *.sql files or a .idea/dataSources.xml in the project.
    count       ///< Number of capabilities.
};

/**
 * @brief Bit set of capabilities (bit i = e_capability i).
 */
using capability_mask_t = std::uint32_t;

/**
 * @brief Returns the mask bit of a capability.
 * @param capability Capability.
 * @return Mask with exactly that bit set (0 for e_capability::none).
 */
constexpr capability_mask_t capability_bit(e_capability capability)
{
    return capability == e_capability::none ? 0u : (1u << static_cast<unsigned>(capability));
}

/**
 * @brief Detects and watches the capabilities of the open project.
 *
 * One instance per process (instance()); c_ide_view calls set_root() when a project opens.
 */
class c_project_capabilities : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Returns the process-wide instance.
     * @return Capability model of the open project.
     */
    static c_project_capabilities* instance();

    /**
     * @brief Detects the capabilities of a project root synchronously and starts watching its markers.
     * @param root Absolute project directory (empty = no project).
     */
    void set_root(const QString& root);

    /**
     * @brief Returns the watched project root.
     * @return Root directory (empty without project).
     */
    QString root() const;

    /**
     * @brief Returns whether the open project has a capability (cheap bit test).
     * @param capability Capability; e_capability::none is always satisfied.
     * @return True when present.
     */
    bool has(e_capability capability) const;

    /**
     * @brief Returns whether the project has any capability of a mask.
     * @param mask Capability bits (0 = always true).
     * @return True when the mask is empty or one of its bits is present.
     */
    bool has_any(capability_mask_t mask) const;

    /**
     * @brief Returns the detected capability bits.
     * @return Capability mask.
     */
    capability_mask_t mask() const;

    /**
     * @brief Re-detects immediately (normally triggered by the file watcher).
     */
    void refresh();

    /**
     * @brief Detects the capabilities of a directory without watching it (used by tests and tools).
     * @param root Absolute project directory.
     * @return Capability mask.
     */
    static capability_mask_t detect(const QString& root);

    /**
     * @brief Returns the identifier of a capability, e.g. "cmake".
     * @param capability Capability.
     * @return Lower-case name.
     */
    static QString name(e_capability capability);

    /**
     * @brief Returns the names of the capabilities of a mask.
     * @param mask Capability bits.
     * @return Names in enum order.
     */
    static QStringList names(capability_mask_t mask);

signals:
    /**
     * @brief Emitted after the capability mask changed (project switch or marker added / removed).
     * @param mask New capability mask.
     */
    void changed(capability_mask_t mask);

private:
    /**
     * @brief Creates the model.
     * @param parent Owning object.
     */
    explicit c_project_capabilities(QObject* parent = nullptr);

    /**
     * @brief Points the file watcher at the root and its marker sub-directories.
     */
    void update_watch();

    QString m_root;                          ///< Watched project root.
    capability_mask_t m_mask = 0;            ///< Detected capabilities.
    QFileSystemWatcher* m_watcher = nullptr; ///< Watches the root directory (and src/, .idea/).
    QTimer* m_debounce = nullptr;            ///< Coalesces bursts of file system events.
};

} // namespace ts_ide
