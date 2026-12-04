/**
 * @file app/ide_view_states.cpp
 * @brief c_ide_view per-action enabled / visible states of the Code, Refactor, Build, Run and Tools menus, like the
 *        reference's AnAction.update() implementations.
 */
#include "app/ide_view.h"
#include "cmake/cmake_service.h"
#include "debug/debug_service.h"
#include "deployment/deployment_service.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "editor/syntax_highlighter.h"
#include "run/run_configuration.h"
#include "run/run_service.h"

#include <QFileInfo>
#include <QSet>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns whether a language has a PSI plugin with code insight handlers in the reference (Override Methods,
 *        Optimize Imports, refactorings, line breakpoints, …).
 * @param language Language of the file.
 * @return True for C/C++, Java/Kotlin, JavaScript/TypeScript, Python, Go, Rust and C#.
 */
bool is_code_language(e_language language)
{
    switch (language)
    {
    case e_language::cpp:
    case e_language::java:
    case e_language::javascript:
    case e_language::python:
    case e_language::go:
    case e_language::rust:
    case e_language::csharp:
        return true;
    default:
        return false;
    }
}

/**
 * @brief Returns whether a language has classes with members to pull up or push down.
 * @param language Language of the file.
 * @return True for C/C++, Java/Kotlin, JavaScript/TypeScript, Python and C#.
 */
bool has_classes(e_language language)
{
    return language == e_language::cpp || language == e_language::java || language == e_language::javascript ||
           language == e_language::python || language == e_language::csharp;
}

/**
 * @brief Returns whether a language's commenter has a block comment (CommentByBlockCommentAction).
 * @param language Language of the file.
 * @return False for plain text and languages with line comments only.
 */
bool has_block_comment(e_language language)
{
    switch (language)
    {
    case e_language::plain:
    case e_language::python:
    case e_language::shell:
    case e_language::yaml:
    case e_language::makefile:
        return false;
    default:
        return true;
    }
}

/**
 * @brief Returns whether a debug session is alive.
 * @param session Session.
 * @return True unless it terminated.
 */
bool is_alive(const c_debug_session* session)
{
    return session && session->state() != e_debug_state::terminated;
}

} // namespace

bool c_ide_view::can_run_selected() const
{
    if (m_root.isEmpty())
    {
        return false;
    }
    const QString selected = m_configs.selected();
    if (!selected.isEmpty() && m_configs.find(selected))
    {
        for (const c_run_session* session : m_runner->sessions())
        {
            if (session->title() == selected && session->is_starting())
            {
                return false;
            }
        }
        return true;
    }
    if (m_cmake && m_cmake->is_cmake_project())
    {
        return false;
    }
    const c_code_editor* editor = m_editors->current_editor();
    return editor && !editor->file_path().isEmpty() &&
           !c_run_configuration_store::for_file(editor->file_path(), m_root).name.isEmpty();
}

bool c_ide_view::has_stoppable() const
{
    if (m_runner && m_runner->is_running())
    {
        return true;
    }
    for (const c_debug_session* session : c_debug_service::instance()->sessions())
    {
        if (is_alive(session))
        {
            return true;
        }
    }
    return false;
}

void c_ide_view::update_action_state(const QString& id, bool& enabled, bool& visible) const
{
    static const QSet<QString> k_code_actions {
        QStringLiteral("code.override_members"),       QStringLiteral("code.implement_members"),
        QStringLiteral("code.generate_popup"),         QStringLiteral("code.optimize_imports"),
        QStringLiteral("refactor.change_signature"),   QStringLiteral("refactor.extract_variable"),
        QStringLiteral("refactor.introduce_constant"), QStringLiteral("refactor.extract_parameter"),
        QStringLiteral("refactor.extract_function"),   QStringLiteral("refactor.inline"),
        QStringLiteral("refactor.safe_delete"),        QStringLiteral("run.toggle_bp"),
    };
    static const QSet<QString> k_cpp_only {
        QStringLiteral("code.generate_definitions"),
        QStringLiteral("code.show_preprocessed"),
    };
    static const QSet<QString> k_cpp_visible {
        QStringLiteral("code.document"),
        QStringLiteral("refactor.introduce_typedef"),
        QStringLiteral("refactor.introduce_define"),
        QStringLiteral("tools.compiler_info"),
    };

    const c_code_editor* editor = m_editors ? m_editors->current_editor() : nullptr;
    const e_language language =
        editor ? c_syntax_highlighter::detect_language(QFileInfo(editor->file_path()).fileName()) : e_language::plain;

    if (k_code_actions.contains(id))
    {
        enabled = enabled && editor && is_code_language(language);
        return;
    }
    if (k_cpp_only.contains(id))
    {
        enabled = enabled && editor && language == e_language::cpp;
        return;
    }
    if (k_cpp_visible.contains(id))
    {
        const bool cpp = editor && language == e_language::cpp;
        enabled = enabled && cpp;
        visible = visible && cpp;
        return;
    }
    if (id == QLatin1String("code.surround_with") || id == QLatin1String("code.unwrap"))
    {
        enabled = enabled && editor && (is_code_language(language) || language == e_language::xml);
        return;
    }
    if (id == QLatin1String("refactor.pull_up") || id == QLatin1String("refactor.push_down"))
    {
        enabled = enabled && editor && has_classes(language);
        return;
    }
    if (id == QLatin1String("code.comment_line") || id == QLatin1String("code.auto_indent"))
    {
        enabled = enabled && editor && language != e_language::plain;
        return;
    }
    if (id == QLatin1String("refactor.rename_file"))
    {
        enabled = enabled && editor && !editor->file_path().isEmpty();
        return;
    }
    if (id == QLatin1String("build.compile_file"))
    {
        const bool source = editor && language == e_language::cpp;
        QString directory;
        visible = visible && source;
        enabled = enabled && source && !compile_command(editor->file_path(), directory).isEmpty();
        return;
    }
    if (id == QLatin1String("code.comment_block"))
    {
        enabled = enabled && editor && has_block_comment(language);
        return;
    }

    const e_build_system system = m_runner ? m_runner->build_system() : e_build_system::none;
    const bool cmake = m_cmake && m_cmake->is_cmake_project();
    const bool selected = !m_configs.selected().isEmpty() && m_configs.find(m_configs.selected());
    if (id == QLatin1String("build.project") || id == QLatin1String("build.rebuild"))
    {
        enabled = enabled && (cmake || (system != e_build_system::none && system != e_build_system::python));
        return;
    }
    if (id == QLatin1String("build.all") || id == QLatin1String("build.install") ||
        id == QLatin1String("build.rebuild_all"))
    {
        visible = visible && cmake;
        enabled = enabled && cmake && selected;
        return;
    }
    if (id == QLatin1String("build.build") || id == QLatin1String("build.rebuild_target"))
    {
        enabled = enabled && (cmake ? selected : (system != e_build_system::none && system != e_build_system::python));
        return;
    }
    if (id == QLatin1String("build.clean"))
    {
        enabled = enabled && (cmake || system == e_build_system::make || system == e_build_system::meson);
        return;
    }

    if (id == QLatin1String("run.run") || id == QLatin1String("run.debug") || id == QLatin1String("run.coverage"))
    {
        enabled = enabled && can_run_selected();
        return;
    }
    if (id == QLatin1String("run.stop") || id == QLatin1String("run.running_list"))
    {
        enabled = enabled && has_stoppable();
        return;
    }
    if (id == QLatin1String("run.stop_background"))
    {
        enabled =
            enabled && (m_reformat || (m_runner && m_runner->is_running()) || (m_cmake && m_cmake->is_configuring()));
        return;
    }
    if (id.startsWith(QLatin1String("debug.")) && id != QLatin1String("debug.mute_breakpoints") &&
        id != QLatin1String("debug.view_breakpoints"))
    {
        const c_debug_session* session = c_debug_service::instance()->current_session();
        const e_debug_state state = session ? session->state() : e_debug_state::terminated;
        if (id == QLatin1String("debug.pause"))
        {
            visible = visible && session;
            enabled = enabled && session && (state == e_debug_state::starting || state == e_debug_state::running);
            return;
        }
        const bool suspended = session && state == e_debug_state::suspended;
        enabled = enabled && suspended && (id != QLatin1String("debug.run_to_cursor") || editor);
        return;
    }

    if (id.startsWith(QLatin1String("deploy.")))
    {
        const c_deployment_service* deployment = c_deployment_service::instance();
        if (id == QLatin1String("deploy.upload") || id == QLatin1String("deploy.download") ||
            id == QLatin1String("deploy.compare") || id == QLatin1String("deploy.sync"))
        {
            enabled = enabled && deployment->default_server();
        }
        else if (id == QLatin1String("deploy.upload_to") || id == QLatin1String("deploy.download_from") ||
                 id == QLatin1String("deploy.compare_with") || id == QLatin1String("deploy.sync_with"))
        {
            enabled = enabled && !deployment->servers().empty();
        }
    }
}

} // namespace ts_ide
