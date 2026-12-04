/**
 * @file app/ide_view_dotnet.cpp
 * @brief .NET part of c_ide_view: the gutter menu of C# tests.
 */
#include "app/ide_view.h"
#include "core/icon_painter.h"
#include "dotnet/dotnet_integration.h"
#include "editor/code_editor.h"

#include <QDir>
#include <QFileInfo>
#include <QMenu>

namespace ts_ide
{

bool c_ide_view::dotnet_test_marker_menu(const QString& path, c_code_editor* editor, const QPoint& pos)
{
    dotnet_test_t test;
    if (!path.endsWith(QLatin1String(".cs")) || !dotnet_test_at(editor->document(), editor->run_marker_line(), &test))
    {
        return false;
    }
    const dotnet_project_t* project = m_dotnet->solution().project_of(path);
    const dotnet_project_t standalone =
        project ? *project : dotnet_load_project(dotnet_find_solution(QFileInfo(path).absolutePath()));
    if (standalone.path.isEmpty())
    {
        notify(tr("Cannot run %1: the file does not belong to a .NET project").arg(test.qualified_name), true);
        return true;
    }
    // A temporary ".NET Project" configuration: "dotnet test <project> --filter" with the console logger, whose
    // "Passed/Failed <name>" lines fill the test tree of the Run tool window.
    const QString simple = test.qualified_name.section(QLatin1Char('.'), test.method ? -2 : -1);
    run_configuration_t c = run_configuration_t::create(e_config_type::dotnet, simple);
    c.extra = QStringLiteral("test");
    c.program = m_root.isEmpty() ? standalone.path : QDir(m_root).relativeFilePath(standalone.path);
    // "~" (contains) also matches the parameterised cases of a theory ("Method(a: 1)").
    c.arguments = QStringLiteral("--filter \"FullyQualifiedName~%1\" --logger \"console;verbosity=normal\"")
                      .arg(test.qualified_name);
    c.temporary = true;
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(c_icon_painter::make_icon(e_icon::run), tr("Run '%1'\tCtrl+Shift+F10").arg(simple), this,
                    [this, c]()
                    {
                        if (dotnet_executable().isEmpty())
                        {
                            notify(tr(".NET SDK is not found. Install the .NET SDK and make sure \"dotnet\" is on "
                                      "the PATH to run unit tests."),
                                   true);
                            return;
                        }
                        save_all();
                        m_configs.set_temporary(c);
                        publish_selection();
                        run_configuration(c.name);
                    });
    menu->addAction(c_icon_painter::make_icon(e_icon::edit), tr("Modify Run Configuration..."), this,
                    [this, c]()
                    {
                        if (!m_root.isEmpty())
                        {
                            m_configs.set_temporary(c);
                            edit_configurations();
                        }
                    });
    menu->popup(pos);
    return true;
}

} // namespace ts_ide
