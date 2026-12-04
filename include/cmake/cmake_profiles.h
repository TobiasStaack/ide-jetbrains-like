/**
 * @file cmake/cmake_profiles.h
 * @brief Stable API over the CMake profiles of a project (the reference' execution targets).
 *
 * Profiles are stored per project in `.tside/cmake.json` (shared profiles, the reference `.idea/cmake.xml`) and
 * `.tside/workspace_cmake.json` (local profiles, order, selection, the reference `workspace.xml`). A project without
 * stored profiles gets the reference default: one enabled "Debug" profile with build type Debug and the build
 * directory `cmake-build-debug`. Every enabled profile is one execution target; the live state (configure results,
 * targets) is owned by c_cmake_service, which emits profiles_changed() whenever the list or the selection changes.
 */
#pragma once

#include "cmake/cmake_model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace ts_ide::cmake_profiles
{

/**
 * @brief Loads the profiles of a project from `.tside/` (the reference default "Debug" profile if none are stored).
 * @param project_root Project root.
 * @return Project CMake settings.
 */
cmake_project_t load(const QString& project_root);

/**
 * @brief Writes the profiles of a project to `.tside/`.
 * @param project_root Project root.
 * @param project      Settings.
 */
void save(const QString& project_root, const cmake_project_t& project);

/**
 * @brief Names of the enabled profiles in display order (the execution targets).
 * @param project Settings.
 * @return Names.
 */
QStringList enabled_names(const cmake_project_t& project);

/**
 * @brief Finds a profile by name.
 * @param project Settings.
 * @param name    Profile name.
 * @return Profile or nullptr.
 */
const cmake_profile_t* find(const cmake_project_t& project, const QString& name);

/**
 * @brief Absolute build directory of a profile (`<root>/cmake-build-debug` by default).
 * @param project_root Project root.
 * @param profile      Profile.
 * @return Directory.
 */
QString build_directory(const QString& project_root, const cmake_profile_t& profile);

/**
 * @brief Name the reference generates for a profile: "<build type>" plus "-<toolchain>" for a non-default toolchain.
 *        The form renames a profile with this when its name still equals the generated one.
 * @param build_type Build type (empty = "Default").
 * @param toolchain  Toolchain name (empty or "Default" = not appended).
 * @return Name.
 */
QString generated_name(const QString& build_type, const QString& toolchain);

/**
 * @brief Creates a new profile as the reference "+" button does: the first build type not used by a profile, taken
 *        from @p registered_build_types (else Debug, Release, RelWithDebInfo, MinSizeRel), "Default" when all are
 *        used. The name is the build type, made unique as "<name> (n)".
 * @param project                Settings the profile is added to.
 * @param registered_build_types CMAKE_CONFIGURATION_TYPES of the loaded model, empty if unknown.
 * @return Profile (not yet added).
 */
cmake_profile_t create_next(const cmake_project_t& project, const QStringList& registered_build_types = {});

/**
 * @brief Copies a profile as the reference "Copy" button does (all fields kept, the name made unique as
 *        "<base> (n)").
 * @param project Settings (used to pick a unique name).
 * @param source  Profile to copy.
 * @return Profile (not yet added).
 */
cmake_profile_t copy_of(const cmake_project_t& project, const cmake_profile_t& source);

} // namespace ts_ide::cmake_profiles
