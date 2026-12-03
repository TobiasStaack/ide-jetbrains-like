/**
 * @file dialogs/cpp_settings_pages.h
 * @brief IDE-style settings pages: Languages & Frameworks › C/C++ (Clangd, Clang-Tidy) and
 *        Build, Execution, Deployment › Compilation Database, Custom Build Targets, Makefile, Debugger.
 */
#pragma once

#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

class QSettings;
class QRadioButton;
class QTreeWidget;

class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QSpinBox;

namespace ts_ide
{

class c_settings_dialog;

/**
 * @brief Values of Settings › Languages & Frameworks › C/C++ › Code Generation and the code style keys used by
 *        the C++ generators (Generate popup, Document, New C++ Class / Header).
 */
struct cpp_codegen_t
{
    int default_body = 0;              ///< 0 empty, 1 return default value, 2 throw std::logic_error, 3 uncompilable.
    int special_body = 0;              ///< Ctors/dtors: 0 "= default", 1 "{}", 2 without body.
    bool call_overridden = true;       ///< Call the overridden function from an overriding one.
    bool default_operators = true;     ///< Generate default operator implementations.
    QString comment_style;             ///< "/**", "/*!", "///" or "//!".
    QString tag_prefix;                ///< "@param" or "\param".
    bool add_brief = false;            ///< Add the @brief tag.
    bool pragma_once = false;          ///< Header guard: "#pragma once" instead of #ifndef.
    QString guard_pattern;             ///< #ifndef pattern (${PROJECT_NAME}, ${FILE_NAME}, ${EXT}).
    QString getter_prefix;             ///< Getter prefix ("get"); empty = property name only.
    QString setter_prefix;             ///< Setter prefix ("set").
    bool snake_case_accessors = false; ///< get_value / set_value instead of getValue / setValue.

    /**
     * @brief Reads the stored values (defaults like the reference).
     * @return Settings.
     */
    static cpp_codegen_t load();
};

/**
 * @brief One "Custom Build Target" (Build, Execution, Deployment › Custom Build Targets).
 */
struct custom_build_target_t
{
    QString name;      ///< Target name.
    QString toolchain; ///< Toolchain name (empty = default).
    QString build;     ///< Build command.
    QString clean;     ///< Clean command.
};

/**
 * @brief Creates the C/C++ and build-related settings pages and persists their values (QSettings "cpp/…").
 *
 * The pages are created on construction; the owner adds them to its page tree and calls save() on Apply/OK.
 */
class c_cpp_settings_pages : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates all pages.
     * @param project_root Current project (used for the empty-state detection of Makefile / compile_commands).
     * @param parent       QObject parent.
     */
    explicit c_cpp_settings_pages(const QString& project_root, QObject* parent = nullptr);

    /** @brief Writes all values to the settings store. */
    void save() const;

    /** @return Serialised Custom Build Targets as edited (modification detection). */
    QString custom_targets_fingerprint();

    /** @brief Discards edits to the Custom Build Targets and reloads the stored ones. */
    void revert_custom_targets();

    /** @return Languages & Frameworks › C/C++ overview page (links to the sub pages). */
    QWidget* cpp_page() const { return m_cpp; }
    /** @return C/C++ › Clangd. */
    QWidget* clangd_page() const { return m_clangd; }
    /** @return C/C++ › Clang-Tidy. */
    QWidget* clang_tidy_page() const { return m_clang_tidy; }
    /** @return Build › Compilation Database. */
    QWidget* compilation_database_page() const { return m_compdb; }
    /** @return Build › Custom Build Targets. */
    QWidget* custom_targets_page() const { return m_custom; }
    /** @return Build › Makefile. */
    QWidget* makefile_page() const { return m_makefile; }
    /** @return Build › Debugger. */
    QWidget* debugger_page() const { return m_debugger; }
    /** @return Build › Debugger › Data Views. */
    QWidget* data_views_page() const { return m_data_views; }
    /** @return Build › Debugger › Stepping. */
    QWidget* stepping_page() const { return m_stepping; }
    /** @return Build › Debugger › Symbol Servers. */
    QWidget* symbol_servers_page() const { return m_symbols; }

    /**
     * @brief Reads the stored Custom Build Targets.
     * @return Targets.
     */
    static std::vector<custom_build_target_t> custom_targets();

    /** @return Whether clangd should run clang-tidy ("Use clang-tidy via clangd"). */
    static bool clangd_uses_clang_tidy();

    /**
     * @brief Process environment for clangd that applies Settings › C/C++ › Clangd: the diagnostic flags become
     *        "CompileFlags: Add" and disabled diagnostics "Diagnostics: Suppress" in a generated user config.yaml
     *        (merged after the user's own clangd config).
     * @return Environment for the clangd process.
     */
    static QProcessEnvironment clangd_environment();

    /**
     * @brief Registers all Build, Execution, Deployment and Languages & Frameworks › C/C++ pages owned by this
     *        object, in the reference order.
     * @param dialog             Settings dialog.
     * @param after_toolchains   Registers the pages that sit between Toolchains and Compilation Database (CMake).
     * @param register_build_tools Registers "Build Tools" at its reference position.
     */
    void register_build_pages(c_settings_dialog* dialog, const std::function<void()>& after_toolchains,
                              const std::function<void()>& register_build_tools);

    /**
     * @brief Registers Languages & Frameworks › C/C++ and its children.
     * @param dialog Settings dialog.
     */
    void register_language_pages(c_settings_dialog* dialog);

    /**
     * @brief Serialised state of the pages without a generic widget scan (Order of #includes table).
     * @return Fingerprint.
     */
    QString includes_fingerprint() const;

signals:
    /**
     * @brief A link on the C/C++ overview page was clicked.
     * @param title Title of the page to open.
     */
    void open_page(const QString& title);

private:
    /** @brief Shows the selected custom target in the detail form. */
    void show_custom_target(int row);

    /** @brief Copies the detail form into the selected custom target. */
    void store_custom_target();

    /** @brief Builds the C/C++ General, Code Generation and Order of #includes pages. */
    void build_language_pages();

    /** @brief Builds Custom Compiler, Meson, Coverage, Deployment, Dynamic Analysis Tools, Embedded, Run Targets. */
    void build_extra_build_pages();

    /** @brief Fills the Order of #includes table from the stored rules. */
    void load_include_rules();

    /**
     * @brief Check box bound to a settings key (written by save()).
     */
    QCheckBox* bound_check(QWidget* parent, const QString& text, const QString& key, bool fallback);

    /**
     * @brief Radio group bound to an integer key; returns the buttons in order.
     */
    std::vector<QRadioButton*> bound_radios(QWidget* parent, const QStringList& texts, const QString& key,
                                            int fallback);

    /**
     * @brief Line edit bound to a string key.
     */
    QLineEdit* bound_line(QWidget* parent, const QString& key, const QString& fallback);

    /**
     * @brief Combo box bound to a string key (current text).
     */
    QComboBox* bound_combo(QWidget* parent, const QStringList& items, const QString& key, const QString& fallback,
                           bool editable = false);

    std::vector<std::function<void(QSettings&)>> m_savers; ///< Writers of the bound controls.
    QString m_root;                                          ///< Project directory.
    QWidget* m_general = nullptr;          ///< C/C++ › General.
    QWidget* m_codegen = nullptr;          ///< C/C++ › Code Generation.
    QWidget* m_includes = nullptr;         ///< C/C++ › Order of #includes.
    QTreeWidget* m_include_rules = nullptr; ///< Sort order table.
    QWidget* m_custom_compiler = nullptr;  ///< Toolchains › Custom Compiler.
    QWidget* m_meson = nullptr;            ///< Meson.
    QWidget* m_coverage = nullptr;         ///< Coverage.
    QWidget* m_deployment = nullptr;       ///< Deployment.
    QWidget* m_dynamic = nullptr;          ///< Dynamic Analysis Tools.
    QWidget* m_valgrind = nullptr;         ///< Dynamic Analysis Tools › Valgrind.
    QWidget* m_sanitizers = nullptr;       ///< Dynamic Analysis Tools › Sanitizers.
    QWidget* m_profiler = nullptr;         ///< Dynamic Analysis Tools › Profiler.
    QWidget* m_embedded = nullptr;         ///< Embedded Development.
    QWidget* m_run_targets = nullptr;      ///< Run Targets.

    QWidget* m_cpp = nullptr;          ///< C/C++ overview.
    QWidget* m_clangd = nullptr;       ///< Clangd page.
    QWidget* m_clang_tidy = nullptr;   ///< Clang-Tidy page.
    QWidget* m_compdb = nullptr;       ///< Compilation Database page.
    QWidget* m_custom = nullptr;       ///< Custom Build Targets page.
    QWidget* m_makefile = nullptr;     ///< Makefile page.
    QWidget* m_debugger = nullptr;     ///< Debugger page.
    QWidget* m_data_views = nullptr;   ///< Data Views page.
    QWidget* m_stepping = nullptr;     ///< Stepping page.
    QWidget* m_symbols = nullptr;      ///< Symbol Servers page.

    QCheckBox* m_show_diagnostics = nullptr;  ///< Show errors and warnings from clangd.
    QLineEdit* m_diagnostic_flags = nullptr;  ///< Clang diagnostic flags.
    QCheckBox* m_tidy_via_clangd = nullptr;   ///< Use clang-tidy via clangd.
    QCheckBox* m_external_tidy = nullptr;     ///< Use external Clang-Tidy.
    QLineEdit* m_external_tidy_path = nullptr; ///< External clang-tidy path.

    QListWidget* m_custom_list = nullptr;     ///< Custom targets list.
    QWidget* m_custom_form = nullptr;         ///< Detail form.
    QWidget* m_custom_empty = nullptr;        ///< "No targets added." state.
    QLineEdit* m_custom_name = nullptr;       ///< Target name.
    QComboBox* m_custom_toolchain = nullptr;  ///< Toolchain.
    QLineEdit* m_custom_build = nullptr;      ///< Build command.
    QLineEdit* m_custom_clean = nullptr;      ///< Clean command.
    std::vector<custom_build_target_t> m_targets; ///< Edited targets.
    int m_custom_row = -1;                    ///< Row shown in the form.
    bool m_loading = false;                   ///< Suppresses form → model writes.
    std::function<void()> m_refresh_custom;   ///< Refills the custom targets list from m_targets.

    QCheckBox* m_hex_values = nullptr;        ///< Data Views: show integers as hex.
    QCheckBox* m_inline_values = nullptr;     ///< Data Views: inline values in editor.
    QCheckBox* m_stl_renderers = nullptr;     ///< Data Views: enable STL renderers.
    QCheckBox* m_step_skip_lib = nullptr;     ///< Stepping: do not step into library sources.
    QCheckBox* m_step_skip_ctors = nullptr;   ///< Stepping: skip simple getters / constructors.
    QLineEdit* m_symbol_servers = nullptr;    ///< Symbol server URLs (';').
    QLineEdit* m_symbol_cache = nullptr;      ///< Symbol cache directory.
    QCheckBox* m_debug_stop_main = nullptr;   ///< Debugger: stop at main.
    QSpinBox* m_debug_timeout = nullptr;      ///< Debugger: connection timeout.
};

} // namespace ts_ide
