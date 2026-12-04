/**
 * @file widgets/run_widget_popup.h
 * @brief Rows of the run widget popups in the title bar: the run configuration selector
 *        (the reference RunConfigurationsActionGroup), the CMake profile switcher (the reference
 *        CLionProfileComboboxAction) and the "More Actions" popup (the reference MoreRunToolbarActions),
 *        plus the per-project start history that feeds "Recent Configurations" and "Pinned".
 */
#pragma once

#include "widgets/list_popup.h"

#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

namespace ts_ide
{

/**
 * @brief One run configuration as the popup shows it.
 */
struct run_widget_config_t
{
    QString name;           ///< Unique configuration name.
    QString type_icon;      ///< SVG resource name of the configuration type.
    QString type_name;      ///< Configuration type display name, groups the rows (one block per type).
    QString folder;         ///< Folder inside the type (empty = none).
    bool temporary = false; ///< Temporary configuration (drawn translucent, offers "Save Configuration").
};

/**
 * @brief Everything the run widget popups need to know about the project.
 */
struct run_widget_state_t
{
    std::vector<run_widget_config_t> configurations; ///< Configurations in type / storage order.
    QString selected;                                ///< Selected configuration (empty = "Current File").
    QStringList pinned;                              ///< Pinned configuration names, in pin order.
    QStringList history;                             ///< Started configurations, most recent first.
    bool all_expanded = false;                       ///< "All Configurations" toggle state.
    bool show_current_file = true; ///< The project offers the "Current File" row (the reference hides it in CMake).
    QStringList profiles;          ///< Enabled CMake profiles (the execution targets).
    QString current_profile;       ///< Selected profile.
    int recent_limit = 5;          ///< The reference advanced setting max.recent.run.configurations.
};

/**
 * @brief Callbacks the popup rows invoke.
 */
struct run_widget_handler_t
{
    std::function<void(const QString&)> select;                  ///< Selects a configuration ("" = Current File).
    std::function<void(const QString&, const QString&)> execute; ///< Runs a configuration with an executor id
                                                                 ///< ("run", "debug", "coverage", "valgrind",
                                                                 ///< "profile"); "" = the current file.
    std::function<void(const QString&)> edit;                    ///< Opens Edit Configurations ("" = no preselection).
    std::function<void(const QString&)> save_temporary;          ///< Makes a temporary configuration permanent.
    std::function<void(const QString&)> remove;                  ///< Deletes a configuration.
    std::function<void(const QString&)> toggle_pin;              ///< Pins / unpins a configuration.
    std::function<void()> toggle_all;                            ///< Flips the "All Configurations" toggle.
    std::function<void()> run_current_file_with_parameters;      ///< "Run with Parameters…" of the current file.
    std::function<void(const QString&)> select_profile;          ///< Selects a CMake profile.
    std::function<void(const QString&)> open_profile_settings;   ///< Opens Settings › CMake ("" = no profile).
};

/**
 * @brief Rows of the run configuration selector popup.
 * @param state   Project state.
 * @param handler Callbacks.
 * @return Rows.
 */
std::vector<list_popup_item_t> run_configurations_popup_items(const run_widget_state_t& state,
                                                              const run_widget_handler_t& handler);

/**
 * @brief Rows of the CMake profile switcher popup.
 * @param state   Project state.
 * @param handler Callbacks.
 * @return Rows.
 */
std::vector<list_popup_item_t> profile_popup_items(const run_widget_state_t& state,
                                                   const run_widget_handler_t& handler);

/**
 * @brief Rows of the "More Actions" (⋮) popup next to the Run / Debug buttons.
 * @param state   Project state.
 * @param handler Callbacks.
 * @return Rows.
 */
std::vector<list_popup_item_t> more_popup_items(const run_widget_state_t& state, const run_widget_handler_t& handler);

/**
 * @brief Per-project start history of the run widget (the reference RunConfigurationStartHistory), stored in
 *        `.tside/run_widget.json`.
 */
class c_run_widget_history
{
public:
    /**
     * @brief Loads the history of a project.
     * @param project_root Project root (empty clears the history).
     */
    void load(const QString& project_root);

    /**
     * @brief Records a start of a configuration (moves it to the front of the history).
     * @param name Configuration name.
     */
    void register_start(const QString& name);

    /**
     * @brief Pins or unpins a configuration.
     * @param name Configuration name.
     */
    void toggle_pin(const QString& name);

    /** @brief Flips the "All Configurations" toggle. */
    void toggle_all();

    /**
     * @brief Drops names that no longer exist.
     * @param existing Names of the current configurations.
     */
    void retain(const QStringList& existing);

    /** @return Started configurations, most recent first. */
    const QStringList& history() const { return m_history; }

    /** @return Pinned configurations. */
    const QStringList& pinned() const { return m_pinned; }

    /** @return "All Configurations" toggle state. */
    bool all_expanded() const { return m_all_expanded; }

private:
    /** @brief Writes the file. */
    void save() const;

    QString m_root;              ///< Project root.
    QStringList m_history;       ///< Most recent first.
    QStringList m_pinned;        ///< Pin order.
    bool m_all_expanded = false; ///< Toggle state.
};

} // namespace ts_ide
