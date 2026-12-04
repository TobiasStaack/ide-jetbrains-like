/**
 * @file app/ide_view_java.cpp
 * @brief Java editor actions of the IDE view: the Generate (Alt+Insert) popup and Show Bytecode.
 */
#include "app/ide_view.h"
#include "app/java_actions.h"
#include "core/icon_painter.h"
#include "dialogs/project_structure_dialog.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "lsp/lsp_manager.h"
#include "run/run_configuration.h"
#include "views/bytecode_view.h"
#include "widgets/flat_button.h"
#include "widgets/status_bar.h"
#include "widgets/tool_window.h"

#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Replaces the editor text with new text as one undoable edit that only touches the changed range.
 * @param editor Editor.
 * @param text   New text.
 * @param caret  Caret offset to set afterwards.
 */
void apply_text(c_code_editor* editor, const QString& text, int caret)
{
    const QString old = editor->toPlainText();
    int prefix = 0;
    while (prefix < old.size() && prefix < text.size() && old[prefix] == text[prefix])
    {
        ++prefix;
    }
    int suffix = 0;
    while (suffix < old.size() - prefix && suffix < text.size() - prefix &&
           old[old.size() - 1 - suffix] == text[text.size() - 1 - suffix])
    {
        ++suffix;
    }
    QTextCursor cursor = editor->textCursor();
    cursor.beginEditBlock();
    cursor.setPosition(prefix);
    cursor.setPosition(old.size() - suffix, QTextCursor::KeepAnchor);
    cursor.insertText(text.mid(prefix, text.size() - prefix - suffix));
    cursor.endEditBlock();
    cursor.setPosition(qBound(0, caret, text.size()));
    editor->setTextCursor(cursor);
    editor->ensureCursorVisible();
}

/**
 * @brief Quotes a shell argument.
 * @param text Argument.
 * @return Quoted argument.
 */
QString shell_quote(const QString& text)
{
    return QLatin1Char('\'') + QString(text).replace(QLatin1Char('\''), QLatin1String("'\\''")) + QLatin1Char('\'');
}

/**
 * @brief Returns the language server entry for a Java or Kotlin file when that server is missing.
 * @param path File path.
 * @return Server, or nullptr when the file is not Java/Kotlin or a server is available.
 */
const lsp_server_t* missing_jvm_server(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix();
    const QString key = suffix == QLatin1String("java")                                   ? QStringLiteral("java")
                        : suffix == QLatin1String("kt") || suffix == QLatin1String("kts") ? QStringLiteral("kotlin")
                                                                                          : QString();
    if (key.isEmpty())
    {
        return nullptr;
    }
    for (const lsp_server_t& server : c_lsp_manager::servers())
    {
        if (server.key == key)
        {
            return c_lsp_manager::resolve_command(server).isEmpty() ? &server : nullptr;
        }
    }
    return nullptr;
}

/**
 * @brief Directory into which a language server is downloaded.
 * @param key Server key.
 * @return Directory.
 */
QString server_directory(const QString& key)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/ts-ide/lsp/") + key;
}

} // namespace

bool c_ide_view::update_java_banner(c_code_editor* editor)
{
    const lsp_server_t* server = missing_jvm_server(editor->file_path());
    if (!server)
    {
        return false;
    }
    if (server->key == QLatin1String("java"))
    {
        editor->set_banner(tr("Java language server is not installed. Code completion, navigation and error "
                              "highlighting are limited to the built-in basic support."),
                           tr("Download Eclipse JDT Language Server..."));
    }
    else
    {
        editor->set_banner(tr("Kotlin language server is not installed. Code completion, navigation and error "
                              "highlighting are not available."),
                           tr("Download Kotlin LSP..."));
    }
    return true;
}

bool c_ide_view::java_banner_action(c_code_editor* editor)
{
    const lsp_server_t* server = missing_jvm_server(editor->file_path());
    if (!server)
    {
        return false;
    }
    const bool java = server->key == QLatin1String("java");
    const QString directory = server_directory(server->key);
    // The reference asks before anything is downloaded and names the source and the destination.
    QDialog dialog(this);
    dialog.setWindowTitle(java ? tr("Download Eclipse JDT Language Server") : tr("Download Kotlin LSP"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 16, 20, 12);
    const QString url = java ? QStringLiteral("https://download.eclipse.org/jdtls/snapshots/"
                                              "jdt-language-server-latest.tar.gz")
                             : QStringLiteral("https://github.com/Kotlin/kotlin-lsp/releases");
    auto* text = new QLabel(
        java
            ? tr("<p>The Eclipse JDT Language Server provides code completion, navigation, refactorings and error "
                 "highlighting for Java.</p><p>It will be downloaded from<br><a href=\"%1\">%1</a><br>and installed "
                 "into<br><code>%2</code></p><p>It requires Java 21 or newer and Python 3.</p>")
                  .arg(url, directory.toHtmlEscaped())
            : tr("<p>Kotlin LSP provides code completion, navigation and error highlighting for Kotlin.</p><p>Download "
                 "the release archive from<br><a href=\"%1\">%1</a><br>and unpack it so that the launcher is "
                 "<code>%2/bin/kotlin-lsp</code>, or install <code>kotlin-lsp</code> on the PATH.</p>")
                  .arg(url, directory.toHtmlEscaped()),
        &dialog);
    text->setWordWrap(true);
    text->setOpenExternalLinks(true);
    text->setTextInteractionFlags(Qt::TextBrowserInteraction);
    text->setMinimumWidth(520);
    layout->addWidget(text);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    QPushButton* download =
        buttons->addButton(java ? tr("Download") : tr("Open Download Page"), QDialogButtonBox::AcceptRole);
    download->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
    {
        return true;
    }
    if (!java)
    {
        QDesktopServices::openUrl(QUrl(url));
        return true;
    }
    auto* process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    m_status->show_message(tr("Downloading Eclipse JDT Language Server..."));
    connect(process, &QProcess::finished, this,
            [this, process, directory](int code, QProcess::ExitStatus)
            {
                const QString log = QString::fromLocal8Bit(process->readAll()).trimmed();
                process->deleteLater();
                m_status->show_message(QString());
                if (code != 0 || !QFileInfo(directory + QStringLiteral("/bin/jdtls")).isExecutable())
                {
                    notify(tr("Eclipse JDT Language Server download failed: %1").arg(log.right(400)), true);
                    return;
                }
                notify(tr("Eclipse JDT Language Server was installed into %1").arg(directory));
                // Start the server for the open Java editors.
                m_lsp->set_root(m_root);
                for (c_code_editor* e : m_editors->editors())
                {
                    m_lsp->attach(e);
                    update_target_banner(e);
                }
            });
    process->start(QStringLiteral("bash"),
                   { QStringLiteral("-c"), QStringLiteral("set -e; mkdir -p %1; curl -fsSL %2 | tar xz -C %1")
                                               .arg(shell_quote(directory), shell_quote(url)) });
    return true;
}

bool c_ide_view::java_test_marker_menu(const QString& path, c_code_editor* editor, const QPoint& pos)
{
    java_test_t test;
    if (!path.endsWith(QLatin1String(".java")) || !java_test_at(editor->document(), editor->run_marker_line(), &test))
    {
        return false;
    }
    const QString simple = test.qualified_class.section(QLatin1Char('.'), -1);
    const QString name = test.method.isEmpty() ? simple : simple + QLatin1Char('.') + test.method;
    run_configuration_t c;
    const QString root = m_root.isEmpty() ? QFileInfo(path).absolutePath() : m_root;
    if (QFileInfo::exists(root + QStringLiteral("/pom.xml")))
    {
        // Maven Surefire selects a method with Class#method.
        c = run_configuration_t::create(e_config_type::maven, name);
        c.extra = QStringLiteral("test -Dsurefire.failIfNoSpecifiedTests=false -Dtest=") + simple +
                  (test.method.isEmpty() ? QString() : QLatin1Char('#') + test.method);
    }
    else if (QFileInfo::exists(root + QStringLiteral("/build.gradle")) ||
             QFileInfo::exists(root + QStringLiteral("/build.gradle.kts")))
    {
        c = run_configuration_t::create(e_config_type::gradle, name);
        c.extra =
            QStringLiteral("test --tests ") +
            shell_quote(test.qualified_class + (test.method.isEmpty() ? QString() : QLatin1Char('.') + test.method));
    }
    else
    {
        // Plain project: compile the sources against the JUnit console launcher and run it.
        const QString launcher = java_find_junit_console();
        if (launcher.isEmpty())
        {
            notify(tr("Cannot run %1: JUnit is not available. Add junit-platform-console-standalone to the local Maven "
                      "repository or use a Maven/Gradle project.")
                       .arg(name),
                   true);
            return true;
        }
        const QString classes = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                    .filePath(QStringLiteral("ts_ide_junit_classes"));
        const QString javac = java_project_settings_t::tool(root, QStringLiteral("javac"));
        c = run_configuration_t::create(e_config_type::java, name);
        c.interpreter = java_project_settings_t::tool(root, QStringLiteral("java"));
        c.program = launcher;
        c.before_launch = { QStringLiteral("cmd:rm -rf %1 && mkdir -p %1 && find %2 -name '*.java' -not -path '*/.*' "
                                           "> %1/sources.txt && %3 -g -d %1 -cp %4 @%1/sources.txt")
                                .arg(shell_quote(classes), shell_quote(root), shell_quote(javac),
                                     shell_quote(launcher)) };
        c.arguments = QStringLiteral("execute --disable-banner --class-path %1 %2")
                          .arg(shell_quote(classes), test.method.isEmpty()
                                                         ? QStringLiteral("--select-class ") + test.qualified_class
                                                         : QStringLiteral("--select-method ") + test.qualified_class +
                                                               QLatin1Char('#') + test.method);
    }
    c.working_directory = m_root.isEmpty() ? root : QStringLiteral("$PROJECT_DIR$");
    c.temporary = true;
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(c_icon_painter::make_icon(e_icon::run), tr("Run '%1'\tCtrl+Shift+F10").arg(name), this,
                    [this, c, root]()
                    {
                        save_all();
                        if (m_root.isEmpty())
                        {
                            c_run_configuration_store scratch;
                            scratch.set_configurations({ c });
                            QString error;
                            const QString command = scratch.command_line(c, root, QString(), error);
                            command.isEmpty() ? notify(error, true) : (void)m_runner->execute(c.name, command, root);
                            return;
                        }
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

c_tool_window* c_ide_view::create_bytecode_window()
{
    m_bytecode_window = new c_tool_window(tr("Bytecode"), false, this);
    m_bytecode = new c_bytecode_view(m_bytecode_window);
    m_bytecode_window->add_header_widget(m_bytecode->tab_bar());
    m_bytecode_window->set_content(m_bytecode);
    // The reference title actions: "Show Debug Info" and "Sync with Editor".
    c_flat_button* debug = m_bytecode_window->add_action(e_icon::info, tr("Show Debug Info"));
    debug->setCheckable(true);
    debug->setChecked(m_bytecode->show_debug_info());
    connect(debug, &QAbstractButton::toggled, m_bytecode, &c_bytecode_view::set_show_debug_info);
    c_flat_button* sync = m_bytecode_window->add_action(e_icon::refresh, tr("Sync with Editor"));
    sync->set_svg(QStringLiteral("autoscroll_to_source"));
    sync->setCheckable(true);
    sync->setChecked(m_bytecode->sync_with_editor());
    connect(sync, &QAbstractButton::toggled, m_bytecode, &c_bytecode_view::set_sync_with_editor);
    connect(m_editors, &c_editor_area::editor_created, this,
            [this](c_code_editor* editor)
            {
                connect(editor, &QPlainTextEdit::cursorPositionChanged, this,
                        [this, editor]()
                        {
                            if (m_bytecode->count() > 0 && editor->file_path().endsWith(QLatin1String(".java")))
                            {
                                m_bytecode->sync(editor->file_path(), editor->textCursor().blockNumber() + 1);
                            }
                        });
            });
    return m_bytecode_window;
}

void c_ide_view::show_project_structure()
{
    if (m_root.isEmpty())
    {
        notify(tr("Open a project to edit its structure"), true);
        return;
    }
    c_project_structure_dialog dialog(m_root, this);
    dialog.exec();
}

bool c_ide_view::handle_java_action(const QString& id, c_code_editor* editor)
{
    if (!editor->file_path().endsWith(QLatin1String(".java")))
    {
        return false;
    }
    if (id == QLatin1String("code.generate_popup"))
    {
        // The reference Java "Generate" popup (Alt+Insert), working on the text so that it needs no language server.
        java_class_t cls;
        const bool in_class = java_enclosing_class(editor->toPlainText(), editor->textCursor().position(), cls);
        QMenu* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addSection(tr("Generate"));
        const struct
        {
            const char* text;
            e_java_generate kind;
        } entries[] = {
            { QT_TR_NOOP("Constructor"), e_java_generate::constructor },
            { QT_TR_NOOP("Getter"), e_java_generate::getter },
            { QT_TR_NOOP("Setter"), e_java_generate::setter },
            { QT_TR_NOOP("Getter and Setter"), e_java_generate::getter_and_setter },
            { QT_TR_NOOP("equals() and hashCode()"), e_java_generate::equals_hash_code },
            { QT_TR_NOOP("toString()"), e_java_generate::to_string },
        };
        for (const auto& entry : entries)
        {
            const e_java_generate kind = entry.kind;
            QAction* action =
                menu->addAction(tr(entry.text), this,
                                [this, editor, kind]()
                                {
                                    QString text = editor->toPlainText();
                                    QString error;
                                    int caret = 0;
                                    if (!java_generate(text, editor->textCursor().position(), kind, error, caret))
                                    {
                                        notify(error, true);
                                        return;
                                    }
                                    apply_text(editor, text, caret);
                                });
            action->setEnabled(in_class && cls.kind != QLatin1String("interface"));
        }
        menu->popup(editor->mapToGlobal(editor->cursorRect().bottomLeft()));
        return true;
    }
    if (id == QLatin1String("view.show_bytecode"))
    {
        // The reference "Show Bytecode": javap on the compiled class of the class at the caret.
        const QString source = editor->file_path();
        const QString text = editor->toPlainText();
        java_class_t cls;
        QString name = QFileInfo(source).completeBaseName();
        if (java_enclosing_class(text, editor->textCursor().position(), cls))
        {
            name = cls.name;
        }
        const QString package = java_package(text);
        const QString qualified = package.isEmpty() ? name : package + QLatin1Char('.') + name;
        const QString javap = java_project_settings_t::tool(project_root(), QStringLiteral("javap"));
        if (javap.isEmpty())
        {
            notify(tr("Show Bytecode: javap was not found. Configure a JDK (File | Project Structure | SDKs)."), true);
            return true;
        }
        QString class_file =
            java_find_class_file(project_root(), qualified, QFileInfo(source).lastModified().toMSecsSinceEpoch());
        QString class_path;
        if (class_file.isEmpty())
        {
            // No up-to-date build output: compile the single file into a scratch folder.
            const QString javac = java_project_settings_t::tool(project_root(), QStringLiteral("javac"));
            if (javac.isEmpty())
            {
                notify(tr("Show Bytecode: class file for %1 not found. Compile the project first.").arg(qualified),
                       true);
                return true;
            }
            class_path = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                             .filePath(QStringLiteral("ts_ide_bytecode"));
            QDir(class_path).removeRecursively();
            QDir().mkpath(class_path);
            QProcess compile;
            compile.setProcessChannelMode(QProcess::MergedChannels);
            m_status->show_message(tr("Compiling %1...").arg(QFileInfo(source).fileName()));
            compile.start(javac, { QStringLiteral("-g"), QStringLiteral("-proc:none"), QStringLiteral("-d"), class_path,
                                   QStringLiteral("-implicit:none"), QStringLiteral("-sourcepath"),
                                   QFileInfo(source).absolutePath(), source });
            compile.waitForFinished(60000);
            if (compile.exitCode() != 0)
            {
                notify(tr("Could not find bytecode. Please build the project and try again.\n%2")
                           .arg(QString(), QString::fromLocal8Bit(compile.readAll()).trimmed().left(400)),
                       true);
                return true;
            }
            class_file = QDir(class_path)
                             .filePath(QString(qualified).replace(QLatin1Char('.'), QLatin1Char('/')) +
                                       QStringLiteral(".class"));
        }
        // The reference opens the listing in the "Bytecode" tool window, one tab per class file.
        if (!m_bytecode->show_class(source, class_file, javap))
        {
            notify(tr("Could not find bytecode: could not read class file %1").arg(class_file), true);
        }
        activate_tool(e_tool_window::bytecode);
        m_bytecode->sync(source, editor->textCursor().blockNumber() + 1);
        m_status->show_message(QString());
        return true;
    }
    return false;
}

} // namespace ts_ide
