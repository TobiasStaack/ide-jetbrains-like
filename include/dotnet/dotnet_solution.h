/**
 * @file dotnet/dotnet_solution.h
 * @brief .NET solution model: .sln / .slnx / .csproj parsing without the .NET SDK, plus SDK detection.
 */
#pragma once

#include "run/run_configuration.h"

#include <QString>
#include <QStringList>

class QTextDocument;

#include <vector>

namespace ts_ide
{

/**
 * @brief One PackageReference of a project.
 */
struct dotnet_package_t
{
    QString id;      ///< Package id ("Newtonsoft.Json").
    QString version; ///< Requested version (may be empty with central package management).
};

/**
 * @brief One project of a solution, read from its project file.
 */
struct dotnet_project_t
{
    QString name;                           ///< Project name (file name without extension).
    QString path;                           ///< Absolute path of the project file.
    QString directory;                      ///< Absolute project directory.
    QString sdk;                            ///< Project SDK ("Microsoft.NET.Sdk"; empty for legacy projects).
    QString output_type;                    ///< OutputType ("Exe", "Library", …; empty = Library).
    QString solution_folder;                ///< Solution folder path ("src/Libs"; empty = solution root).
    QStringList frameworks;                 ///< Target frameworks ("net8.0").
    QStringList project_references;         ///< Absolute paths of referenced project files.
    std::vector<dotnet_package_t> packages; ///< Package references.
    bool test = false;                      ///< True for test projects (test SDK or a known test framework).

    /** @return True for projects that produce an executable. */
    bool executable() const;

    /**
     * @brief Framework references shown under "Frameworks" (from the SDK; not resolved without the SDK).
     * @return Framework names.
     */
    QStringList framework_references() const;

    /**
     * @brief Analyzers shown under "Analyzers": the SDK analyzers plus analyzer packages.
     * @return Analyzer names.
     */
    QStringList analyzers() const;
};

/**
 * @brief A loaded solution (or a single project opened without a solution file).
 */
struct dotnet_solution_t
{
    QString path;                           ///< Absolute path of the .sln / .slnx / project file (empty = none).
    QString name;                           ///< Solution name.
    std::vector<dotnet_project_t> projects; ///< Projects in file order.
    QStringList folders;                    ///< Solution folder paths ("src", "src/Libs").

    /** @return True if a solution or project file was found. */
    bool valid() const { return !path.isEmpty(); }

    /**
     * @brief Finds the project that contains a file.
     * @param file Absolute file path.
     * @return Project, or nullptr.
     */
    const dotnet_project_t* project_of(const QString& file) const;
};

/**
 * @brief Finds the solution file of a directory: a .sln / .slnx at the root, otherwise a single project file.
 * @param root Project root.
 * @return Absolute path, or an empty string.
 */
QString dotnet_find_solution(const QString& root);

/**
 * @brief Loads a solution, .slnx solution or project file.
 * @param path Absolute path.
 * @return Solution (invalid if the file cannot be read).
 */
dotnet_solution_t dotnet_load_solution(const QString& path);

/**
 * @brief Reads a project file.
 * @param path Absolute .csproj / .fsproj / .vbproj path.
 * @return Project.
 */
dotnet_project_t dotnet_load_project(const QString& path);

/**
 * @brief Files and folders of a project as the Solution view shows them (bin, obj and hidden entries excluded).
 * @param directory Directory to list.
 * @return Absolute paths, folders first, both sorted case-insensitively.
 */
QStringList dotnet_project_entries(const QString& directory);

/**
 * @brief Locates the .NET SDK driver ("dotnet").
 * @return Absolute path, or an empty string when the SDK is not installed.
 */
QString dotnet_executable();

/**
 * @brief Profiles of a project's Properties/launchSettings.json that "dotnet run" can start.
 * @param project_file Absolute project file.
 * @return Profile names in file order (only "commandName": "Project" profiles).
 */
QStringList dotnet_launch_profiles(const QString& project_file);

/**
 * @brief A test method or test class found at a line of a C# file (gutter run markers).
 */
struct dotnet_test_t
{
    QString qualified_name; ///< "Namespace.Class" or "Namespace.Class.Method".
    bool method = false;    ///< True for a method, false for a class with test methods.
};

/**
 * @brief Detects a test method declaration ([Fact], [Theory], [Test], [TestCase], [TestMethod], …) or a class
 *        that contains test methods at a line.
 * @param document C# document.
 * @param block    0-based line.
 * @param out      Receives the test (may be nullptr).
 * @return True if the line declares a test or a test class.
 */
bool dotnet_test_at(const QTextDocument* document, int block, dotnet_test_t* out = nullptr);

/**
 * @brief ".NET Project" and ".NET Launch Settings Profile" run configurations of a directory: launch profiles of
 *        executable projects, otherwise one ".NET Project" configuration per executable project.
 * @param root Project root.
 * @return Configurations.
 */
std::vector<run_configuration_t> dotnet_run_configurations(const QString& root);

} // namespace ts_ide
