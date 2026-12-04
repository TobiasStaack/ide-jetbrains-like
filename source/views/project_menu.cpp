/**
 * @file views/project_menu.cpp
 * @brief Implementation of project_tree_menu(), transcribed from reference 2026.3's project view popup.
 */
#include "views/project_menu.h"
#include "editor/syntax_highlighter.h"

#include <QFileInfo>

namespace ts_ide
{

namespace
{

using st = e_menu_state;

menu_entry_t item(const QString& id, const QString& text, const char* shortcut = "", st state = st::always,
                  e_icon icon = e_icon::none)
{
    return { id, text, QString::fromUtf8(shortcut), state, icon, {} };
}

menu_entry_t item(const char* id, const char* text, const char* shortcut = "", st state = st::always,
                  e_icon icon = e_icon::none)
{
    return item(QString::fromUtf8(id), QString::fromUtf8(text), shortcut, state, icon);
}

/**
 * @brief Restricts an entry to C/C++ projects, like the CLion-only reference actions.
 * @param entry Entry.
 * @return The entry, hidden in projects without C/C++.
 */
menu_entry_t cpp(menu_entry_t entry)
{
    entry.capability = e_capability::cpp;
    return entry;
}

/**
 * @brief Shows an entry only in projects under Git, like the reference VCS popup group.
 * @param entry Entry.
 * @return The entry, hidden outside a Git repository.
 */
menu_entry_t in_repo(menu_entry_t entry)
{
    entry.visible_when = st::in_repo;
    return entry;
}

menu_entry_t sep()
{
    return {};
}

menu_entry_t sub(const char* text, std::vector<menu_entry_t> children, st state = st::always,
                 e_icon icon = e_icon::none)
{
    return { QString(), QString::fromUtf8(text), QString(), state, icon, std::move(children) };
}

} // namespace

std::vector<menu_entry_t> project_tree_menu(const project_menu_context_t& c)
{
    const bool dir = c.is_directory;
    std::vector<menu_entry_t> menu;

    menu.push_back(
        sub("&New", {
                        cpp(item("tree.new_cpp_class", "C++ Class", "", st::always, e_icon::symbol_class)),
                        sep(),
                        cpp(item("tree.new_cpp_source", "C/C++ Source File", "", st::always, e_icon::file_cpp)),
                        cpp(item("tree.new_cpp_header", "C/C++ Header File", "", st::always, e_icon::file_h)),
                        sep(),
                        item("tree.new_file", "File", "", st::always, e_icon::file_text),
                        item("tree.new_scratch", "Scratch File", "Ctrl+Alt+Shift+Insert", st::always, e_icon::scratch),
                        item("tree.new_folder", "Directory", "", st::always, e_icon::new_folder),
                        sep(),
                        cpp(item("tree.new_cmakelists", "CMakeLists.txt", "", st::always, e_icon::file_generic)),
                        cpp(item("tree.new_qt_ui_class", "Qt UI Class", "", st::always, e_icon::file_generic)),
                        item("tree.new_markdown", "Markdown File", "", st::always, e_icon::markdown),
                    }));
    if (c.cmake_project)
    {
        menu.push_back(item("tree.cmake_reload", "Reload CMake Project", "", st::always, e_icon::refresh));
    }
    menu.push_back(sep());
    menu.push_back(item("tree.cut", "Cu&t", "Ctrl+X", c.is_root ? st::never : st::always, e_icon::cut));
    menu.push_back(item("tree.copy", "&Copy", "Ctrl+C", st::always, e_icon::copy));
    menu.push_back(item("tree.copy_path", "Copy Path/Reference..."));
    menu.push_back(item("tree.paste", "&Paste", "Ctrl+V", st::needs_file_clipboard, e_icon::paste));
    menu.push_back(sep());
    if (!dir)
    {
        menu.push_back(item("tree.find_usages", "Find &Usages", "Alt+F7"));
    }
    if (dir)
    {
        menu.push_back(item("tree.find_in_files", "Find in Files...", "Ctrl+Shift+F"));
        menu.push_back(item("tree.replace_in_files", "Repl&ace in Files...", "Ctrl+Shift+R"));
    }
    menu.push_back(item("", "Inspect Code...", "", st::never));
    menu.push_back(sep());
    menu.push_back(item("tree.rename", "&Rename...", "Shift+F6", c.is_root ? st::never : st::always));
    menu.push_back(
        sub("&Refactor", {
                             item("tree.rename", "Rename...", "Shift+F6", c.is_root ? st::never : st::always),
                             item("tree.move", "Move...", "F6", c.is_root ? st::never : st::always),
                             item("tree.copy_to", "Copy...", "F5", c.is_root ? st::never : st::always),
                             sep(),
                             item("tree.delete", "Safe Delete...", "Alt+Delete", c.is_root ? st::never : st::always),
                         }));
    menu.push_back(sub("Bookmarks", { item("", "Add Bookmark", "F11", st::never),
                                      item("", "Add Mnemonic Bookmark...", "Ctrl+F11", st::never) }));
    menu.push_back(item("tree.delete", "&Delete...", "Delete", c.is_root ? st::never : st::always));
    menu.push_back(sep());
    if (dir || c_syntax_highlighter::detect_language(c.path) != e_language::plain)
    {
        menu.push_back(item("tree.reformat", "&Reformat Code", "Ctrl+Alt+L", st::always, e_icon::reformat));
    }
    menu.push_back(item("", "Optimize Imports", "Ctrl+Alt+O", st::never));
    if (!dir)
    {
        menu.push_back(item("", "Override File Type", "", st::never));
    }
    menu.push_back(sep());

    if (!dir && !c.run_target.isEmpty())
    {
        menu.push_back(item(QStringLiteral("tree.run_target"), QStringLiteral("Run '%1'").arg(c.run_target),
                            "Ctrl+Shift+F10", st::always, e_icon::run));
        menu.push_back(item(QStringLiteral("tree.debug_target"), QStringLiteral("Debug '%1'").arg(c.run_target), "",
                            st::never, e_icon::debug));
        menu.push_back(item("run.edit_configurations", "Modify Run Configuration..."));
        menu.push_back(sep());
    }
    else if (!dir && c.runnable_file)
    {
        menu.push_back(item(QStringLiteral("tree.run"), QStringLiteral("Run '%1'").arg(QFileInfo(c.path).fileName()),
                            "Ctrl+Shift+F10", st::always, e_icon::run));
        menu.push_back(item("run.edit_configurations", "Modify Run Configuration..."));
        menu.push_back(sep());
    }

    if (!dir)
    {
        menu.push_back(item("tree.open_split", "Open in Right Split", "Shift+Enter", st::always, e_icon::split));
    }
    menu.push_back(
        sub("Open In", { item("tree.open_in_files", "Explorer"), item("tree.open_terminal", "Terminal"),
                         item("tree.open_external", "Associated Application", "", dir ? st::never : st::always) }));
    menu.push_back(sep());
    menu.push_back(sub("Local &History", { item("tree.git_history", "Show History", "", st::always, e_icon::history),
                                           item("localhistory.put_label", "Put Label...") }));
    menu.push_back(
        in_repo(sub("&Git", { item("vcs.commit", dir ? "Commit Directory..." : "Commit File..."),
                              item("tree.git_add", "Add", "Ctrl+Alt+A"), sep(),
                              item("tree.git_diff", "Show Diff", "", dir ? st::never : st::always, e_icon::diff),
                              item("tree.git_history", "Show History", "", st::always, e_icon::history),
                              item("tree.git_rollback", "Rollback...", "Ctrl+Alt+Z", st::always, e_icon::revert) })));
    menu.push_back(item("tree.reload", "Reload from Disk", "", st::always, e_icon::refresh));
    menu.push_back(sep());
    menu.push_back(item("tree.compare_with", "Compare With...", "Ctrl+D", st::always, e_icon::diff));
    if (!dir)
    {
        menu.push_back(item("tree.compare_editor", "Compare File with Editor", "",
                            c.can_compare_with_editor ? st::always : st::never));
    }
    menu.push_back(sep());

    std::vector<menu_entry_t> marks;
    if (dir)
    {
        if (c.mark == e_dir_mark::none)
        {
            marks = { item("tree.mark_sources", "Project Sources and Headers", "", st::always, e_icon::folder),
                      item("tree.mark_library", "Library Files", "", st::always, e_icon::library),
                      item("tree.mark_excluded", "Excluded", "", st::always, e_icon::folder) };
        }
        else
        {
            const char* label = c.mark == e_dir_mark::sources   ? "Unmark Project Sources and Headers"
                                : c.mark == e_dir_mark::library ? "Unmark Library Files"
                                                                : "Cancel Exclusion";
            marks = { item("tree.mark_none", label) };
        }
        menu.push_back(sub("Mar&k Directory as", marks, c.is_root ? st::never : st::always));
    }
    else
    {
        marks = { c.mark == e_dir_mark::excluded
                      ? item("tree.mark_none", "Cancel Exclusion")
                      : item("tree.mark_excluded", "Excluded", "", st::always, e_icon::folder) };
        menu.push_back(sub("Mar&k File As", marks));
    }
    return menu;
}

} // namespace ts_ide
