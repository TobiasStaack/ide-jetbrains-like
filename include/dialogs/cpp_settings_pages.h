/**
 * @file dialogs/cpp_settings_pages.h
 * @brief CLion-style settings pages: Languages & Frameworks › C/C++ (Clangd, Clang-Tidy) and
 *        Build, Execution, Deployment › Compilation Database, Custom Build Targets, Makefile, Debugger.
 */
#pragma once

#include <QObject>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QSpinBox;

namespace ts_ide
{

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
