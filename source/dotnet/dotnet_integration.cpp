/**
 * @file dotnet/dotnet_integration.cpp
 * @brief Implementation of c_dotnet_integration.
 */
#include "dotnet/dotnet_integration.h"
#include "core/icon_painter.h"
#include "dotnet/dotnet_settings_pages.h"
#include "dotnet/dotnet_views.h"
#include "lsp/lsp_manager.h"
#include "run/run_service.h"
#include "views/project_view.h"
#include "widgets/flat_button.h"
#include "widgets/list_popup.h"
#include "widgets/tool_window.h"

#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>

namespace ts_ide
{

namespace
{

/** @brief Settings key of the selected Project tool window pane. */
const QString c_pane_key = QStringLiteral("dotnet/solution_pane");

/**
 * @brief Adds the files and folders of a directory below a Solution pane node.
 * @param tree   Tree.
 * @param parent Parent node.
 * @param dir    Directory.
 * @param depth  Recursion depth (guards against symlink loops).
 */
void add_entries(c_project_view* tree, QTreeWidgetItem* parent, const QString& dir, int depth = 0)
{
    if (depth > 24)
    {
        return;
    }
    for (const QString& path : dotnet_project_entries(dir))
    {
        const QFileInfo info(path);
        if (info.isDir())
        {
            // The reference shows "Properties" with its own icon; plain folders otherwise.
            QTreeWidgetItem* folder =
                tree->add_node(parent, info.fileName(), c_icon_painter::make_icon(e_icon::folder));
            add_entries(tree, folder, path, depth + 1);
        }
        else
        {
            tree->add_node(parent, info.fileName(), c_icon_painter::file_icon(info.fileName()), path);
        }
    }
}

} // namespace

c_dotnet_integration::c_dotnet_integration(c_run_service* runner, QObject* parent)
    : QObject(parent), m_runner(runner),
      m_solution_pane(QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")).value(c_pane_key, true).toBool())
{
}

void c_dotnet_integration::set_root(const QString& root)
{
    m_root = root;
    const QString path = dotnet_find_solution(root);
    m_solution = path.isEmpty() ? dotnet_solution_t() : dotnet_load_solution(path);
    if (m_nuget)
    {
        m_nuget->set_solution(m_solution);
    }
    if (m_tests)
    {
        m_tests->set_solution(m_solution);
    }
    apply_pane();
    emit solution_changed();
}

bool c_dotnet_integration::has_solution() const
{
    return m_solution.valid();
}

const dotnet_solution_t& c_dotnet_integration::solution() const
{
    return m_solution;
}

void c_dotnet_integration::attach_project_view(c_tool_window* window, c_project_view* tree)
{
    m_project_window = window;
    m_tree = tree;
    // The reference project view title is a pane switcher ("Project ▾" / "Solution ▾").
    connect(window->title_button(), &QAbstractButton::clicked, this,
            [this]()
            {
                if (!has_solution() || !m_project_window)
                {
                    return;
                }
                std::vector<list_popup_item_t> items;
                list_popup_item_t solution;
                solution.text = tr("Solution");
                solution.icon = c_icon_painter::svg_icon(QStringLiteral("dn_solution"));
                solution.checked = m_solution_pane;
                solution.on_triggered = [this]()
                {
                    m_solution_pane = true;
                    QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")).setValue(c_pane_key, true);
                    apply_pane();
                };
                list_popup_item_t files;
                files.text = tr("Project");
                files.icon = c_icon_painter::make_icon(e_icon::folder);
                files.checked = !m_solution_pane;
                files.on_triggered = [this]()
                {
                    m_solution_pane = false;
                    QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")).setValue(c_pane_key, false);
                    apply_pane();
                };
                auto* popup = new c_list_popup(QString(), { solution, files }, true, m_project_window);
                QWidget* title = m_project_window->title_button();
                popup->show_at(title->mapToGlobal(QPoint(0, title->height())));
            });
    apply_pane();
}

void c_dotnet_integration::apply_pane()
{
    if (!m_tree || !m_project_window)
    {
        return;
    }
    const bool solution = has_solution() && m_solution_pane;
    m_project_window->title_button()->setText(solution ? tr("Solution") : tr("Project"));
    if (solution)
    {
        m_tree->set_view_builder([this](c_project_view* tree) { build_solution_pane(tree); });
    }
    else
    {
        m_tree->set_view_builder({});
    }
}

void c_dotnet_integration::build_solution_pane(c_project_view* tree) const
{
    // Layout of the reference Solution pane: Solution › solution folders › projects › Dependencies (per target
    // framework: Analyzers, Frameworks, Packages, Projects) › project files.
    const int count = static_cast<int>(m_solution.projects.size());
    QTreeWidgetItem* root =
        tree->add_node(nullptr, m_solution.name, c_icon_painter::svg_icon(QStringLiteral("dn_solution")),
                       m_solution.path, count == 1 ? tr("1 project") : tr("%1 projects").arg(count));
    QFont bold = tree->font();
    bold.setWeight(QFont::DemiBold);
    root->setFont(0, bold);
    root->setExpanded(true);

    QHash<QString, QTreeWidgetItem*> folders;
    const std::function<QTreeWidgetItem*(const QString&)> folder_node = [&](const QString& path) -> QTreeWidgetItem*
    {
        if (path.isEmpty())
        {
            return root;
        }
        if (QTreeWidgetItem* item = folders.value(path))
        {
            return item;
        }
        QTreeWidgetItem* parent = folder_node(path.section(QLatin1Char('/'), 0, -2));
        QTreeWidgetItem* item = tree->add_node(parent, path.section(QLatin1Char('/'), -1),
                                               c_icon_painter::make_icon(e_icon::folder, &palette_t::text_muted));
        folders.insert(path, item);
        return item;
    };
    for (const QString& folder : m_solution.folders)
    {
        folder_node(folder);
    }

    std::vector<const dotnet_project_t*> projects;
    for (const dotnet_project_t& project : m_solution.projects)
    {
        projects.push_back(&project);
    }
    std::sort(projects.begin(), projects.end(), [](const dotnet_project_t* a, const dotnet_project_t* b)
              { return a->name.compare(b->name, Qt::CaseInsensitive) < 0; });
    const QIcon package_icon = c_icon_painter::svg_icon(QStringLiteral("dn_nuget"));
    const QIcon library_icon = c_icon_painter::svg_icon(QStringLiteral("library"));
    const QIcon folder_icon = c_icon_painter::svg_icon(QStringLiteral("dn_dependencies"));
    for (const dotnet_project_t* project : projects)
    {
        QTreeWidgetItem* node = tree->add_node(folder_node(project->solution_folder), project->name,
                                               c_icon_painter::svg_icon(QStringLiteral("ft_csharp")), project->path,
                                               project->frameworks.join(QStringLiteral(", ")));
        QTreeWidgetItem* dependencies = tree->add_node(node, tr("Dependencies"), folder_icon);
        const QStringList frameworks = project->frameworks.isEmpty() ? QStringList { QString() } : project->frameworks;
        for (const QString& framework : frameworks)
        {
            // With one target framework the reference still shows the framework node (".NETCoreApp net8.0").
            QTreeWidgetItem* target =
                framework.isEmpty() ? dependencies : tree->add_node(dependencies, framework, folder_icon);
            const QStringList analyzers = project->analyzers();
            if (!analyzers.isEmpty())
            {
                QTreeWidgetItem* group = tree->add_node(target, tr("Analyzers"), folder_icon);
                for (const QString& analyzer : analyzers)
                {
                    tree->add_node(group, analyzer, library_icon);
                }
            }
            const QStringList references = project->framework_references();
            if (!references.isEmpty())
            {
                QTreeWidgetItem* group = tree->add_node(target, tr("Frameworks"), folder_icon);
                for (const QString& reference : references)
                {
                    tree->add_node(group, reference, library_icon);
                }
            }
            if (!project->packages.empty())
            {
                QTreeWidgetItem* group = tree->add_node(target, tr("Packages"), folder_icon);
                for (const dotnet_package_t& package : project->packages)
                {
                    tree->add_node(group, package.id, package_icon, QString(),
                                   package.version.isEmpty() ? QString() : QStringLiteral("(%1)").arg(package.version));
                }
            }
            if (!project->project_references.isEmpty())
            {
                QTreeWidgetItem* group = tree->add_node(target, tr("Projects"), folder_icon);
                for (const QString& reference : project->project_references)
                {
                    tree->add_node(group, QFileInfo(reference).completeBaseName(),
                                   c_icon_painter::svg_icon(QStringLiteral("ft_csharp")), reference);
                }
            }
        }
        add_entries(tree, node, project->directory);
    }
    // Solution-level files next to the solution file ("Solution Items" in the reference are explicit; the
    // file system shows them anyway, so only the solution node itself is added here).
}

c_tool_window* c_dotnet_integration::create_nuget_window(QWidget* parent)
{
    auto* window = new c_tool_window(tr("NuGet"), false, parent);
    m_nuget = new c_nuget_view(window);
    window->set_content(m_nuget);
    connect(m_nuget, &c_nuget_view::projects_changed, this, [this]() { set_root(m_root); });
    m_nuget->set_solution(m_solution);
    return window;
}

c_tool_window* c_dotnet_integration::create_unit_tests_window(QWidget* parent)
{
    auto* window = new c_tool_window(tr("Unit Tests"), false, parent);
    m_tests = new c_unit_tests_view(window, m_runner);
    window->set_content(m_tests);
    connect(m_tests, &c_unit_tests_view::open_requested, this, &c_dotnet_integration::open_requested);
    connect(m_tests, &c_unit_tests_view::notification, this, &c_dotnet_integration::notification);
    m_tests->set_solution(m_solution);
    return window;
}

bool c_dotnet_integration::handle_action(const QString& id)
{
    if (!has_solution())
    {
        return false;
    }
    if (id == QLatin1String("build.build") || id == QLatin1String("build.project") ||
        id == QLatin1String("build.all") || id == QLatin1String("dotnet.build_solution"))
    {
        build(QStringLiteral("build"));
        return true;
    }
    if (id == QLatin1String("build.rebuild") || id == QLatin1String("build.rebuild_all") ||
        id == QLatin1String("build.rebuild_target") || id == QLatin1String("dotnet.rebuild_solution"))
    {
        build(QStringLiteral("rebuild"));
        return true;
    }
    if (id == QLatin1String("dotnet.silent_cleanup"))
    {
        code_cleanup(QString(), nullptr);
        return true;
    }
    if (id == QLatin1String("build.clean") || id == QLatin1String("dotnet.clean_solution"))
    {
        build(QStringLiteral("clean"));
        return true;
    }
    return false;
}

void c_dotnet_integration::build(const QString& verb, const QString& project)
{
    const QString dotnet = dotnet_executable();
    if (dotnet.isEmpty())
    {
        emit notification(tr(".NET SDK is not found. Install the .NET SDK and make sure \"dotnet\" is on the PATH "
                             "to build the solution."),
                          true);
        return;
    }
    const QString target = project.isEmpty() ? m_solution.path : project;
    QStringList arguments;
    if (verb == QLatin1String("clean"))
    {
        arguments << QStringLiteral("clean");
    }
    else
    {
        arguments << QStringLiteral("build");
        if (verb == QLatin1String("rebuild"))
        {
            arguments << QStringLiteral("--no-incremental");
        }
    }
    arguments << target << QStringLiteral("-nologo") << QStringLiteral("-consoleLoggerParameters:NoSummary");
    process_step_t step;
    step.program = dotnet;
    step.arguments = arguments;
    step.directory = QFileInfo(target).absolutePath();
    const QString title = verb == QLatin1String("clean")     ? tr("Clean Solution")
                          : verb == QLatin1String("rebuild") ? tr("Rebuild Solution")
                                                             : tr("Build Solution");
    m_runner->execute_steps(project.isEmpty() ? title : QFileInfo(project).completeBaseName(), { step },
                            step.directory);
}

QString c_dotnet_integration::banner_for(const QString& path) const
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != QLatin1String("cs") && suffix != QLatin1String("csx"))
    {
        return {};
    }
    for (const lsp_server_t& server : c_lsp_manager::servers())
    {
        if (server.key == QLatin1String("csharp") && !c_lsp_manager::resolve_command(server).isEmpty())
        {
            return {};
        }
    }
    return tr("C# code insight is not available: no C# language server (csharp-ls or OmniSharp) is installed.");
}

QString c_dotnet_integration::banner_action()
{
    return tr("Set Up C# Language Server...");
}

void c_dotnet_integration::show_setup_instructions(QWidget* parent)
{
    const bool sdk = !dotnet_executable().isEmpty();
    QString text = tr("Code completion, navigation, inspections and refactorings for C# files are provided by a "
                      "C# language server.\n\n");
    if (!sdk)
    {
        text += tr("1. Install the .NET SDK (for example \"pacman -S dotnet-sdk\").\n2. ");
    }
    text += tr("Install csharp-ls with \"dotnet tool install -g csharp-ls\" and make sure ~/.dotnet/tools is on the "
               "PATH, or install OmniSharp.\n\nOpen the file again after the installation.");
    QMessageBox::information(parent, tr("C# Language Server"), text);
}

void c_dotnet_integration::code_cleanup(const QString& file, QWidget* anchor)
{
    if (!has_solution() && !file.endsWith(QLatin1String(".cs")))
    {
        emit notification(tr("Code Cleanup is available for C# files and .NET solutions"), false);
        return;
    }
    const auto run = [this, file](const code_cleanup_profile_t& profile)
    {
        const QString dotnet = dotnet_executable();
        if (dotnet.isEmpty())
        {
            emit notification(tr(".NET SDK is not found. Code Cleanup runs \"dotnet format\"; install the .NET SDK "
                                 "and make sure \"dotnet\" is on the PATH."),
                              true);
            return;
        }
        const QString target = m_solution.valid() ? m_solution.path : QString();
        QList<process_step_t> steps;
        for (QStringList arguments : code_cleanup_commands(profile))
        {
            process_step_t step;
            step.program = dotnet;
            arguments.prepend(QStringLiteral("format"));
            if (!target.isEmpty())
            {
                arguments << target;
            }
            if (!file.isEmpty())
            {
                arguments << QStringLiteral("--include") << file;
            }
            arguments << QStringLiteral("--verbosity") << QStringLiteral("normal");
            step.arguments = arguments;
            step.directory = target.isEmpty() ? QFileInfo(file).absolutePath() : QFileInfo(target).absolutePath();
            step.label = tr("Code Cleanup: %1").arg(arguments.at(1));
            steps << step;
        }
        if (steps.isEmpty())
        {
            emit notification(tr("The profile \"%1\" has no tasks").arg(profile.name), false);
            return;
        }
        m_runner->execute_steps(tr("Code Cleanup"), steps, steps.front().directory);
    };
    const std::vector<code_cleanup_profile_t> profiles = load_code_cleanup_profiles();
    if (!anchor)
    {
        const QString name = default_code_cleanup_profile();
        for (const code_cleanup_profile_t& profile : profiles)
        {
            if (profile.name == name)
            {
                run(profile);
                return;
            }
        }
        run(profiles.front());
        return;
    }
    std::vector<list_popup_item_t> items;
    for (const code_cleanup_profile_t& profile : profiles)
    {
        list_popup_item_t item;
        item.text = profile.name;
        item.checked = profile.name == default_code_cleanup_profile();
        item.on_triggered = [run, profile]() { run(profile); };
        items.push_back(item);
    }
    auto* popup = new c_list_popup(file.isEmpty() ? tr("Code Cleanup: Solution")
                                                  : tr("Code Cleanup: %1").arg(QFileInfo(file).fileName()),
                                   items, true, anchor);
    popup->show_at(anchor->mapToGlobal(QPoint(anchor->width() / 2 - 150, anchor->height() / 4)));
}

bool c_dotnet_integration::tree_menu(const QString& path, const QPoint& global_pos)
{
    if (!has_solution() || !m_solution_pane || path.isEmpty())
    {
        return false;
    }
    const bool solution = path == m_solution.path;
    const dotnet_project_t* project = nullptr;
    for (const dotnet_project_t& p : m_solution.projects)
    {
        if (p.path == path)
        {
            project = &p;
        }
    }
    if (!solution && !project)
    {
        return false;
    }
    const QString target = solution ? QString() : project->path;
    QMenu* menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(c_icon_painter::make_icon(e_icon::hammer),
                    solution ? tr("Build Solution") : tr("Build Selected Projects"), this,
                    [this, target]() { build(QStringLiteral("build"), target); });
    menu->addAction(c_icon_painter::make_icon(e_icon::rebuild),
                    solution ? tr("Rebuild Solution") : tr("Rebuild Selected Projects"), this,
                    [this, target]() { build(QStringLiteral("rebuild"), target); });
    menu->addAction(solution ? tr("Clean Solution") : tr("Clean Selected Projects"), this,
                    [this, target]() { build(QStringLiteral("clean"), target); });
    menu->addSeparator();
    if (project && project->test)
    {
        menu->addAction(c_icon_painter::make_icon(e_icon::run), tr("Run Unit Tests"), this,
                        [this, target]()
                        {
                            if (m_tests)
                            {
                                m_tests->run_project(target);
                            }
                        });
    }
    menu->addAction(c_icon_painter::svg_icon(QStringLiteral("dn_nuget")), tr("Manage NuGet Packages"), this,
                    [this]() { emit nuget_requested(); });
    menu->addAction(c_icon_painter::make_icon(e_icon::refresh), tr("Reload"), this, [this]() { set_root(m_root); });
    menu->popup(global_pos);
    return true;
}

} // namespace ts_ide
