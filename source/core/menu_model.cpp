/**
 * @file core/menu_model.cpp
 * @brief Menu data transcribed from the reference.
 */
#include "core/menu_model.h"

namespace ts_ide
{

namespace
{

/// Shorthand for the enablement enum inside this file.
using st = e_menu_state;

/**
 * @brief Creates an action entry.
 * @param id       Action identifier.
 * @param text     Label.
 * @param shortcut Shortcut text.
 * @param state    Enablement rule.
 * @param icon     Leading icon.
 * @return The entry.
 */
menu_entry_t item(const char* id, const char* text, const char* shortcut = "", st state = st::always,
                  e_icon icon = e_icon::none)
{
    return { QString::fromUtf8(id), QString::fromUtf8(text), QString::fromUtf8(shortcut), state, icon, {}, {} };
}

/**
 * @brief Restricts an entry to projects with a capability (hidden otherwise, like actions of inapplicable plugins).
 * @param capability Required project capability.
 * @param entry      Entry to restrict.
 * @return The restricted entry.
 */
menu_entry_t needs(e_capability capability, menu_entry_t entry)
{
    entry.capability = capability;
    return entry;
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
 * @param state    Enablement rule.
 * @param icon     Leading icon.
 * @return The sub-menu entry.
 */
menu_entry_t sub(const char* text, std::vector<menu_entry_t> children, st state = st::always,
                 e_icon icon = e_icon::none)
{
    return { QString(), QString::fromUtf8(text), QString(), state, icon, std::move(children), {} };
}

/**
 * @brief Creates an action entry with a bundled SVG icon.
 * @param id       Action identifier.
 * @param text     Label.
 * @param shortcut Shortcut text.
 * @param state    Enablement rule.
 * @param svg      Bundled SVG icon name.
 * @return The entry.
 */
menu_entry_t item_svg(const char* id, const char* text, const char* shortcut, st state, const char* svg)
{
    menu_entry_t entry = item(id, text, shortcut, state);
    entry.svg = QString::fromUtf8(svg);
    return entry;
}

/**
 * @brief Creates an always disabled entry for a reference action without an implementation.
 * @param text     Label.
 * @param shortcut Shortcut text.
 * @return The entry.
 */
menu_entry_t off(const char* text, const char* shortcut = "")
{
    return item("", text, shortcut, st::never);
}

/**
 * @brief Restricts an entry to projects under Git, like the reference Git.MainMenu group.
 * @param entry Entry.
 * @return The entry, hidden while the project is not a Git repository.
 */
menu_entry_t in_repo(menu_entry_t entry)
{
    entry.visible_when = st::in_repo;
    return entry;
}

/**
 * @brief Restricts an entry to projects without version control, like the reference VcsGroups fallback.
 * @param entry Entry.
 * @return The entry, hidden while the project is a Git repository.
 */
menu_entry_t no_repo(menu_entry_t entry)
{
    entry.visible_when = st::no_repo;
    return entry;
}

/**
 * @brief Shows an entry only while a context rule holds, like reference actions that call setEnabledAndVisible().
 * @param rule  Visibility rule.
 * @param entry Entry.
 * @return The entry, hidden while the rule does not hold.
 */
menu_entry_t shown_if(st rule, menu_entry_t entry)
{
    entry.visible_when = rule;
    return entry;
}

} // namespace

const std::vector<top_menu_t>& main_menus()
{
    static const std::vector<top_menu_t> menus = {
        { QStringLiteral("&File"),
          {
              sub("&New",
                  {
                      item("file.new_project", "&Project…", "", st::always, e_icon::folder),
                      item("file.new_project", "Project from Existing Sources…"),
                      item("vcs.clone", "Project from Version Control…"),
                      off("&Module…"),
                      sep(),
                      needs(e_capability::cpp,
                            item("tree.new_cpp_class", "C++ Class", "", st::needs_project, e_icon::file_cpp)),
                      needs(e_capability::cpp,
                            item("tree.new_cpp_source", "C/C++ Source File", "", st::needs_project, e_icon::file_cpp)),
                      needs(e_capability::cpp,
                            item("tree.new_cpp_header", "C/C++ Header File", "", st::needs_project, e_icon::file_h)),
                      sep(),
                      item("file.new_file", "File", "", st::always, e_icon::file_text),
                      item("tree.new_scratch", "Scratch File", "Ctrl+Alt+Shift+Insert", st::always, e_icon::file_text),
                      item("tree.new_folder", "Directory", "", st::needs_project, e_icon::folder),
                      needs(e_capability::cpp,
                            item("tree.new_cmakelists", "CMakeLists.txt", "", st::needs_project, e_icon::file_generic)),
                      item("file.new_markdown", "Markdown File", "", st::always, e_icon::markdown),
                  }),
              item_svg("file.open", "&Open…", "", st::always, "open"),
              sub("&Recent Projects", { menu_entry_t { QStringLiteral("dynamic:recent_projects"),
                                                       QStringLiteral("Recent Projects"),
                                                       QString(),
                                                       st::always,
                                                       e_icon::none,
                                                       {},
                                                       {} },
                                        sep(), item("file.recent_projects", "Manage Projects…") }),
              item("file.close_project", "Close Pro&ject", "", st::needs_project),
              sep(),
              off("Connect to Remote…"),
              sep(),
              item("file.settings", "Se&ttings…", "Ctrl+Alt+S", st::always),
              item_svg("file.project_structure", "Project Structure…", "Ctrl+Alt+Shift+S", st::needs_project,
                       "project_structure"),
              item("file.plugins", "Plugins…"),
              sub("File Properties",
                  { shown_if(st::needs_file, off("File Encoding")), off("Remove BOM"), off("Associate with File Type…"),
                    shown_if(st::needs_file, off("Toggle Read-Only Attribute")),
                    sub("Line Separators", { off("CRLF - Windows (\\r\\n)"), off("LF - Unix and macOS (\\n)"),
                                             off("CR - Classic macOS (\\r)") }) }),
              sep(),
              sub("Local &History",
                  { item("localhistory.show", "Show &History…", "", st::needs_file),
                    shown_if(st::needs_editor, off("Show History for Selection…")), sep(), off("Show Project History…"),
                    item("view.vcs", "R&ecent Changes", "Alt+Shift+C", st::needs_project),
                    item("localhistory.put_label", "Put &Label…", "", st::needs_project) }),
              sep(),
              item_svg("file.save_all", "&Save All", "Ctrl+S", st::always, "save"),
              item_svg("file.reload", "Reload All from Disk", "Ctrl+Alt+Y", st::always, "refresh"),
              off("Repair IDE"),
              off("Invalidate Caches…"),
              sep(),
              sub("Manage IDE Settings", { off("Import Settings…"), off("&Export Settings…"), sep(),
                                           off("Restore Default Settings…"), off("Backup and Sync…") }),
              sub("New Projects Setup",
                  { item("file.settings", "Settings for New Projects…"), off("Run Configuration Templates…"),
                    item("file.toolchains", "Toolchains for New Projects…") }),
              sep(),
              off("Save File as Temp&late…"),
              sep(),
              sub("Export", { off("Files or Selection to &HTML…") }),
              item_svg("", "&Print…", "", st::never, "print"),
              sep(),
              off("Power Save Mode"),
              sep(),
              item("file.exit", "E&xit", "", st::always),
          } },
        { QStringLiteral("&Edit"),
          {
              item("edit.undo", "Undo", "Ctrl+Z", st::needs_undo, e_icon::undo),
              item("edit.redo", "Redo", "Ctrl+Shift+Z", st::needs_redo, e_icon::redo),
              sep(),
              item("edit.cut", "Cu&t", "Ctrl+X", st::needs_cut_copy, e_icon::cut),
              item("edit.copy", "&Copy", "Ctrl+C", st::needs_cut_copy, e_icon::copy),
              sub("Copy Path/Reference…",
                  { item("editor.copy_path", "Absolute Path", "|Ctrl+Shift+C", st::needs_file), off("File Name"), sep(),
                    off("Path from Content Root"), off("Path from Source Root"), off("Path From Repository Root"),
                    sep(), off("Toolbox URL"), off("Cop&y Reference", "Ctrl+Alt+Shift+C") },
                  st::needs_editor),
              sub("Paste",
                  { item("edit.paste", "&Paste", "Ctrl+V", st::needs_paste, e_icon::paste),
                    item("edit.paste_history", "Past&e from History…", "Ctrl+Shift+V", st::needs_clipboard_history),
                    item("edit.paste_plain", "Paste as P&lain Text", "Ctrl+Alt+Shift+V", st::needs_editor) }),
              item("edit.delete", "&Delete", "Delete", st::needs_cut_copy),
              sep(),
              sub("&Find",
                  { item("edit.find", "&Find…", "Ctrl+F", st::needs_editor, e_icon::find),
                    item("edit.replace", "&Replace…", "Ctrl+R", st::needs_editor, e_icon::replace),
                    item("edit.find_next", "Find &Next / Move to Next Occurrence", "F3", st::needs_editor),
                    item("edit.find_prev", "Find Pre&vious / Move to Previous Occurrence", "Shift+F3",
                         st::needs_editor),
                    item("edit.all_occurrences", "Select All Occurrences", "Ctrl+Alt+Shift+J", st::needs_editor),
                    item("edit.next_occurrence", "Add Selection for Next Occurrence", "Alt+J", st::needs_editor),
                    item("edit.unselect_occurrence", "Unselect Occurrence", "Alt+Shift+J", st::needs_editor),
                    off("Search in Selection Only", "Ctrl+Alt+E"), sep(),
                    off("Next Occurrence of the Word at Caret", "Ctrl+F3"),
                    off("Previous Occurrence of the Word at Caret", "Ctrl+Shift+F3"), sep(),
                    item("find.in_files", "Find in Files…", "Ctrl+Shift+F", st::needs_project),
                    item("find.replace_in_files", "Repl&ace in Files…", "Ctrl+Shift+R", st::needs_project), sep(),
                    off("Search S&tructurally…"), off("Repla&ce Structurally…") }),
              sub("Find Usages",
                  { item("edit.find_usages", "Find &Usages", "Alt+F7", st::needs_identifier),
                    off("Find Usages Settings…", "Ctrl+Alt+Shift+7"), off("&Show Usages", "Ctrl+Alt+7"), sep(),
                    off("F&ind Usages in File", "Ctrl+F7"), off("&Highlight Usages in File", "Ctrl+Shift+F7"),
                    off("Next Highlighted Usage"), off("Previous Highlighted Usage") }),
              sep(),
              item("edit.column_mode", "Column Selection &Mode", "Alt+Shift+Insert", st::needs_editor),
              item("edit.select_all", "Select &All", "Ctrl+A", st::needs_editor),
              item("edit.carets_line_ends", "Add Carets to Ends of Selected Lines", "Alt+Shift+G", st::needs_editor),
              item("edit.extend_selection", "Extend Selection", "Ctrl+W", st::needs_editor),
              item("edit.shrink_selection", "Shrink Selection", "Ctrl+Shift+W", st::needs_editor),
              sep(),
              item("edit.toggle_case", "Toggle Case", "Ctrl+Shift+U", st::needs_editor),
              item("edit.join_lines", "Join Lines", "Ctrl+Shift+J", st::needs_editor),
              item("edit.duplicate", "Duplicate Line or Selection", "Ctrl+D", st::needs_editor),
              off("Fill Paragraph"),
              item("edit.sort_lines", "Sort Lines", "", st::needs_editor),
              item("edit.reverse_lines", "Reverse Lines", "", st::needs_editor),
              off("Transpose"),
              sep(),
              item("edit.indent", "Indent Selection", "Tab", st::needs_selection),
              item("edit.unindent", "Unindent Line or Selection", "Shift+Tab", st::needs_editor),
              sub("Convert Indents", { item("edit.indents_to_spaces", "To Spaces", "", st::needs_editor),
                                       item("edit.indents_to_tabs", "To Tabs", "", st::needs_editor) }),
              sep(),
              sub("Macro&s", { off("Pla&y Back Last Macro"), off("Start/Stop Macro &Recording"), off("&Edit Macros"),
                               off("Play Saved Macros…") }),
              sub("Boo&kmarks", { item("bookmarks.toggle", "Toggle &Bookmark", "F11", st::needs_editor),
                                  off("Toggle Bookmark Mnemonic…", "Ctrl+F11"), sep(), off("Previous Line Bookmark"),
                                  off("Next Line Bookmark"), sep(),
                                  item("bookmarks.show", "Show Bookmarks…", "Shift+F11", st::needs_project),
                                  off("Go to Mnemonic…", "Ctrl+Shift+F11") }),
              sep(),
              shown_if(st::never, off("Emo&ji && Symbols", "Ctrl+Alt+;")),
              off("Encode XML/HTML Special Characters"),
          } },
        { QStringLiteral("&View"),
          {
              sub("&Tool Windows",
                  { item("view.project", "Project", "Alt+1", st::needs_project, e_icon::folder),
                    item("view.bookmarks", "Bookmarks", "Alt+2", st::needs_project), item("view.find", "Find", "Alt+3"),
                    item("view.run", "Run", "Alt+4", st::needs_project, e_icon::services),
                    item("view.problems", "Problems", "Alt+6", st::needs_project, e_icon::problems),
                    item("view.structure", "Structure", "Alt+7", st::needs_project, e_icon::structure),
                    item("view.services", "Services", "Alt+8", st::needs_project),
                    item("view.vcs", "Git", "Alt+9", st::needs_project, e_icon::branch),
                    item("view.commit", "Commit", "Alt+0", st::needs_project, e_icon::check),
                    item("view.terminal", "Terminal", "Alt+F12", st::needs_project, e_icon::terminal),
                    item("view.todo", "TODO", "", st::needs_project),
                    item("view.file_transfer", "File Transfer", "", st::needs_project),
                    item("view.merge_requests", "Merge Requests", "", st::needs_project),
                    item("view.pull_requests", "Pull Requests", "", st::needs_project),
                    item("view.remote_host", "Remote Host", "", st::needs_project),
                    item("view.build", "Build", "", st::needs_project),
                    item("view.hierarchy", "Hierarchy", "", st::needs_project),
                    item("view.coverage", "Coverage", "", st::needs_project),
                    item("view.notifications", "Notifications", "", st::always, e_icon::bell) }),
              sub("&Appearance",
                  { off("Toggle Presentation Mode"), off("Toggle Distraction Free Mode"),
                    off("Toggle Full Screen Mode"), off("Toggle Zen Mode"), sep(), off("Compact Mode"), off("Zoom IDE"),
                    sep(), off("Presentation Assistant"), sep(), off("Toolbar"),
                    sub("Navigation Bar",
                        { off("Top"), off("In Status Bar"), off("Don't Show"), sep(), off("Show Members") }),
                    item("view.toggle_tool_strips", "Tool Window Bars"), item("view.toggle_status_bar", "&Status Bar"),
                    sub("Status Bar &Widgets", { off("Status Text") }) }),
              sep(),
              item("navigate.quick_definition", "Quic&k Definition", "Ctrl+Shift+I", st::needs_project),
              item("navigate.quick_type_definition", "Quick Type Definition", "", st::needs_project),
              item("code.quick_doc", "Quick &Documentation", "Ctrl+Q", st::needs_identifier),
              needs(e_capability::jvm, item("view.show_bytecode", "Show Bytecode", "", st::needs_editor)),
              off("E&xternal Documentation", "Shift+F1"),
              item("code.parameter_info", "&Parameter Info", "Ctrl+P", st::needs_editor),
              off("Typ&e Info", "Ctrl+Shift+P"),
              item("view.context_info", "&Context Info", "Alt+Q", st::needs_editor),
              off("E&rror Description", "Ctrl+F1"),
              sep(),
              item_svg("", "&Jump to Source", "F4", st::never, "edit"),
              item_svg("", "Open in Right Split", "Shift+Enter", st::never, "split_vertically"),
              shown_if(st::no_editor, off("Sho&w Source", "Ctrl+Enter")),
              sep(),
              item("navigate.recent_files", "Rece&nt Files", "Ctrl+E"),
              item("navigate.recent_changed", "Recently Changed Files"),
              item("navigate.recent_locations", "Recent Locations", "Ctrl+Shift+E"),
              item("view.vcs", "R&ecent Changes", "Alt+Shift+C", st::needs_project),
              sep(),
              item_svg("vcs.diff", "Compare &Files", "Ctrl+D", st::needs_file, "diff"),
              off("Co&mpare File with Editor"),
              item_svg("view.compare_clipboard", "Compare with Clip&board", "", st::needs_editor,
                       "diff_with_clipboard"),
              sep(),
              item("view.quick_switch_scheme", "&Quick Switch Scheme…", "Ctrl+`"),
              sub("Active Editor",
                  { item_svg("", "Soft-Wrap", "", st::never, "soft_wrap"), sep(), off("Sh&ow Whitespaces"),
                    item("view.toggle_line_numbers", "Show L&ine Numbers", "", st::needs_editor),
                    off("Show Gutter Ic&ons"), off("Sh&ow Indent Guides"), off("Show Breadcrumbs"), sep(),
                    off("Increase Font Size"), off("Decrease Font Size") }),
              sep(),
              item("view.zoom_in", "Increase Font Size in All Editors", "Alt+Shift+.|Alt+Shift+=", st::needs_editor),
              item("view.zoom_out", "Decrease Font Size in All Editors", "Alt+Shift+Comma|Alt+Shift+-",
                   st::needs_editor),
              item("view.reset_font", "Reset Font Size in All Editors"),
              sep(),
              sub("Bidi Text Base Direction", { off("Content-Based"), off("Left-to-Right"), off("Right-to-Left") }),
          } },
        { QStringLiteral("&Navigate"),
          {
              item_svg("navigate.back", "&Back", "Ctrl+Alt+Left", st::needs_back, "back"),
              item_svg("navigate.forward", "For&ward", "Ctrl+Alt+Right", st::needs_forward, "forward"),
              sep(),
              item("navigate.search_everywhere", "Search Everywhere", "Shift+Shift", st::always, e_icon::search),
              sep(),
              item("navigate.class", "&Class…", "Ctrl+N"),
              item("navigate.file", "&File…", "Ctrl+Shift+N"),
              item("navigate.symbols", "&Symbol…", "Ctrl+Alt+Shift+N"),
              item("navigate.text", "Text…", "Ctrl+Alt+Shift+E"),
              needs(e_capability::database, off("Database Object…")),
              shown_if(st::needs_editor, item("navigate.line", "&Line:Column…", "Ctrl+G", st::needs_editor)),
              sep(),
              item("navigate.next_error", "&Next Highlighted Error", "F2", st::needs_editor),
              item("navigate.prev_error", "&Previous Highlighted Error", "Shift+F2", st::needs_editor),
              sep(),
              item("navigate.last_edit", "Last Edit L&ocation", "Ctrl+Shift+Backspace", st::needs_last_edit),
              item("navigate.next_edit", "Next Edit Location", "", st::needs_next_edit),
              sep(),
              sub("Navigate in File", { off("N&ext Method", "Alt+Down"), off("Prev&ious Method", "Alt+Up"),
                                        off("Move Caret to Matching Brace", "Ctrl+Shift+M"), sep(),
                                        off("Next Live Template Parameter"), off("Previous Live Template Parameter"),
                                        shown_if(st::needs_editor, off("Custom Folding…", "Ctrl+Alt+.")), sep(),
                                        shown_if(st::in_repo_editor, item_svg("", "Next C&hange", "Ctrl+Alt+Shift+Down",
                                                                              st::never, "down")),
                                        shown_if(st::in_repo_editor, item_svg("", "Previous Ch&ange",
                                                                              "Ctrl+Alt+Shift+Up", st::never, "up")) }),
              sep(),
              shown_if(st::needs_editor, item("navigate.select_in", "Se&lect In…", "Alt+F1", st::needs_editor)),
              item("navigate.select_in", "&Jump to Navigation Bar", "Alt+Home", st::needs_project),
              sep(),
              item("navigate.declaration", "&Declaration or Usages", "Ctrl+B", st::needs_editor),
              item("navigate.implementation", "I&mplementation(s)", "Ctrl+Alt+B", st::needs_editor),
              item("navigate.type_declaration", "&Type Declaration", "Ctrl+Shift+B", st::needs_editor),
              item("navigate.super_method", "S&uper Method", "Ctrl+U", st::needs_editor),
              shown_if(st::never, off("T&est", "Ctrl+Shift+T")),
              item("navigate.switch_header", "&Related Symbol…", "Ctrl+Alt+Home", st::needs_editor),
              needs(e_capability::cpp, item("navigate.switch_header", "Header/Source", "F10", st::needs_editor)),
              sep(),
              item("view.structure", "F&ile Structure", "Ctrl+F12", st::needs_editor),
              shown_if(st::needs_file, item("navigate.file_path", "File &Path", "Ctrl+Alt+Shift+2", st::needs_file)),
              needs(e_capability::cpp, off("Includes Hierarchy", "Alt+Shift+H")),
              item("navigate.type_hierarchy", "Type &Hierarchy", "Ctrl+H", st::needs_identifier),
              item("navigate.method_hierarchy", "&Method Hierarchy", "Ctrl+Shift+H", st::needs_identifier),
              item("navigate.call_hierarchy", "Call Hierarch&y", "Ctrl+Alt+H", st::needs_identifier),
              sep(),
              item_svg("navigate.prev_occurrence", "Previ&ous Occurrence", "Ctrl+Alt+Up", st::needs_previous_occurrence,
                       "up"),
              item_svg("navigate.next_occurrence", "Ne&xt Occurrence", "Ctrl+Alt+Down", st::needs_next_occurrence,
                       "down"),
          } },
        { QStringLiteral("&Code"),
          {
              item("code.override_members", "&Override Methods…", "Ctrl+O", st::needs_editor),
              item("code.implement_members", "&Implement Methods…", "Ctrl+I", st::needs_editor),
              item("code.generate_definitions", "Generate Definitions…", "Ctrl+Shift+D", st::needs_editor),
              item("code.generate_popup", "Generate…", "Alt+Insert", st::needs_editor),
              sep(),
              sub("Code &Completion",
                  { item("code.completion", "&Basic", "Ctrl+Space", st::needs_editor),
                    off("Type-Matching", "Ctrl+Shift+Space"), sep(),
                    off("Complete Current Statement", "Ctrl+Shift+Enter"), sep(), off("Cyclic &Expand Word", "Alt+/"),
                    off("Cyclic Expand Word (Backward)", "Alt+Shift+/") },
                  st::needs_editor),
              sep(),
              item("code.inspect", "&Inspect Code…", "", st::needs_project),
              item("code.cleanup", "&Code Cleanup…", "", st::needs_project),
              sub("Analyze Code",
                  { off("Silent Code Cleanup"), off("Run Inspection by Name…", "Ctrl+Alt+Shift+I"),
                    off("Configure Current File Analysis…", "Alt+Shift+H"), off("View &Offline Inspection Results…"),
                    off("&Locate Duplicates…"), sep(), off("&Dependencies…"), off("&Backward Dependencies…"),
                    off("&Cyclic Dependencies…"), sep(), off("Data Flow &to Here…"), off("Data Flow &from Here…"),
                    sep(), item("code.show_preprocessed", "Show Preprocessed File", "", st::needs_editor) }),
              off("Analyze &Stack Trace or Thread Dump…"),
              off("Import SARIF Results…"),
              sep(),
              item("code.insert_live_template", "Insert Live &Template…", "Ctrl+J", st::needs_editor),
              off("Save as L&ive Template…"),
              sep(),
              item("code.surround_with", "&Surround With…", "Ctrl+Alt+Shift+B", st::needs_editor),
              item("code.unwrap", "Un&wrap/Remove…", "Ctrl+Shift+Delete", st::needs_editor),
              sep(),
              sub("Folding",
                  { item("code.fold.expand", "E&xpand", "Ctrl+NumPad +|Ctrl+=", st::needs_editor),
                    item("code.fold.expand_recursive", "Expand &Recursively",
                         "Ctrl+Alt+NumPad +|Ctrl+Alt+=", st::needs_editor),
                    item("code.fold.expand_all", "&Expand All", "Ctrl+Shift+NumPad +|Ctrl+Shift+=", st::needs_editor),
                    sep(), item("code.fold.collapse", "&Collapse", "Ctrl+NumPad -|Ctrl+-", st::needs_editor),
                    item("code.fold.collapse_recursive", "Coll&apse Recursively", "Ctrl+Alt+NumPad -|Ctrl+Alt+-",
                         st::needs_editor),
                    item("code.fold.collapse_all", "Collapse &All", "Ctrl+Shift+NumPad -|Ctrl+Shift+-",
                         st::needs_editor),
                    sep(), sub("Expand to L&evel", { off("&1"), off("&2"), off("&3"), off("&4"), off("&5") }),
                    sub("Expand All to &Level", { off("&1"), off("&2"), off("&3"), off("&4"), off("&5") }), sep(),
                    off("Expand &Doc Comments"), off("Collapse D&oc Comments"), sep(), off("Toggle Folding"), sep(),
                    off("Fold &Selection / Remove Region", "Ctrl+."), off("Fold Code &Block", "Ctrl+Shift+.") }),
              sep(),
              item("code.comment_line", "Comment with &Line Comment", "Ctrl+/", st::needs_editor),
              item("code.comment_block", "Comment with &Block Comment", "Ctrl+Shift+/", st::needs_editor),
              item("code.reformat", "&Reformat Code", "Ctrl+Alt+L", st::needs_editor, e_icon::reformat),
              item("code.reformat_dialog", "Reformat File…", "Ctrl+Alt+Shift+L", st::needs_editor),
              item("code.auto_indent", "&Auto-Indent Lines", "Ctrl+Alt+I", st::needs_editor),
              item("code.optimize_imports", "Optimi&ze Imports", "Ctrl+Alt+O", st::needs_editor),
              off("Rearrange Code"),
              item("code.document", "Document", "", st::needs_editor),
              sep(),
              item("code.move_line_down", "Move Statement Do&wn", "Ctrl+Shift+Down", st::needs_editor),
              item("code.move_line_up", "Move Statement &Up", "Ctrl+Shift+Up", st::needs_editor),
              off("Move Element Left", "Ctrl+Alt+Shift+Left"),
              off("Move Element Right", "Ctrl+Alt+Shift+Right"),
              item("code.move_line_down", "Move Line Do&wn", "Alt+Shift+Down", st::needs_editor),
              item("code.move_line_up", "Move Line &Up", "Alt+Shift+Up", st::needs_editor),
              sep(),
              off("Update Copyright…"),
          } },
        { QStringLiteral("&Refactor"),
          {
              item("refactor.this", "Refactor This…", "Ctrl+Alt+Shift+T", st::needs_editor),
              item("refactor.rename", "&Rename…", "Shift+F6", st::needs_editor),
              item("refactor.rename_file", "Rename File…", "", st::needs_editor),
              item("refactor.change_signature", "Change Si&gnature…", "Ctrl+F6", st::needs_editor),
              sep(),
              sub("E&xtract/Introduce",
                  { item("refactor.extract_variable", "Introduce &Variable…", "Ctrl+Alt+V", st::needs_editor),
                    item("refactor.introduce_constant", "Introduce &Constant…", "Ctrl+Alt+C", st::needs_editor),
                    off("Introduce &Field…", "Ctrl+Alt+F"),
                    item("refactor.extract_parameter", "Introduce &Parameter…", "Ctrl+Alt+P", st::needs_editor),
                    item("refactor.introduce_typedef", "Introduce &Typedef…", "", st::needs_editor),
                    item("refactor.introduce_define", "Introduce &Define…", "", st::needs_editor), sep(),
                    item("refactor.extract_function", "Extract &Method…", "Ctrl+Alt+M", st::needs_editor), sep(),
                    off("Extract &Interface…"), off("Extract S&uperclass…") },
                  st::needs_editor),
              item("refactor.inline", "I&nline…", "Ctrl+Alt+N", st::needs_editor),
              off("Find and Replace &Code Duplicates…"),
              sep(),
              item("refactor.move", "&Move…", "F6", st::needs_editor),
              off("C&opy…", "F5"),
              item("refactor.safe_delete", "Safe &Delete…", "Alt+Delete", st::needs_editor),
              sep(),
              item("refactor.pull_up", "Pu&ll Members Up…", "", st::needs_editor),
              item("refactor.push_down", "Pu&sh Members Down…", "", st::needs_editor),
              sep(),
              off("T&ype Migration…", "Ctrl+Shift+F6"),
              off("Make S&tatic…"),
              off("C&onvert To Instance Method…"),
              sep(),
              off("Invert &Boolean…"),
          } },
        { QStringLiteral("&Build"),
          {
              item("build.project", "Build &Project", "", st::needs_project),
              needs(e_capability::cpp, item("build.all", "Build &All", "", st::needs_project)),
              item("build.build", "&Build", "Ctrl+F9", st::needs_project, e_icon::hammer),
              needs(e_capability::cpp, item("build.compile_file", "Compile", "", st::needs_editor)),
              needs(e_capability::jvm, off("Recompile")),
              sep(),
              needs(e_capability::cmake, item("build.install", "&Install", "", st::needs_project)),
              sep(),
              item("build.rebuild", "&Rebuild Project", "", st::needs_project),
              needs(e_capability::cpp, item("build.rebuild_all", "Rebuild A&ll", "", st::needs_project)),
              item("build.rebuild_target", "Re&build", "Ctrl+Shift+F9", st::needs_project),
              item("build.clean", "&Clean", "", st::needs_project),
          } },
        { QStringLiteral("R&un"),
          {
              menu_entry_t {
                  QStringLiteral("dynamic:run_configurations"),
                  QStringLiteral("Run Configurations"),
                  QString(),
                  st::always,
                  e_icon::none,
                  { item("run.run", "&Run", "Shift+F10", st::needs_project, e_icon::run),
                    item("run.debug", "&Debug", "Shift+F9", st::needs_project, e_icon::debug),
                    item("run.coverage", "Run with Co&verage", "", st::needs_project),
                    needs(e_capability::cpp, item("run.valgrind", "Run with Valgrind Memcheck", "", st::never)) },
                  {} },
              sep(),
              item("run.choose", "Run…", "Alt+Shift+F10", st::needs_project, e_icon::run),
              item("run.debug_choose", "Debug…", "Alt+Shift+F9", st::needs_project, e_icon::debug),
              needs(e_capability::cpp, item("run.core_dump", "Open Core Dump…", "", st::needs_project)),
              item("run.attach", "Attach to Process…", "Ctrl+Alt+5", st::needs_project),
              item("run.attach_unstarted", "Attach to an Unstarted Process…", "", st::never),
              item("run.edit_configurations", "Edit Configu&rations…", "", st::needs_project),
              item("run.manage_targets", "Manage Targets…", "", st::needs_project),
              sep(),
              needs(e_capability::cpp, off("Import Valgrind XML Results")),
              item("run.stop", "Stop", "Ctrl+F2", st::always, e_icon::stop),
              item("run.stop_background", "Stop Background Processes…", "Ctrl+Shift+F2", st::always),
              item("run.running_list", "Show Running List", "", st::always),
              sep(),
              sub("Debugging Actions",
                  { item_svg("debug.step_over", "Step &Over", "F8", st::always, "dbg_step_over"),
                    off("Force Step O&ver", "Alt+Shift+F8"),
                    item_svg("debug.step_into", "Step &Into", "F7", st::always, "dbg_step_into"),
                    item_svg("debug.force_step_into", "Force Step I&nto", "Alt+Shift+F7", st::always,
                             "dbg_force_step_into"),
                    off("Smart Ste&p Into", "Shift+F7"),
                    item_svg("debug.step_out", "Step Ou&t", "Shift+F8", st::always, "dbg_step_out"),
                    item_svg("debug.run_to_cursor", "Run to &Cursor", "Alt+Shift+9", st::always, "dbg_run_to_cursor"),
                    off("Force Run to Cur&sor", "Ctrl+Alt+9"), off("Reset &Frame"),
                    item_svg("debug.pause", "&Pause Program", "", st::always, "dbg_pause"),
                    item_svg("debug.resume", "Resume Pro&gram", "F9", st::always, "dbg_resume"), sep(),
                    item_svg("debug.evaluate", "Evaluate E&xpression…", "Alt+F8", st::always, "dbg_evaluate"),
                    item_svg("debug.show_execution_point", "Show E&xecution Point", "Alt+F10", st::always,
                             "dbg_show_frame"),
                    sep(),
                    item_svg("debug.mute_breakpoints", "Mute Breakpoints", "", st::always, "dbg_mute_breakpoints") }),
              sub("Toggle Breakpoint",
                  { item("run.toggle_bp", "&Line Breakpoint", "Ctrl+F8", st::needs_editor),
                    off("Temporary Line Breakpoint", "Ctrl+Alt+Shift+F8"), off("Toggle &Breakpoint Enabled") },
                  st::needs_editor),
              item_svg("run.view_breakpoints", "View Brea&kpoints…", "Ctrl+Shift+F8", st::always,
                       "dbg_view_breakpoints"),
          } },
        { QStringLiteral("&Tools"),
          {
              item("tools.launcher", "Create Command Line Launcher…", "", st::never),
              off("Create Desktop Entry…"),
              sep(),
              menu_entry_t { QStringLiteral("tools.external_tools"),
                             QStringLiteral("External Tools"),
                             QString(),
                             st::always,
                             e_icon::none,
                             { item("", "No external tools configured", "", st::never) },
                             {} },
              item("tools.ssh", "Start SSH Session…", "", st::never),
              item("view.terminal", "Open Terminal", "Alt+F12", st::always, e_icon::terminal),
              item("file.toolchains", "Toolchains…"),
              sub("D&eployment",
                  { item_svg("deploy.upload", "Upload to Default Server", "", st::needs_project, "upload"),
                    item("deploy.upload_to", "Upload To…", "Ctrl+Alt+Shift+X", st::needs_project),
                    item_svg("deploy.download", "Download from Default Server", "", st::needs_project, "download"),
                    item("deploy.download_from", "Download From…", "", st::needs_project), sep(),
                    item("deploy.compare", "Compare Local File with Deployed Version", "", st::needs_editor,
                         e_icon::diff),
                    item("deploy.compare_with", "Compare with Deployed To…", "", st::needs_editor),
                    item("deploy.sync", "Sync Local Subtree with Deployed", "", st::needs_project, e_icon::refresh),
                    item("deploy.sync_with", "Sync with Deployed To…", "", st::needs_project), sep(),
                    item("deploy.configuration", "Configuration…", "", st::needs_project),
                    item("deploy.options", "Options…", "", st::needs_project),
                    item("deploy.auto_upload", "&Automatic Upload", "", st::needs_project), sep(),
                    item("deploy.browse", "&Browse Remote Host", "", st::needs_project) },
                  st::needs_project),
              sep(),
              needs(e_capability::cmake,
                    sub("CMake",
                        { item("cmake.reload", "Reload CMake Project", "", st::needs_project, e_icon::refresh),
                          item("cmake.change_root", "Change Project Root", "", st::needs_project), sep(),
                          item("cmake.reset_cache", "Reset Cache and Reload Project", "", st::needs_project,
                               e_icon::refresh),
                          item("cmake.clean_reload", "Clean Build Directories and Reload Project", "",
                               st::needs_project, e_icon::remove),
                          sep(), item("tools.compiler_info", "Show Compiler Info", "", st::needs_editor), sep(),
                          item("cmake.unload", "Unload CMake Project", "", st::needs_project) },
                        st::needs_project)),
              sep(),
              sub("Markdown",
                  { off("Import Word Document…"), off("Export Markdown File To…"), off("Configure Pandoc…") }),
          } },
        { QStringLiteral("&Git"),
          {
              no_repo(item("vcs.init", "&Enable Version Control Integration…")),
              no_repo(item("vcs.clone", "Get from Version Control…")),
              in_repo(item("vcs.commit", "Comm&it…", "Ctrl+K", st::always, e_icon::check)),
              in_repo(item("vcs.push", "Push…", "Ctrl+Shift+K", st::always, e_icon::push)),
              in_repo(item("vcs.pull", "&Update Project…", "Ctrl+T", st::always, e_icon::update)),
              in_repo(item("vcs.pull_dialog", "Pull…")),
              in_repo(item("vcs.fetch", "Fetch", "", st::git_can_fetch, e_icon::fetch)),
              sep(),
              in_repo(item_svg("vcs.merge", "Merge…", "", st::always, "merge")),
              shown_if(st::git_merging_resolved, item("vcs.state.merge_commit", "Commit merge")),
              shown_if(st::git_merging, item("vcs.state.merge_abort", "Abort Merge")),
              shown_if(st::git_not_rebasing, item("vcs.rebase", "Rebase…", "", st::git_can_rebase)),
              shown_if(st::git_rebasing, sub("&Rebase", { item("vcs.state.rebase_abort", "Abort Rebase"),
                                                          item("vcs.state.rebase_continue", "Continue Rebase"),
                                                          item("vcs.state.rebase_skip", "Skip Commit") })),
              shown_if(st::git_conflicts, item("vcs.resolve_conflicts", "Resolve Conflicts…")),
              sep(),
              in_repo(item("vcs.branches", "&Branches…", "Ctrl+Shift+`", st::always, e_icon::branch)),
              in_repo(item("vcs.new_branch", "New Branch…", "Ctrl+Alt+N", st::git_not_fresh, e_icon::plus)),
              in_repo(item("vcs.new_tag", "New Tag…")),
              in_repo(item("vcs.reset_head", "Reset HEAD…")),
              sep(),
              in_repo(item("view.vcs", "Show Git Log", "", st::always)),
              in_repo(sub("Patch", { item_svg("", "Create Patch from Local Changes…", "", st::never, "patch"),
                                     off("Apply Patch…"), off("Apply Patch from Clipboard…") })),
              in_repo(
                  sub("&Uncommitted Changes",
                      { off("Shelve Changes…"), off("Show Shelf"), off("Show Git Stash"),
                        item("vcs.stash", "Stash Changes…"), item("vcs.unstash", "Unstash Changes…"),
                        item("vcs.rollback", "&Rollback…", "Ctrl+Alt+Z", st::git_tracked_changes, e_icon::revert) })),
              in_repo(
                  sub("Current File",
                      { item("vcs.commit", "Comm&it File", "", st::needs_editor), off("Add"), sep(), off("A&nnotate"),
                        item("vcs.diff", "Compare with Same Repositor&y Version", "", st::needs_editor, e_icon::diff),
                        off("&Compare with Revision…"), off("Compare with Branch or Tag…"),
                        item("localhistory.show", "Show &History", "", st::needs_editor, e_icon::history),
                        off("Show History &for Selection…") })),
              sep(),
              in_repo(sub("GitHub", { off("Create Pull Request…"), off("View Pull Requests"), off("Sync Fork"),
                                      off("Create Gist…"), sep(), off("Share Project on GitHub"),
                                      off("Clone Repository…"), sep(), off("Manage Accounts…") })),
              in_repo(sub("GitLab", { off("Create Merge Request…"), off("View Merge Requests"), off("Create Snippet…"),
                                      sep(), off("Share Project on GitLab"), off("Clone Repository…"), sep(),
                                      off("Manage Accounts…") })),
              in_repo(off("Manage Remotes…")),
              in_repo(item("vcs.clone", "Clone…")),
              no_repo(item("vcs.init", "Create Git Repository…")),
              sep(),
              in_repo(item("vcs.operations_popup", "VCS Operations Popup…", "Alt+`")),
              sep(),
              shown_if(st::git_reverting, item("vcs.state.revert_abort", "Abort Revert")),
              shown_if(st::git_cherry_picking_resolved, item("vcs.state.cherry_pick_continue", "Continue Cherry-Pick")),
              shown_if(st::git_cherry_picking, item("vcs.state.cherry_pick_abort", "Abort Cherry-Pick")),
          } },
        { QStringLiteral("&Window"),
          {
              sub("&Layouts",
                  { off("Default"), sep(), item("view.restore_layout", "&Restore Current Layout", "Shift+F12"),
                    off("&Save Changes in Current Layout"), off("Save Current Layout as &New…") }),
              sep(),
              sub("Active Tool Window",
                  { item("window.hide_active_tool", "Hi&de Active Tool Window", "Shift+Esc", st::needs_active_tool),
                    item("window.hide_side_tools", "Hide Side Tool Windows", "", st::needs_side_tools),
                    item("window.hide_bottom_tools", "Hide Bottom Tool Windows", "", st::needs_bottom_tools),
                    item("view.hide_tools", "Hide All &Tool Windows", "Ctrl+Shift+F12", st::needs_any_tool),
                    shown_if(st::never, off("P&in Active Tool Window Tab")),
                    item("window.jump_last_tool", "&Jump to Last Tool Window", "F12", st::needs_last_tool),
                    item("window.maximize_tool", "Maximize Tool Window", "Ctrl+Shift+'", st::needs_focused_tool), sep(),
                    item("window.next_tool_tab", "Select Ne&xt Tab", "Alt+Right", st::needs_tool_tabs),
                    item("window.prev_tool_tab", "Se&lect Previous Tab", "Alt+Left", st::needs_tool_tabs),
                    item("window.close_tool_tab", "Cl&ose Active Tab", "Ctrl+Shift+F4", st::needs_closable_tool_tab) }),
              sub("Editor &Tabs",
                  { item("editor.next_tab", "Select Ne&xt Tab", "Alt+Right", st::needs_multiple_tabs),
                    item("editor.prev_tab", "Se&lect Previous Tab", "Alt+Left", st::needs_multiple_tabs),
                    shown_if(st::needs_editor, off("P&in Active Tab")), sep(),
                    item("editor.close_tab", "&Close Tab", "Ctrl+F4", st::needs_editor), off("Close &Other Tabs"),
                    item("editor.close_all", "Close &All Tabs", "", st::needs_editor), off("Close &Unmodified Tabs"),
                    off("Close All but Pinned"), sep(), shown_if(st::never, off("Reopen Closed Tab")),
                    shown_if(st::needs_editor, off("Split Right")), shown_if(st::needs_editor, off("Split Down")),
                    off("Un&split"), off("U&nsplit All"), sep(), off("Configure Editor Tabs…") }),
              sub("Notifications",
                  { item("view.notifications", "Show Notifications"), off("Close First"), off("Close All") }),
              sub("Processes", { item("run.running_list", "Show"), off("Auto Show") }),
              sep(),
              off("Next Project Window", "Ctrl+Alt+]"),
              off("Previous Project Window", "Ctrl+Alt+["),
          } },
        { QStringLiteral("&Help"),
          {
              item("navigate.search_everywhere", "&Find Action…", "Ctrl+Shift+A"),
              sep(),
              item("help.help", "&Help", "", st::always, e_icon::help),
              sep(),
              off("Learn IDE Features"),
              off("What's &New"),
              sep(),
              off("&Getting Started"),
              item("help.keymap", "&Keyboard Shortcuts PDF"),
              sep(),
              off("Contact &Support…"),
              off("Submit a Bug Report…"),
              off("Submit &Feedback…"),
              sep(),
              off("Open Log in Editor"),
              off("Show &Log in Files"),
              sub("Diagnostic Tools",
                  { off("Activity Monitor…"), off("Dump Threads"), sep(), off("D&ebug Log Settings…"),
                    off("Special Files and Folders…"), off("Collect Troubleshooting Information") }),
              off("Change Memory Settings"),
              off("Edit Custom Properties…"),
              off("Edit Custom VM Options…"),
              sep(),
              off("&Register…"),
              off("&Check for Updates…"),
              item("help.about", "&About"),
          } },
    };
    return menus;
}

const std::vector<menu_entry_t>& gear_menu()
{
    static const std::vector<menu_entry_t> entries = {
        item("navigate.search_everywhere", "Search Everywhere...", "Shift+Shift", st::always, e_icon::search),
        sep(),
        item("file.settings", "Settings...", "Ctrl+Alt+S", st::always, e_icon::gear),
        item("file.plugins", "Plugins..."),
        item("file.toolchains", "Toolchains..."),
        sep(),
        item("file.settings", "Theme..."),
        item("help.keymap", "Keymap..."),
    };
    return entries;
}

const std::vector<menu_entry_t>& project_context_menu()
{
    static const std::vector<menu_entry_t> entries = {
        sub("&New", { item("tree.new_file", "File", "", st::always, e_icon::add_file),
                      item("tree.new_folder", "Directory", "", st::always, e_icon::new_folder), sep(),
                      item("tree.new_file", "C/C++ Source File", "", st::always, e_icon::file_cpp),
                      item("tree.new_file", "C/C++ Header File", "", st::always, e_icon::file_h),
                      item("tree.new_file", "Java Class", "", st::always, e_icon::file_generic),
                      item("tree.new_file", "Python File", "", st::always, e_icon::file_generic),
                      item("tree.new_file", "JavaScript / TypeScript File", "", st::always, e_icon::file_generic) }),
        sep(),
        item("tree.cut", "Cu&t", "Ctrl+X", st::always, e_icon::cut),
        item("tree.copy", "&Copy", "Ctrl+C", st::always, e_icon::copy),
        item("tree.copy_path", "Copy Path/Reference..."),
        item("tree.paste", "&Paste", "Ctrl+V", st::always, e_icon::paste),
        sep(),
        item("find.in_files", "Find in Files...", "Ctrl+Shift+F"),
        sep(),
        item("tree.rename", "Rename...", "Shift+F6"),
        sep(),
        item("tree.reformat", "&Reformat Code", "Ctrl+Alt+L", st::always, e_icon::reformat),
        item("tree.delete", "&Delete...", "Delete"),
        sep(),
        item("tree.run", "Run File", "Ctrl+Shift+F10", st::always, e_icon::run),
        sep(),
        sub("Open In", { item("tree.open_split", "Right Split", "Shift+Enter"), item("tree.open_in_files", "Files"),
                         item("tree.open_terminal", "Terminal") }),
        sep(),
        sub("Git", { item("vcs.commit", "Commit File..."), item("tree.git_add", "Add"), sep(),
                     item("tree.git_diff", "Show Diff", "", st::always, e_icon::diff),
                     item("tree.git_rollback", "Rollback...", "", st::always, e_icon::revert) }),
        item("tree.reload", "Reload from Disk", "", st::always, e_icon::refresh),
    };
    return entries;
}

const std::vector<menu_entry_t>& welcome_new_menu()
{
    static const std::vector<menu_entry_t> entries = {
        item("file.new_project", "Project...", "", st::always, e_icon::folder),
        sep(),
        item("file.new_file", "Text File", "Ctrl+Alt+Shift+Insert", st::always, e_icon::file_text),
        item("file.new_markdown", "Markdown File", "", st::always, e_icon::markdown),
    };
    return entries;
}

} // namespace ts_ide
