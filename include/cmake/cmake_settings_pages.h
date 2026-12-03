/**
 * @file cmake/cmake_settings_pages.h
 * @brief Settings pages "Build, Execution, Deployment → Toolchains" and "→ CMake", modelled on CLion.
 */
#pragma once

#include "cmake/cmake_model.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QToolButton;
class QTreeWidget;
class QWidget;

namespace ts_ide
{

/**
 * @brief Small list toolbar (+ − copy ↑ ↓) used above CLion's master lists.
 */
struct list_toolbar_t
{
    QWidget* bar = nullptr;       ///< Container.
    QToolButton* add = nullptr;   ///< "+".
    QToolButton* remove = nullptr; ///< "−".
    QToolButton* copy = nullptr;  ///< Copy.
    QToolButton* up = nullptr;    ///< Move up.
    QToolButton* down = nullptr;  ///< Move down.

    /**
     * @brief Creates the toolbar.
     * @param parent Parent widget.
     * @return Toolbar.
     */
    static list_toolbar_t create(QWidget* parent);
};

/**
 * @brief "Toolchains" page: list of toolchains with a per-kind form.
 */
class c_toolchains_page : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the page with the persisted toolchains.
     * @param parent Parent.
     */
    explicit c_toolchains_page(QWidget* parent = nullptr);

    /** @return Toolchains as edited. */
    std::vector<toolchain_t> toolchains();

    /** @brief Persists the edited toolchains. */
    void save();

signals:
    /** @brief Toolchains were added, removed or renamed. */
    void changed();

private:
    /** @brief Refills the list from m_items. */
    void rebuild_list();
    /** @brief Shows a toolchain in the form. */
    void show_item(int index);
    /** @brief Copies the form into m_items[m_current]. */
    void store_form();
    /** @brief Updates the version / detection hints. */
    void refresh_hints();

    std::vector<toolchain_t> m_items; ///< Toolchains.
    int m_current = -1;               ///< Index in the form.
    bool m_loading = false;           ///< Suppresses store_form while filling.

    QListWidget* m_list = nullptr;      ///< Master list.
    QWidget* m_form = nullptr;          ///< Detail form.
    QLineEdit* m_name = nullptr;        ///< Name.
    QComboBox* m_toolset = nullptr;     ///< Toolset path.
    QLabel* m_toolset_hint = nullptr;   ///< "✓ Version: ...".
    QWidget* m_vs_row = nullptr;        ///< Architecture / Platform / Version (Visual Studio).
    QComboBox* m_arch = nullptr;        ///< Architecture.
    QComboBox* m_platform = nullptr;    ///< Platform.
    QComboBox* m_sdk = nullptr;         ///< Windows SDK version.
    QComboBox* m_cmake = nullptr;       ///< CMake.
    QLabel* m_cmake_hint = nullptr;     ///< "✓ Version: ...".
    QLineEdit* m_build_tool = nullptr;  ///< Build tool.
    QLineEdit* m_cc = nullptr;          ///< C compiler.
    QLineEdit* m_cxx = nullptr;         ///< C++ compiler.
    QComboBox* m_debugger = nullptr;    ///< Debugger.
    QLabel* m_env_file = nullptr;       ///< "Environment: <file>" line.
};

/**
 * @brief "CMake" page: reload option and profile list with CLion's profile form.
 */
class c_cmake_profiles_page : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the page.
     * @param project_root Project (empty = page disabled).
     * @param toolchains   Toolchains page (for the toolchain combo), may be nullptr.
     * @param parent       Parent.
     */
    c_cmake_profiles_page(const QString& project_root, c_toolchains_page* toolchains, QWidget* parent = nullptr);

    /** @return Settings as edited. */
    cmake_project_t project();

    /** @brief Persists the profiles. */
    void save();

    /** @brief Refreshes the toolchain combo (after the toolchains page changed). */
    void refresh_toolchains();

signals:
    /** @brief "Manage toolchains..." was clicked. */
    void manage_toolchains();

private:
    void rebuild_list();
    void show_item(int index);
    void store_form();
    void refresh_cache();
    void refresh_placeholders();
    /** @brief Serialises the edited settings to detect modifications ("Revert changes"). */
    QString fingerprint();
    /** @brief Shows / hides the "Revert changes" link. */
    void update_revert();
    /** @brief Reloads the stored settings into the page. */
    void revert();

    QString m_root;                     ///< Project root.
    c_toolchains_page* m_toolchains_page = nullptr; ///< Toolchain source.
    cmake_project_t m_project;          ///< Edited settings.
    int m_current = -1;                 ///< Index in the form.
    bool m_loading = false;             ///< Suppresses store_form while filling.

    QCheckBox* m_reload = nullptr;       ///< Reload on edit.
    QLabel* m_revert = nullptr;          ///< "Revert changes" link (visible when modified).
    QString m_saved;                     ///< Fingerprint of the stored settings.
    QListWidget* m_list = nullptr;       ///< Profiles.
    QWidget* m_form = nullptr;           ///< Form.
    QCheckBox* m_enabled = nullptr;      ///< Enable profile.
    QLineEdit* m_name = nullptr;         ///< Name.
    QCheckBox* m_share = nullptr;        ///< Share.
    QComboBox* m_build_type = nullptr;   ///< Build type.
    QComboBox* m_toolchain = nullptr;    ///< Toolchain.
    QComboBox* m_generator = nullptr;    ///< Generator.
    QLineEdit* m_options = nullptr;      ///< CMake options.
    QToolButton* m_cache_toggle = nullptr; ///< "Cache variables" expander.
    QWidget* m_cache_box = nullptr;      ///< Cache table + toolbar.
    QCheckBox* m_show_advanced = nullptr; ///< Show advanced.
    QTreeWidget* m_cache = nullptr;      ///< Cache table.
    QLineEdit* m_build_dir = nullptr;    ///< Build directory.
    QLineEdit* m_build_options = nullptr; ///< Build options.
    QLineEdit* m_environment = nullptr;  ///< Environment.
};

} // namespace ts_ide
