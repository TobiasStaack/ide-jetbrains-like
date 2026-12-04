/**
 * @file dotnet/dotnet_views.h
 * @brief Contents of the NuGet and Unit Tests tool windows.
 */
#pragma once

#include "dotnet/dotnet_solution.h"

#include <functional>

#include <QHash>
#include <QPointer>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProcess;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_run_service;
class c_run_session;
class c_tool_window;

/**
 * @brief One package row of the NuGet tool window.
 */
struct nuget_row_t
{
    QString id;           ///< Package id.
    QString version;      ///< Installed (or latest found) version.
    QString latest;       ///< Newer version from "dotnet list package --outdated" (empty = up to date).
    QString description;  ///< Description from the search result.
    QStringList projects; ///< Absolute project files that reference the package.
};

/**
 * @brief The NuGet tool window: Packages (search, installed, updates), Sources and Log tabs.
 *
 * Installed packages come from the project files and work without the SDK; search, updates, sources and
 * install / remove call the dotnet CLI and are disabled with a hint when it is missing.
 */
class c_nuget_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view inside its tool window.
     * @param window Tool window (tabs are added to its header).
     */
    explicit c_nuget_view(c_tool_window* window);

    /**
     * @brief Shows the packages of a solution.
     * @param solution Solution (copied).
     */
    void set_solution(const dotnet_solution_t& solution);

    /** @brief Starts "dotnet list package --outdated" to fill the update column. */
    void check_updates();

signals:
    /** @brief Project files changed (install / remove finished): the owner reloads the solution. */
    void projects_changed();

private:
    /** @brief Rebuilds the package list from the installed packages and the last search result. */
    void rebuild_list();

    /** @brief Shows the details of the selected package. */
    void show_details();

    /** @brief Runs "dotnet package search" with the search field text. */
    void search();

    /**
     * @brief Runs a dotnet CLI command and logs it to the Log tab.
     * @param arguments Arguments after "dotnet".
     * @param done      Called with the exit code and standard output.
     */
    void run(const QStringList& arguments, std::function<void(int, const QString&)> done);

    /**
     * @brief Appends a line to the Log tab.
     * @param text Line.
     */
    void log(const QString& text);

    /** @brief Loads the package sources ("dotnet nuget list source"). */
    void load_sources();

    dotnet_solution_t m_solution;         ///< Shown solution.
    std::vector<nuget_row_t> m_installed; ///< Installed packages (merged over projects).
    std::vector<nuget_row_t> m_found;     ///< Last search result.
    QHash<QString, QString> m_updates;    ///< Package id → newest version.
    QStackedWidget* m_pages = nullptr;    ///< Packages / Sources / Log.
    QLineEdit* m_search = nullptr;        ///< Search field.
    QComboBox* m_scope = nullptr;         ///< "Solution" or one project.
    QCheckBox* m_prerelease = nullptr;    ///< "Prerelease".
    QTreeWidget* m_list = nullptr;        ///< Package list (Installed / Search results groups).
    QWidget* m_details = nullptr;         ///< Details panel.
    QLabel* m_title = nullptr;            ///< Details: package id.
    QLabel* m_description = nullptr;      ///< Details: description and versions.
    QComboBox* m_version = nullptr;       ///< Details: version to install.
    QTreeWidget* m_targets = nullptr;     ///< Details: projects with install / remove state.
    QLabel* m_sdk_hint = nullptr;         ///< Shown when the SDK is missing.
    QListWidget* m_sources = nullptr;     ///< Sources tab.
    QPlainTextEdit* m_log = nullptr;      ///< Log tab.
};

/**
 * @brief State of one test node.
 */
enum class e_test_state
{
    unknown, ///< Not run yet.
    passed,  ///< Passed.
    failed,  ///< Failed.
    ignored, ///< Skipped.
    running  ///< Running.
};

/**
 * @brief The Unit Tests tool window: a session tree grouped by project, namespace and class.
 *
 * Discovery uses "dotnet test --list-tests"; without the SDK the test attributes in the sources are scanned so
 * the tree still shows the tests ([Fact], [Theory], [Test], [TestCase], [TestMethod], [DataTestMethod]).
 */
class c_unit_tests_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view inside its tool window.
     * @param window Tool window (actions are added to its header).
     * @param runner Run service for test sessions.
     */
    c_unit_tests_view(c_tool_window* window, c_run_service* runner);

    /** @brief Releases the toolbar state bindings before the child widgets are destroyed. */
    ~c_unit_tests_view() override;

    /**
     * @brief Shows the tests of a solution and starts discovery.
     * @param solution Solution (copied).
     */
    void set_solution(const dotnet_solution_t& solution);

    /** @brief Discovers the tests again. */
    void discover();

    /**
     * @brief Runs tests.
     * @param items Selected nodes (empty = all tests).
     */
    void run(const QList<QTreeWidgetItem*>& items);

    /**
     * @brief Runs all tests of one project.
     * @param project_file Absolute project file.
     */
    void run_project(const QString& project_file);

signals:
    /**
     * @brief A test should be opened in the editor.
     * @param path File.
     * @param line 1-based line.
     */
    void open_requested(const QString& path, int line);

    /**
     * @brief A message for the Notifications tool window.
     * @param text  Message.
     * @param error True for errors.
     */
    void notification(const QString& text, bool error);

private:
    /**
     * @brief Adds a test by its fully qualified name.
     * @param project Project node.
     * @param name    "Namespace.Class.Method" (parameters allowed).
     * @param path    Source file (empty = unknown).
     * @param line    1-based line (0 = unknown).
     */
    void add_test(QTreeWidgetItem* project, const QString& name, const QString& path, int line);

    /**
     * @brief Scans the sources of a test project for test attributes.
     * @param project Project node.
     * @param model   Project.
     */
    void scan_sources(QTreeWidgetItem* project, const dotnet_project_t& model);

    /**
     * @brief Sets the state of a test and its ancestors.
     * @param item  Test node.
     * @param state New state.
     * @param time  Duration text (may be empty).
     */
    void set_state(QTreeWidgetItem* item, e_test_state state, const QString& time = QString());

    /** @brief Recomputes the state of group nodes and the summary line. */
    void update_summary();

    /**
     * @brief Parses console logger output of a test run.
     * @param text Output chunk.
     */
    void parse_output(const QString& text);

    c_run_service* m_runner = nullptr;        ///< Run service.
    dotnet_solution_t m_solution;             ///< Shown solution.
    QTreeWidget* m_tree = nullptr;            ///< Session tree.
    QLabel* m_summary = nullptr;              ///< Summary line above the tree.
    QHash<QString, QTreeWidgetItem*> m_tests; ///< Fully qualified name → test node.
    QList<QPointer<QProcess>> m_discovery;    ///< Running discovery processes.
    QString m_pending;                        ///< Incomplete output line of the running session.
    QPointer<c_run_session> m_session;        ///< Running test session.
    std::function<void()> m_update_actions;   ///< Re-applies the toolbar button states.
};

} // namespace ts_ide
