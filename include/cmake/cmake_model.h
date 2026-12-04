/**
 * @file cmake/cmake_model.h
 * @brief the reference CMake project model: toolchains (global), CMake profiles (per project), the CMake File API
 *        and the command lines derived from them.
 */
#pragma once

#include <QMap>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <vector>

namespace ts_ide
{

/** @brief Generator value meaning "Let CMake decide" (no -G passed). */
inline constexpr const char* k_let_cmake_decide = "<let cmake decide>";

/**
 * @brief Kind of a toolchain, as in the reference' "+" menu of Settings → Toolchains.
 */
enum class e_toolchain_kind
{
    mingw,         ///< MinGW (Windows).
    cygwin,        ///< Cygwin (Windows).
    visual_studio, ///< Visual Studio / MSVC (Windows).
    wsl,           ///< Windows Subsystem for Linux.
    system,        ///< Compilers found on the system (Linux / macOS).
    remote_host,   ///< Remote host (not implemented).
    docker         ///< Docker (not implemented).
};

/**
 * @brief One toolchain (Settings → Build, Execution, Deployment → Toolchains).
 *
 * Empty tool fields mean "detect automatically" (the reference grey "Detected: ..." placeholder).
 */
struct toolchain_t
{
    QString name;                                ///< Display name ("MinGW", "Visual Studio").
    e_toolchain_kind kind = e_toolchain_kind::system; ///< Kind.
    QString toolset;                             ///< MinGW / Cygwin / VS installation directory, WSL distribution.
    QString architecture = QStringLiteral("amd64"); ///< VS: amd64, x86, arm64, amd64_x86, amd64_arm64.
    QString platform;                            ///< VS: store / uwp / empty.
    QString sdk_version;                         ///< VS: Windows SDK version (empty = default).
    QString cmake;                               ///< CMake executable (empty = "Bundled").
    QString build_tool;                          ///< Make / Ninja executable (empty = detect).
    QString c_compiler;                          ///< C compiler (empty = detect).
    QString cxx_compiler;                        ///< C++ compiler (empty = detect).
    QString debugger;                            ///< Debugger (empty = bundled).
    QString environment_file;                    ///< "Add environment → From file" script (empty = none).

    /** @return Display name of a kind ("Visual Studio"). */
    static QString kind_name(e_toolchain_kind kind);
    /** @return Stable identifier of a kind ("visual_studio"). */
    static QString kind_id(e_toolchain_kind kind);
    /** @return Kind for an identifier (system if unknown). */
    static e_toolchain_kind kind_from_id(const QString& id);
    /** @return Icon resource name for a kind. */
    static QString kind_icon(e_toolchain_kind kind);
    /** @return True when the kind is implemented (others are listed but disabled). */
    static bool kind_supported(e_toolchain_kind kind);
    /** @return Kinds in the reference "+" menu order. */
    static std::vector<e_toolchain_kind> all_kinds();
};

/**
 * @brief Global toolchain list, persisted in QSettings ("toolchains" JSON).
 */
class c_toolchains
{
public:
    /**
     * @brief Loads the toolchains; detects them on first use.
     * @return Toolchains, the first one is the default.
     */
    static std::vector<toolchain_t> load();

    /**
     * @brief Persists the toolchains.
     * @param toolchains Toolchains (first = default).
     */
    static void save(const std::vector<toolchain_t>& toolchains);

    /**
     * @brief Auto-detects toolchains (Visual Studio via vswhere, MinGW via PATH, system compilers).
     * @return Detected toolchains.
     */
    static std::vector<toolchain_t> detect();

    /**
     * @brief Creates a toolchain of a kind with detected defaults.
     * @param kind Kind.
     * @return Toolchain.
     */
    static toolchain_t create(e_toolchain_kind kind);

    /**
     * @brief Finds a toolchain by name; empty name or unknown returns the default.
     * @param toolchains List.
     * @param name       Name.
     * @return Pointer or nullptr if the list is empty.
     */
    static const toolchain_t* find(const std::vector<toolchain_t>& toolchains, const QString& name);

    /** @return CMake executable used by a toolchain ("Bundled" = VS-bundled or PATH). */
    static QString cmake_program(const toolchain_t& toolchain);
    /** @return Build tool used by a toolchain (ninja / make), may be empty. */
    static QString build_tool(const toolchain_t& toolchain);
    /** @return C compiler used by a toolchain, may be empty. */
    static QString c_compiler(const toolchain_t& toolchain);
    /** @return C++ compiler used by a toolchain, may be empty. */
    static QString cxx_compiler(const toolchain_t& toolchain);
    /** @return Debugger shown for a toolchain ("Bundled GDB" / "Bundled LLDB" or path). */
    static QString debugger_name(const toolchain_t& toolchain);
    /**
     * @brief Debugger executable of a toolchain ("Bundled GDB" resolves to gdb on PATH, "Bundled LLDB" to lldb).
     * @param toolchain Toolchain.
     * @return Executable path, empty if not found.
     */
    static QString debugger_program(const toolchain_t& toolchain);

    /**
     * @brief Returns "cmake version" / "g++ version" output's version number (cached).
     * @param program Executable.
     * @return Version or empty.
     */
    static QString tool_version(const QString& program);

    /**
     * @brief Version of the toolset (VS major version / MinGW gcc version), or empty.
     * @param toolchain Toolchain.
     * @return Version text.
     */
    static QString toolset_version(const toolchain_t& toolchain);

    /**
     * @brief Process environment for building with the toolchain (vcvarsall for Visual Studio, PATH for MinGW,
     *        "From file" script). Cached per toolchain.
     * @param toolchain Toolchain.
     * @return Environment.
     */
    static QProcessEnvironment environment(const toolchain_t& toolchain);

    /** @return Installed Visual Studio directories (vswhere). */
    static QStringList visual_studio_installations();

    /** @brief Forgets cached environments and versions. */
    static void clear_cache();
};

/**
 * @brief A CMake profile (Settings → Build, Execution, Deployment → CMake).
 */
struct cmake_profile_t
{
    bool enabled = true;                         ///< "Enable profile".
    QString name = QStringLiteral("Debug");      ///< Name.
    bool shared = false;                         ///< "Share": stored in the project file (else workspace).
    QString build_type = QStringLiteral("Debug"); ///< CMAKE_BUILD_TYPE.
    QString toolchain;                           ///< Toolchain name (empty = "Use default").
    QString generator;                           ///< Generator (empty = "Use default").
    QString options;                             ///< Extra CMake options.
    QString build_directory;                     ///< Build directory (empty = cmake-build-<name>).
    QString build_options;                       ///< Build options (empty = "-j <cores>").
    QString environment;                         ///< "KEY=value;KEY2=value2".

    /** @return Default build directory for a profile name ("cmake-build-debug"). */
    static QString default_build_directory(const QString& name);
    /** @return Default build options ("-j <cores>"). */
    static QString default_build_options();
    /**
     * @brief Absolute build directory.
     * @param project_root Project root.
     * @return Directory.
     */
    QString build_path(const QString& project_root) const;
};

/**
 * @brief The CMake settings of one project, persisted in .tside/cmake.json (shared profiles) and
 *        .tside/workspace_cmake.json (local profiles, selection, reload flag).
 */
struct cmake_project_t
{
    bool reload_on_edit = false;           ///< "Reload CMake project on editing CMakeLists.txt ...".
    std::vector<cmake_profile_t> profiles; ///< Profiles in display order.
    QString selected;                      ///< Active profile name.

    /**
     * @brief Loads the settings of a project (a "Debug" profile if none exist).
     * @param project_root Project root.
     * @return Settings.
     */
    static cmake_project_t load(const QString& project_root);

    /**
     * @brief Writes the settings.
     * @param project_root Project root.
     */
    void save(const QString& project_root) const;

    /** @return The active enabled profile (or the first enabled), nullptr if none. */
    const cmake_profile_t* active() const;

    /** @return Enabled profiles. */
    std::vector<const cmake_profile_t*> enabled() const;
};

/**
 * @brief A target reported by the CMake File API.
 */
struct cmake_target_t
{
    QString name;      ///< Target name.
    QString type;      ///< EXECUTABLE, STATIC_LIBRARY, SHARED_LIBRARY, UTILITY ...
    QString artifact;  ///< Absolute path of the main artifact (empty for utility targets).
};

/**
 * @brief One entry of CMakeCache.txt.
 */
struct cmake_cache_entry_t
{
    QString name;          ///< Variable name.
    QString type;          ///< BOOL, STRING, PATH, FILEPATH, INTERNAL, STATIC, UNINITIALIZED.
    QString value;         ///< Value.
    QString help;          ///< Doc string.
    bool advanced = false; ///< Marked as advanced.
};

/**
 * @brief CMake command line generation and build-directory introspection.
 */
class c_cmake
{
public:
    /**
     * @brief Default generator of a toolchain ("Ninja" if ninja is available, else the native Makefiles).
     * @param toolchain Toolchain.
     * @return Generator name.
     */
    static QString default_generator(const toolchain_t& toolchain);

    /** @return Generators offered in the profile combo. */
    static QStringList generators();

    /**
     * @brief Arguments for configuring (without the cmake executable).
     * @param profile      Profile.
     * @param toolchain    Toolchain.
     * @param project_root Source directory.
     * @return Arguments.
     */
    static QStringList configure_arguments(const cmake_profile_t& profile, const toolchain_t& toolchain,
                                           const QString& project_root);

    /**
     * @brief Arguments for building a target (empty target = all).
     * @param profile      Profile.
     * @param project_root Project root.
     * @param target       Target name.
     * @return Arguments.
     */
    static QStringList build_arguments(const cmake_profile_t& profile, const QString& project_root,
                                       const QString& target);

    /**
     * @brief Environment for configure / build: toolchain environment plus the profile's variables.
     * @param profile   Profile.
     * @param toolchain Toolchain.
     * @return Environment.
     */
    static QProcessEnvironment environment(const cmake_profile_t& profile, const toolchain_t& toolchain);

    /**
     * @brief Writes the File API codemodel query into a build directory.
     * @param build_directory Build directory.
     */
    static void write_file_api_query(const QString& build_directory);

    /**
     * @brief Reads targets from the newest File API reply.
     * @param build_directory Build directory.
     * @return Targets (empty if the project has not been configured).
     */
    static std::vector<cmake_target_t> targets(const QString& build_directory);

    /**
     * @brief Parses CMakeCache.txt.
     * @param build_directory Build directory.
     * @return Entries (INTERNAL / STATIC skipped).
     */
    static std::vector<cmake_cache_entry_t> cache(const QString& build_directory);

    /**
     * @brief Splits a command-line string honouring quotes.
     * @param text Text.
     * @return Arguments.
     */
    static QStringList split_arguments(const QString& text);

    /**
     * @brief Parses "KEY=value;KEY2=value2".
     * @param text Text.
     * @return Map.
     */
    static QMap<QString, QString> parse_environment(const QString& text);
};

} // namespace ts_ide
