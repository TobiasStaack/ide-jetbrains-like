/**
 * @file app/ide_view_debug.cpp
 * @brief Debug tool window wiring of the workspace: Debug action, breakpoints and stepping actions.
 */
#include "app/ide_view.h"
#include "cmake/cmake_model.h"
#include "cmake/cmake_service.h"
#include "debug/debug_service.h"
#include "debug/debug_view.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "run/run_configuration.h"
#include "run/run_field_dialogs.h"
#include "run/run_service.h"
#include "widgets/tool_window.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QTextBlock>
#include <QTextCursor>

namespace ts_ide
{

void c_ide_view::build_debug_window()
{
    install_debug_editor_hooks();
    m_debug_window = new c_tool_window(tr("Debug"), false, this);
    m_debug_view = new c_debug_view(m_debug_window);
    m_debug_window->set_content(m_debug_view);
    m_debug_view->set_editor_context(
        [this](QString& file, int& line, QString& word)
        {
            c_code_editor* editor = m_editors->current_editor();
            if (!editor)
            {
                return false;
            }
            file = editor->file_path();
            line = editor->textCursor().blockNumber() + 1;
            word = editor->textCursor().hasSelection() ? editor->textCursor().selectedText()
                                                       : editor->word_at(editor->textCursor().position());
            return true;
        });
    connect(m_debug_view, &c_debug_view::location_activated, this,
            [this](const QString& path, int line, int column) { open_file(path, line, column); });
    connect(m_debug_view, &c_debug_view::session_started, this, [this]() { activate_tool(e_tool_window::debug); });

    // Follow the execution point like the reference does when a session suspends or a frame is selected.
    auto last = std::make_shared<QPair<QString, int>>();
    connect(c_debug_service::instance(), &c_debug_service::execution_point_changed, this,
            [this, last]()
            {
                QString file;
                int line = 0;
                if (!c_debug_service::instance()->execution_point(file, line))
                {
                    last->first.clear();
                    return;
                }
                if (last->first != file || last->second != line)
                {
                    *last = { file, line };
                    if (QFileInfo::exists(file))
                    {
                        open_file(file, line, 1);
                    }
                }
            });
}

void c_ide_view::debug_selected()
{
    const QString selected = m_configs.selected();
    if (const run_configuration_t* c = selected.isEmpty() ? nullptr : m_configs.find(selected))
    {
        debug_configuration(*c);
        return;
    }
    c_code_editor* editor = m_editors->current_editor();
    if (!editor)
    {
        notify(tr("Open a file or add a run configuration (Run › Edit Configurations…)"), true);
        return;
    }
    const run_configuration_t c = c_run_configuration_store::for_file(editor->file_path(), m_root);
    if (c.name.isEmpty())
    {
        notify(tr("Don't know how to debug %1 files").arg(QFileInfo(editor->file_path()).suffix()), true);
        return;
    }
    debug_configuration(c);
}

void c_ide_view::debug_configuration(const run_configuration_t& c)
{
    save_all();
    debug_launch_t launch;
    launch.name = c.name;
    launch.directory = expand_macros(c_run_configuration_store::working_directory(c, m_root));
    launch.arguments = c_cmake::split_arguments(expand_macros(c.arguments));
    const QMap<QString, QString> vars = c_cmake::parse_environment(expand_macros(c.environment));
    for (auto it = vars.begin(); it != vars.end(); ++it)
    {
        if (launch.environment.isEmpty())
        {
            launch.environment = QProcessEnvironment::systemEnvironment();
        }
        launch.environment.insert(it.key(), it.value());
    }
    QList<process_step_t> build;
    QString target;
    switch (c.type)
    {
    case e_config_type::cmake_application:
    case e_config_type::google_test:
    case e_config_type::catch_test:
    case e_config_type::doctest:
        launch.language = QStringLiteral("native");
        target = c.extra;
        launch.program = expand_macros(QString(c.program).replace(QLatin1String("$PROJECT_DIR$"), m_root));
        if (c.before_launch.contains(QStringLiteral("build")) && m_cmake->is_cmake_project())
        {
            build = m_cmake->build_steps(target);
        }
        break;
    case e_config_type::application:
    case e_config_type::custom_build:
        launch.language = QStringLiteral("native");
        launch.program = expand_macros(QString(c.program).replace(QLatin1String("$PROJECT_DIR$"), m_root));
        break;
    case e_config_type::python:
        launch.language = QStringLiteral("python");
        launch.program = expand_macros(QString(c.program).replace(QLatin1String("$PROJECT_DIR$"), m_root));
        if (QFileInfo(launch.program).isRelative())
        {
            launch.program = QDir(m_root).absoluteFilePath(launch.program);
        }
        break;
    default:
        notify(tr("Debugging '%1' configurations is not supported").arg(run_configuration_t::type_name(c.type)), true);
        return;
    }

    debug_adapter_t adapter;
    QString error;
    if (!c_debug_service::find_adapter(launch.language, adapter, error))
    {
        notify(error, true);
        return;
    }

    QPointer<c_ide_view> self = this;
    auto start = [self, launch, adapter, target]() mutable
    {
        if (!self)
        {
            return;
        }
        if (launch.program.isEmpty() && !target.isEmpty())
        {
            launch.program = self->m_cmake->target(target).artifact;
        }
        if (launch.program.isEmpty() || !QFileInfo::exists(launch.program))
        {
            self->notify(tr("Executable for '%1' not found. Reload the CMake project.").arg(launch.name), true);
            return;
        }
        c_debug_service::instance()->start_session(launch, adapter);
    };
    if (build.isEmpty())
    {
        start();
        return;
    }
    if (!target.isEmpty())
    {
        m_cmake->set_current_target(target);
    }
    c_run_session* session = m_runner->execute_steps(tr("Build"), build, launch.directory);
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(session, &c_run_session::finished, this,
                          [connection, start](int exit_code, qint64) mutable
                          {
                              QObject::disconnect(*connection);
                              if (exit_code == 0)
                              {
                                  start();
                              }
                          });
}

} // namespace ts_ide
