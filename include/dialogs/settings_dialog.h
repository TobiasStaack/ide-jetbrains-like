/**
 * @file dialogs/settings_dialog.h
 * @brief IDE settings: persisted values and the "Settings" dialog.
 */
#pragma once

#include <QDialog>

class QCheckBox;
class QLineEdit;
class QSpinBox;
class QStackedWidget;
class QTreeWidget;
class QLabel;

namespace ts_ide { class c_toolchains_page; class c_cmake_profiles_page; class c_cpp_settings_pages; }

namespace ts_ide
{

/**
 * @brief Persisted IDE settings (QSettings "ts-ide").
 */
struct ide_settings_t
{
    int font_size = 13;       ///< Editor font pixel size.
    bool line_numbers = true; ///< Show line numbers in editors.
    bool autosave = true;     ///< Save files when the IDE window loses focus.
    bool status_bar = true;   ///< Show the status bar.
    bool tool_strips = true;  ///< Show the tool window bars.
    QString build_override;   ///< Custom build command for the current project.

    /**
     * @brief Loads the settings (project overrides keyed by root).
     * @param project_root Current project root (may be empty).
     * @return Loaded settings.
     */
    static ide_settings_t load(const QString& project_root);

    /**
     * @brief Writes the settings.
     * @param project_root Current project root (may be empty).
     */
    void save(const QString& project_root) const;
};

/**
 * @brief Modal settings dialog with a searchable category tree, like IntelliJ's.
 */
class c_settings_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param settings     Current settings (copied).
     * @param project_root Current project (for the build overrides; may be empty).
     * @param parent       Parent window.
     */
    c_settings_dialog(const ide_settings_t& settings, const QString& project_root, QWidget* parent = nullptr);

    /**
     * @brief Returns the edited settings.
     * @return Settings as shown in the dialog.
     */
    ide_settings_t settings() const;

    /**
     * @brief Opens the page whose title matches.
     * @param title Page title, e.g. "Keymap" or "Plugins".
     */
    void select_page(const QString& title);

signals:
    /**
     * @brief Apply / OK was pressed.
     * @param settings New settings.
     */
    void applied(const ide_settings_t& settings);

    /** @brief Toolchains or CMake profiles were saved (Apply / OK). */
    void cmake_settings_changed();

private:
    /**
     * @brief Adds a page to the tree and the stack.
     * @param parent_title Title of the parent tree node (empty for top level).
     * @param title        Page title.
     * @param page         Page widget (nullptr creates a group node only).
     */
    void add_page(const QString& parent_title, const QString& title, QWidget* page);

    QTreeWidget* m_tree = nullptr;       ///< Category tree.
    QStackedWidget* m_pages = nullptr;   ///< Pages.
    QLabel* m_breadcrumb = nullptr;      ///< "Group › Page" title.
    QSpinBox* m_font_size = nullptr;     ///< Editor font size.
    QCheckBox* m_line_numbers = nullptr; ///< Line numbers toggle.
    QCheckBox* m_autosave = nullptr;     ///< Autosave toggle.
    QCheckBox* m_status_bar = nullptr;   ///< Status bar toggle.
    QCheckBox* m_tool_strips = nullptr;  ///< Tool window bars toggle.
    QLineEdit* m_build = nullptr;        ///< Build command override.
    c_toolchains_page* m_toolchains = nullptr;  ///< Build › Toolchains.
    c_cmake_profiles_page* m_cmake = nullptr;   ///< Build › CMake.
    c_cpp_settings_pages* m_cpp = nullptr;      ///< C/C++, Custom Build Targets, Debugger pages.
};

} // namespace ts_ide
