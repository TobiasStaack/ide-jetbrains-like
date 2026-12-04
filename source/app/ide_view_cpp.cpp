/**
 * @file app/ide_view_cpp.cpp
 * @brief c_ide_view: reference C/C++ editor actions and the "does not belong to any project target" banner.
 */
#include "app/cpp_actions.h"
#include "app/ide_view.h"
#include "cmake/cmake_model.h"
#include "cmake/cmake_service.h"
#include "core/icon_painter.h"
#include "dialogs/new_cpp_dialogs.h"
#include "dotnet/dotnet_integration.h"
#include "editor/code_editor.h"
#include "editor/cpp_editor_tools.h"
#include "editor/editor_area.h"
#include "lsp/code_insight.h"
#include "vcs/commit_view.h"
#include "widgets/status_bar.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMenu>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QToolTip>
#include <QUrl>

namespace ts_ide
{

namespace
{

/**
 * @brief Build directory of the active CMake profile (empty if none).
 */
QString active_build_directory(c_cmake_service* cmake)
{
    if (!cmake || !cmake->is_cmake_project() || !cmake->current_profile())
    {
        return {};
    }
    return cmake->current_profile()->build_path(cmake->source_directory());
}

/**
 * @brief Converts leading indentation of the selected lines (or the whole document) between tabs and spaces.
 */
void convert_indents(c_code_editor* editor, bool to_spaces)
{
    QTextCursor cursor = editor->textCursor();
    QTextDocument* document = editor->document();
    QTextBlock first = cursor.hasSelection() ? document->findBlock(cursor.selectionStart()) : document->firstBlock();
    QTextBlock last = cursor.hasSelection() ? document->findBlock(cursor.selectionEnd()) : document->lastBlock();
    static const QRegularExpression leading(QStringLiteral("^[ \\t]+"));
    QTextCursor edit(document);
    edit.beginEditBlock();
    for (QTextBlock block = first; block.isValid(); block = block.next())
    {
        const QRegularExpressionMatch m = leading.match(block.text());
        if (m.hasMatch())
        {
            const QString indent = m.captured(0);
            int width = 0;
            for (QChar c : indent)
            {
                width = c == QLatin1Char('\t') ? (width / 4 + 1) * 4 : width + 1;
            }
            const QString replacement =
                to_spaces ? QString(width, QLatin1Char(' '))
                          : QString(width / 4, QLatin1Char('\t')) + QString(width % 4, QLatin1Char(' '));
            if (replacement != indent)
            {
                QTextCursor c(block);
                c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, static_cast<int>(indent.size()));
                c.insertText(replacement);
            }
        }
        if (block == last)
        {
            break;
        }
    }
    edit.endEditBlock();
}

/**
 * @brief Text of the nearest enclosing function / class header above the caret (Context Info).
 */
QString context_line(c_code_editor* editor)
{
    static const QRegularExpression header(QStringLiteral(
        R"(^\s*(?:template\s*<.*>\s*)?(?:class|struct|namespace|[\w:<>,\*&\s~]+\s*\([^;]*\)\s*(?:const)?\s*(?:noexcept)?\s*(?:override)?\s*\{?\s*$))"));
    int depth = 0;
    for (QTextBlock block = editor->textCursor().block(); block.isValid(); block = block.previous())
    {
        const QString text = block.text();
        depth += static_cast<int>(text.count(QLatin1Char('}')) - text.count(QLatin1Char('{')));
        if (depth < 0 && header.match(text).hasMatch())
        {
            return QStringLiteral("%1: %2").arg(block.blockNumber() + 1).arg(text.trimmed());
        }
        if (depth < 0)
        {
            depth = 0;
        }
    }
    return {};
}

} // namespace

bool c_ide_view::handle_cpp_action(const QString& id, c_code_editor* editor)
{
    if (id == QLatin1String("navigate.switch_header"))
    {
        const QString other = cpp_counterpart_file(editor->file_path(), m_root);
        if (other.isEmpty())
        {
            notify(tr("No matching header or source file found for %1").arg(QFileInfo(editor->file_path()).fileName()));
        }
        else
        {
            m_editors->open_file(other);
        }
    }
    else if (id == QLatin1String("navigate.file_path"))
    {
        // the reference "File Path" popup: every parent directory; choosing one opens it in the file manager.
        QMenu* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        QFileInfo info(editor->file_path());
        menu->addAction(c_icon_painter::make_icon(e_icon::file_generic), info.fileName(), this,
                        [path = info.absoluteFilePath()]()
                        { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
        for (QDir dir = info.dir();;)
        {
            const QString path = dir.absolutePath();
            menu->addAction(c_icon_painter::make_icon(e_icon::folder), QDir::toNativeSeparators(path), this,
                            [path]() { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
            if (!dir.cdUp())
            {
                break;
            }
        }
        menu->popup(editor->mapToGlobal(editor->cursorRect().bottomLeft()));
    }
    else if (id == QLatin1String("navigate.select_in"))
    {
        QMenu* menu = new QMenu(tr("Select In"), this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction(tr("1. Project View"), this, [this]() { handle_action(QStringLiteral("view.project")); });
        menu->addAction(tr("2. Explorer"), this, [path = editor->file_path()]()
                        { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
        menu->addAction(tr("3. Terminal"), this, [this]() { handle_action(QStringLiteral("view.terminal")); });
        menu->popup(editor->mapToGlobal(editor->cursorRect().bottomLeft()));
    }
    else if (id == QLatin1String("edit.paste_plain"))
    {
        editor->insertPlainText(QGuiApplication::clipboard()->text());
    }
    else if (id == QLatin1String("edit.indents_to_spaces") || id == QLatin1String("edit.indents_to_tabs"))
    {
        convert_indents(editor, id == QLatin1String("edit.indents_to_spaces"));
    }
    else if (id == QLatin1String("view.context_info"))
    {
        const QString context = context_line(editor);
        QToolTip::showText(editor->mapToGlobal(editor->cursorRect().topLeft()),
                           context.isEmpty() ? tr("No context") : context, editor);
    }
    else if (id == QLatin1String("view.compare_clipboard"))
    {
        // Diff of clipboard vs. selection (or whole file), shown in the diff viewer.
        QTemporaryDir dir;
        if (!dir.isValid())
        {
            return true;
        }
        const QString left = dir.filePath(QStringLiteral("Clipboard"));
        const QString right = dir.filePath(QFileInfo(editor->file_path()).fileName());
        QFile l(left);
        QFile r(right);
        if (l.open(QIODevice::WriteOnly) && r.open(QIODevice::WriteOnly))
        {
            l.write(QGuiApplication::clipboard()->text().toUtf8());
            const QTextCursor cursor = editor->textCursor();
            r.write((cursor.hasSelection() ? cursor.selectedText().replace(QChar(0x2029), QLatin1Char('\n'))
                                           : editor->toPlainText())
                        .toUtf8());
            l.close();
            r.close();
            QProcess git;
            git.setWorkingDirectory(dir.path());
            git.start(QStringLiteral("git"),
                      { QStringLiteral("diff"), QStringLiteral("--no-index"), QStringLiteral("--no-color"),
                        QStringLiteral("Clipboard"), QFileInfo(right).fileName() });
            git.waitForFinished(10000);
            const QString diff = QString::fromUtf8(git.readAllStandardOutput());
            if (diff.isEmpty())
            {
                notify(tr("Contents are identical"));
            }
            else
            {
                show_diff_dialog(this, tr("Clipboard vs. %1").arg(QFileInfo(editor->file_path()).fileName()), diff);
            }
        }
    }
    else if (id == QLatin1String("code.surround_with"))
    {
        cpp_surround_with(editor, this);
    }
    else if (id == QLatin1String("code.unwrap"))
    {
        if (!cpp_unwrap_remove(editor, this))
        {
            notify(tr("Nothing to unwrap here"));
        }
    }
    else if (id == QLatin1String("refactor.introduce_constant") || id == QLatin1String("refactor.introduce_typedef") ||
             id == QLatin1String("refactor.introduce_define"))
    {
        const e_cpp_introduce kind = id.endsWith(QLatin1String("constant"))  ? e_cpp_introduce::constant
                                     : id.endsWith(QLatin1String("typedef")) ? e_cpp_introduce::type_alias
                                                                             : e_cpp_introduce::define;
        QString error;
        if (!cpp_introduce(editor, kind, this, error))
        {
            notify(error, true);
        }
    }
    else if (id == QLatin1String("code.surround_live_template"))
    {
        cpp_surround_with_live_template(editor, this);
    }
    else if (id == QLatin1String("code.insert_live_template"))
    {
        cpp_insert_live_template(editor, this);
    }
    else if (id == QLatin1String("code.document"))
    {
        cpp_document(editor);
    }
    else if (id == QLatin1String("code.inspect"))
    {
        activate_tool(e_tool_window::problems);
    }
    else if (id == QLatin1String("code.override_members") || id == QLatin1String("code.implement_members") ||
             id == QLatin1String("code.generate_definitions"))
    {
        // clangd offers these as code actions (Define outline, Override pure virtual methods ...).
        m_insight->handle_action(QStringLiteral("code.generate"));
    }
    else if (id == QLatin1String("code.generate_popup"))
    {
        // the reference "Generate" popup (Alt+Insert) for C++.
        const bool in_class = !cpp_enclosing_class(editor).isEmpty();
        QMenu* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addSection(tr("Generate"));
        const struct
        {
            const char* text;
            e_cpp_generate kind;
        } entries[] = {
            { QT_TR_NOOP("&Definitions"), e_cpp_generate::definitions },
            { QT_TR_NOOP("&Constructor"), e_cpp_generate::constructor },
            { QT_TR_NOOP("D&estructor"), e_cpp_generate::destructor },
            { QT_TR_NOOP("Copy and &move operations"), e_cpp_generate::copy_move },
            { QT_TR_NOOP("&Getters and setters"), e_cpp_generate::getters_setters },
            { QT_TR_NOOP("&Missing members"), e_cpp_generate::missing_members },
            { QT_TR_NOOP("&Overriding members"), e_cpp_generate::overriding },
            { QT_TR_NOOP("E&quality operators"), e_cpp_generate::equality },
            { QT_TR_NOOP("&Relational operators"), e_cpp_generate::relational },
            { QT_TR_NOOP("&Stream operations"), e_cpp_generate::stream },
            { QT_TR_NOOP("&Hash function"), e_cpp_generate::hash },
            { QT_TR_NOOP("S&wap function"), e_cpp_generate::swap },
        };
        for (const auto& entry : entries)
        {
            const e_cpp_generate kind = entry.kind;
            QAction* action =
                menu->addAction(tr(entry.text), this,
                                [this, editor, kind]()
                                {
                                    if (kind == e_cpp_generate::definitions ||
                                        kind == e_cpp_generate::missing_members || kind == e_cpp_generate::overriding)
                                    {
                                        m_insight->handle_action(QStringLiteral("code.generate"));
                                        return;
                                    }
                                    QString error;
                                    if (!cpp_generate(editor, kind, error))
                                    {
                                        notify(error, true);
                                    }
                                });
            const bool clangd = kind == e_cpp_generate::definitions || kind == e_cpp_generate::missing_members ||
                                kind == e_cpp_generate::overriding;
            action->setEnabled(clangd || in_class);
        }
        menu->popup(editor->mapToGlobal(editor->cursorRect().bottomLeft()));
    }
    else if (id == QLatin1String("editor.show_assembly"))
    {
        const QString build_dir = active_build_directory(m_cmake);
        const QString source = editor->file_path();
        const QString output =
            QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                .filePath(QStringLiteral("ts_ide_asm_%1.s").arg(QFileInfo(source).completeBaseName()));
        QString program;
        QStringList arguments;
        QString directory;
        if (!cpp_is_source(source) || !cpp_assembly_command(source, build_dir, output, program, arguments, directory))
        {
            notify(tr("Show Assembly: %1 has no compile command in the active CMake profile (reload the CMake project "
                      "first)")
                       .arg(QFileInfo(source).fileName()),
                   true);
            return true;
        }
        auto* process = new QProcess(this);
        process->setWorkingDirectory(directory);
        if (const cmake_profile_t* profile = m_cmake->current_profile())
        {
            process->setProcessEnvironment(c_cmake::environment(*profile, m_cmake->toolchain_for(*profile)));
        }
        process->setProcessChannelMode(QProcess::MergedChannels);
        m_status->show_message(tr("Compiling %1 to assembly...").arg(QFileInfo(source).fileName()));
        connect(process, &QProcess::finished, this,
                [this, process, output](int code, QProcess::ExitStatus)
                {
                    const QString log = QString::fromLocal8Bit(process->readAll());
                    process->deleteLater();
                    if (code != 0 || !QFileInfo::exists(output))
                    {
                        notify(tr("Show Assembly failed: %1").arg(log.trimmed().left(400)), true);
                        return;
                    }
                    m_editors->open_file(output);
                });
        process->start(program, arguments);
    }
    else
    {
        return false;
    }
    return true;
}

void c_ide_view::update_target_banner(c_code_editor* editor)
{
    if (!editor)
    {
        return;
    }
    if (update_java_banner(editor))
    {
        return;
    }
    const QString path = editor->file_path();
    // C# files without a language server get the setup notification instead (dotnet/dotnet_integration.h).
    if (const QString csharp = m_dotnet ? m_dotnet->banner_for(path) : QString(); !csharp.isEmpty())
    {
        editor->set_banner(csharp, c_dotnet_integration::banner_action());
        return;
    }
    if (!cpp_is_source(path) || !m_cmake || !m_cmake->is_cmake_project())
    {
        editor->set_banner(QString());
        return;
    }
    // Only sources inside the project tree, and only when a compile database exists (as reference after a reload).
    if (QDir(m_root).relativeFilePath(path).startsWith(QLatin1String("..")))
    {
        editor->set_banner(QString());
        return;
    }
    const int listed = cpp_in_compile_database(path, active_build_directory(m_cmake));
    if (listed == 0)
    {
        editor->set_banner(
            tr("This file does not belong to any project target; code insight features might not work properly."),
            tr("Fix..."));
    }
    else
    {
        editor->set_banner(QString());
    }
}

void c_ide_view::fix_target_membership(c_code_editor* editor)
{
    if (java_banner_action(editor))
    {
        return;
    }
    const std::vector<cmake_declared_target_t> targets =
        cmake_declared_targets(m_cmake ? m_cmake->source_directory() : m_root);
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(tr("Add to Target"));
    if (targets.empty())
    {
        menu->addAction(tr("No targets declared in CMakeLists.txt"))->setEnabled(false);
    }
    const QString path = editor->file_path();
    for (const cmake_declared_target_t& target : targets)
    {
        menu->addAction(c_icon_painter::make_icon(target.library ? e_icon::file_h : e_icon::run), target.name, this,
                        [this, target, path]()
                        {
                            if (cmake_add_sources(target, { path }))
                            {
                                notify(tr("Added %1 to target %2").arg(QFileInfo(path).fileName(), target.name));
                                m_editors->open_file(target.cmake_file);
                                handle_action(QStringLiteral("cmake.reload"));
                            }
                            else
                            {
                                notify(tr("Could not add %1 to target %2").arg(QFileInfo(path).fileName(), target.name),
                                       true);
                            }
                        });
    }
    menu->addSeparator();
    menu->addAction(tr("Reload CMake Project"), this, [this]() { handle_action(QStringLiteral("cmake.reload")); });
    menu->popup(QCursor::pos());
}

} // namespace ts_ide
