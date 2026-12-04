/**
 * @file dotnet/dotnet_integration.h
 * @brief .NET support of the workspace: Solution view pane, solution build actions, NuGet and Unit Tests tool
 *        windows and the C# language server setup banner.
 */
#pragma once

#include "dotnet/dotnet_solution.h"

#include <QObject>
#include <QPointer>

class QWidget;

namespace ts_ide
{

class c_project_view;
class c_run_service;
class c_tool_window;
class c_nuget_view;
class c_unit_tests_view;

/**
 * @brief Owns the .NET state of one workspace. The workspace forwards its hooks (root, actions, banner) here.
 */
class c_dotnet_integration : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the integration.
     * @param runner Run service used for build and test sessions.
     * @param parent Owning object.
     */
    c_dotnet_integration(c_run_service* runner, QObject* parent = nullptr);

    /**
     * @brief Loads the solution of a project root (or forgets it for non-.NET projects).
     * @param root Project root.
     */
    void set_root(const QString& root);

    /** @return True while a .NET solution or project is open. */
    bool has_solution() const;

    /** @return The loaded solution. */
    const dotnet_solution_t& solution() const;

    /**
     * @brief Attaches the Project tool window: its title opens the view pane popup ("Project" / "Solution").
     * @param window Project tool window.
     * @param tree   Project tree.
     */
    void attach_project_view(c_tool_window* window, c_project_view* tree);

    /**
     * @brief Creates the NuGet tool window.
     * @param parent Owning widget.
     * @return Tool window.
     */
    c_tool_window* create_nuget_window(QWidget* parent);

    /**
     * @brief Creates the Unit Tests tool window.
     * @param parent Owning widget.
     * @return Tool window.
     */
    c_tool_window* create_unit_tests_window(QWidget* parent);

    /**
     * @brief Handles Build menu actions for .NET solutions (Build, Rebuild, Clean).
     * @param id Action identifier.
     * @return True if handled.
     */
    bool handle_action(const QString& id);

    /**
     * @brief Text of the editor banner for a file: the language server setup notification for C# files.
     * @param path File path.
     * @return Banner text, or an empty string.
     */
    QString banner_for(const QString& path) const;

    /** @return Action link text of the banner ("How to install..."). */
    static QString banner_action();

    /** @brief Shows the C# language server setup instructions (the banner action). */
    void show_setup_instructions(QWidget* parent);

    /**
     * @brief Runs "dotnet build" style commands on the solution, or on one project.
     * @param verb    "build", "rebuild" or "clean".
     * @param project Project file (empty = whole solution).
     */
    void build(const QString& verb, const QString& project = QString());

    /**
     * @brief Code | Code Cleanup: runs a cleanup profile with "dotnet format".
     * @param file   File to clean up (empty = whole solution).
     * @param anchor Widget the profile popup is centred on; nullptr runs the default profile silently.
     */
    void code_cleanup(const QString& file, QWidget* anchor);

    /**
     * @brief Context menu of a solution or project node in the Solution pane (Build / Rebuild / Clean, NuGet).
     * @param path       Path of the selected node.
     * @param global_pos Menu position.
     * @return True if the menu was shown (the default project menu is skipped).
     */
    bool tree_menu(const QString& path, const QPoint& global_pos);

signals:
    /**
     * @brief A message for the Notifications tool window.
     * @param text  Message.
     * @param error True for errors.
     */
    void notification(const QString& text, bool error);

    /**
     * @brief A source location should be opened.
     * @param path File.
     * @param line 1-based line (0 = none).
     */
    void open_requested(const QString& path, int line);

    /** @brief "Manage NuGet Packages" was chosen: the workspace shows the NuGet tool window. */
    void nuget_requested();

    /** @brief The loaded solution changed (tool windows become available or unavailable). */
    void solution_changed();

private:
    /**
     * @brief Fills a project tree with the reference Solution pane.
     * @param tree Cleared tree.
     */
    void build_solution_pane(c_project_view* tree) const;

    /** @brief Switches the Project tool window between the file system and the Solution pane. */
    void apply_pane();

    c_run_service* m_runner = nullptr;        ///< Run service.
    QString m_root;                           ///< Project root.
    dotnet_solution_t m_solution;             ///< Loaded solution.
    QPointer<c_tool_window> m_project_window; ///< Project tool window.
    QPointer<c_project_view> m_tree;          ///< Project tree.
    bool m_solution_pane = true;              ///< True while the Solution pane is selected.
    QPointer<c_nuget_view> m_nuget;           ///< NuGet tool window content.
    QPointer<c_unit_tests_view> m_tests;      ///< Unit Tests tool window content.
};

} // namespace ts_ide
