/**
 * @file run/run_configuration.h
 * @brief Run configurations (like IntelliJ's "Run/Debug Configurations"): data model, persistence,
 *        auto-detection and translation into shell commands.
 */
#pragma once

#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace ts_ide
{

/**
 * @brief Kind of a run configuration. Each type has its own form in the editor dialog.
 */
enum class e_config_type
{
    application,       ///< Any native executable.
    cmake_application, ///< A CMake executable target (built before running).
    python,            ///< Python script or module.
    node,              ///< Node.js script (JavaScript / TypeScript via tsx).
    npm,               ///< npm script from package.json.
    java,              ///< Java main class, single .java file or .jar.
    maven,             ///< Maven goals.
    gradle,            ///< Gradle tasks.
    cargo,             ///< Cargo command (run, test, build …).
    go,                ///< go run / go test on a package, file or directory.
    dotnet,            ///< dotnet run / test / build.
    shell_script,      ///< Shell script file or inline script text.
    make,              ///< Makefile targets.
    compound,          ///< Several configurations started together.
    google_test,       ///< Google Test executable of a CMake target (filter in options).
    catch_test,        ///< Catch executable of a CMake target (test spec in options).
    doctest,           ///< Doctest executable of a CMake target (test case filter in options).
    ctest,             ///< CTest Application: runs ctest in the profile's build directory.
    custom_build,      ///< Custom Build Application: a build command, then an executable.
    dotnet_launch_profile ///< .NET Launch Settings Profile: dotnet run with a launchSettings.json profile.
};

/**
 * @brief One "before launch" step executed before the configuration starts.
 *
 * Encoded as text: "build" (build the project), "config:<name>" (run another configuration
 * to completion) or "cmd:<shell command>".
 */
using before_launch_t = QString;

/**
 * @brief A single run configuration.
 *
 * The generic fields are interpreted per type (see c_run_configurations_dialog for the labels):
 *
 * | Type              | program               | extra                       | options                 | interpreter |
 * mode                      |
 * |-------------------|-----------------------|-----------------------------|-------------------------|----------------|---------------------------|
 * | application       | executable            | –                           | –                       | – | – | |
 * cmake_application | executable override   | target                      | extra CMake args        | –              |
 * build type                | | python            | script / module       | –                           | interpreter
 * options     | python binary  | "script" / "module"       | | node              | JS / TS file          | – | node
 * options            | node binary    | –                         | | npm               | package.json dir      |
 * script name                 | –                       | npm / pnpm …   | command (run, install …)  | | java | main
 * class/.java/.jar | classpath                   | VM options              | java binary    | – | | maven             |
 * –                     | goals                       | –                       | mvn            | – | | gradle | – |
 * tasks                       | –                       | gradle(w)      | –                         | | cargo | – |
 * command ("run", "test" …)   | cargo options           | cargo          | –                         | | go | package /
 * file / dir  | –                           | go tool arguments       | go             | "run" / "test" / "build"  | |
 * dotnet            | project path          | command (run, test, build)  | –                       | dotnet         |
 * –                         | | shell_script      | script file           | inline script text          | interpreter
 * options     | bash / zsh …   | "file" / "text"           | | make              | Makefile              | targets |
 * make options            | make           | –                         | | compound          | –                     |
 * –                           | –                       | –              | –                         |
 */
struct run_configuration_t
{
    QString name;                                    ///< Unique display name.
    e_config_type type = e_config_type::application; ///< Configuration type.
    QString program;                                 ///< Main target (see table).
    QString arguments;                               ///< Program / application arguments.
    QString options;                                 ///< Interpreter / VM / tool options.
    QString interpreter;                             ///< Interpreter or tool binary (empty = default).
    QString extra;                                   ///< Type-specific value (target, script, goals …).
    QString mode;                                    ///< Type-specific mode (see table).
    QString working_directory;    ///< Working directory ($PROJECT_DIR$ allowed; empty = project root).
    QString environment;          ///< "KEY=value;KEY2=value2".
    QStringList before_launch;    ///< Before-launch steps, executed in order.
    QStringList compound_members; ///< Names of the configurations a compound starts.
    bool allow_parallel = false;  ///< Allow multiple running instances.
    bool shared = true;           ///< Stored in the project file (else workspace-local).
    bool temporary = false;       ///< Created on the fly (gutter / "Run file"); replaced on next temp run.
    QString folder;               ///< Folder inside the type node of the dialog tree (empty = none).
    bool redirect_input = false;  ///< "Redirect input from".
    QString input_file;           ///< File used when redirect_input is set.
    bool run_as_admin = false;    ///< "Run with Administrator privileges".
    bool external_console = false; ///< "Run in external console".
    bool emulate_terminal = false; ///< "Emulate terminal in the output console".
    bool show_page = false;       ///< Before launch: "Show this page".
    bool activate_tool_window = true; ///< Before launch: "Activate tool window".
    bool focus_tool_window = false;   ///< Before launch: "Focus tool window".

    /**
     * @brief Human-readable name of a type ("CMake Application").
     * @param type Type.
     * @return Display name.
     */
    static QString type_name(e_config_type type);

    /**
     * @brief Stable identifier of a type used in the JSON file ("cmake_application").
     * @param type Type.
     * @return Identifier.
     */
    static QString type_id(e_config_type type);

    /**
     * @brief Parses a type identifier.
     * @param id Identifier.
     * @return Type (application if unknown).
     */
    static e_config_type type_from_id(const QString& id);

    /**
     * @brief SVG icon resource name for a type.
     * @param type Type.
     * @return Icon name inside ":/icons/".
     */
    static QString type_icon(e_config_type type);

    /**
     * @brief All types in menu order.
     * @return Types.
     */
    static std::vector<e_config_type> all_types();

    /**
     * @brief Creates a configuration pre-filled with sensible defaults for a type.
     * @param type Type.
     * @param name Name.
     * @return New configuration.
     */
    static run_configuration_t create(e_config_type type, const QString& name);
};

/**
 * @brief Holds the configurations of one project and persists them.
 *
 * Shared configurations live in "<project>/.tside/run_configurations.json" (commit it to share with the team);
 * local ones and the selection live in "<project>/.tside/workspace.json".
 */
class c_run_configuration_store
{
public:
    /**
     * @brief Loads the configurations of a project; auto-detects them if no file exists yet.
     * @param project_root Project directory (empty = no project).
     */
    void load(const QString& project_root);

    /**
     * @brief Writes the configuration files.
     */
    void save() const;

    /**
     * @brief Returns all configurations.
     * @return Configurations in display order.
     */
    const std::vector<run_configuration_t>& configurations() const;

    /**
     * @brief Replaces all configurations (used by the editor dialog).
     * @param configurations New list.
     */
    void set_configurations(const std::vector<run_configuration_t>& configurations);

    /**
     * @brief Finds a configuration by name.
     * @param name Name.
     * @return Pointer or nullptr.
     */
    const run_configuration_t* find(const QString& name) const;

    /**
     * @brief Adds (or replaces) the single temporary configuration.
     * @param configuration Temporary configuration.
     */
    void set_temporary(run_configuration_t configuration);

    /**
     * @brief Returns the selected configuration name (empty = "Current File").
     * @return Selection.
     */
    QString selected() const;

    /**
     * @brief Changes the selection.
     * @param name Configuration name (empty = "Current File").
     */
    void set_selected(const QString& name);

    /**
     * @brief Generates configurations from the project's build files (CMake targets, npm scripts …).
     * @param project_root Project directory.
     * @return Detected configurations.
     */
    static std::vector<run_configuration_t> detect(const QString& project_root);

    /**
     * @brief Creates a CMake Application configuration for every CMake target seen for the first time.
     *
     * Called after each CMake reload, like the reference does. Targets that were seen before are remembered in the
     * workspace file, so a deleted configuration is not created again.
     * @param targets Targets of the reloaded CMake model.
     * @return True if configurations were added.
     */
    bool sync_cmake_targets(const QStringList& targets);
    /**
     * @brief Creates the "All CTest" configuration once per project, like the reference does when tests are found.
     * @return True if it was added.
     */
    bool ensure_all_ctest();
    /**
     * @brief Lists the executable targets declared in CMakeLists.txt files.
     * @param project_root Project directory.
     * @return Target names.
     */
    static QStringList cmake_targets(const QString& project_root);

    /**
     * @brief Installs a provider for CMake targets (CMake File API); used by cmake_targets() when set.
     * @param provider Returns target names.
     */
    static void set_cmake_target_provider(std::function<QStringList()> provider);

    /**
     * @brief Lists the scripts of a package.json.
     * @param directory Directory containing package.json.
     * @return Script names.
     */
    static QStringList npm_scripts(const QString& directory);

    /**
     * @brief Translates a configuration (including its before-launch steps) into one bash command line.
     * @param configuration Configuration.
     * @param project_root  Project directory.
     * @param build_command Command used for the "build" before-launch step.
     * @param error         Receives a message when the configuration is incomplete.
     * @return Command line (empty on error).
     */
    QString command_line(const run_configuration_t& configuration, const QString& project_root,
                         const QString& build_command, QString& error) const;

    /**
     * @brief Resolves the working directory of a configuration.
     * @param configuration Configuration.
     * @param project_root  Project directory.
     * @return Absolute directory.
     */
    static QString working_directory(const run_configuration_t& configuration, const QString& project_root);

    /**
     * @brief Creates a temporary configuration that runs a file (gutter ▶ / "Run File").
     * @param file_path    File to run.
     * @param project_root Project directory.
     * @return Configuration (type chosen from the extension), or one with empty name if unsupported.
     */
    static run_configuration_t for_file(const QString& file_path, const QString& project_root);

    /**
     * @brief Loads the configuration templates (one per type, "Edit configuration templates...").
     *
     * Stored in "<project>/.tside/run_templates.json"; types without a stored template get the defaults.
     * @param project_root Project directory.
     * @return Templates in all_types() order (name = type name).
     */
    static std::vector<run_configuration_t> load_templates(const QString& project_root);

    /**
     * @brief Writes the configuration templates.
     * @param project_root Project directory.
     * @param templates    Templates.
     */
    static void save_templates(const QString& project_root, const std::vector<run_configuration_t>& templates);

    /**
     * @brief Creates a new configuration from the template of a type.
     * @param project_root Project directory.
     * @param type         Type.
     * @param name         Name of the new configuration.
     * @return Configuration.
     */
    static run_configuration_t from_template(const QString& project_root, e_config_type type, const QString& name);

private:
    /**
     * @brief Builds the command of the configuration itself (without before-launch steps).
     * @param configuration Configuration.
     * @param project_root  Project directory.
     * @param error         Receives a message when incomplete.
     * @return Command.
     */
    QString main_command(const run_configuration_t& configuration, const QString& project_root, QString& error) const;

    QString m_root;                           ///< Project directory.
    std::vector<run_configuration_t> m_items; ///< Configurations.
    QString m_selected;                       ///< Selected configuration.
    QStringList m_known_targets;              ///< CMake targets that already had a configuration created.
};

} // namespace ts_ide
