/**
 * @file editor/editor_context_menu.cpp
 * @brief Implementation of the code editor's popup menu.
 *
 * Structure of the reference's "EditorPopupMenu" for a source file in a Git project (new UI):
 * ShowIntentionsGroup, $Cut/$Copy (selection only), CopyAsRichText (selection only), $Paste,
 * "Copy / Paste Special", EditorToggleColumnMode | EditorPopupMenu1 (FindSelectionInPath with a
 * selection, Find Usages, "Go To", "Folding", "Analyze" without a selection) | $SearchWeb (selection
 * only) | EditorLangPopupMenu ("Refactor", Generate, the run context group, "Open In", "Local History",
 * "Git") | CompareClipboardWithSelection, Create Gist.
 */
#include "editor/editor_context_menu.h"
#include "core/icon_painter.h"
#include "core/menu_factory.h"
#include "editor/code_editor.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QUrl>

namespace ts_ide
{

namespace
{

/// Shorthand for the enablement enum inside this file.
using st = e_menu_state;

/// Ids of the actions this module handles itself instead of the factory's dispatcher.
const QString c_copy_reference = QStringLiteral("editor_menu.copy_reference");
const QString c_copy_plain = QStringLiteral("editor_menu.copy_plain");
const QString c_copy_rich = QStringLiteral("editor_menu.copy_rich");
const QString c_search_web = QStringLiteral("editor_menu.search_web");
const QString c_open_associated = QStringLiteral("editor_menu.open_associated");
const QString c_open_github = QStringLiteral("editor_menu.open_github");
const QString c_git_add = QStringLiteral("editor_menu.git_add");

/**
 * @brief Creates an action entry.
 * @param id       Action identifier (empty for entries without a feature behind them).
 * @param text     Label.
 * @param shortcut Shortcut text of the reference's default keymap.
 * @param state    Enablement rule.
 * @param icon     Leading icon.
 * @return The entry.
 */
menu_entry_t item(const QString& id, const QString& text, const char* shortcut = "", st state = st::always,
                  e_icon icon = e_icon::none)
{
    return { id, text, QString::fromUtf8(shortcut), state, icon, {}, {} };
}

/**
 * @brief Creates an entry for a feature this IDE does not have; it is shown disabled.
 * @param text     Label.
 * @param shortcut Shortcut text of the reference's default keymap.
 * @param icon     Leading icon.
 * @return The entry.
 */
menu_entry_t off(const QString& text, const char* shortcut = "", e_icon icon = e_icon::none)
{
    return item(QString(), text, shortcut, st::never, icon);
}

/**
 * @brief Creates a separator entry.
 * @return The separator.
 */
menu_entry_t sep()
{
    return {};
}

/**
 * @brief Creates a sub-menu entry.
 * @param text     Label.
 * @param children Sub-menu entries.
 * @param icon     Leading icon.
 * @return The sub-menu entry.
 */
menu_entry_t sub(const QString& text, std::vector<menu_entry_t> children, e_icon icon = e_icon::none)
{
    return { QString(), text, QString(), st::always, icon, std::move(children), {} };
}

/**
 * @brief Returns the state for an entry that only works with a selection.
 * @param context Editor context.
 * @return Enabled with a selection, disabled otherwise.
 */
st with_selection(const editor_menu_context_t& context)
{
    return context.has_selection ? st::always : st::never;
}

/**
 * @brief Finds the work tree of the Git repository containing a path.
 * @param path File path.
 * @return Work tree directory, or an empty string outside a repository.
 */
QString find_git_root(const QString& path)
{
    QDir dir = QFileInfo(path).absoluteDir();
    while (true)
    {
        if (QFileInfo::exists(dir.filePath(QStringLiteral(".git"))))
        {
            return dir.absolutePath();
        }
        if (!dir.cdUp())
        {
            return QString();
        }
    }
}

/**
 * @brief Reads the GitHub web URL of a repository from its remotes.
 * @param git_root Work tree of the repository.
 * @return "https://github.com/owner/repo", or an empty string without a GitHub remote.
 */
QString find_github_url(const QString& git_root)
{
    QFile config(QDir(git_root).filePath(QStringLiteral(".git/config")));
    if (git_root.isEmpty() || !config.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    static const QRegularExpression c_remote(
        QStringLiteral(
            R"(url\s*=\s*(?:https?://|ssh://)?(?:[^@\s]+@)?github\.com[:/]([^/\s]+/[^/\s]+?)(?:\.git)?\s*$)"),
        QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = c_remote.match(QString::fromUtf8(config.readAll()));
    return match.hasMatch() ? QStringLiteral("https://github.com/") + match.captured(1) : QString();
}

/**
 * @brief Reads the current branch (or commit) of a repository.
 * @param git_root Work tree of the repository.
 * @return Branch name or commit hash; "HEAD" when unknown.
 */
QString current_revision(const QString& git_root)
{
    QFile head(QDir(git_root).filePath(QStringLiteral(".git/HEAD")));
    if (!head.open(QIODevice::ReadOnly))
    {
        return QStringLiteral("HEAD");
    }
    const QString text = QString::fromUtf8(head.readAll()).trimmed();
    return text.startsWith(QLatin1String("ref: refs/heads/")) ? text.mid(16) : text;
}

/**
 * @brief Renders an SVG of the icon resources as a menu icon.
 * @param name Resource name without extension.
 * @return The icon.
 */
QIcon svg_icon(const QString& name)
{
    return c_icon_painter::svg_icon(name);
}

/**
 * @brief Calls a function for every action of a menu and its sub-menus.
 * @param menu  Menu to walk.
 * @param visit Callback.
 */
template <typename F> void for_each_action(QMenu* menu, const F& visit)
{
    for (QAction* action : menu->actions())
    {
        if (action->menu())
        {
            for_each_action(action->menu(), visit);
        }
        visit(action);
    }
}

/**
 * @brief Path of the edited file relative to the project root (or its name outside the project).
 * @param context Editor context.
 * @return The path.
 */
QString project_relative_path(const editor_menu_context_t& context)
{
    const QString root = context.project_root.isEmpty() ? context.git_root : context.project_root;
    const QString relative = root.isEmpty() ? QString() : QDir(root).relativeFilePath(context.file_path);
    return relative.isEmpty() || relative.startsWith(QLatin1String("..")) ? QFileInfo(context.file_path).fileName()
                                                                          : relative;
}

/**
 * @brief Runs the action of an id handled by this module.
 * @param id      Action id.
 * @param editor  Editor the menu was opened for.
 * @param context Editor context.
 */
void run_local_action(const QString& id, c_code_editor* editor, const editor_menu_context_t& context)
{
    const QTextCursor cursor = editor->textCursor();
    if (id == c_copy_reference)
    {
        // The reference copies "path:line" for elements without a qualified name.
        QApplication::clipboard()->setText(
            QStringLiteral("%1:%2").arg(project_relative_path(context)).arg(cursor.blockNumber() + 1));
    }
    else if (id == c_copy_plain)
    {
        QApplication::clipboard()->setText(cursor.selection().toPlainText());
    }
    else if (id == c_copy_rich)
    {
        // Rich text keeps the editor font and colours of the selected fragment.
        auto* mime = new QMimeData();
        const QTextDocumentFragment fragment = cursor.selection();
        mime->setText(fragment.toPlainText());
        mime->setHtml(QStringLiteral("<pre style=\"font-family:'%1'\">%2</pre>")
                          .arg(editor->font().family(), fragment.toPlainText().toHtmlEscaped()));
        QApplication::clipboard()->setMimeData(mime);
    }
    else if (id == c_search_web)
    {
        QUrl url(QStringLiteral("https://www.google.com/search"));
        url.setQuery(QStringLiteral("q=") + QString::fromUtf8(QUrl::toPercentEncoding(cursor.selectedText())));
        QDesktopServices::openUrl(url);
    }
    else if (id == c_open_associated)
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(context.file_path));
    }
    else if (id == c_open_github)
    {
        const QString relative = QDir(context.git_root).relativeFilePath(context.file_path);
        QDesktopServices::openUrl(QUrl(QStringLiteral("%1/blob/%2/%3#L%4")
                                           .arg(context.github_url, current_revision(context.git_root), relative)
                                           .arg(cursor.blockNumber() + 1)));
    }
    else if (id == c_git_add)
    {
        QProcess::startDetached(QStringLiteral("git"),
                                { QStringLiteral("add"), QStringLiteral("--"), context.file_path }, context.git_root);
    }
}

} // namespace

editor_menu_context_t editor_menu_context(const c_code_editor* editor, const QString& project_root)
{
    editor_menu_context_t context;
    context.project_root = project_root;
    if (!editor)
    {
        return context;
    }
    context.file_path = editor->file_path();
    context.has_selection = editor->textCursor().hasSelection();
    context.git_root = context.file_path.isEmpty() ? QString() : find_git_root(context.file_path);
    context.github_url = find_github_url(context.git_root);
    // The reference offers "Run" when a run configuration can be created from the context: a file with main().
    static const QRegularExpression c_main(QStringLiteral(R"(\bint\s+main\s*\()"));
    context.runnable = !context.file_path.isEmpty() && editor->toPlainText().contains(c_main);
    return context;
}

std::vector<menu_entry_t> editor_context_menu_entries(const editor_menu_context_t& context)
{
    const bool selection = context.has_selection;
    std::vector<menu_entry_t> entries;
    const auto add = [&entries](menu_entry_t entry) { entries.push_back(std::move(entry)); };

    // ShowIntentionsGroup (LangActions.xml, anchor "first").
    add(item(QStringLiteral("code.quick_fix"), QObject::tr("Show Context Actions"), "Alt+Enter"));
    add(sep());

    // $Cut, $Copy and CopyAsRichText are hidden in the popup without a selection.
    if (selection)
    {
        add(item(QStringLiteral("edit.cut"), QObject::tr("Cu&t"), "Ctrl+X", st::always, e_icon::cut));
        add(item(QStringLiteral("edit.copy"), QObject::tr("&Copy"), "Ctrl+C", st::always, e_icon::copy));
        add(item(c_copy_rich, QObject::tr("Copy as Rich Text")));
    }
    add(item(QStringLiteral("edit.paste"), QObject::tr("&Paste"), "Ctrl+V", st::always, e_icon::paste));
    add(sub(QObject::tr("Copy / Paste Special"),
            {
                item(c_copy_reference, QObject::tr("Cop&y Reference"), "Ctrl+Alt+Shift+C"),
                item(c_copy_plain, QObject::tr("Copy as Plain Text"), "", with_selection(context)),
                item(QStringLiteral("edit.paste_plain"), QObject::tr("Paste as P&lain Text"), "Ctrl+Alt+Shift+V"),
                off(QObject::tr("Past&e from History..."), "Ctrl+Shift+V"),
            }));
    // QPlainTextEdit has no block selection, so the toggle cannot be offered.
    add(item(QStringLiteral("edit.column_mode"), QObject::tr("Column Selection &Mode"), "Alt+Shift+Insert"));
    add(sep());

    // EditorPopupMenu1: FindSelectionInPath, then the compact EditorPopupMenu1.FindRefactor group.
    if (selection)
    {
        add(item(QStringLiteral("find.in_files"), QObject::tr("Find in Files")));
    }
    add(item(QStringLiteral("edit.find_usages"), QObject::tr("Find &Usages"), "Alt+F7"));
    add(sub(QObject::tr("Go To"),
            {
                item(QStringLiteral("navigate.declaration"), QObject::tr("&Declaration or Usages"), "Ctrl+B"),
                item(QStringLiteral("navigate.implementation"), QObject::tr("I&mplementation(s)"), "Ctrl+Alt+B"),
                item(QStringLiteral("navigate.type_declaration"), QObject::tr("&Type Declaration"), "Ctrl+Shift+B"),
                item(QStringLiteral("navigate.super_method"), QObject::tr("S&uper Method"), "Ctrl+U"),
                item(QStringLiteral("navigate.related"), QObject::tr("&Related Symbol..."), "Ctrl+Alt+Home"),
                off(QObject::tr("T&est"), "Ctrl+Shift+T"),
            }));
    add(sep());
    add(sub(
        QObject::tr("Folding"),
        {
            item(QStringLiteral("code.fold.expand"), QObject::tr("E&xpand"), "Ctrl+NumPad +"),
            item(QStringLiteral("code.fold.expand_recursive"), QObject::tr("Expand &Recursively"), "Ctrl+Alt+NumPad +"),
            item(QStringLiteral("code.fold.expand_all"), QObject::tr("&Expand All"), "Ctrl+Shift+NumPad +"),
            sep(),
            item(QStringLiteral("code.fold.collapse"), QObject::tr("&Collapse"), "Ctrl+NumPad -"),
            item(QStringLiteral("code.fold.collapse_recursive"), QObject::tr("Coll&apse Recursively"),
                 "Ctrl+Alt+NumPad -"),
            item(QStringLiteral("code.fold.collapse_all"), QObject::tr("Collapse &All"), "Ctrl+Shift+NumPad -"),
            sep(),
            sub(QObject::tr("Expand to L&evel"),
                { item(QStringLiteral("code.fold.level_1"), QStringLiteral("1"), "Ctrl+NumPad * 1"),
                  item(QStringLiteral("code.fold.level_2"), QStringLiteral("2"), "Ctrl+NumPad * 2"),
                  item(QStringLiteral("code.fold.level_3"), QStringLiteral("3"), "Ctrl+NumPad * 3"),
                  item(QStringLiteral("code.fold.level_4"), QStringLiteral("4"), "Ctrl+NumPad * 4"),
                  item(QStringLiteral("code.fold.level_5"), QStringLiteral("5"), "Ctrl+NumPad * 5") }),
            sub(QObject::tr("Expand All to &Level"),
                { item(QStringLiteral("code.fold.all_level_1"), QStringLiteral("1"), "Ctrl+Shift+NumPad * 1"),
                  item(QStringLiteral("code.fold.all_level_2"), QStringLiteral("2"), "Ctrl+Shift+NumPad * 2"),
                  item(QStringLiteral("code.fold.all_level_3"), QStringLiteral("3"), "Ctrl+Shift+NumPad * 3"),
                  item(QStringLiteral("code.fold.all_level_4"), QStringLiteral("4"), "Ctrl+Shift+NumPad * 4"),
                  item(QStringLiteral("code.fold.all_level_5"), QStringLiteral("5"), "Ctrl+Shift+NumPad * 5") }),
            sep(),
            item(QStringLiteral("code.fold.expand_doc"), QObject::tr("Expand &Doc Comments")),
            item(QStringLiteral("code.fold.collapse_doc"), QObject::tr("Collapse D&oc Comments")),
        }));
    // EditorPopupMenuAnalyze is an EditorPopupNoSelectionGroup; its anchor misses, so it lands last in the group.
    if (!selection)
    {
        add(sub(QObject::tr("Analy&ze"), {
                                             item(QStringLiteral("code.inspect"), QObject::tr("&Inspect Code...")),
                                             item(QStringLiteral("code.cleanup"), QObject::tr("&Code Cleanup...")),
                                             sep(),
                                             off(QObject::tr("Silent Code Cleanup")),
                                             off(QObject::tr("Run Inspection by Name..."), "Ctrl+Alt+Shift+I"),
                                             off(QObject::tr("Configure Current File Analysis..."), "Ctrl+Alt+Shift+H"),
                                             off(QObject::tr("View &Offline Inspection Results...")),
                                         }));
    }
    add(sep());

    // $SearchWeb is visible only with a selection.
    if (selection)
    {
        add(item(c_search_web, QObject::tr("&Search with Google")));
        add(sep());
    }

    // EditorLangPopupMenu: RenameElement hides itself in popups, then "Refactor" and Generate.
    add(sub(QObject::tr("&Refactor"),
            {
                item(QStringLiteral("refactor.this"), QObject::tr("Refactor This..."), "Ctrl+Alt+Shift+T"),
                item(QStringLiteral("refactor.rename"), QObject::tr("&Rename..."), "Shift+F6"),
                item(QStringLiteral("refactor.change_signature"), QObject::tr("Change Signature..."), "Ctrl+F6"),
                sep(),
                sub(QObject::tr("Extract/Introduce"),
                    {
                        item(QStringLiteral("refactor.extract_variable"), QObject::tr("Introduce &Variable..."),
                             "Ctrl+Alt+V"),
                        item(QStringLiteral("refactor.introduce_constant"), QObject::tr("Introduce &Constant..."),
                             "Ctrl+Alt+C"),
                        off(QObject::tr("Introduce &Field..."), "Ctrl+Alt+F"),
                        item(QStringLiteral("refactor.extract_parameter"), QObject::tr("Introduce &Parameter..."), "Ctrl+Alt+P"),
                        sep(),
                        item(QStringLiteral("refactor.extract_function"), QObject::tr("&Method..."), "Ctrl+Alt+M"),
                    }),
                item(QStringLiteral("refactor.inline"), QObject::tr("&Inline..."), "Ctrl+Alt+N"),
                sep(),
                item(QStringLiteral("refactor.move"), QObject::tr("&Move..."), "F6"),
                off(QObject::tr("C&opy..."), "F5"),
                item(QStringLiteral("refactor.safe_delete"), QObject::tr("&Safe Delete..."), "Alt+Delete"),
            }));
    add(item(QStringLiteral("code.generate_popup"), QObject::tr("Generate..."), "Alt+Insert"));
    add(sep());

    // EditorPopupMenu.Run: RunContextGroup with the executor actions and "More Run/Debug".
    if (context.runnable)
    {
        const QString name = QFileInfo(context.file_path).fileName();
        add(item(QStringLiteral("run.current_file"), QObject::tr("Run '%1'").arg(name), "Ctrl+Shift+F10", st::always,
                 e_icon::run));
        add(off(QObject::tr("Debug '%1'").arg(name), "", e_icon::debug));
        add(sub(QObject::tr("More Run/Debug"),
                {
                    item(QStringLiteral("run.coverage"), QObject::tr("Run '%1' with Coverage").arg(name)),
                    off(QObject::tr("Profile '%1'").arg(name)),
                    sep(),
                    item(QStringLiteral("run.edit_configurations"), QObject::tr("Modify Run Configuration...")),
                }));
        add(sep());
    }

    // SplitRevealGroup: OpenInRightSplit needs a project-view selection, the RevealGroup popup follows.
    std::vector<menu_entry_t> open_in = {
        item(QStringLiteral("editor.open_in_files"), QObject::tr("Files")),
        item(QStringLiteral("navigate.file_path"), QObject::tr("File &Path"), "Ctrl+Alt+Shift+2"),
        item(QStringLiteral("view.terminal"), QObject::tr("Terminal")),
        item(c_open_associated, QObject::tr("Associated Application")),
    };
    if (!context.github_url.isEmpty())
    {
        open_in.push_back(item(c_open_github, QObject::tr("GitHub")));
    }
    add(sub(QObject::tr("Open In"), std::move(open_in)));
    add(sep());

    // VersionControlsGroup: "Local History" first, then the VCS group of the file's repository.
    add(sub(QObject::tr("Local &History"),
            {
                item(QStringLiteral("localhistory.show"), QObject::tr("Show &History...")),
                item(QStringLiteral("localhistory.show_selection"), QObject::tr("Show History for Selection...")),
                sep(),
                off(QObject::tr("Show Project History...")),
                off(QObject::tr("R&ecent Changes"), "Alt+Shift+C"),
                item(QStringLiteral("localhistory.put_label"), QObject::tr("Put &Label...")),
            }));
    if (!context.git_root.isEmpty())
    {
        add(sub(
            QObject::tr("&Git"),
            {
                item(QStringLiteral("vcs.commit"), QObject::tr("Comm&it File...")),
                item(c_git_add, QObject::tr("Add"), "Ctrl+Alt+A", st::always, e_icon::plus),
                sep(),
                off(QObject::tr("A&nnotate with Git Blame")),
                item(QStringLiteral("editor.git_diff"), QObject::tr("Show Diff"), "Ctrl+D", st::always, e_icon::diff),
                off(QObject::tr("&Compare with Revision...")),
                off(QObject::tr("Compare with Branch or Tag...")),
                off(QObject::tr("Show &History"), "", e_icon::history),
                off(QObject::tr("Show History &for Selection...")),
                sep(),
                item(QStringLiteral("vcs.rollback"), QObject::tr("&Rollback..."), "Ctrl+Alt+Z", st::always,
                     e_icon::revert),
                sep(),
                item(QStringLiteral("vcs.push"), QObject::tr("Push..."), "Ctrl+Shift+K", st::always, e_icon::push),
                item(QStringLiteral("vcs.pull"), QObject::tr("Pull...")),
                item(QStringLiteral("vcs.fetch"), QObject::tr("Fetch"), "", st::always, e_icon::fetch),
                sep(),
                off(QObject::tr("Merge...")),
                off(QObject::tr("Rebase...")),
                sep(),
                item(QStringLiteral("vcs.branches"), QObject::tr("&Branches..."), "Ctrl+Shift+`", st::always,
                     e_icon::branch),
                item(QStringLiteral("vcs.new_branch"), QObject::tr("New Branch...")),
                off(QObject::tr("New Tag...")),
                off(QObject::tr("Reset HEAD...")),
                sep(),
                off(QObject::tr("Stash Changes...")),
                off(QObject::tr("Unstash Changes...")),
                sep(),
                off(QObject::tr("Manage Remotes...")),
                item(QStringLiteral("vcs.clone"), QObject::tr("Clone...")),
            }));
    }
    add(sep());

    // CompareClipboardWithSelection, then the GitHub plugin's Create Gist (appended to the group).
    add(item(QStringLiteral("view.compare_clipboard"), QObject::tr("Compare with Clip&board")));
    add(off(QObject::tr("Create Gist...")));
    return entries;
}

const std::vector<menu_entry_t>& editor_context_menu()
{
    // Every entry the popup can show, for the keymap settings page.
    static const std::vector<menu_entry_t> entries = []()
    {
        editor_menu_context_t context;
        context.file_path = QStringLiteral("main.cpp");
        context.git_root = QStringLiteral("/");
        context.github_url = QStringLiteral("https://github.com/");
        context.has_selection = true;
        context.runnable = true;
        return editor_context_menu_entries(context);
    }();
    return entries;
}

QMenu* create_editor_context_menu(c_menu_factory& factory, c_code_editor* editor, const QString& project_root,
                                  QWidget* parent)
{
    const editor_menu_context_t context = editor_menu_context(editor, project_root);
    QMenu* menu = factory.create_menu(editor_context_menu_entries(context), parent);
    menu->setAttribute(Qt::WA_DeleteOnClose);

    // Icons the shared e_icon set does not have, from the reference's icon set.
    static const QHash<QString, QString> c_svg_icons = {
        { QStringLiteral("code.quick_fix"), QStringLiteral("intention_bulb") },
        { QStringLiteral("view.compare_clipboard"), QStringLiteral("diff_with_clipboard") },
        { c_open_github, QStringLiteral("github") },
    };
    const QString gist = QObject::tr("Create Gist...");
    for_each_action(menu,
                    [&](QAction* action)
                    {
                        const QString id = action->property("ts_menu_id").toString();
                        if (c_svg_icons.contains(id))
                        {
                            action->setIcon(svg_icon(c_svg_icons.value(id)));
                        }
                        else if (action->property("ts_menu_text").toString() == gist)
                        {
                            action->setIcon(svg_icon(QStringLiteral("github")));
                        }
                        if (!id.startsWith(QLatin1String("editor_menu.")) || !editor)
                        {
                            return;
                        }
                        // Local actions bypass the shared dispatcher, which does not know their ids.
                        QObject::disconnect(action, &QAction::triggered, &factory, nullptr);
                        QObject::connect(action, &QAction::triggered, editor,
                                         [id, editor, context]() { run_local_action(id, editor, context); });
                    });
    return menu;
}

} // namespace ts_ide
