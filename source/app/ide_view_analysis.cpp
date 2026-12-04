/**
 * @file app/ide_view_analysis.cpp
 * @brief c_ide_view: the reference C/C++ analysis actions (Code › Inspect Code… with clang-tidy, Show Compiler
 *        Info, Show Preprocessed File) and the C/C++ test gutter menu.
 */
#include "analysis/cpp_tests.h"
#include "analysis/inspect_code.h"
#include "app/cpp_actions.h"
#include "app/ide_view.h"
#include "cmake/cmake_model.h"
#include "cmake/cmake_service.h"
#include "core/icon_painter.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "run/run_service.h"
#include "widgets/status_bar.h"
#include "widgets/tool_window.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QProcess>
#include <QStackedWidget>
#include <QStandardPaths>

namespace ts_ide
{

namespace
{

/**
 * @brief Build directory of the active CMake profile (empty if none).
 * @param cmake CMake service.
 * @return Directory.
 */
QString analysis_build_directory(c_cmake_service* cmake)
{
    if (!cmake || !cmake->is_cmake_project() || !cmake->current_profile())
    {
        return {};
    }
    return cmake->current_profile()->build_path(cmake->source_directory());
}

/**
 * @brief Runs a process synchronously and returns its merged output.
 * @param program   Program.
 * @param arguments Arguments.
 * @param directory Working directory.
 * @param env       Environment.
 * @return Output (empty on failure).
 */
QString run_sync(const QString& program, const QStringList& arguments, const QString& directory,
                 const QProcessEnvironment& env)
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.setProcessEnvironment(env);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(program, arguments);
    process.waitForFinished(30000);
    return QString::fromLocal8Bit(process.readAll());
}

/**
 * @brief Writes a generated text into the temporary directory.
 * @param name Base name.
 * @param text Contents.
 * @return Path (empty on failure).
 */
QString write_temp(const QString& name, const QString& text)
{
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                            .filePath(QStringLiteral("ts_ide_analysis"));
    QDir().mkpath(dir);
    const QString path = QDir(dir).filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return {};
    }
    file.write(text.toUtf8());
    return path;
}

/// Source extensions inspected by Inspect Code.
bool is_cpp_file(const QString& path)
{
    static const QStringList ext = { QStringLiteral("c"),   QStringLiteral("cc"),  QStringLiteral("cpp"),
                                     QStringLiteral("cxx"), QStringLiteral("c++"), QStringLiteral("h"),
                                     QStringLiteral("hh"),  QStringLiteral("hpp"), QStringLiteral("hxx") };
    return ext.contains(QFileInfo(path).suffix().toLower());
}

} // namespace

bool c_ide_view::handle_analysis_action(const QString& id, c_code_editor* editor)
{
    const QString current = editor ? editor->file_path() : QString();
    if (id == QLatin1String("code.inspect"))
    {
        const bool has_vcs = !m_root.isEmpty() && QFileInfo::exists(QDir(m_root).filePath(QStringLiteral(".git")));
        c_inspect_code_dialog dialog(is_cpp_file(current) ? current : QString(), has_vcs, this);
        if (dialog.exec() != QDialog::Accepted)
        {
            return true;
        }
        const QString database = find_compile_database(m_root, analysis_build_directory(m_cmake));
        QStringList files;
        QString scope_name;
        switch (dialog.scope())
        {
        case e_inspection_scope::file:
            files << current;
            scope_name = tr("File '%1'").arg(QFileInfo(current).fileName());
            break;
        case e_inspection_scope::uncommitted:
        {
            QProcess git;
            git.setWorkingDirectory(m_root);
            git.start(QStringLiteral("git"), { QStringLiteral("status"), QStringLiteral("--porcelain"),
                                               QStringLiteral("--untracked-files=all") });
            git.waitForFinished(10000);
            for (const QString& line : QString::fromUtf8(git.readAllStandardOutput()).split(QLatin1Char('\n')))
            {
                const QString path = QDir(m_root).filePath(line.mid(3).section(QStringLiteral(" -> "), -1));
                if (line.size() > 3 && !line.startsWith(QLatin1Char('D')) && is_cpp_file(path) &&
                    QFileInfo::exists(path))
                {
                    files << path;
                }
            }
            scope_name = tr("Uncommitted Files");
            break;
        }
        case e_inspection_scope::project:
            files = database.isEmpty() ? QStringList() : compile_database_files(database);
            scope_name = tr("Project '%1'").arg(QFileInfo(m_root).fileName());
            break;
        }
        if (!dialog.include_tests())
        {
            files.erase(std::remove_if(files.begin(), files.end(), [](const QString& f)
                                       { return f.contains(QLatin1String("test"), Qt::CaseInsensitive); }),
                        files.end());
        }
        if (files.isEmpty())
        {
            notify(database.isEmpty() && dialog.scope() == e_inspection_scope::project
                       ? tr("Inspect Code: no compilation database found (reload the CMake project first)")
                       : tr("Inspect Code: no C/C++ files in the selected scope"),
                   true);
            return true;
        }
        run_inspection(files, scope_name);
    }
    else if (id == QLatin1String("tools.compiler_info") || id == QLatin1String("code.show_preprocessed"))
    {
        const bool info = id == QLatin1String("tools.compiler_info");
        const QString build_dir = find_compile_database(m_root, analysis_build_directory(m_cmake));
        QString program;
        QStringList arguments;
        QString directory;
        if (!editor ||
            !cpp_assembly_command(current, build_dir, QStringLiteral("/dev/null"), program, arguments, directory))
        {
            notify(
                tr("%1: %2 has no compile command (reload the CMake project first)")
                    .arg(info ? tr("Show Compiler Info") : tr("Show Preprocessed File"), QFileInfo(current).fileName()),
                true);
            return true;
        }
        // cpp_assembly_command() appends "-S -fverbose-asm -o <output>"; replace that tail.
        if (arguments.size() >= 4 && arguments.at(arguments.size() - 4) == QLatin1String("-S"))
        {
            arguments.resize(arguments.size() - 4);
        }
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        if (m_cmake && m_cmake->current_profile())
        {
            env =
                c_cmake::environment(*m_cmake->current_profile(), m_cmake->toolchain_for(*m_cmake->current_profile()));
        }
        const QString base = QFileInfo(current).fileName();
        if (!info)
        {
            const QString output = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                       .filePath(QStringLiteral("ts_ide_analysis/%1.i").arg(base));
            QDir().mkpath(QFileInfo(output).absolutePath());
            const QString log =
                run_sync(program, arguments + QStringList { QStringLiteral("-E"), QStringLiteral("-o"), output },
                         directory, env);
            if (!QFileInfo::exists(output))
            {
                notify(tr("Show Preprocessed File failed: %1").arg(log.trimmed().left(400)), true);
                return true;
            }
            m_editors->open_file(output);
            return true;
        }
        // Compiler info: kind, version, switches, include search paths and predefined macros, as the reference
        // "Compiler Info" view lists them.
        QStringList switches;
        for (const QString& a : arguments)
        {
            if (QFileInfo(QDir(directory).absoluteFilePath(a)).absoluteFilePath() !=
                QFileInfo(current).absoluteFilePath())
            {
                switches << a;
            }
        }
        const QString language = current.endsWith(QLatin1String(".c")) ? QStringLiteral("c") : QStringLiteral("c++");
        const QString version = run_sync(program, { QStringLiteral("--version") }, directory, env);
        const QString verbose = run_sync(program,
                                         switches + QStringList { QStringLiteral("-x"), language, QStringLiteral("-E"),
                                                                  QStringLiteral("-v"), QStringLiteral("-o"),
                                                                  QProcess::nullDevice(), QProcess::nullDevice() },
                                         directory, env);
        QString defines = run_sync(program,
                                   switches + QStringList { QStringLiteral("-x"), language, QStringLiteral("-E"),
                                                            QStringLiteral("-dM"), QProcess::nullDevice() },
                                   directory, env);
        QStringList define_lines = defines.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        define_lines.sort();
        QStringList includes;
        bool in_includes = false;
        for (const QString& line : verbose.split(QLatin1Char('\n')))
        {
            if (line.startsWith(QLatin1String("#include <...> search starts here:")) ||
                line.startsWith(QLatin1String("#include \"...\" search starts here:")))
            {
                in_includes = true;
                continue;
            }
            if (line.startsWith(QLatin1String("End of search list.")))
            {
                in_includes = false;
            }
            if (in_includes && line.startsWith(QLatin1Char(' ')))
            {
                includes << line.trimmed();
            }
        }
        const QString kind = version.contains(QLatin1String("clang"), Qt::CaseInsensitive) ? QStringLiteral("Clang")
                                                                                           : QStringLiteral("GCC");
        QString text;
        text += tr("Compiler info for %1 in configuration '%2'\n\n")
                    .arg(QDir(m_root).relativeFilePath(current),
                         m_cmake && m_cmake->current_profile() ? m_cmake->current_profile()->name : tr("<none>"));
        text += tr("Compiler kind: %1  path: %2\n").arg(kind, program);
        text += tr("Compiler version: %1\n\n").arg(version.section(QLatin1Char('\n'), 0, 0).trimmed());
        text += tr("Compiler switches:\n");
        for (const QString& s : switches)
        {
            text += QStringLiteral("  ") + s + QLatin1Char('\n');
        }
        text += tr("\nHeader search paths:\n");
        for (const QString& s : includes)
        {
            text += QStringLiteral("  ") + s + QLatin1Char('\n');
        }
        text += tr("\nDefines (%1):\n").arg(define_lines.size());
        text += define_lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
        const QString path = write_temp(tr("Compiler Info - %1.txt").arg(base), text);
        if (!path.isEmpty())
        {
            m_editors->open_file(path);
        }
    }
    else
    {
        return false;
    }
    return true;
}

void c_ide_view::run_inspection(const QStringList& files, const QString& scope_name)
{
    if (!m_inspection)
    {
        m_inspection = new c_inspection_results_view(m_problems_stack);
        m_problems_stack->addWidget(m_inspection);
        m_problems_window->add_tab(tr("Inspection"));
        connect(m_inspection, &c_inspection_results_view::location_activated, this,
                [this](const QString& path, int line, int column) { open_file(path, line, column); });
        connect(m_inspection, &c_inspection_results_view::rerun_requested, this,
                [this]()
                {
                    if (!m_inspection_files.isEmpty())
                    {
                        run_inspection(m_inspection_files, m_inspection_scope);
                    }
                });
    }
    if (!m_tidy)
    {
        m_tidy = new c_clang_tidy_runner(this);
        connect(m_tidy, &c_clang_tidy_runner::progress, this,
                [this](int done, int total, const QString& file)
                {
                    m_inspection->set_progress(done, total);
                    m_status->show_message(
                        tr("Inspecting code... %1/%2 %3").arg(done).arg(total).arg(QFileInfo(file).fileName()), 0);
                });
        connect(m_tidy, &c_clang_tidy_runner::finished, this,
                [this](const QList<inspection_problem_t>& problems, bool cancelled)
                {
                    m_inspection->set_results(problems, m_root);
                    m_status->show_message(cancelled ? tr("Inspection cancelled")
                                                     : tr("Code inspection finished: %n problem(s)", nullptr,
                                                          static_cast<int>(problems.size())));
                });
    }
    m_inspection_files = files;
    m_inspection_scope = scope_name;
    m_inspection->begin(scope_name, static_cast<int>(files.size()));
    activate_tool(e_tool_window::problems);
    m_problems_window->set_current_tab(2);
    m_problems_stack->setCurrentIndex(1);
    m_tidy->start(files, find_compile_database(m_root, analysis_build_directory(m_cmake)), m_root);
}

bool c_ide_view::cpp_test_marker_menu(const QString& path, c_code_editor* editor, const QPoint& pos)
{
    cpp_test_t test;
    if (!cpp_test_at(editor->document(), editor->run_marker_line(), &test) || m_root.isEmpty())
    {
        return false;
    }
    const QString target = cpp_target_of_file(path, find_compile_database(m_root, analysis_build_directory(m_cmake)));
    if (target.isEmpty())
    {
        notify(tr("%1 does not belong to any CMake target (reload the CMake project)").arg(QFileInfo(path).fileName()),
               true);
        return true;
    }
    const run_configuration_t c = cpp_test_configuration(test, target);
    if (c.name.isEmpty())
    {
        return false;
    }
    // The reference gutter popup of a test: Run '<test>' and Modify Run Configuration...
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(c_icon_painter::make_icon(e_icon::run), tr("Run '%1'\tCtrl+Shift+F10").arg(c.name), this,
                    [this, c]()
                    {
                        save_all();
                        m_configs.set_temporary(c);
                        publish_selection();
                        run_configuration(c.name);
                    });
    menu->addAction(c_icon_painter::make_icon(e_icon::edit), tr("Modify Run Configuration..."), this,
                    [this, c]()
                    {
                        m_configs.set_temporary(c);
                        edit_configurations();
                    });
    menu->popup(pos);
    return true;
}

} // namespace ts_ide
