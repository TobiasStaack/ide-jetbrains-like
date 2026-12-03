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
                      item("file.new_project", "Project...", "", st::always, e_icon::folder),
                      item("file.new_project", "Project from Existing Sources..."),
                      item("vcs.clone", "Project from Version Control..."),
                      sep(),
                      item("tree.new_cpp_class", "C++ Class", "", st::needs_project, e_icon::file_cpp),
                      item("tree.new_cpp_source", "C/C++ Source File", "", st::needs_project, e_icon::file_cpp),
                      item("tree.new_cpp_header", "C/C++ Header File", "", st::needs_project, e_icon::file_h),
                      sep(),
                      item("file.new_file", "File", "", st::always, e_icon::file_text),
                      item("tree.new_scratch", "Scratch File", "Ctrl+Alt+Shift+Insert", st::always, e_icon::file_text),
                      item("tree.new_folder", "Directory", "", st::needs_project, e_icon::folder),
                      item("tree.new_cmakelists", "CMakeLists.txt", "", st::needs_project, e_icon::file_generic),
                      item("file.new_markdown", "Markdown File", "", st::always, e_icon::markdown),
                  }),
              item("file.open", "&Open...", "", st::always, e_icon::folder),
              sub("&Recent Projects", { item("file.recent_projects", "Manage Projects...") }),
              item("file.close_project", "Close Project", "", st::needs_project),
              item("", "Connect to Remote...", "", st::never, e_icon::remote),
              sep(),
              item("file.settings", "Se&ttings...", "Ctrl+Alt+S", st::always, e_icon::gear),
              item("file.plugins", "Plugins...", "", st::always, e_icon::plugin),
              sep(),
              item("cmake.reload", "Reload CMake Project", "", st::needs_project, e_icon::refresh),
              sep(),
              sub("File Properties", { item("", "File Encoding", "", st::never),
                                       item("", "Line Separators", "", st::never),
                                       item("", "Make File Read-Only", "", st::never) }),
              sub("Local &History", { item("", "Show History", "", st::never), item("", "Put Label...", "", st::never) }),
              sep(),
              item("file.save_all", "&Save All", "Ctrl+S", st::always, e_icon::save),
              item("file.reload", "Reload All from Disk", "Ctrl+Alt+Y", st::always, e_icon::refresh),
              item("", "Repair IDE", "", st::never),
              item("", "Invalidate Caches...", "", st::never),
              sep(),
              sub("Manage IDE Settings", { item("", "Import Settings...", "", st::never),
                                           item("", "Export Settings...", "", st::never),
                                           item("", "Restore Default Settings...", "", st::never) }),
              sub("New Projects Setup", { item("file.toolchains", "Toolchains for New Projects..."),
                                          item("file.settings", "Settings for New Projects...") }),
              item("", "Save File as Template...", "", st::never),
              sep(),
              sub("Export", { item("", "Files or Selection to HTML...", "", st::never) }),
              item("", "&Print...", "", st::never),
              sep(),
              item("", "Power Save Mode", "", st::never),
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
              item("editor.copy_path", "C&opy Path/Reference...", "", st::needs_editor),
              sub("&Paste", { item("edit.paste", "Paste", "Ctrl+V", st::needs_editor, e_icon::paste),
                              item("edit.paste_plain", "Paste as Plain Text", "Ctrl+Alt+Shift+V", st::needs_editor),
                              item("", "Paste from History...", "Ctrl+Shift+V", st::never) }),
              item("edit.delete", "&Delete", "Delete", st::needs_editor, e_icon::remove),
              sep(),
              item("", "Search In Selection", "Ctrl+Alt+E", st::never),
              sub("&Find", { item("edit.find", "Find...", "Ctrl+F", st::needs_editor, e_icon::search),
                             item("edit.replace", "Replace...", "Ctrl+R", st::needs_editor, e_icon::replace),
                             item("edit.find_next", "Find Next Occurrence", "F3", st::needs_editor),
                             item("edit.find_prev", "Find Previous Occurrence", "Shift+F3", st::needs_editor), sep(),
                             item("navigate.text", "Find in Files...", "Ctrl+Shift+F", st::always, e_icon::find),
                             item("navigate.text", "Replace in Files...", "Ctrl+Shift+R") }),
              sub("Find &Usages", { item("edit.find_usages", "Find Usages", "Alt+F7", st::needs_editor) }),
              sep(),
              item("", "Column Selection Mode", "Alt+Shift+Insert", st::never),
              item("edit.select_all", "Select &All", "Ctrl+A", st::needs_editor),
              item("", "Add Carets to Ends of Selected Lines", "Alt+Shift+G", st::never),
              item("edit.extend_selection", "Extend Selection", "Ctrl+W", st::needs_editor),
              item("", "Shrink Selection", "Ctrl+Shift+W", st::never),
              sep(),
              item("edit.toggle_case", "Toggle Case", "Ctrl+Shift+U", st::needs_editor),
              item("edit.join_lines", "Join Lines", "Ctrl+Shift+J", st::needs_editor),
              item("edit.duplicate", "Duplicate Line or Selection", "Ctrl+D", st::needs_editor),
              item("", "Fill Paragraph", "", st::never),
              item("edit.sort_lines", "Sort Lines", "", st::needs_editor),
              item("edit.reverse_lines", "Reverse Lines", "", st::needs_editor),
              item("", "Transpose", "", st::never),
              sep(),
              item("edit.indent", "Indent Selection", "Tab", st::needs_editor),
              item("edit.unindent", "Unindent Line or Selection", "Shift+Tab", st::needs_editor),
              sub("Convert Indents",
                  { item("edit.indents_to_spaces", "To Spaces", "", st::needs_editor),
                    item("edit.indents_to_tabs", "To Tabs", "", st::needs_editor) }),
              sep(),
              sub("Macro&s", { item("", "Start Macro Recording", "", st::never) }),
              sub("Boo&kmarks", { item("", "Toggle Bookmark", "F11", st::never),
                                  item("", "Show All Bookmarks", "Shift+F11", st::never) }),
              sep(),
              item("", "Encode XML/HTML Special Characters", "", st::never),
              item("", "Edit as Table...", "", st::never),
          } },
        { QStringLiteral("&View"),
          {
              sub("&Tool Windows", { item("view.project", "Project", "Alt+1", st::needs_project, e_icon::folder),
                                     item("view.find", "Find", "Alt+3"),
                                     item("view.run", "Run", "Alt+4", st::needs_project, e_icon::services),
                                     item("view.problems", "Problems", "Alt+6", st::needs_project, e_icon::problems),
                                     item("view.structure", "Structure", "Alt+7", st::needs_project, e_icon::structure),
                                     item("view.vcs", "Git", "Alt+9", st::needs_project, e_icon::branch),
                                     item("view.commit", "Commit", "Alt+0", st::needs_project, e_icon::check),
                                     item("view.terminal", "Terminal", "Alt+F12", st::needs_project, e_icon::terminal),
                                     item("view.notifications", "Notifications", "", st::always, e_icon::bell) }),
              sub("&Appearance",
                  { item("view.toggle_status_bar", "Status Bar"), item("view.toggle_tool_strips", "Tool Window Bars"),
                    item("view.toggle_line_numbers", "Line Numbers", "", st::needs_editor), sep(),
                    item("view.zoom_in", "Zoom In", "Ctrl+=", st::needs_editor),
                    item("view.zoom_out", "Zoom Out", "Ctrl+-", st::needs_editor) }),
              sep(),
              item("navigate.declaration", "Quick Definition", "Ctrl+Shift+I", st::needs_editor),
              item("navigate.type_declaration", "Quick Type Definition", "", st::needs_editor),
              item("code.quick_doc", "Quick Documentation", "Ctrl+Q", st::needs_editor),
              item("code.parameter_info", "Parameter Information", "Ctrl+P", st::needs_editor),
              item("view.context_info", "Context Info", "Alt+Q", st::needs_editor),
              sep(),
              item("navigate.recent", "Recent Locations", "Ctrl+Shift+E"),
              item("navigate.recent", "Recen&t Files", "Ctrl+E"),
              item("navigate.recent", "Recently Changed Files"),
              item("view.vcs", "Recent Changes", "Alt+Shift+C", st::needs_project),
              sep(),
              item("vcs.diff", "Compare With...", "Ctrl+D", st::needs_editor),
              item("view.compare_clipboard", "Compare with Clipboard", "", st::needs_editor),
              sep(),
              item("", "Quick Switch Scheme...", "Ctrl+`", st::never),
              sub("Active Editor", { item("view.toggle_line_numbers", "Show Line Numbers", "", st::needs_editor) }),
              sep(),
              item("view.zoom_in", "Increase Font Size in All Editors", "Alt+Shift+.", st::needs_editor),
              item("view.zoom_out", "Decrease Font Size in All Editors", "Alt+Shift+Comma", st::needs_editor),
              item("view.reset_font", "Reset Font Size in All Editors"),
              sep(),
              sub("Bidi Text Base Direction",
                  { item("", "Content-based", "", st::never), item("", "Left-to-Right", "", st::never),
                    item("", "Right-to-Left", "", st::never) }),
          } },
        { QStringLiteral("&Navigate"),
          {
              item("navigate.back", "&Back", "Ctrl+Alt+Left", st::needs_editor),
              item("navigate.forward", "F&orward", "Ctrl+Alt+Right", st::needs_editor),
              item("navigate.search_everywhere", "Search Everywhere", "Shift+Shift", st::always, e_icon::search),
              sep(),
              item("navigate.symbol", "&Class...", "Ctrl+N", st::needs_editor),
              item("navigate.file", "&File...", "Ctrl+Shift+N"),
              item("navigate.symbol", "S&ymbol...", "Ctrl+Alt+Shift+N", st::needs_editor),
              item("navigate.text", "Text...", "Ctrl+Alt+Shift+E"),
              item("", "Database Object...", "", st::never),
              item("navigate.line", "&Line:Column...", "Ctrl+G", st::needs_editor),
              sep(),
              item("navigate.next_error", "Next Highlighted Error", "F2", st::needs_editor),
              item("navigate.prev_error", "Previous Highlighted Error", "Shift+F2", st::needs_editor),
              item("", "Last Edit L&ocation", "Ctrl+Shift+Backspace", st::never),
              item("", "Next Edit Location", "", st::never),
              sep(),
              sub("Navigate in File", { item("navigate.line", "Line:Column...", "Ctrl+G", st::needs_editor),
                                        item("view.structure", "File Structure", "Ctrl+F12", st::needs_editor) }),
              sep(),
              item("navigate.select_in", "Select In...", "Alt+F1", st::needs_editor),
              item("navigate.select_in", "&Jump to Navigation Bar", "Alt+Home", st::needs_editor),
              sep(),
              item("navigate.declaration", "Declaration or Usages", "Ctrl+B", st::needs_editor),
              item("navigate.implementation", "I&mplementation(s)", "Ctrl+Alt+B", st::needs_editor),
              item("navigate.type_declaration", "Type Declaration", "Ctrl+Shift+B", st::needs_editor),
              item("navigate.super_method", "Super Definition", "Ctrl+U", st::needs_editor),
              item("navigate.switch_header", "Related Files...", "Ctrl+Alt+Home", st::needs_editor),
              item("navigate.switch_header", "Switch Header/Source", "F10", st::needs_editor),
              sep(),
              item("view.structure", "File Structure", "Ctrl+F12", st::needs_editor),
              item("navigate.file_path", "File Path", "Ctrl+Alt+F12", st::needs_editor),
              item("", "Includes Hierarchy", "Alt+Shift+H", st::never),
              item("navigate.type_hierarchy", "Type Hierarchy", "Ctrl+H", st::needs_editor),
              item("navigate.type_hierarchy", "Method Hierarchy", "Ctrl+Shift+H", st::needs_editor),
              item("navigate.call_hierarchy", "Call Hierarchy", "Ctrl+Alt+H", st::needs_editor),
              sep(),
              item("view.problems", "Previous Error", "Ctrl+Alt+Up", st::needs_project),
              item("view.problems", "Next Error", "Ctrl+Alt+Down", st::needs_project),
          } },
        { QStringLiteral("&Code"),
          {
              item("code.override_members", "&Override Members...", "Ctrl+O", st::needs_editor),
              item("code.implement_members", "&Implement Missing Members...", "Ctrl+I", st::needs_editor),
              item("code.generate_definitions", "Generate &Definitions by Declarations...", "Ctrl+Shift+D",
                   st::needs_editor),
              item("code.generate_popup", "&Generate Code...", "Alt+Insert", st::needs_editor),
              sep(),
              sub("Code &Completion", { item("code.completion", "Basic", "Ctrl+Space", st::needs_editor) }, st::needs_editor),
              sep(),
              item("code.inspect", "&Inspect Code...", "", st::needs_editor),
              item("code.cleanup", "&Code Cleanup...", "", st::needs_editor),
              sub("Analyze Code", { item("", "Run Inspection by Name...", "Ctrl+Alt+Shift+I", st::never),
                                    item("", "Configure Current File Analysis...", "Ctrl+Alt+Shift+H", st::never) }),
              item("", "Analyze &Stack Trace or Thread Dump...", "", st::never),
              item("", "Import SARIF Results...", "", st::never),
              sep(),
              item("", "Insert Live &Template...", "Ctrl+J", st::never),
              item("", "Save as Live Template...", "", st::never),
              sep(),
              item("", "&Surround with Template...", "Ctrl+Alt+T", st::never),
              item("", "Un&wrap/Remove...", "Ctrl+Shift+Delete", st::never),
              sep(),
              sub("Folding",
                  { item("", "Expand", "Ctrl+=", st::never), item("", "Collapse", "Ctrl+-", st::never) }),
              sep(),
              item("code.comment_line", "Comment with &Line Comment", "Ctrl+/", st::needs_editor),
              item("code.comment_block", "Comment with &Block Comment", "Ctrl+Shift+/", st::needs_editor),
              item("code.reformat", "&Reformat Code", "Ctrl+Alt+L", st::needs_editor, e_icon::reformat),
              item("tree.reformat", "Reformat File...", "Ctrl+Alt+Shift+L", st::needs_project, e_icon::reformat),
              item("code.auto_indent", "&Auto-Indent Lines", "Ctrl+Alt+I", st::needs_editor),
              item("code.optimize_imports", "Optimi&ze Imports", "Ctrl+Alt+O", st::needs_editor),
              item("", "Rearrange Code", "", st::never),
              item("code.document", "Document", "", st::needs_editor),
              sep(),
              item("code.move_line_down", "Move Statement Do&wn", "Ctrl+Shift+Down", st::needs_editor),
              item("code.move_line_up", "Move Statement &Up", "Ctrl+Shift+Up", st::needs_editor),
              item("", "Move Element Left", "Ctrl+Alt+Shift+Left", st::never),
              item("", "Move Element Right", "Ctrl+Alt+Shift+Right", st::never),
              item("code.move_line_down", "Move Line Do&wn", "Alt+Shift+Down", st::needs_editor),
              item("code.move_line_up", "Move Line &Up", "Alt+Shift+Up", st::needs_editor),
              sep(),
              item("", "Update Copyright...", "", st::never),
          } },
        { QStringLiteral("&Refactor"),
          {
              item("refactor.this", "Refactor This...", "Ctrl+Alt+Shift+T", st::needs_editor),
              item("refactor.rename", "&Rename...", "Shift+F6", st::needs_editor),
              item("", "Change Signature...", "Ctrl+F6", st::never),
              sub("Extract/Introduce", { item("refactor.extract", "Variable...", "Ctrl+Alt+V", st::needs_editor),
                                         item("refactor.extract", "Constant...", "Ctrl+Alt+C", st::needs_editor),
                                         item("refactor.extract", "Parameter...", "Ctrl+Alt+P", st::needs_editor),
                                         item("refactor.extract", "Typedef...", "", st::needs_editor),
                                         item("refactor.extract", "Define...", "", st::needs_editor),
                                         item("refactor.extract", "Function...", "Ctrl+Alt+M", st::needs_editor) },
                  st::needs_editor),
              item("refactor.inline", "&Inline...", "Ctrl+Alt+N", st::needs_editor),
              sep(),
              item("", "Pull Members Up...", "", st::never),
              item("", "Push Members Down...", "", st::never),
              sep(),
              item("", "C&opy...", "F5", st::never),
              item("", "&Move...", "F6", st::never),
              item("", "Sa&fe Delete...", "Alt+Delete", st::never),
          } },
        { QStringLiteral("&Build"),
          {
              item("build.project", "Build &Project", "", st::needs_project),
              item("build.all", "Build &All", "", st::needs_project),
              item("build.build", "&Build", "Ctrl+F9", st::needs_project, e_icon::hammer),
              item("build.install", "&Install", "", st::needs_project),
              sep(),
              item("build.rebuild", "&Rebuild Project", "", st::needs_project),
              item("build.rebuild_all", "Rebuild A&ll", "", st::needs_project),
              item("build.rebuild_target", "Re&build", "", st::needs_project),
              item("build.clean", "&Clean", "", st::needs_project),
          } },
        { QStringLiteral("R&un"),
          {
              item("run.run", "&Run", "Shift+F10", st::needs_project, e_icon::run),
              item("run.debug", "&Debug", "Shift+F9", st::never, e_icon::debug),
              item("run.coverage", "Run with Co&verage", "", st::never),
              item("run.valgrind", "Run Valgrind Memcheck", "", st::never),
              sub("Profile", { item("run.profile", "Profile", "", st::never) }, st::needs_project),
              sep(),
              item("run.choose", "Run...", "Alt+Shift+F10", st::needs_project, e_icon::run),
              item("run.debug_choose", "Debug...", "Alt+Shift+F9", st::never, e_icon::debug),
              item("run.attach", "Attach to Process...", "Ctrl+Alt+F5", st::never),
              item("run.attach_unstarted", "Attach to an Unstarted Process...", "", st::never),
              item("run.core_dump", "Open Core Dump...", "", st::never),
              item("run.edit_configurations", "Edit Configurations...", "", st::needs_project),
              item("run.manage_targets", "Manage Targets...", "", st::needs_project),
              sep(),
              item("run.stop", "Stop", "Ctrl+F2", st::always, e_icon::stop),
              item("run.stop_background", "Stop Background Processes...", "Ctrl+Shift+F2", st::always),
              item("run.running_list", "Show Running List", "", st::always),
              sep(),
              sub("Debugging Actions", { item("run.debug_action", "Step Over", "F8", st::never) }, st::never),
              sub("Toggle Breakpoint", { item("run.toggle_bp", "Line Breakpoint", "Ctrl+F8", st::never) }, st::never),
              item("run.view_breakpoints", "View Breakpoints...", "Ctrl+Shift+F8", st::never),
          } },
        { QStringLiteral("&Tools"),
          {
              item("tools.launcher", "Create Command Line Launcher...", "", st::never),
              sub("Markdown", { item("file.new_markdown", "New Markdown File") }),
              sep(),
              menu_entry_t { QStringLiteral("tools.external_tools"), QStringLiteral("External Tools"), QString(), st::always,
                             e_icon::none, { item("", "No external tools configured", "", st::never) } },
              item("tools.ssh", "Start SSH Session...", "", st::never),
              item("view.terminal", "Open Terminal", "Alt+F12", st::always, e_icon::terminal),
              item("file.toolchains", "Toolchains..."),
              sep(),
              sub("CMake",
                  { item("cmake.reload", "Reload CMake Project", "", st::needs_project, e_icon::refresh),
                    item("cmake.change_root", "Change Project Root", "", st::needs_project),
                    sep(),
                    item("cmake.reset_cache", "Reset Cache and Reload Project", "", st::needs_project, e_icon::refresh),
                    item("cmake.clean_reload", "Clean Build Directories and Reload Project", "", st::needs_project,
                         e_icon::remove),
                    sep(),
                    item("cmake.unload", "Unload CMake Project", "", st::needs_project) },
                  st::needs_project),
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
              sub("&Layouts", { item("view.restore_layout", "Restore Default Layout", "Shift+F12"),
                                item("", "Save Current Layout as New...", "", st::never),
                                item("", "Save Changes in Current Layout", "", st::never) }),
              sub("Active Tool Window", { item("view.hide_tools", "Hide All Tool Windows", "Ctrl+Shift+F12") }),
              sub("Editor &Tabs", { item("editor.close_tab", "Close Tab", "Ctrl+F4", st::needs_editor),
                                    item("editor.close_all", "Close All Tabs", "", st::needs_editor),
                                    item("editor.next_tab", "Select Next Tab", "Alt+Right", st::needs_editor),
                                    item("editor.prev_tab", "Select Previous Tab", "Alt+Left", st::needs_editor) }),
              sub("Notifications", { item("view.notifications", "Show Notifications") }),
              sub("Processes", { item("run.running_list", "Show Running List"),
                                 item("run.stop_background", "Stop Background Processes...", "Ctrl+Shift+F2") }),
              sep(),
              item("", "Next Project Window", "Ctrl+Alt+]", st::never),
              item("", "Previous Project Window", "Ctrl+Alt+[", st::never),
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
    // Order as in the reference' editor popup for C/C++ files.
    static const std::vector<menu_entry_t> entries = {
        item("code.quick_fix", "Show Context Actions", "Alt+Enter"),
        sep(),
        item("edit.paste", "&Paste", "Ctrl+V", st::always, e_icon::paste),
        sub("Copy / Paste Special", { item("edit.cut", "Cu&t", "Ctrl+X", st::always, e_icon::cut),
                                      item("edit.copy", "&Copy", "Ctrl+C", st::always, e_icon::copy),
                                      item("editor.copy_path", "Copy Path/Reference..."),
                                      item("edit.paste_plain", "Paste as Plain Text", "Ctrl+Alt+Shift+V") }),
        item("", "Column Selection Mode", "Alt+Shift+Insert", st::never),
        sep(),
        sub("Go To", { item("navigate.declaration", "Declaration or Usages", "Ctrl+B"),
                       item("navigate.implementation", "Implementation(s)", "Ctrl+Alt+B"),
                       item("navigate.type_declaration", "Type Declaration", "Ctrl+Shift+B"),
                       item("navigate.super_method", "Super Definition", "Ctrl+U"),
                       item("navigate.switch_header", "Header/Source", "F10"),
                       sep(),
                       item("navigate.line", "Line:Column...", "Ctrl+G") }),
        sep(),
        sub("Folding", { item("", "Expand", "Ctrl+=", st::never), item("", "Collapse", "Ctrl+-", st::never) }),
        item("code.inspect", "Inspect This...", "Ctrl+Alt+Shift+A"),
        sep(),
        sub("Refactor", { item("refactor.this", "Refactor This...", "Ctrl+Alt+Shift+T"),
                          item("refactor.rename", "Rename...", "Shift+F6"),
                          item("refactor.extract", "Extract..."),
                          item("refactor.inline", "Inline...", "Ctrl+Alt+N") }),
        item("code.generate_popup", "Generate Code...", "Alt+Insert"),
        sep(),
        sub("Open In", { item("editor.open_in_files", "Explorer"), item("view.terminal", "Terminal") }),
        sep(),
        sub("Local History", { item("", "Show History", "", st::never) }),
        sub("Git", { item("editor.git_diff", "Show Diff", "", st::always, e_icon::diff),
                     item("vcs.commit", "Commit File...") }),
        sep(),
        item("view.compare_clipboard", "Compare with Clipboard"),
        item("editor.show_assembly", "Show Assembly"),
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
