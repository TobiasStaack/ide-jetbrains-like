/**
 * @file dialogs/project_structure_dialog.h
 * @brief The reference "Project Structure" dialog (Ctrl+Alt+Shift+S) for Java projects:
 *        Project, Modules and Libraries pages under "Project Settings", SDKs under "Platform Settings".
 */
#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QListWidget;
class QStackedWidget;
class QComboBox;
class QLineEdit;

namespace ts_ide
{

/**
 * @brief Java settings of a project, stored in .tside/java_project.json.
 */
struct java_project_settings_t
{
    QString sdk_home;       ///< Home of the project JDK ("" = not chosen yet, "none" = <No SDK>).
    QString language_level; ///< "SDK default" or a release number like "17".
    QString output;         ///< Compiler output directory relative to the project ("out").
    QStringList extra_sdks; ///< JDK homes added by hand on the SDKs page.

    /**
     * @brief Loads the settings of a project.
     * @param root Project directory.
     * @return Settings (defaults when the file does not exist).
     */
    static java_project_settings_t load(const QString& root);

    /**
     * @brief Saves the settings of a project.
     * @param root Project directory.
     * @return True on success.
     */
    bool save(const QString& root) const;

    /**
     * @brief Returns a tool of the project JDK, or the one on the PATH.
     * @param root Project directory.
     * @param tool Tool name ("java", "javac", "javap").
     * @return Executable path, or an empty string.
     */
    static QString tool(const QString& root, const QString& tool);
};

/**
 * @brief The Project Structure dialog.
 */
class c_project_structure_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog for a project.
     * @param root   Project directory.
     * @param parent Parent widget.
     */
    explicit c_project_structure_dialog(const QString& root, QWidget* parent = nullptr);

    /**
     * @brief Selects a page by name ("Project", "Modules", "Libraries", "SDKs").
     * @param name Page name.
     */
    void select_page(const QString& name);

private:
    /** @brief Writes the edited settings to the project. */
    void apply();

    /**
     * @brief Builds the Project page.
     * @return Page widget.
     */
    QWidget* create_project_page();

    /**
     * @brief Builds the Modules page.
     * @return Page widget.
     */
    QWidget* create_modules_page();

    /**
     * @brief Builds the Libraries page.
     * @return Page widget.
     */
    QWidget* create_libraries_page();

    /**
     * @brief Builds the SDKs page.
     * @return Page widget.
     */
    QWidget* create_sdks_page();

    /** @brief Refills the SDK combo box of the Project page from the detected and added JDKs. */
    void refill_sdk_combo();

    QString m_root;                     ///< Project directory.
    java_project_settings_t m_settings; ///< Edited settings.
    QListWidget* m_nav = nullptr;       ///< Left navigation list.
    QStackedWidget* m_pages = nullptr;  ///< Pages.
    QComboBox* m_sdk = nullptr;         ///< Project SDK.
    QComboBox* m_level = nullptr;       ///< Language level.
    QLineEdit* m_output = nullptr;      ///< Compiler output.
    QListWidget* m_sdk_list = nullptr;  ///< SDKs page list.
};

} // namespace ts_ide
