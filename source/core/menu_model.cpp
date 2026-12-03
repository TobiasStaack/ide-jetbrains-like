/**
 * @file core/menu_model.cpp
 * @brief Menu data transcribed from IntelliJ IDEA.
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
    return { QString::fromUtf8(id), QString::fromUtf8(text), QString::fromUtf8(shortcut), state, icon, {} };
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
    return { QString(), QString::fromUtf8(text), QString(), state, icon, std::move(children) };
}

} // namespace

const std::vector<top_menu_t>& main_menus()
{
    static const std::vector<top_menu_t> menus = {
        { QStringLiteral("&File"),
          {
              sub("&New",
                  {
                      item("file.new_project", "Project..."),
                      item("file.new_project", "Project from Existing Sources..."),
                      item("vcs.clone", "Get from Version Control..."),
                      sep(),
                      item("file.new_file", "Text File", "Ctrl+Alt+Shift+Insert", st::always, e_icon::file_text),
                      item("file.new_markdown", "Markdown File", "", st::always, e_icon::markdown),
                      item("tree.new_folder", "Directory", "", st::needs_project, e_icon::folder),
                  }),
              item("file.open", "&Open...", "", st::always, e_icon::folder),
              item("file.open_file", "Open &File...", "Ctrl+O"),
              item("file.recent_projects", "&Recent Projects..."),
              item("file.close_project", "Close Project", "", st::needs_project),
              sep(),
              item("file.settings", "Se&ttings...", "Ctrl+Alt+S", st::always, e_icon::gear),
              item("file.plugins", "Plugins..."),
              sub("File Properties", { item("", "File Encoding", "", st::needs_editor),
                                       item("", "Line Separators", "", st::needs_editor) }),
              sep(),
              sub("Local &History", { item("", "Show History", "", st::needs_editor) }),
              sep(),
              item("file.save_all", "&Save All", "Ctrl+S", st::always, e_icon::save),
              item("file.reload", "Reload All from Disk", "Ctrl+Alt+Y", st::always, e_icon::refresh),
              sep(),
              item("file.save_as", "Save File &As...", "Ctrl+Shift+S", st::needs_editor),
              sep(),
              item("file.exit", "E&xit", "", st::always, e_icon::exit),
          } },
        { QStringLiteral("&Edit"),
          {
              item("edit.undo", "&Undo", "Ctrl+Z", st::needs_editor, e_icon::undo),
              item("edit.redo", "&Redo", "Ctrl+Shift+Z", st::needs_editor, e_icon::redo),
              sep(),
              item("edit.cut", "Cu&t", "Ctrl+X", st::needs_editor, e_icon::cut),
              item("edit.copy", "&Copy", "Ctrl+C", st::needs_editor, e_icon::copy),
              item("edit.copy", "Copy as Plain Text", "", st::needs_editor),
              item("edit.paste", "&Paste", "Ctrl+V", st::needs_editor, e_icon::paste),
              item("edit.delete", "&Delete", "Delete", st::needs_editor, e_icon::remove),
              sep(),
              item("", "Search In Selection", "Ctrl+Alt+E", st::needs_editor),
              sub("&Find", { item("edit.find", "Find...", "Ctrl+F", st::needs_editor, e_icon::search),
                             item("edit.replace", "Replace...", "Ctrl+R", st::needs_editor, e_icon::replace),
                             item("edit.find_next", "Find Next Occurrence", "F3", st::needs_editor),
                             item("edit.find_prev", "Find Previous Occurrence", "Shift+F3", st::needs_editor), sep(),
                             item("navigate.text", "Find in Files...", "Ctrl+Shift+F", st::always, e_icon::find) }),
              sub("Find Usages", { item("edit.find_usages", "Find Usages", "Alt+F7", st::needs_editor) }),
              sep(),
              item("edit.select_all", "Select &All", "Ctrl+A", st::needs_editor),
              item("", "Add Carets to Ends of Selected Lines", "Alt+Shift+G", st::needs_editor),
              item("edit.extend_selection", "Extend Selection", "Ctrl+W", st::needs_editor),
              item("", "Shrink Selection", "Ctrl+Shift+W", st::needs_editor),
              sep(),
              item("edit.toggle_case", "Toggle Case", "Ctrl+Shift+U", st::needs_editor),
              item("edit.join_lines", "Join Lines", "Ctrl+Shift+J", st::needs_editor),
              item("edit.duplicate", "Duplicate Line or Selection", "Ctrl+D", st::needs_editor),
              item("", "Fill Paragraph", "", st::needs_editor),
              item("edit.sort_lines", "Sort Lines", "", st::needs_editor),
              item("edit.reverse_lines", "Reverse Lines", "", st::needs_editor),
              item("", "Transpose", "", st::needs_editor),
              sep(),
              item("edit.indent", "Indent Selection", "Tab", st::needs_editor),
              item("edit.unindent", "Unindent Line or Selection", "Shift+Tab", st::needs_editor),
              sub("Convert Indents",
                  { item("", "To Spaces", "", st::needs_editor), item("", "To Tabs", "", st::needs_editor) }),
              sep(),
              sub("Macro&s", { item("", "Start Macro Recording", "", st::needs_editor) }),
              sub("Boo&kmarks", { item("", "Toggle Bookmark", "F11", st::needs_editor),
                                  item("", "Show All Bookmarks", "Shift+F11") }),
              sep(),
              item("", "Encode XML/HTML Special Characters", "", st::needs_editor),
          } },
        { QStringLiteral("&View"),
          {
              sub("&Tool Windows", { item("view.project", "Project", "Alt+1", st::needs_project, e_icon::folder),
                                     item("view.find", "Find", "Alt+3"),
                      item("view.structure", "Structure", "Alt+7", st::needs_project, e_icon::structure),
                                     item("view.run", "Run", "Alt+4", st::needs_project, e_icon::services),
                                     item("view.commit", "Commit", "Alt+0", st::needs_project, e_icon::check),
                                     item("view.terminal", "Terminal", "Alt+F12", st::needs_project, e_icon::terminal),
                                     item("view.problems", "Problems", "Alt+6", st::needs_project, e_icon::problems),
                                     item("view.vcs", "Git", "Alt+9", st::needs_project, e_icon::branch),
                                     item("view.notifications", "Notifications", "", st::always, e_icon::bell) }),
              sub("&Appearance",
                  { item("view.toggle_status_bar", "Status Bar"), item("view.toggle_tool_strips", "Tool Window Bars"),
                    item("view.toggle_line_numbers", "Line Numbers", "", st::needs_editor), sep(),
                    item("view.zoom_in", "Zoom In", "Ctrl+=", st::needs_editor),
                    item("view.zoom_out", "Zoom Out", "Ctrl+-", st::needs_editor) }),
              sep(),
              item("code.quick_doc", "Quick Documentation", "Ctrl+Q", st::needs_editor),
              item("code.parameter_info", "Parameter Info", "Ctrl+P", st::needs_editor),
              item("code.quick_fix", "Show Context Actions", "Alt+Enter", st::needs_editor),
              sep(),
              item("navigate.recent", "Recent Locations", "Ctrl+Shift+E"),
              item("navigate.recent", "Recen&t Files", "Ctrl+E"),
              item("navigate.recent", "Recently Changed Files"),
              sep(),
              item("view.reset_font", "Reset Font Size in All Editors"),
              sep(),
              sub("Bidi Text Base Direction",
                  { item("", "Content-based"), item("", "Left-to-Right"), item("", "Right-to-Left") }),
          } },
        { QStringLiteral("&Navigate"),
          {
              item("navigate.back", "&Back", "Ctrl+Alt+Left", st::needs_editor),
              item("navigate.forward", "F&orward", "Ctrl+Alt+Right", st::needs_editor),
              sep(),
              item("navigate.search_everywhere", "Search Everywhere", "Shift+Shift", st::always, e_icon::search),
              item("navigate.file", "&File...", "Ctrl+Shift+N"),
              item("navigate.text", "Text...", "Ctrl+Alt+Shift+E"),
              sep(),
              item("navigate.next_error", "Next Highlighted Error", "F2", st::needs_editor),
              item("navigate.prev_error", "Previous Highlighted Error", "Shift+F2", st::needs_editor),
              sep(),
              item("", "Last Edit L&ocation", "Ctrl+Shift+Backspace", st::needs_editor),
              item("", "Next Edit Location", "", st::needs_editor),
              sep(),
              sub("Navigate in File", { item("navigate.line", "Line:Column...", "Ctrl+G", st::needs_editor) }),
              sep(),
              item("", "&Jump to Navigation Bar", "Alt+Home"),
              sep(),
              item("navigate.symbol", "S&ymbol...", "Ctrl+Alt+Shift+N", st::needs_editor),
              item("navigate.declaration", "Declaration or Usages", "Ctrl+B", st::needs_editor),
              item("navigate.implementation", "I&mplementation(s)", "Ctrl+Alt+B", st::needs_editor),
              item("navigate.type_declaration", "Type Declaration", "Ctrl+Shift+B", st::needs_editor),
              item("navigate.super_method", "Super Method", "Ctrl+U", st::needs_editor),
              item("navigate.related", "Related Symbol...", "Ctrl+Alt+Home", st::needs_editor),
              sep(),
              item("view.structure", "File Structure", "Ctrl+F12", st::needs_editor),
              item("navigate.type_hierarchy", "Type Hierarchy", "Ctrl+H", st::needs_editor),
              item("navigate.call_hierarchy", "Call Hierarchy", "Ctrl+Alt+H", st::needs_editor),
          } },
        { QStringLiteral("&Code"),
          {
              item("code.generate", "&Override Methods...", "Ctrl+O", st::needs_editor),
              item("code.generate", "&Implement Methods...", "Ctrl+I", st::needs_editor),
              item("code.generate", "Generate...", "Alt+Insert", st::needs_editor),
              sep(),
              sub("Code &Completion", { item("code.completion", "Basic", "Ctrl+Space", st::needs_editor) }, st::needs_editor),
              sep(),
              item("", "&Inspect Code...", "", st::needs_project),
              item("code.cleanup", "&Code Cleanup...", "", st::needs_project),
              sub("Analyze Code", { item("", "Run Inspection by Name...", "Ctrl+Alt+Shift+I") }),
              item("", "Analyze &Stack Trace or Thread Dump..."),
              sep(),
              item("", "Insert Live &Template...", "Ctrl+J", st::needs_editor),
              item("", "Save as Live Template...", "", st::needs_editor),
              sep(),
              item("", "&Surround With...", "Ctrl+Alt+Shift+B", st::needs_editor),
              item("", "Un&wrap/Remove...", "Ctrl+Shift+Delete", st::needs_editor),
              sep(),
              sub("Folding",
                  { item("", "Expand", "Ctrl+=", st::needs_editor), item("", "Collapse", "Ctrl+-", st::needs_editor) }),
              sep(),
              item("code.comment_line", "Comment with &Line Comment", "Ctrl+/", st::needs_editor),
              item("code.comment_block", "Comment with &Block Comment", "Ctrl+Shift+/", st::needs_editor),
              item("code.reformat", "&Reformat Code", "Alt+Shift+L", st::needs_editor, e_icon::reformat),
              item("tree.reformat", "Reformat Project / Directory...", "Ctrl+Alt+Shift+L", st::needs_project,
                   e_icon::reformat),
              item("code.auto_indent", "&Auto-Indent Lines", "Ctrl+Alt+I", st::needs_editor),
              item("code.optimize_imports", "Optimi&ze Imports", "Ctrl+Alt+O", st::needs_editor),
              item("", "Rearrange Code", "", st::needs_editor),
              sep(),
              item("code.move_line_down", "Move Statement Do&wn", "Ctrl+Shift+Down", st::needs_editor),
              item("code.move_line_up", "Move Statement &Up", "Ctrl+Shift+Up", st::needs_editor),
              item("", "Move Element Left", "Ctrl+Alt+Shift+Left", st::needs_editor),
              item("", "Move Element Right", "Ctrl+Alt+Shift+Right", st::needs_editor),
              item("code.move_line_down", "Move Line Do&wn", "Alt+Shift+Down", st::needs_editor),
              item("code.move_line_up", "Move Line &Up", "Alt+Shift+Up", st::needs_editor),
              sep(),
          } },
        { QStringLiteral("&Refactor"),
          {
              item("refactor.this", "Refactor This...", "Ctrl+Alt+Shift+T", st::needs_editor),
              item("refactor.rename", "&Rename...", "Shift+F6", st::needs_editor),
              sub("Extract/Introduce", { item("refactor.extract", "Extract...", "", st::needs_editor) }, st::needs_editor),
              item("refactor.inline", "&Inline...", "Ctrl+Alt+N", st::needs_editor),
              sep(),
              item("", "C&opy...", "F5", st::needs_editor),
              sep(),
          } },
        { QStringLiteral("&Build"),
          {
              item("build.build", "Build &Project", "Ctrl+F9", st::needs_project, e_icon::hammer),
              item("build.rebuild", "&Rebuild Project", "Ctrl+Shift+F9", st::needs_project, e_icon::rebuild),
          } },
        { QStringLiteral("R&un"),
          {
              item("run.run", "Run Selected Configuration", "Shift+F10", st::always, e_icon::run),
              item("run.choose", "Run...", "Alt+Shift+F10", st::needs_project, e_icon::run),
              item("run.current_file", "Run Current File", "Ctrl+Shift+F10", st::needs_editor, e_icon::run),
              sep(),
              item("run.edit_configurations", "Edit Configurations...", "", st::needs_project, e_icon::gear),
              sep(),
              item("run.stop", "Stop", "Ctrl+F2", st::always, e_icon::stop),
              item("run.rerun", "Rerun", "Ctrl+F5", st::always, e_icon::rerun),
          } },
        { QStringLiteral("&Tools"),
          {
              sub("Markdown", { item("file.new_markdown", "New Markdown File") }),
              item("view.terminal", "Open Terminal", "Alt+F12", st::always, e_icon::terminal),
              item("file.toolchains", "Toolchains..."),
          } },
        { QStringLiteral("&Git"),
          {
              item("vcs.commit", "&Commit...", "Ctrl+K", st::needs_project, e_icon::check),
              item("vcs.push", "&Push...", "Ctrl+Shift+K", st::needs_project, e_icon::push),
              item("vcs.pull", "&Update Project (Pull)...", "Ctrl+T", st::needs_project, e_icon::update),
              item("vcs.fetch", "&Fetch", "", st::needs_project, e_icon::fetch),
              sep(),
              item("vcs.branches", "&Branches...", "Ctrl+Shift+`", st::needs_project, e_icon::branch),
              item("vcs.new_branch", "&New Branch...", "", st::needs_project, e_icon::plus),
              sep(),
              item("view.vcs", "Show Git &Log", "Alt+9", st::needs_project),
              item("vcs.diff", "Show &Diff", "Ctrl+Shift+D", st::needs_editor, e_icon::diff),
              item("vcs.rollback", "&Rollback File...", "", st::needs_editor, e_icon::revert),
              sep(),
              item("vcs.init", "Create Git &Repository...", "", st::needs_project),
              item("vcs.clone", "C&lone...", ""),
          } },
        { QStringLiteral("&Window"),
          {
              sub("&Layouts", { item("view.restore_layout", "Restore Default Layout", "Shift+F12") }),
              sep(),
              sub("Active Tool Window", { item("view.hide_tools", "Hide All Tool Windows", "Ctrl+Shift+F12") }),
              sub("Editor &Tabs", { item("editor.close_tab", "Close Tab", "Ctrl+F4", st::needs_editor),
                                    item("editor.close_all", "Close All Tabs", "", st::needs_editor),
                                    item("editor.next_tab", "Select Next Tab", "Alt+Right", st::needs_editor),
                                    item("editor.prev_tab", "Select Previous Tab", "Alt+Left", st::needs_editor) }),
              sub("Notifications", { item("view.notifications", "Show Notifications") }),

          } },
        { QStringLiteral("&Help"),
          {
              item("navigate.search_everywhere", "&Find Action...", "Ctrl+Shift+A"),
              item("help.help", "&Help", "", st::always, e_icon::help),
              item("help.keymap", "&Keyboard Shortcuts"),
              sep(),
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
        // Order and grouping as in IntelliJ's project view popup (features we do not have are left out).
        sep(),
        item("tree.cut", "Cu&t", "Ctrl+X", st::always, e_icon::cut),
        item("tree.copy", "&Copy", "Ctrl+C", st::always, e_icon::copy),
        item("tree.copy_path", "Copy Path/Reference..."),
        item("tree.paste", "&Paste", "Ctrl+V", st::always, e_icon::paste),
        sep(),
        item("navigate.text", "Find in Files...", "Ctrl+Shift+F"),
        sep(),
        item("tree.rename", "Rename...", "Shift+F6"),
        sep(),
        item("tree.reformat", "Reformat Code", "Alt+Shift+L", st::always, e_icon::reformat),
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

const std::vector<menu_entry_t>& editor_context_menu()
{
    // Order as in IntelliJ's editor popup (Java-only entries left out).
    static const std::vector<menu_entry_t> entries = {
        item("code.quick_fix", "Show Context Actions", "Alt+Enter"),
        sep(),
        item("edit.cut", "Cu&t", "Ctrl+X", st::always, e_icon::cut),
        item("edit.copy", "&Copy", "Ctrl+C", st::always, e_icon::copy),
        item("edit.paste", "&Paste", "Ctrl+V", st::always, e_icon::paste),
        item("editor.copy_path", "Copy Path/Reference..."),
        sep(),
        item("edit.find_usages", "Find &Usages", "Alt+F7"),
        sub("Refactor", { item("refactor.this", "Refactor This...", "Ctrl+Alt+Shift+T"),
                          item("refactor.rename", "Rename...", "Shift+F6"),
                          item("refactor.extract", "Extract..."),
                          item("refactor.inline", "Inline...", "Ctrl+Alt+N") }),
        sep(),
        sub("Go To", { item("navigate.declaration", "Declaration or Usages", "Ctrl+B"),
                       item("navigate.implementation", "Implementation(s)", "Ctrl+Alt+B"),
                       item("navigate.type_declaration", "Type Declaration", "Ctrl+Shift+B"),
                       item("navigate.related", "Related Symbol...", "Ctrl+Alt+Home"),
                       sep(),
                       item("navigate.line", "Line:Column...", "Ctrl+G") }),
        item("code.generate", "Generate...", "Alt+Insert"),
        sep(),
        item("code.comment_line", "Comment with Line Comment", "Ctrl+/"),
        item("code.reformat", "Reformat Code", "Alt+Shift+L", st::always, e_icon::reformat),
        item("code.optimize_imports", "Optimize Imports", "Ctrl+Alt+O"),
        sep(),
        item("run.current_file", "Run File", "Ctrl+Shift+F10", st::always, e_icon::run),
        sep(),
        sub("Open In", { item("editor.open_in_files", "Files"), item("view.terminal", "Terminal") }),
        sub("Git", { item("editor.git_diff", "Show Diff", "", st::always, e_icon::diff),
                     item("vcs.commit", "Commit File...") }),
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
