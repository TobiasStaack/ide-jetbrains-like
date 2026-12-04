#pragma once

#include <QString>
#include <QStringList>

#include "run/run_configuration.h"

class QTextDocument;

namespace ts_ide
{

/**
 * @brief Kind of a JavaScript / TypeScript run marker in the editor gutter.
 */
enum class e_web_marker
{
    none,       ///< No marker on the line.
    npm_script, ///< A script entry inside the "scripts" object of package.json.
    test_suite, ///< A describe(...) block of a Jest / Vitest test file.
    test_case,  ///< An it(...) / test(...) call of a Jest / Vitest test file.
};

/**
 * @brief Run marker found on a line, as shown by the reference in package.json and test files.
 */
struct web_marker_t
{
    e_web_marker kind = e_web_marker::none; ///< Marker kind.
    QString name;                           ///< Script name or test name.
};

/**
 * @brief Detection helpers for the web tooling (npm scripts, Jest, Vitest).
 */
namespace web_tooling
{
/**
 * @brief Tells whether a file is a Jest / Vitest test file (*.test.* / *.spec.* or under __tests__).
 * @param path File path.
 * @return True for a test file.
 */
bool is_test_file(const QString& path);

/**
 * @brief Finds the run marker of a line in package.json or a test file.
 * @param path File path.
 * @param document Editor document.
 * @param block_number Line (block) number.
 * @return The marker; kind none when the line has none.
 */
web_marker_t marker_at(const QString& path, const QTextDocument* document, int block_number);

/**
 * @brief Finds the directory of the nearest package.json at or above a path.
 * @param path File or directory path.
 * @return The directory, or an empty string.
 */
QString package_directory(const QString& path);

/**
 * @brief Detects the package manager of a project from its lock files ("pnpm", "yarn", "bun" or "npm").
 * @param directory Package directory.
 * @return Package manager binary name.
 */
QString package_manager(const QString& directory);

/**
 * @brief Detects the test runner of a package from its dependencies and config files.
 * @param directory Package directory.
 * @return "vitest", "jest" or an empty string when none is found.
 */
QString test_runner(const QString& directory);

/**
 * @brief Builds the command-line arguments that run one test file or test with a runner.
 * @param runner "vitest" or "jest".
 * @param file Test file path relative to the package directory.
 * @param test_name Test or suite name (empty = the whole file).
 * @return Arguments starting with the runner binary.
 */
QString test_arguments(const QString& runner, const QString& file, const QString& test_name);

/**
 * @brief Builds the temporary run configuration for a gutter marker (npm script or Jest / Vitest test).
 * @param path File that holds the marker.
 * @param marker Marker.
 * @param root Project root (may be empty in light edit mode).
 * @return The configuration; empty name when it cannot be built (no package.json or no test runner).
 */
run_configuration_t configuration_for(const QString& path, const web_marker_t& marker, const QString& root);
} // namespace web_tooling
} // namespace ts_ide
