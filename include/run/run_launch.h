/**
 * @file run/run_launch.h
 * @brief Resolves a run configuration and a CMake profile to the program that is started (used by Run and Debug).
 */
#pragma once

#include "run/run_configuration.h"
#include "run/run_service.h"

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace ts_ide
{

class c_cmake_service;

/**
 * @brief Everything needed to start (or debug) the program of a run configuration.
 */
struct launch_spec_t
{
    QString executable;              ///< Absolute path of the program.
    QStringList arguments;           ///< Program arguments, macros expanded.
    QString working_directory;       ///< Absolute working directory, macros expanded.
    QProcessEnvironment environment; ///< Toolchain + profile environment plus the configuration's variables.
    QString input_file;              ///< File redirected to stdin (empty = none).
    bool run_as_admin = false;       ///< "Run with Administrator privileges".
    QString profile;                 ///< Name of the CMake profile used (empty for non-CMake configurations).
    QString build_directory;         ///< Build directory of that profile.
    QString target;                  ///< CMake target (empty for non-CMake configurations).
};

/**
 * @brief Returns whether a configuration type builds and runs through the CMake profiles.
 * @param type Type.
 * @return True for CMake Application, the test types and CTest Application.
 */
bool is_cmake_based(e_config_type type);

/**
 * @brief Arguments that restrict a Google Test, Catch or Doctest run to the configured suite, test or pattern.
 * @param configuration Test configuration (mode = "All in target", "Suite", "Test" or "Pattern"; filter in options).
 * @return Arguments (empty for other types or when all tests run).
 */
QStringList test_filter_arguments(const run_configuration_t& configuration);

/**
 * @brief Returns whether a configured build directory declares CTest tests (add_test in CTestTestfile.cmake).
 * @param build_directory Build directory of a profile.
 * @return True if at least one test exists.
 */
bool has_ctest_tests(const QString& build_directory);

/**
 * @brief Resolves a CMake Application configuration for a profile.
 *
 * The executable is the "Executable" field when set, otherwise the artifact of the target in the profile's
 * build directory (CMake File API). Call it again after the build when the project was not configured yet.
 * @param configuration CMake Application configuration.
 * @param cmake         CMake service of the project.
 * @param project_root  Project directory.
 * @param profile_name  Profile (empty = the selected execution target).
 * @param spec          Receives the launch data.
 * @param error         Receives a message when the configuration cannot be resolved.
 * @return True on success.
 */
bool resolve_cmake_launch(const run_configuration_t& configuration, const c_cmake_service& cmake,
                          const QString& project_root, const QString& profile_name, launch_spec_t& spec,
                          QString& error);

/**
 * @brief Steps for the configuration's "Before launch: Build" in the selected profile (configure first if needed).
 * @param configuration CMake Application configuration.
 * @param cmake         CMake service of the project.
 * @return Steps (empty when the configuration has no Build step).
 */
QList<process_step_t> cmake_before_launch_build(const run_configuration_t& configuration, const c_cmake_service& cmake);

} // namespace ts_ide
