/**
 * @file run/run_configurations_dialog.h
 * @brief "Run/Debug Configurations" editor dialog (Run › Edit Configurations…).
 */
#pragma once

#include "run/run_configuration.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class QWidget;

namespace ts_ide
{

/**
 * @brief Editor for all run configurations of a project, modelled after IntelliJ's dialog.
 */
class c_run_configurations_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param configurations Current configurations (copied; edited in the dialog).
     * @param selected       Configuration to select initially.
     * @param project_root   Project directory (for browsing, target / script detection).
     * @param parent         Parent window.
     * @param templates      Edit the configuration templates instead ("Run/Debug Configuration Templates").
     */
    c_run_configurations_dialog(const std::vector<run_configuration_t>& configurations, const QString& selected,
                                const QString& project_root, QWidget* parent = nullptr, bool templates = false);

    /**
     * @brief Returns the edited configurations.
     * @return Configurations.
     */
    const std::vector<run_configuration_t>& configurations() const;

    /**
     * @brief Returns the configuration selected when the dialog closed.
     * @return Name.
     */
    QString selected_name() const;

    /**
     * @brief Creates a new configuration of a type and selects it (used by "Add Configuration…").
     * @param type Type to add.
     */
    void add_configuration(e_config_type type);

signals:
    /**
     * @brief "Apply" or "OK" was pressed.
     * @param configurations New configurations.
     */
    void applied(const std::vector<run_configuration_t>& configurations);

    /**
     * @brief The "Run" button was pressed.
     * @param name Configuration to run (after applying).
     */
    void run_requested(const QString& name);

private:
    /** @brief Rebuilds the left tree from m_items. */
    void rebuild_tree();
    /**
     * @brief Shows a configuration in the form.
     * @param index Index in m_items (-1 = none).
     */
    void show_configuration(int index);
    /** @brief Writes the form back into m_items[m_current]. */
    void store_form();
    /**
     * @brief Adapts labels / visibility of the form rows to a type.
     * @param type Configuration type.
     */
    void configure_form(e_config_type type);
    /**
     * @brief Moves a configuration into a folder (drag and drop).
     * @param index  Index in m_items.
     * @param target Item it was dropped on (type node, folder or configuration).
     */
    void drop_configuration(int index, QTreeWidgetItem* target);
    /** @brief Fills the before-launch list from the current configuration. */
    void refresh_before_launch();
    /**
     * @brief Generates a unique name ("Unnamed (2)").
     * @param base Desired name.
     * @return Unique name.
     */
    QString unique_name(const QString& base) const;
    /**
     * @brief Validates names (unique, non-empty).
     * @return Error text (empty = valid).
     */
    QString validate() const;

    std::vector<run_configuration_t> m_items; ///< Edited configurations.
    int m_current = -1;                       ///< Index shown in the form.
    QString m_root;                           ///< Project directory.
    bool m_loading = false;                   ///< Suppresses change handlers while filling the form.

    bool m_templates = false;                 ///< Template editor mode.
    QTreeWidget* m_tree = nullptr;            ///< Left tree (types → configurations).
    QWidget* m_form_page = nullptr;           ///< Right side.
    QLabel* m_empty = nullptr;                ///< Shown when nothing is selected.
    QLineEdit* m_name = nullptr;              ///< Name.
    QCheckBox* m_shared = nullptr;            ///< Store as project file.
    QFormLayout* m_form = nullptr;            ///< Type-specific rows.
    QLineEdit* m_program = nullptr;           ///< program field.
    QComboBox* m_extra_combo = nullptr;       ///< extra (target / script / command) as combo.
    QPlainTextEdit* m_extra_text = nullptr;   ///< extra as multi-line text (inline shell script).
    QComboBox* m_mode = nullptr;              ///< mode field.
    QLineEdit* m_arguments = nullptr;         ///< arguments field.
    QLineEdit* m_options = nullptr;           ///< options field.
    QLineEdit* m_interpreter = nullptr;       ///< interpreter field.
    QLineEdit* m_working_directory = nullptr; ///< working directory field.
    QLineEdit* m_environment = nullptr;       ///< environment field.
    QListWidget* m_compound = nullptr;        ///< Compound members.
    QWidget* m_program_row = nullptr;         ///< program + browse button.
    QWidget* m_wd_row = nullptr;              ///< working dir + browse button.
    QListWidget* m_before = nullptr;          ///< Before-launch steps.
    QWidget* m_before_box = nullptr;          ///< Before-launch section.
    QCheckBox* m_parallel = nullptr;          ///< Allow multiple instances.
    QLabel* m_error = nullptr;                ///< Validation message.
    QLabel* m_preview = nullptr;              ///< Command-line preview.
    QWidget* m_arguments_row = nullptr;       ///< Arguments + macro / expand buttons.
    QWidget* m_env_row = nullptr;             ///< Environment + dialog button.
    QWidget* m_native_box = nullptr;          ///< TS IDE's checkbox block for native applications.
    QCheckBox* m_redirect = nullptr;          ///< Redirect input from.
    QLineEdit* m_input_file = nullptr;        ///< Redirect input file.
    QCheckBox* m_admin = nullptr;             ///< Run with Administrator privileges.
    QCheckBox* m_external = nullptr;          ///< Run in external console.
    QCheckBox* m_emulate = nullptr;           ///< Emulate terminal in the output console.
    QCheckBox* m_show_page = nullptr;         ///< Show this page.
    QCheckBox* m_activate = nullptr;          ///< Activate tool window.
    QCheckBox* m_focus = nullptr;             ///< Focus tool window.
    QLabel* m_empty_left = nullptr;           ///< "No run configurations added." on the left.
    QWidget* m_folder_page = nullptr;         ///< Right side while a folder is selected.
    QLineEdit* m_folder_name = nullptr;       ///< "Folder name:" field of the folder page.
    QString m_folder;                         ///< Name of the selected folder.
    int m_folder_type = -1;                   ///< Type (as int) of the selected folder.
};

} // namespace ts_ide
