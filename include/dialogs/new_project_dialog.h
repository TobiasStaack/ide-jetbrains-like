/**
 * @file dialogs/new_project_dialog.h
 * @brief "New Project" wizard with language templates and the "Clone Repository" dialog.
 */
#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

namespace ts_ide
{

/**
 * @brief Project templates offered by the wizard.
 */
enum class e_project_template
{
    cpp_cmake,   ///< C++ Executable (CMake).
    cpp_library, ///< C++ Library (CMake, static or shared).
    c_cmake,     ///< C Executable (CMake).
    c_library,   ///< C Library (CMake, static or shared).
    java_maven, ///< Java 17 with Maven.
    python,     ///< Python 3 with a virtual-env friendly layout.
    node,       ///< Node.js (JavaScript).
    typescript, ///< Node.js + TypeScript.
    go,         ///< Go module.
    rust,       ///< Rust (Cargo).
    empty       ///< Empty directory.
};

/**
 * @brief Options of the C/C++ templates (the reference "Language standard", "Library type", "Add onboarding tips").
 */
struct project_options_t
{
    QString standard;           ///< "C++20", "C17" ... (empty = template default).
    bool shared_library = false; ///< Library type: shared instead of static.
    bool onboarding_tips = true; ///< Write TS IDE-style TIP comments into main.
};

/**
 * @brief Wizard that creates a new project directory from a template.
 */
class c_new_project_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the wizard.
     * @param parent Parent window.
     */
    explicit c_new_project_dialog(QWidget* parent = nullptr);

    /**
     * @brief Absolute directory of the created project (valid after accept()).
     * @return Project directory.
     */
    QString project_path() const;

    /**
     * @brief Writes the template files into a directory.
     * @param directory  Target directory (created if missing).
     * @param name       Project name.
     * @param kind       Template.
     * @param init_git   True to run "git init" and write a .gitignore.
     * @param error      Receives an error message on failure.
     * @return True on success.
     */
    static bool create_project(const QString& directory, const QString& name, e_project_template kind, bool init_git,
                               QString& error, const project_options_t& options = {});

private:
    /** @brief Validates the input, creates the project and closes the dialog. */
    void create();

    /** @brief Shows the option rows that apply to the selected template. */
    void update_options();

    QListWidget* m_templates = nullptr; ///< Template list (with group headers).
    QLineEdit* m_name = nullptr;        ///< Unused (TS IDE derives the name from the location); kept hidden.
    QLineEdit* m_location = nullptr;    ///< Full project directory ("…/TSIdeProjects/untitled").
    QComboBox* m_standard = nullptr;    ///< Language standard.
    QComboBox* m_library_type = nullptr; ///< static / shared.
    QCheckBox* m_tips = nullptr;        ///< Add onboarding tips.
    QWidget* m_standard_row = nullptr;  ///< Label + combo of the language standard.
    QWidget* m_library_row = nullptr;   ///< Label + combo of the library type.
    QCheckBox* m_git = nullptr;         ///< Create Git repository.
    QLabel* m_preview = nullptr;        ///< "Project will be created in …".
    QString m_path;                     ///< Created project path.
};

/**
 * @brief Asks for a repository URL and target directory, then clones with progress output.
 */
class c_clone_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param parent Parent window.
     */
    explicit c_clone_dialog(QWidget* parent = nullptr);

    /**
     * @brief Directory the repository was cloned into (valid after accept()).
     * @return Directory.
     */
    QString cloned_path() const;

private:
    QLineEdit* m_url = nullptr;       ///< Repository URL.
    QLineEdit* m_directory = nullptr; ///< Target directory.
    QLabel* m_status = nullptr;       ///< Progress / error text.
    QString m_path;                   ///< Cloned directory.
};

} // namespace ts_ide
