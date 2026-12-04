/**
 * @file views/build_tool_view.h
 * @brief "Gradle" and "Maven" tool window content: the project tree with tasks, lifecycle, plugins and dependencies.
 */
#pragma once

#include <QPointer>
#include <QWidget>

class QProcess;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_tool_window;

/**
 * @brief Build system shown by a c_build_tool_view.
 */
enum class e_build_tool
{
    gradle, ///< build.gradle(.kts) / settings.gradle(.kts).
    maven   ///< pom.xml.
};

/**
 * @brief Tree of the reference external system view: project › Tasks / Lifecycle / Plugins / Dependencies.
 *
 * Maven projects are read from pom.xml; Gradle tasks come from "gradle tasks --all", dependencies from the build
 * scripts. Tasks and goals run through run_requested() in the Run tool window.
 */
class c_build_tool_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param tool   Build system.
     * @param parent Owning widget.
     */
    c_build_tool_view(e_build_tool tool, QWidget* parent = nullptr);

    ~c_build_tool_view() override;

    /**
     * @brief Returns whether a directory contains a project of a build system.
     * @param tool Build system.
     * @param root Directory.
     * @return True if the marker files exist.
     */
    static bool applies(e_build_tool tool, const QString& root);

    /**
     * @brief Sets the project root and reads it.
     * @param root Absolute directory (may be empty).
     */
    void set_project(const QString& root);

    /**
     * @brief Adds the reference header actions to the tool window.
     * @param window Tool window hosting this view.
     */
    void install_actions(c_tool_window* window);

    /**
     * @brief Re-reads the project ("Sync All … Projects").
     */
    void reload();

    /**
     * @brief Returns the command that runs tasks or goals, with the offline / skip-tests flags.
     * @param tasks Task names or goals.
     * @return Shell command line.
     */
    QString command_for(const QStringList& tasks) const;

signals:
    /**
     * @brief Asks the IDE to run a command in the Run tool window.
     * @param title     Session title.
     * @param command   Shell command line.
     * @param directory Working directory.
     */
    void run_requested(const QString& title, const QString& command, const QString& directory);

    /**
     * @brief Asks the IDE to open a file.
     * @param path Absolute path.
     */
    void file_requested(const QString& path);

protected:
    /**
     * @brief Loads the Gradle tasks the first time the view is shown.
     * @param event Show event.
     */
    void showEvent(QShowEvent* event) override;

private:
    /** @brief Returns the settings key of the managed pom.xml list of this project. */
    QString managed_key() const;

    /**
     * @brief Returns the managed pom.xml files (the reference MavenProjectsManager managed files).
     * @return Absolute paths, the root pom.xml by default.
     */
    QStringList managed_files() const;

    /**
     * @brief Returns the pom.xml files of the selected project nodes.
     * @return Absolute paths.
     */
    QStringList selected_project_files() const;

    /**
     * @brief Returns whether Unlink Maven Projects applies, like the reference RemoveManagedFilesAction.
     * @return True if projects are selected and every selected module's managed aggregator is selected too.
     */
    bool can_remove_managed_files() const;

    /** @brief Asks for a pom.xml and adds it to the managed files ("Add Maven Projects"). */
    void add_managed_file();

    /** @brief Removes the selected projects from the managed files ("Unlink Maven Projects"). */
    void remove_managed_files();

    /**
     * @brief Builds the Maven tree from pom.xml (recursively for modules).
     * @param pom    pom.xml path.
     * @param parent Parent item (null = top level).
     */
    void add_maven_project(const QString& pom, QTreeWidgetItem* parent);

    /**
     * @brief Builds the Gradle tree from the build scripts.
     */
    void build_gradle_tree();

    /**
     * @brief Adds the "Dependencies" node of a Gradle build script.
     * @param script Build script path.
     * @param parent Project item.
     */
    void add_gradle_dependencies(const QString& script, QTreeWidgetItem* parent);

    /**
     * @brief Fills the Gradle "Tasks" node from "gradle tasks --all" output.
     * @param output Process output.
     */
    void apply_gradle_tasks(const QString& output);

    /**
     * @brief Runs the item (task, goal or lifecycle phase).
     * @param item Tree item.
     */
    void execute_item(QTreeWidgetItem* item);

    /**
     * @brief Asks for tasks or goals and runs them ("Execute Gradle Task" / "Execute Maven Goal").
     */
    void execute_dialog();

    /**
     * @brief Returns the wrapper or the installed tool.
     * @return Program, e.g. "./gradlew" or "mvn".
     */
    QString program() const;

    e_build_tool m_tool;                ///< Build system.
    QString m_root;                     ///< Project root.
    QTreeWidget* m_tree = nullptr;      ///< Project tree.
    QTreeWidgetItem* m_tasks = nullptr; ///< Gradle "Tasks" node.
    QPointer<QProcess> m_process;       ///< Running "gradle tasks" process.
    bool m_loaded = false;              ///< Gradle tasks were loaded once.
};

} // namespace ts_ide
