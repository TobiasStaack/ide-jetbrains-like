/**
 * @file cmake/cmake_service.h
 * @brief Project-level CMake state (profiles, toolchains, configure runs, File API targets) and the CMake actions
 *        of the reference Build / Tools → CMake menus.
 */
#pragma once

#include "cmake/cmake_model.h"
#include "run/run_service.h"

#include <QHash>
#include <QObject>

class QProcess;

namespace ts_ide
{

/**
 * @brief Owns the CMake model of the open project.
 *
 * Other components (menus, project tree, run configurations) call the public slots; the CMake tool window shows
 * the configure output per profile.
 */
class c_cmake_service : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the service.
     * @param runner Run service used for builds (owned elsewhere).
     * @param parent QObject parent.
     */
    explicit c_cmake_service(c_run_service* runner, QObject* parent = nullptr);

    /**
     * @brief Opens a project: loads profiles and configures the active profile if CMakeLists.txt exists.
     * @param root Project root (empty = none).
     */
    void set_root(const QString& root);

    /** @return True if the project has a CMakeLists.txt and is not unloaded. */
    bool is_cmake_project() const;

    /** @return CMake source directory (project root or the root chosen with change_project_root()). */
    QString source_directory() const;

    /** @return Project settings (profiles). */
    const cmake_project_t& project() const;

    /** @return Toolchains (first = default). */
    const std::vector<toolchain_t>& toolchains() const;

    /** @return Active profile, or nullptr. */
    const cmake_profile_t* current_profile() const;

    /** @return Name of the active profile (empty if none). */
    QString current_profile_name() const;

    /**
     * @brief Toolchain of a profile (default toolchain if unset).
     * @param profile Profile.
     * @return Toolchain (a default-constructed one if none exist).
     */
    toolchain_t toolchain_for(const cmake_profile_t& profile) const;

    /**
     * @brief Targets of a profile, from the File API reply.
     * @param profile Profile name (empty = active).
     * @return Targets.
     */
    std::vector<cmake_target_t> targets(const QString& profile = QString()) const;

    /**
     * @brief Finds a target of the active profile.
     * @param name Target.
     * @return Target (empty name if unknown).
     */
    cmake_target_t target(const QString& name) const;

    /** @return Selected target for Build actions (from the selected run configuration), may be empty. */
    QString current_target() const;

    /**
     * @brief Sets the target used by build_project() style actions (follows the run configuration).
     * @param name Target name.
     */
    void set_current_target(const QString& name);

    /**
     * @brief Steps that build a target of the active profile (configure first when needed).
     * @param target Target (empty = all).
     * @param clean_first Run "--clean-first".
     * @return Steps.
     */
    QList<process_step_t> build_steps(const QString& target, bool clean_first = false) const;

    /** @return True while a configure run is active. */
    bool is_configuring() const;

    /**
     * @brief Returns the last configure output of a profile.
     * @param profile Profile name.
     * @return Text.
     */
    QString output(const QString& profile) const;

    /**
     * @brief Returns whether the last configure of a profile failed.
     * @param profile Profile name.
     * @return True on failure.
     */
    bool failed(const QString& profile) const;

    /**
     * @brief Informs the service that a file was saved (reload on CMakeLists.txt edits if enabled).
     * @param path Saved file.
     */
    void file_saved(const QString& path);

public slots:
    /** @brief Re-reads profiles / toolchains from disk (after Settings) and reconfigures if they changed. */
    void reload_settings();
    /** @brief Selects the active profile. */
    void set_current_profile(const QString& name);
    /** @brief Tools → CMake → Reload CMake Project. */
    void reload_project();
    /** @brief Stops the running configure. */
    void stop();
    /** @brief Tools → CMake → Reset Cache and Reload Project. */
    void reset_cache_and_reload();
    /** @brief Tools → CMake → Clean Build Directories and Reload Project. */
    void clean_build_dirs_and_reload();
    /** @brief Tools → CMake → Unload CMake Project. */
    void unload_project();
    /** @brief Tools → CMake → Change Project Root. */
    void change_project_root(const QString& directory);
    /** @brief Build → Build Project (all targets). */
    void build_project();
    /** @brief Build → Build '<target>'. */
    void build_target(const QString& name);
    /** @brief Build → Rebuild Project. */
    void rebuild_project();
    /** @brief Rebuilds one target (--clean-first) in the current profile. @param name Target. */
    void rebuild_target(const QString& name);
    /** @brief Build → Clean. */
    void clean();
    /** @brief Build → Install. */
    void install();
    /** @brief Disables the active profile (gear menu of the CMake tool window). */
    void disable_profile(const QString& name);
    /**
     * @brief Enables or disables a profile and persists it (tool window "Enable Profile" / "Disable This Profile").
     * @param name    Profile name.
     * @param enabled New state.
     */
    void set_profile_enabled(const QString& name, bool enabled);

signals:
    /** @brief Profiles, toolchains or the selection changed. */
    void profiles_changed();
    /** @brief A configure started. */
    void configure_started(const QString& profile);
    /** @brief Configure output arrived. */
    void configure_output(const QString& profile, const QString& text, bool error);
    /** @brief A configure finished; targets were refreshed. */
    void configure_finished(const QString& profile, bool success);
    /** @brief A configure output was cleared (reload). */
    void output_cleared(const QString& profile);
    /** @brief Targets changed (after configure). */
    void targets_changed();
    /** @brief Message for the notification area. */
    void notification(const QString& text, bool error);

private:
    /** @brief Starts configuring a profile (stops a running configure, keeps the queue). */
    void configure(const QString& profile_name);
    /**
     * @brief Configures the given profiles one after another, as the reference reloads every enabled profile.
     * @param names Profile names in order.
     */
    void configure_profiles(const QStringList& names);
    /** @brief Starts the next queued profile, if any. */
    void configure_next();
    /** @brief Kills the running configure without clearing the queue. */
    void stop_process();
    /** @brief Builds with the given arguments in the Run tool window. */
    void run_build(const QString& title, const QString& target, bool clean_first, const QStringList& extra = {});
    const cmake_profile_t* profile(const QString& name) const;

    c_run_service* m_runner = nullptr;           ///< Runs builds.
    QString m_root;                              ///< Project root.
    QString m_source;                            ///< CMake source directory override.
    bool m_unloaded = false;                     ///< Unload CMake Project.
    cmake_project_t m_project;                   ///< Profiles.
    std::vector<toolchain_t> m_toolchains;       ///< Toolchains.
    QString m_target;                            ///< Current target.
    QProcess* m_process = nullptr;               ///< Running configure.
    QString m_configuring;                       ///< Profile being configured.
    QStringList m_queue;                         ///< Profiles waiting to be configured.
    QHash<QString, QString> m_output;            ///< Output per profile.
    QHash<QString, bool> m_failed;               ///< Last result per profile.
};

} // namespace ts_ide
