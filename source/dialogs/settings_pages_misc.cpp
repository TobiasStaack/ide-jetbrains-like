/**
 * @file dialogs/settings_pages_misc.cpp
 * @brief reference pages transcribed from the reference 2026.3 captures (scratchpad/settings_ref/<NNN>_*.png).
 *
 * Every label, default and help text below is copied from the screenshots. Content that the captures do not show
 * (inner tabs, dropdown items, collapsed sections) is marked "TODO(capture)" and left out instead of guessed.
 */
#include "dialogs/settings_pages_misc.h"

#include "dialogs/settings_dialog.h"
#include "dialogs/settings_spec.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QStandardPaths>

namespace ts_ide::extra_pages
{

using namespace spec;

namespace
{

QString T(const char* text)
{
    return QObject::tr(text);
}

const QString k_bed = QStringLiteral("Build, Execution, Deployment|");
const QString k_lf = QStringLiteral("Languages & Frameworks|");
const QString k_tools = QStringLiteral("Tools|");

/** @brief Check box with an inline trailing text/link (and optional inline field). */
row_t check_with(const QString& key, const QString& label, bool fallback, const QString& trailing, int indent = 0,
                 bool dis = false)
{
    row_t r = check(key, label, fallback, indent, {}, dis);
    r.trailing = trailing;
    return r;
}

/** @brief Link-styled inline HTML. */
QString a(const QString& text)
{
    return QStringLiteral("<a href=\"#\" style=\"text-decoration:none;\">%1</a>").arg(text.toHtmlEscaped());
}

row_t horizontal(row_t r)
{
    r.horizontal = true;
    return r;
}

row_t checkable(row_t r)
{
    r.checkable = true;
    return r;
}

row_t trailing(row_t r, const QString& text)
{
    r.trailing = text;
    return r;
}

QString detected(const QString& exe)
{
    const QString path = QStandardPaths::findExecutable(exe);
    return path.isEmpty() ? QString() : QDir::toNativeSeparators(path);
}

} // namespace

// =============================================================================================================
// Build, Execution, Deployment

void custom_compiler(c_settings_dialog* d, const QString& project_root)
{
    // 209: check box + path field (placeholder = project directory).
    register_page(d, k_bed + T("Toolchains") + QStringLiteral("|") + T("Custom Compiler"),
                  QStringLiteral("ide/custom_compiler"),
                  { check(QStringLiteral("enabled"), T("Use custom compiler config (*.yaml)"), false),
                    browse(QStringLiteral("file"), QString(), QString(), QDir::toNativeSeparators(project_root)) },
                  true, { QStringLiteral("yaml") });
}

void cmake_children(c_settings_dialog* d)
{
    // 212
    register_page(d, k_bed + T("CMake") + QStringLiteral("|") + T("Python Integration"),
                  QStringLiteral("ide/cmake_python"),
                  { check(QStringLiteral("pass_interpreter"), T("Pass Python Interpreter to CMake"), true, 0,
                          T("If no Python executable variables are present in CMake Options, the path to the "
                            "project's Python interpreter will be passed to CMake. This integration does not work "
                            "with Remote, Docker, and WSL toolchains.")) },
                  true);
}

void meson(c_settings_dialog* d, const QString& project_root)
{
    // 214. TODO(capture): the page of a detected Meson project was not captured.
    const bool has = !project_root.isEmpty() && QFileInfo::exists(QDir(project_root).filePath(QStringLiteral("meson.build")));
    register_page(d, k_bed + T("Meson"), QStringLiteral("ide/meson"),
                  { has ? text(QString()) : centered(T("No Meson project detected")) }, true);
}

void after_makefile(c_settings_dialog* d)
{
    // 217. TODO(capture): "Add Interpreter" drop-down items.
    {
        row_t interp = combo(QStringLiteral("interpreter"), T("Python Interpreter:"), { T("<No interpreter>") },
                             T("<No interpreter>"));
        interp.trailing = a(T("Add Interpreter")) + QStringLiteral(" ▾");
        register_page(d, k_bed + T("Python Interpreter"), QStringLiteral("ide/python_interpreter"),
                      { interp,
                        table({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move_up") },
                              { T("Package"), T("Version"), T("Latest version") }, {}, T("Nothing to show"), 300) },
                      true);
    }
    // 218
    register_page(d, k_bed + T("Build Tools"), QStringLiteral("ide/build_tools"),
                  { check(QStringLiteral("sync"), T("Sync project after changes in the build scripts:"), true),
                    radios(QStringLiteral("sync_on"), QString(), { T("Any changes"), T("External changes") }, 1, 1,
                           { QString(), T("Changes outside the IDE or from version control.") }) },
                  true);
    // 219
    register_page(d, k_bed + T("Build Tools") + QStringLiteral("|") + T("Make"), QStringLiteral("ide/make"),
                  { browse(QStringLiteral("executable"), T("Make executable:"), QStringLiteral("/usr/bin/make")),
                    check(QStringLiteral("cygwin"), T("Use Cygwin"), false) },
                  true);
    // 220. TODO(capture): other "Run tests using" items.
    register_page(d, k_bed + T("Build Tools") + QStringLiteral("|") + T("Cargo"), QStringLiteral("ide/cargo"),
                  { check(QStringLiteral("show_first_error"),
                          T("When a build fails, automatically show the first error in the editor"), true),
                    check(QStringLiteral("offline"), T("Offline mode"), false, 0,
                          T("Pass the --offline option to Cargo commands to avoid network requests")),
                    combo(QStringLiteral("tests"), T("Run tests using:"), { T("Cargo test") }, T("Cargo test")) },
                  true);
}

void after_build_tools(c_settings_dialog* d)
{
    const QString path_hint = T("Specify path to executable or leave it empty to let TS IDE detect it automatically");
    // 221
    register_page(d, k_bed + T("Coverage"), QStringLiteral("ide/coverage"),
                  { section(T("When New Coverage Is Gathered")),
                    radios(QStringLiteral("on_new"), QString(),
                           { T("Show options before applying coverage to the editor"),
                             T("Do not apply collected coverage"), T("Replace active suites with the new one"),
                             T("Add to the active suites") },
                           0, 1),
                    check(QStringLiteral("activate_view"), T("Activate Coverage View"), true, 1),
                    check(QStringLiteral("project_view"), T("Show coverage in the project view"), true, 1),
                    section(T("Tools")),
                    check(QStringLiteral("branch"), T("Show branch coverage"), true, 1,
                          T("GCC/LLVM(12.0.0 or newer) are supported")),
                    browse(QStringLiteral("gcov"), T("gcov:"), QString(), path_hint, 1),
                    browse(QStringLiteral("llvm_cov"), T("llvm-cov:"), QString(), path_hint, 1),
                    browse(QStringLiteral("llvm_profdata"), T("llvm-profdata:"), QString(), path_hint, 1) },
                  true, { QStringLiteral("gcov") });

    // 222 — keys kept from the earlier Debugger page ("debugger/…").
    const QString dbg = k_bed + T("Debugger");
    {
        row_t rust = combo(QStringLiteral("rust_debugger"), T("Debugger:"), { QStringLiteral("LLDB-21") },
                           QStringLiteral("LLDB-21"));
        rust.comment = T("Must be downloaded");
        register_page(d, dbg, QStringLiteral("debugger"),
                      { check(QStringLiteral("show_window"), T("Show debug window on breakpoint"), true),
                        check(QStringLiteral("focus_app"), T("Focus application on breakpoint"), true, 1),
                        check(QStringLiteral("hide_on_exit"), T("Hide debug window on process termination"), false),
                        check(QStringLiteral("scroll_center"), T("Scroll execution point to center"), false),
                        check(QStringLiteral("run_to_cursor"), T("Click line number to perform run to cursor"), true),
                        radios(QStringLiteral("remove_breakpoint"), T("Remove breakpoint:"),
                               { T("Click with left mouse button"),
                                 T("Drag to the editor or click with middle mouse button") },
                               0),
                        check(QStringLiteral("confirm_remove"), T("Confirm removal of conditional or logging breakpoints"),
                              false, 1),
                        section(T("Native Languages")),
                        check(QStringLiteral("pause_all"), T("Pause all native processes on breakpoint hit"), false),
                        section(T("Rust")), rust,
                        check(QStringLiteral("rust_download"), T("Download and update the debugger automatically"), false),
                        check(QStringLiteral("rust_break_panic"), T("Break on panic"), true) },
                      false, { QStringLiteral("breakpoint") });
    }
    // 223
    const QString pydbg = dbg + QStringLiteral("|") + T("Python Debugger");
    {
        row_t mode = radios(QStringLiteral("mode"), T("Debugger mode:"), { QStringLiteral("pydevd"), QStringLiteral("debugpy") }, 1);
        mode.horizontal = true;
        register_page(d, pydbg, QStringLiteral("ide/python_debugger"),
                      { mode,
                        text(T("Python debugger backend built on the Debug Adapter Protocol, with a more stable "
                               "connection model. Lower overhead on Python 3.12+.")),
                        check(QStringLiteral("subprocess"), T("Attach to subprocess automatically while debugging"), true),
                        check(QStringLiteral("gevent"), T("Gevent compatible"), false),
                        check(QStringLiteral("failed_tests"), T("Drop into debugger on failed tests"), false),
                        field(QStringLiteral("attach_filter"), T("Attach to Process:"), QStringLiteral("python")) },
                      true);
    }
    // 224
    register_page(d, pydbg + QStringLiteral("|") + T("Console"), QStringLiteral("ide/python_debugger_console"),
                  { check(QStringLiteral("always_show"), T("Always show Debug Console"), true),
                    check(QStringLiteral("ipython"), T("Use IPython if available"), true),
                    check(QStringLiteral("queue"), T("Command queue"), false), section(T("Starting Script")),
                    editor(QStringLiteral("script"),
                           QStringLiteral("import sys; print('Python %s on %s' % (sys.version, sys.platform))")) },
                  true);
    // 225
    register_page(d, pydbg + QStringLiteral("|") + T("Python Type Renderers"), QStringLiteral("ide/python_renderers"),
                  { text(T("Define custom display formats for various data types across your application. Works only "
                           "in ") + a(T("debugpy mode")) + QStringLiteral("."),
                         0, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move_up"),
                           QStringLiteral("move_down") },
                         {}, T("No renderers"), 320) },
                  false);
    // 226
    const QString views = dbg + QStringLiteral("|") + T("Data Views");
    {
        row_t tooltip = check(QStringLiteral("value_tooltip"), T("Show value tooltip."), true, 1,
                              T("If disabled, use \"alt\" to show/hide tooltips"));
        tooltip.trailing = T("Value tooltip delay (ms):");
        tooltip.inline_key = QStringLiteral("value_tooltip_delay");
        tooltip.inline_value = QStringLiteral("700");
        register_page(d, views, QStringLiteral("debugger"),
                      { check(QStringLiteral("sort_alpha"), T("Sort values alphabetically"), false),
                        check(QStringLiteral("auto_expressions"), T("Enable auto expressions in Variables view"), true),
                        section(T("Editor")),
                        check(QStringLiteral("inline_values"), T("Show values inline"), true, 1), tooltip,
                        check(QStringLiteral("tooltip_on_selection"), T("Show value tooltip on code selection"), false,
                              1) },
                      false);
    }
    // 227. TODO(capture): other "Natvis diagnostics" items.
    register_page(d, views + QStringLiteral("|") + T("C/C++"), QStringLiteral("debugger"),
                  { section(T("Renderers")),
                    check(QStringLiteral("renderers"), T("Enable GNU C++ library renderers"), true, 1),
                    check(QStringLiteral("qt_renderers"), T("Enable Qt renderers"), true, 1),
                    with_help(check(QStringLiteral("natvis"), T("Enable Natvis renderers for LLDB"), true, 1)),
                    text(T("Additional directories:"), 2, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move_up"),
                           QStringLiteral("move_down") },
                         {}, T("No additional directories"), 90, 2),
                    combo(QStringLiteral("natvis_diagnostics"), T("Natvis diagnostics:"), { T("Disabled") },
                          T("Disabled"), 2),
                    section(T("Variables")),
                    check(QStringLiteral("hide_out_of_scope"), T("Hide out-of-scope variables"), true, 1,
                          T("Do not show variables that are not initialized or not available in the current scope")),
                    check(QStringLiteral("near_execution"), T("Show fields and global variables used near the execution point"),
                          true, 1, T("ReSharper C++ language engine only")),
                    check(QStringLiteral("hex"), T("Show integers as hex values"), false, 1),
                    check(QStringLiteral("hex_both"), T("Show both original and hex values"), true, 2, {}, true),
                    check(QStringLiteral("template_args_types"), T("Show template arguments in types"), true, 1),
                    section(T("Frames")), check(QStringLiteral("module_name"), T("Show module name"), false, 1),
                    check(QStringLiteral("parameter_types"), T("Show parameter types"), true, 1),
                    check(QStringLiteral("template_args_functions"), T("Show template arguments in functions"), false, 1),
                    section(T("C++ Types (Frames and Variables)")),
                    check(QStringLiteral("strip_namespaces"), T("Strip auxiliary namespaces"), true, 1,
                          T("Remove global and function scope specifier and std ABI version namespace")),
                    check(QStringLiteral("simplify_stl"), T("Simplify STL types"), true, 1,
                          T("Replace standard library types with more readable aliases")) },
                  false);
    // 228. TODO(capture): renderer combo items.
    register_page(d, views + QStringLiteral("|") + T("Rust"), QStringLiteral("ide/data_views_rust"),
                  { combo(QStringLiteral("lldb"), T("LLDB renderers:"), { T("Bundled renderers") }, T("Bundled renderers")),
                    combo(QStringLiteral("gdb"), T("GDB renderers:"), { T("Bundled renderers") }, T("Bundled renderers")),
                    check(QStringLiteral("decorate_msvc"), T("Decorate MSVC type names"), true),
                    check(QStringLiteral("shorten_types"), T("Shorten type names"), true, 1),
                    check(QStringLiteral("shorten_symbols"), T("Shorten symbol names in the frames view"), true),
                    text(T("Changing these options will affect the next debug session")) },
                  false);
    // 229
    register_page(d, views + QStringLiteral("|") + T("JavaScript"), QStringLiteral("ide/data_views_js"),
                  { check(QStringLiteral("properties"), T("Show the following properties for an object node:"), false),
                    [] {
                        row_t r = list({ QStringLiteral("add"), QStringLiteral("remove") },
                                       { QStringLiteral("id"), QStringLiteral("name") }, QString(), 180);
                        r.disabled = true;
                        return r;
                    }() },
                  false);
    // 230. TODO(capture): contents of the collapsed "Advanced" section.
    {
        row_t exe = browse(QStringLiteral("gdb_executable"), T("Executable:"), QString(), T("Auto-detected GDB"), 0,
                           T("Leave empty to use the bundled GDB (if available) or GDB from the PATH"));
        row_t all = with_help(check(QStringLiteral("gdb_all_projects"), T("Available for all projects"), true));
        all.trailing = QStringLiteral("&nbsp;&nbsp;&nbsp;");
        register_page(d, dbg + QStringLiteral("|") + T("Debug Profiles"), QStringLiteral("ide/debug_profiles"),
                      { split({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("copy") },
                              { T("Create Profile"), QStringLiteral("GDB    GDB"), QStringLiteral("LLDB    LLDB") },
                              { field(QStringLiteral("gdb_name"), T("Name:"), QStringLiteral("GDB")), all,
                                with_help(check(QStringLiteral("gdb_share"), T("Share"), false, 0, {}, true)), exe,
                                collapsible(T("Advanced")), section(QString()),
                                trailing(button(T("Configure Profile in .json")),
                                         QString()),
                                text(T("Edit file in editor for more flexibility")) },
                              270) },
                      true);
    }
    // 231. TODO(capture): the stepping filter list continues below the visible 7 rows.
    register_page(d, dbg + QStringLiteral("|") + T("Stepping"), QStringLiteral("ide/stepping"),
                  { section(T("C/C++")),
                    check(QStringLiteral("load_rules"), T("Load stepping rules from configuration files (.natjmc, .natstepfilter)"),
                          true),
                    check(QStringLiteral("skip_functions"), T("Do not step into functions:"), true, 0,
                          T("Please be aware that .natstepfilter files may overwrite these settings")),
                    checkable(list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit"),
                                     QStringLiteral("move_up"), QStringLiteral("move_down"), QStringLiteral("copy") },
                                   { QStringLiteral("std::forward<.*"), QStringLiteral("std::move<.*"),
                                     QStringLiteral("operator new"), QStringLiteral("operator delete"),
                                     QStringLiteral("std::(.*::)?operator.*"),
                                     QStringLiteral("std::(.*::)?(empty|size|max_size|capacity)(<.*>)?"),
                                     QStringLiteral("std::(.*::)?(at|front|back|data|top)(<.*>)?") },
                                   QString(), 210)),
                    combo(QStringLiteral("diagnostics"), T("Stepping diagnostics:"), { T("Errors only") }, T("Errors only")),
                    section(T("Oracle")),
                    combo(QStringLiteral("oracle_mode"), T("Stepping mode:"), { T("Graceful") }, T("Graceful")),
                    horizontal(check(QStringLiteral("oracle_pause"), T("Pause at begin:"), false)),
                    section(T("Rust")),
                    check(QStringLiteral("rust_stdlib"), T("Don't step into stdlib (std, core, alloc)"), false),
                    check(QStringLiteral("rust_cargo"), T("Don't step into external Cargo dependencies"), false),
                    section(T("Python")), check(QStringLiteral("py_smart"), T("Always do smart step into"), true),
                    check(QStringLiteral("py_library"), T("Do not step into library scripts"), false),
                    check(QStringLiteral("py_scripts"), T("Do not step into scripts:"), false),
                    list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit"),
                           QStringLiteral("move_up"), QStringLiteral("move_down"), QStringLiteral("copy") },
                         {}, T("No script filters configured"), 220) },
                  false);
    // 232
    {
        row_t storage = browse(QStringLiteral("symbol_cache"), T("Local symbols storage:"),
                               QDir::toNativeSeparators(QDir::tempPath() + QStringLiteral("/SymbolCache")));
        storage.disabled = true;
        row_t servers_label = text(T("Symbol servers:"));
        row_t storages_label = text(T("Shared symbol storages:"));
        register_page(d, dbg + QStringLiteral("|") + T("Symbol Servers"), QStringLiteral("debugger"),
                      { check(QStringLiteral("symbol_servers_enabled"), T("Enable symbol servers support"), false, 0,
                              T("Symbol servers are supported only for LLDB on Windows")),
                        servers_label,
                        disabled(list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move_up"),
                                        QStringLiteral("move_down"), QStringLiteral("copy") },
                                      {}, T("No symbol servers configured"), 150)),
                        text(T("Add Microsoft symbol server")), storages_label,
                        disabled(list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move_up"),
                                        QStringLiteral("move_down"), QStringLiteral("copy") },
                                      {}, T("No symbol storages configured"), 150)),
                        storage },
                      false);
    }
    // 233 / 234
    register_page(d, k_bed + T("Deployment"), QStringLiteral("ide/deployment"),
                  { master({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("checkmark") },
                           T("Not configured"), T("Add a web server to configure")) },
                  true, { QStringLiteral("SFTP") });
    {
        row_t files = check(QStringLiteral("perm_files"), T("Override default permissions on files:"), false);
        files.inline_key = QStringLiteral("perm_files_value");
        files.placeholder = T("(none)");
        row_t folders = check(QStringLiteral("perm_folders"), T("Override default permissions on folders:"), false);
        folders.inline_key = QStringLiteral("perm_folders_value");
        folders.placeholder = T("(none)");
        register_page(
            d, k_bed + T("Deployment") + QStringLiteral("|") + T("Options"), QStringLiteral("ide/deployment_options"),
            { field(QStringLiteral("exclude"), T("Exclude items by name:"),
                    QStringLiteral(".svn;.cvs;.idea;.DS_Store;.git;.hg;*.hprof;*.pyc"), QString(), 0,
                    T("use ; as delimiter, * and ? as wildcards")),
              combo(QStringLiteral("logging"), T("Operations logging:"), { T("Details") }, T("Details")),
              check(QStringLiteral("overwrite"), T("Overwrite up-to-date files"), true),
              check(QStringLiteral("temp_file"), T("Use a temporary file during upload"), false),
              check(QStringLiteral("timestamps"), T("Preserve file timestamps"), true),
              check(QStringLiteral("delete_target"),
                    T("Delete target items when source ones do not exist (when transferring from Project view or "
                      "Remote Host view)"),
                    false),
              check(QStringLiteral("confirm_delete"), T("Confirm deleting remote files (except rsync)"), true),
              check(QStringLiteral("empty_dirs"), T("Create empty directories"), false),
              check(QStringLiteral("prompt_local"), T("Prompt when overwriting or deleting local items"), true),
              check(QStringLiteral("confirm_upload"), T("Confirm uploading files"), true),
              combo(QStringLiteral("auto_upload"), T("Upload changed files automatically to the default server"),
                    { T("Never") }, T("Never")),
              with_help(check(QStringLiteral("skip_external"), T("Skip external changes"), false, 1, {}, true)),
              check(QStringLiteral("delete_remote"), T("Delete remote files when local are deleted"), false, 1, {}, true),
              files, folders,
              combo(QStringLiteral("warn_newer"), T("Warn when uploading over newer file:"), { T("No") }, T("No")),
              check(QStringLiteral("notify_remote"), T("Notify of remote changes"), false, 1, {}, true),
              text(T("Set up advanced SFTP options in ") + a(T("SSH Configuration")) + T(" settings."), 0, false) },
            true);
    }
    // 235–239. TODO(capture): Docker list toolbar (page was still loading in 235_0).
    register_page(d, k_bed + T("Docker"), QStringLiteral("ide/docker"),
                  { master({ QStringLiteral("add"), QStringLiteral("remove") }, T("Nothing to show"),
                           T("To configure integration with Docker, click '+'")) },
                  true);
    register_page(d, k_bed + T("Docker") + QStringLiteral("|") + T("Console"), QStringLiteral("ide/docker_console"),
                  { check(QStringLiteral("fold"), T("Fold previous sessions in the Log console"), true) }, false);
    register_page(d, k_bed + T("Docker") + QStringLiteral("|") + T("Docker Compose"), QStringLiteral("ide/docker_compose"),
                  { check(QStringLiteral("detect_content"), T("Detect Docker Compose files by content"), true, 0,
                          T("Without this option, the IDE recognizes a Docker Compose file only by a standard name such "
                            "as compose.yaml or docker-compose.yml.")),
                    section(QString()),
                    check(QStringLiteral("completion"), T("Enable Docker Compose service completion"), true),
                    check(QStringLiteral("popup"), T("Show popup on basic completion invocation"), true, 1),
                    check(QStringLiteral("inline_hint"), T("Show inline service completion hint"), true, 1) },
                  false);
    register_page(d, k_bed + T("Docker") + QStringLiteral("|") + T("Docker Registry"), QStringLiteral("ide/docker_registry"),
                  { master({ QStringLiteral("add"), QStringLiteral("remove") }, T("Nothing to show"),
                           T("To configure Docker Registry, click '+'")) },
                  false);

    // 240–243
    const QString dyn = k_bed + T("Dynamic Analysis Tools");
    register_group(d, dyn, QString());
    register_page(d, dyn + QStringLiteral("|") + T("Profilers"), QStringLiteral("ide/profilers"),
                  { section(T("Perf")), browse(QStringLiteral("perf"), T("Perf executable:"), QString(), QString(), 1),
                    field(QStringLiteral("frequency"), T("Sampling frequency:"), QStringLiteral("997"), QString(), 1,
                          T("Samples per second")),
                    browse(QStringLiteral("output"), T("Output directory:"), QString(),
                           T("Profiler data will be preserved in temp directory"), 1),
                    check(QStringLiteral("delete_on_exit"), T("Delete file(s) on exit"), true, 1),
                    check(QStringLiteral("inlined"), T("Show inlined functions"), false, 1,
                          T("Enabling this option can decrease profiler performance")),
                    table({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("undo") },
                          { T("Group"), T("Filters") },
                          { { QStringLiteral("std"), QStringLiteral("std::*") },
                            { QStringLiteral("Boost"), QStringLiteral("boost::*") },
                            { QStringLiteral("Catch"), QStringLiteral("Catch::*") },
                            { QStringLiteral("Google Test"), QStringLiteral("testing::*") } },
                          {}, 140),
                    text(T("List of patterns to collapse the frames into a single node")) },
                  false, { QStringLiteral("perf") });
    register_page(d, dyn + QStringLiteral("|") + T("Sanitizers"), QStringLiteral("ide/sanitizers"),
                  { check(QStringLiteral("visual"), T("Use visual representation for Sanitizer's output"), true),
                    text(T("Note: To enable this feature Clang (>=3.8.0) or GCC(>=5.0.0) is required"), 0, false),
                    section(T("Runtime Flags")),
                    text(T("Each tool parses the options from the corresponding environment variable<br>Note: "
                           "log_path, stack_trace_format, print_summary, print_stacktrace will be overwritten"),
                         0, false),
                    button(T("Import flags from existing environment variables"), 0, true),
                    expand(QStringLiteral("asan"), T("AddressSanitizer"), QStringLiteral("detect_stack_use_after_return=false")),
                    expand(QStringLiteral("msan"), T("MemorySanitizer"), QString(), QStringLiteral("MSAN_OPTIONS")),
                    expand(QStringLiteral("lsan"), T("LeakSanitizer"), QString(), QStringLiteral("LSAN_OPTIONS")),
                    expand(QStringLiteral("tsan"), T("ThreadSanitizer"), QString(), QStringLiteral("TSAN_OPTIONS")),
                    expand(QStringLiteral("ubsan"), T("UndefinedBehaviorSanitizer"), QString(),
                           QStringLiteral("UBSAN_OPTIONS")) },
                  false, { QStringLiteral("ASAN") });
    register_page(d, dyn + QStringLiteral("|") + T("Valgrind"), QStringLiteral("ide/valgrind"),
                  { browse(QStringLiteral("executable"), T("Valgrind executable:"), QString()),
                    expand(QStringLiteral("memcheck"), T("Memcheck options:"),
                           QStringLiteral("--leak-check=full --leak-resolution=med --track-origins=yes --vgdb=no"),
                           QString(), 0,
                           T("These arguments will be added automatically: --tool=memcheck, --xml=yes, "
                             "--xml-file=<file>, --gen-suppressions=all, <program>, program arguments and all "
                             "suppression files")),
                    text(T("Add suppression files:"), 0, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move_up"),
                           QStringLiteral("move_down") },
                         {}, T("No suppression files"), 130) },
                  false, { QStringLiteral("memcheck") });

    // 244–247
    const QString emb = k_bed + T("Embedded Development");
    register_page(d, emb, QStringLiteral("ide/embedded"),
                  { browse(QStringLiteral("openocd"), T("OpenOCD location:"), QString()),
                    link(T("Download...") + QStringLiteral(" ↗"), 5) },
                  false, { QStringLiteral("OpenOCD") });
    register_page(d, emb + QStringLiteral("|") + T("West"), QStringLiteral("ide/west"),
                  { centered(T("No West project detected")) }, true);
    {
        row_t rtos = check(QStringLiteral("rtos"), T("Enable RTOS Integration"), false, 0,
                           T("GDB version 7.4 or later with Python support is required"));
        rtos.trailing = QStringLiteral("<span style=\"color:gray\">%1 ▾</span>").arg(T("Auto"));
        register_page(d, emb + QStringLiteral("|") + T("RTOS Integration"), QStringLiteral("ide/rtos"),
                      { rtos, check(QStringLiteral("threads"), T("Enable thread awareness"), false, 0,
                                    T("You may need to disable this option if the debug server you are using supports a "
                                      "similar feature."),
                                    true) },
                      true);
    }
    register_page(d, emb + QStringLiteral("|") + T("STM32"), QStringLiteral("ide/stm32"),
                  { browse(QStringLiteral("cubemx"), T("STM32CubeMX:"), QString(), T("Not detected")),
                    link(T("Download...") + QStringLiteral(" ↗"), 5),
                    browse(QStringLiteral("cubeclt"), T("STM32CubeCLT:"), QString(), T("Not detected")),
                    link(T("Download...") + QStringLiteral(" ↗"), 5),
                    browse(QStringLiteral("cube_cli"), T("Cube CLI Command:"), QString(),
                           T("Not detected: Not found in PATH or default locations")) },
                  false);

    // 248. TODO(capture): the interpreter combos next to the two radio buttons.
    register_page(d, k_bed + T("Python Console"), QStringLiteral("ide/python_console"),
                  { check(QStringLiteral("ipython"), T("Use IPython if available"), true),
                    check(QStringLiteral("variables"), T("Show console variables by default"), true),
                    check(QStringLiteral("existing"), T("Use existing console for \"Run with Python Console\""), false),
                    check(QStringLiteral("queue"), T("Command queue for Python Console"), false),
                    combo(QStringLiteral("completion"), T("Code completion"), { T("Static") }, T("Static")),
                    section(T("Environment")), text(T("Environment variables:"), 1, false),
                    env(QStringLiteral("env"), QString(), 1),
                    radios(QStringLiteral("interpreter"), T("Python interpreter:"),
                           { T("Use SDK of module:"), T("Use specified interpreter:") }, 1, 1),
                    expand(QStringLiteral("options"), T("Interpreter options:"), QString(), QString(), 1),
                    browse(QStringLiteral("workdir"), T("Working directory:"), QString(), QString(), 1),
                    check(QStringLiteral("content_roots"), T("Add content roots to PYTHONPATH"), true, 1),
                    check(QStringLiteral("source_roots"), T("Add source roots to PYTHONPATH"), true, 1),
                    section(T("Starting Script")),
                    editor(QStringLiteral("script"),
                           QStringLiteral("import sys; print('Python %s on %s' % (sys.version, sys.platform))\n"
                                          "sys.path.extend([WORKING_DIR_AND_PYTHON_PATHS])")) },
                  true);
    // 249
    register_page(d, k_bed + T("Run Targets"), QStringLiteral("ide/run_targets"),
                  { master({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("copy") },
                           T("No targets created") + QStringLiteral("<br>") + a(T("Add new target...")) +
                               QStringLiteral(" <span style=\"color:gray\">Alt+Insert</span>"),
                           T("Select target to configure")) },
                  true, { QStringLiteral("WSL"), QStringLiteral("SSH") });
}

// =============================================================================================================
// Languages & Frameworks (after C/C++)

void languages(c_settings_dialog* d)
{
    // 257
    register_page(d, k_lf + T("QML"), QStringLiteral("ide/qml"),
                  { browse(QStringLiteral("imports"), T("QML imports:"), QString(), T("Not detected")),
                    browse(QStringLiteral("qt_bin"), T("Qt binaries:"), QString(), T("Not detected")),
                    expand(QStringLiteral("extra"), T("Extra QML imports:"), QString(), QString(), 0,
                           T("Separate multiple paths with `;`")),
                    check_with(QStringLiteral("qmlformat"), T("Enable `qmlformat` as formatter"), false,
                               T("⚠ `qmlformat` is missing in the Qt binaries folder"), 0, true),
                    check_with(QStringLiteral("qmlls"), T("Enable QML language server"), false,
                               T("⚠ `qmlls` is missing in the Qt binaries folder"), 0, true),
                    check(QStringLiteral("qmlls_completion"), T("Use completion from QML language server"), false, 1, {},
                          true) },
                  true);
    // 258–260
    const QString rust = k_lf + T("Rust");
    register_page(d, rust, QStringLiteral("ide/rust"),
                  { combo(QStringLiteral("toolchain"), T("Toolchain location:"), {}, QString()),
                    link(T("Install Rustup")),
                    value(T("Toolchain version:"), QStringLiteral("<span style=\"color:#e05555\">N/A</span>")),
                    browse(QStringLiteral("stdlib"), T("Standard library:"), QString()),
                    env(QStringLiteral("env"), T("Environment variables:")),
                    check(QStringLiteral("macros"), T("Expand macros"), true, 0,
                          T("Enable the processing of macro invocations. This will allow for proper name resolution and "
                            "type inference for macros")),
                    check(QStringLiteral("doc_inject"), T("Inject Rust language into documentation comments"), true) },
                  true);
    register_page(d, rust + QStringLiteral("|") + T("External Linters"), QStringLiteral("ide/rust_linters"),
                  { check(QStringLiteral("on_the_fly"), T("Run external linter on the fly"), true, 0,
                          T("Adds code highlighting based on external linter results. May affect IDE performance.")),
                    combo(QStringLiteral("tool"), T("External tool:"), { T("Cargo Check") }, T("Cargo Check"), 0,
                          T("Performs additional code analysis")),
                    expand(QStringLiteral("args"), T("Additional arguments:"), QString(), QString(), 0,
                           T("Additional arguments for <b>cargo check</b> / <b>cargo clippy</b>")),
                    disabled(combo(QStringLiteral("channel"), T("Channel:"), { T("[default]") }, T("[default]"))),
                    env(QStringLiteral("env"), T("Environment variables:")) },
                  true);
    register_page(d, rust + QStringLiteral("|") + T("Rustfmt"), QStringLiteral("ide/rustfmt"),
                  { expand(QStringLiteral("args"), T("Additional arguments:"), QString(), QString(), 0,
                           T("Additional arguments for <b>rustfmt</b> / <b>cargo fmt</b>")),
                    disabled(combo(QStringLiteral("channel"), T("Channel:"), { T("[default]") }, T("[default]"))),
                    env(QStringLiteral("env"), T("Environment variables:")),
                    check(QStringLiteral("use"), T("Use Rustfmt instead of the built-in formatter"), true, 0,
                          T("Rustfmt will only be used to format whole files. For code fragments, the IDE will switch "
                            "to the built-in formatter.")),
                    link(T("Configure actions on save...")) },
                  true);
    // 261
    register_page(d, k_lf + T("Devicetree"), QStringLiteral("ide/devicetree"),
                  { section(T("Zephyr")), check(QStringLiteral("sync_cmake"), T("Sync with CMake"), true, 1),
                    browse(QStringLiteral("base"), T("Zephyr base:"), QString(), T("Could not detect base path"), 1),
                    browse(QStringLiteral("board"), T("Board:"), QString(), T("No board selected"), 1) },
                  true);
    // 262–271. TODO(capture): language version items; JSHint page beyond its first viewport.
    const QString js = k_lf + T("JavaScript");
    register_page(d, js, QStringLiteral("ide/javascript"),
                  { trailing(combo(QStringLiteral("version"), T("JavaScript language version"), { T("ECMAScript 6+") },
                                   T("ECMAScript 6+")),
                             T("ECMAScript 2015+, some proposals and JSX")),
                    link(T("Configure code completion settings")) },
                  true);
    const QString cq = js + QStringLiteral("|") + T("Code Quality Tools");
    register_group(d, cq, QString());
    register_page(d, cq + QStringLiteral("|") + T("ESLint"), QStringLiteral("ide/eslint"),
                  { radios(QStringLiteral("mode"), QString(),
                           { T("Disable ESLint"), T("Automatic ESLint configuration"), T("Manual ESLint configuration") },
                           0),
                    disabled(field(QStringLiteral("files"), T("Run for files:"), QString(),
                                   QStringLiteral("**/*.{js,ts,jsx,tsx,cjs,cts,mjs,mts,html,vue}"), 0,
                                   T("Use a glob pattern, for example, **/*.{js,ts}"))),
                    check_with(QStringLiteral("fix_on_save"), T("Run eslint --fix on save"), false,
                               a(T("All actions on save...")), 0, true) },
                  true);
    register_page(d, cq + QStringLiteral("|") + T("JSHint"), QStringLiteral("ide/jshint"),
                  { check(QStringLiteral("enable"), T("Enable"), false),
                    disabled(combo(QStringLiteral("package"), T("JSHint package:"), {}, QString(), 1)),
                    check(QStringLiteral("config_files"), T("Use config files"), false, 1, {}, true),
                    text(T("Enforcing options"), 1, false),
                    disabled(checkable(list({},
                                            { QStringLiteral("Warn about using bitwise operators  bitwise"),
                                              QStringLiteral("!Warn about variable naming  camelcase"),
                                              QStringLiteral("Warn when blocks omit {}  curly"),
                                              QStringLiteral("!Warn when code doesn't follow the most strict configuration  enforceall"),
                                              QStringLiteral("Warn about unsafe comparisons  eqeqeq"),
                                              QStringLiteral("!Warn about incompatibilities with the ES3 specification  es3"),
                                              QStringLiteral("!Warn about incompatibilities with the ES5 specification  es5"),
                                              QStringLiteral("Warn about unsafe for..in  forin"),
                                              QStringLiteral("!Warn about overwriting prototypes of native objects  freeze"),
                                              QStringLiteral("!Warn about the use of immediate function invocations without wrapping them in parentheses  immed"),
                                              QStringLiteral("!Warn about the use of a uncapitalized constructor  newcap"),
                                              QStringLiteral("Warn about arguments.caller and .callee  noarg"),
                                              QStringLiteral("!Warn about the use of the comma operator  nocomma"),
                                              QStringLiteral("Warn about empty blocks  noempty"),
                                              QStringLiteral("!Warn about \"non-breaking whitespace\" characters  nonbsp"),
                                              QStringLiteral("Warn about new usage for side effects  nonew"),
                                              QStringLiteral("Warn when variable is undefined  undef"),
                                              QStringLiteral("!Warn about the use of VariableStatements  varstmt") },
                                            QString(), 380, 1))) },
                  true);
    register_page(d, js + QStringLiteral("|") + T("Libraries"), QStringLiteral("ide/js_libraries"),
                  { text(T("Libraries:"), 0, false),
                    checkable(table({}, { T("Enabled"), T("Name"), T("Type") },
                                    { { QString(), QStringLiteral("HTML"), T("Predefined") },
                                      { QStringLiteral("!"), T("HTTP Pre-Request and Response Handler"), T("Predefined") } },
                                    {}, 140)),
                    button(T("Add...")), button(T("Edit..."), 0, true), button(T("Remove"), 0, true),
                    button(T("Download...")), button(T("Manage Scopes...")) },
                  true);
    register_page(d, js + QStringLiteral("|") + T("Prettier"), QStringLiteral("ide/prettier"),
                  { radios(QStringLiteral("mode"), QString(),
                           { T("Disable Prettier"), T("Automatic Prettier configuration"),
                             T("Manual Prettier configuration") },
                           0),
                    disabled(field(QStringLiteral("files"), T("Run for files:"), QString(),
                                   QStringLiteral("**/*.{js,ts,jsx,tsx,cjs,cts,mjs,mts,json,vue,astro}"), 0,
                                   T("Use a glob pattern, for example, **/*.{js,ts}"))),
                    check(QStringLiteral("on_save"), T("Run on save"), false, 0, {}, true),
                    check(QStringLiteral("on_paste"), T("Run on paste"), true, 0, {}, true),
                    check(QStringLiteral("prefer"), T("Prefer Prettier configuration to IDE code style"), true, 0, {}, true) },
                  true);
    register_page(d, js + QStringLiteral("|") + T("Storybook"), QStringLiteral("ide/storybook"),
                  { button(T("Reset Dismissed Suggestions"), 0, true),
                    text(T("Offer the Storybook Connect plugin again for this project.")) },
                  true);
    register_page(d, js + QStringLiteral("|") + T("Styled Components"), QStringLiteral("ide/styled_components"),
                  { text(T("Additional template tag prefixes:"), 0, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove") }, {}, T("Nothing to show"), 110) },
                  true);
    for (const char* bundler : { "Vite", "Webpack" })
    {
        register_page(d, js + QStringLiteral("|") + T(bundler),
                      QStringLiteral("ide/") + QString::fromLatin1(bundler).toLower(),
                      { radios(QStringLiteral("detect"),
                               T("Detect %1 configuration files for module resolution:").replace(QStringLiteral("%1"),
                                                                                                QString::fromLatin1(bundler)),
                               { T("Disabled"), T("Automatically"), T("Manually") }, 1) },
                      true);
    }
    // 272
    {
        const QString npm = detected(QStringLiteral("npm"));
        const QString node = detected(QStringLiteral("node"));
        register_page(d, k_lf + T("JavaScript Runtime"), QStringLiteral("ide/js_runtime"),
                      { with_help(combo(QStringLiteral("preferred"), T("Preferred runtime:"),
                                        { T("Node.js  Auto-detected") }, T("Node.js  Auto-detected"))),
                        combo(QStringLiteral("package_manager"), T("Package manager:"),
                              { npm.isEmpty() ? QStringLiteral("npm") : QStringLiteral("npm  ") + npm },
                              npm.isEmpty() ? QStringLiteral("npm") : QStringLiteral("npm  ") + npm),
                        section(QStringLiteral("Node.js")),
                        combo(QStringLiteral("node"), T("Node runtime:"),
                              { node.isEmpty() ? QStringLiteral("node") : QStringLiteral("node  ") + node },
                              node.isEmpty() ? QStringLiteral("node") : QStringLiteral("node  ") + node, 1),
                        check(QStringLiteral("assistance"), T("Coding assistance for Node.js"), false, 1) },
                      true);
    }
    // 273. TODO(capture): contents of the collapsed "Custom CSS" and "Pandoc Settings" sections.
    register_page(d, k_lf + T("Markdown"), QStringLiteral("ide/markdown"),
                  { combo(QStringLiteral("layout"), T("Preview layout:"), { T("Split vertically") }, T("Split vertically")),
                    combo(QStringLiteral("font_size"), T("Preview font size:"), {}, QStringLiteral("13")),
                    check(QStringLiteral("sync_scroll"), T("Sync scroll in the editor and preview"), true),
                    check(QStringLiteral("align_tables"), T("Align table cells visually"), true, 0,
                          T("Aligns column separators regardless of character width")),
                    check(QStringLiteral("inject"), T("Inject languages in code fences"), true),
                    check(QStringLiteral("fence_errors"), T("Show errors in code fences"), false),
                    check(QStringLiteral("strip"), T("Strip trailing spaces in Markdown files on save"), false),
                    check(QStringLiteral("group"),
                          T("Group documents with the same name, but different extensions (.md, .html, .docx, .pdf)"),
                          false),
                    check(QStringLiteral("commands"), T("Detect commands that can be run right from Markdown files"), true),
                    combo(QStringLiteral("run_from"), T("Run commands from:"), { QString() }, QString()),
                    text(T("Markdown Extensions:"), 0, false),
                    check_with(QStringLiteral("plantuml"), T("PlantUML"), false, a(T("Install")), 1, true),
                    collapsible(T("Custom CSS")), collapsible(T("Pandoc Settings")), section(QString()),
                    text(T("Configure in-editor assistance in ") + a(T("Smart Keys Settings"))) },
                  false);
    register_page(d, k_lf + T("Mermaid"), QStringLiteral("ide/mermaid"),
                  { combo(QStringLiteral("theme"), T("Theme:"), { T("Follow IDE") }, T("Follow IDE")) }, false);
    register_page(d, k_lf + T("PlatformIO"), QStringLiteral("ide/platformio"),
                  { text(T("PlatformIO Executable Installation Path"), 0, false),
                    browse(QStringLiteral("path"), QString(), QString(), T("Not detected")),
                    link(T("Installation guide")) },
                  false);
    // 276–283
    const QString py = k_lf + T("Python");
    register_group(d, py,
                   T("Configure key Python development settings to customize your coding, debugging, data "
                     "visualization, and documentation workflows."));
    register_page(d, py + QStringLiteral("|") + T("Type Engine"), QStringLiteral("ide/python_type_engine"),
                  { text(T("You can configure PyCharm type engine only for a single-module project now.")),
                    link(T("Use Pyrefly as an LSP tool instead")) },
                  true);
    const QString pyt = py + QStringLiteral("|") + T("Tools");
    register_group(d, pyt, T("Configure external Python tool settings."));
    register_page(d, pyt + QStringLiteral("|") + T("Integrated Tools"), QStringLiteral("ide/python_integrated"),
                  { section(T("Packaging")),
                    browse(QStringLiteral("requirements"), T("Package requirements file for SDK:"), QString(), QString(), 1),
                    section(T("Testing")),
                    combo(QStringLiteral("runner"), T("Default test runner:"), { T("Autodetect") }, T("Autodetect"), 1),
                    section(T("Docstrings")),
                    combo(QStringLiteral("docstring"), T("Docstring format:"), { T("reStructuredText") },
                          T("reStructuredText"), 1),
                    check(QStringLiteral("analyze"), T("Analyze Python code in docstrings"), true, 1),
                    check(QStringLiteral("inspections"), T("Run inspections in Python code blocks"), false, 2),
                    check(QStringLiteral("stdlib_docs"), T("Render external documentation for stdlib"), false, 1),
                    section(T("reStructuredText")),
                    browse(QStringLiteral("sphinx"), T("Sphinx working directory:"), QString(), QString(), 1),
                    check(QStringLiteral("txt_rst"), T("Treat *.txt files as reStructuredText"), false, 1) },
                  true);
    {
        QList<QStringList> tools;
        for (const char* name : { "Basedpyright", "Black", "Pyrefly", "Pyright", "Ruff", "ty", "Zuban" })
        {
            tools << QStringList { QString::fromLatin1(name), QStringLiteral("Env → Path → uvx") };
        }
        register_page(d, pyt + QStringLiteral("|") + T("External Tools"), QStringLiteral("ide/python_external_tools"),
                      { text(T("Enable and configure tools, choose a lookup method, and optionally override the path. "
                               "The tool can be detected from the environment and path, or you can run it manually "
                               "without installation via the 'uvx <tool>' command. ") +
                                 a(T("All actions on save...")),
                             0, false),
                        table({}, { T("Tool"), T("Lookup") }, tools, {}, 200) },
                      true);
    }
    {
        QList<QStringList> managers;
        for (const char* name : { "Conda", "Hatch", "Pipenv", "Poetry" })
        {
            managers << QStringList { QString::fromLatin1(name), T("Not found in $PATH   Install") };
        }
        const QString uv = detected(QStringLiteral("uv"));
        managers << QStringList { QStringLiteral("uv"), uv.isEmpty() ? T("Not found in $PATH   Install") : uv };
        register_page(d, pyt + QStringLiteral("|") + T("Package Managers"), QStringLiteral("ide/python_package_managers"),
                      { text(T("Python package and environment managers detected on your machine. Install a missing "
                               "one, upgrade it, or browse to a custom executable. The chosen path is used everywhere "
                               "the IDE runs the manager."),
                             0, false),
                        table({}, { T("Tool"), T("Path") }, managers, {}, 170) },
                      true);
    }
    register_page(
        d, py + QStringLiteral("|") + T("External Documentation"), QStringLiteral("ide/python_external_docs"),
        { text(T("Configure URLs for Python external documentation to enable quick access to relevant resources."), 0,
               false),
          table({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit") }, { QString(), QString() },
                { { QStringLiteral("matplotlib"),
                    QStringLiteral("http://matplotlib.org/api/{module.basename}_api.html#{element.qname}") },
                  { QStringLiteral("wx"),
                    QStringLiteral("http://www.wxpython.org/docs/api/{module.name}.{class.name}-class.html#{function.name}") },
                  { QStringLiteral("gtk"),
                    QStringLiteral("http://library.gnome.org/devel/pygtk/stable/class-gtk{class.name.lower}.html#method-gtk{class.name.lower}--{function.name}") },
                  { QStringLiteral("pyramid"),
                    QStringLiteral("http://docs.pylonsproject.org/projects/pyramid/en/latest/api/{module.basename}.html#{element.qname}") },
                  { QStringLiteral("pandas"),
                    QStringLiteral("https://pandas.pydata.org/pandas-docs/stable/generated/{element.qname}.html") },
                  { QStringLiteral("PySide"),
                    QStringLiteral("http://pyside.github.io/docs/pyside/{module.name.slashes}/{class.name}.html#{module.name}.{element.qname}") },
                  { QStringLiteral("PyQt5"),
                    QStringLiteral("http://doc.qt.io/qt-5/{class.name.lower}.html#{functionToProperty.name}{functionIsProperty?-prop}") },
                  { QStringLiteral("kivy"), QStringLiteral("http://kivy.org/docs/api-{module.name}.html") },
                  { QStringLiteral("PyQt4"),
                    QStringLiteral("http://pyqt.sourceforge.net/Docs/PyQt4/{class.name.lower}.html#{function.name}") },
                  { QStringLiteral("flask"), QStringLiteral("http://flask.pocoo.org/docs/latest/api/#{element.qname}") } },
                {}, 420) },
        false);
    register_page(d, py + QStringLiteral("|") + T("Package Repositories"), QStringLiteral("ide/python_repositories"),
                  { split({ QStringLiteral("add"), QStringLiteral("remove") }, { QStringLiteral("PyPI") },
                          { check(QStringLiteral("pypi_enabled"), T("Enable repository"), true),
                            disabled(field(QStringLiteral("pypi_name"), T("Name:"), QString(), QStringLiteral("PyPI"))),
                            disabled(field(QStringLiteral("pypi_url"), T("Repository URL:"), QString(),
                                           QStringLiteral("https://pypi.org/simple/"))),
                            disabled(radios(QStringLiteral("pypi_auth"), T("Authorization:"),
                                            { T("None"), T("Basic HTTP") }, 0)) },
                          230) },
                  true);
    // 284–288
    const QString schemas = k_lf + T("Schemas and DTDs");
    register_page(d, schemas, QStringLiteral("ide/schemas"),
                  { text(T("External schemas and DTDs:"), 0, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit") }, {},
                         T("No external resources"), 330),
                    text(T("Ignored schemas and DTDs:"), 0, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit") },
                         { QStringLiteral("http://exslt.org/common"), QStringLiteral("http://exslt.org/dates-and-times"),
                           QStringLiteral("http://exslt.org/dynamic"), QStringLiteral("http://exslt.org/math"),
                           QStringLiteral("http://exslt.org/sets"), QStringLiteral("http://exslt.org/strings"),
                           QStringLiteral("http://relaxng.org/ns/compatibility/annotations/1.0"),
                           QStringLiteral("urn:idea:xslt-plugin#extensions") },
                         QString(), 300) },
                  true);
    register_page(d, schemas + QStringLiteral("|") + T("Default XML Schemas"), QStringLiteral("ide/xml_schemas"),
                  { radios(QStringLiteral("html"), T("Default HTML language level:"),
                           { T("HTML 4 (\"http://www.w3.org/TR/html4/loose.dtd\")"), T("HTML 5"), T("Other doctype:") }, 1),
                    radios(QStringLiteral("xsd"), T("XML Schema version:"), { T("XML Schema 1.0"), T("XML Schema 1.1") }, 0) },
                  true);
    // TODO(capture): toolbar of the JSON Schema Mappings list.
    register_page(d, schemas + QStringLiteral("|") + T("JSON Schema Mappings"), QStringLiteral("ide/json_mappings"),
                  { master({ QStringLiteral("add"), QStringLiteral("remove") }, T("Nothing to show"),
                           T("Please add a JSON Schema file and configure its usage")) },
                  true);
    register_page(d, schemas + QStringLiteral("|") + T("Remote JSON Schemas"), QStringLiteral("ide/json_remote"),
                  { check(QStringLiteral("allow"), T("Allow downloading JSON Schemas from remote sources"), true),
                    check(QStringLiteral("schemastore"), T("Use schemastore.org JSON Schema catalog"), true, 1,
                          T("Schemas will be downloaded and assigned using the SchemaStore API ↗")),
                    check(QStringLiteral("auto_apply"), T("Automatically apply schemas for known file names"), true, 1,
                          T("Popular schemas would be applied automatically for matching file names")),
                    check(QStringLiteral("latest"), T("Always download the most recent version of schemas"), false, 1,
                          T("Schemas will always be downloaded from the SchemaStore, even if some of them are bundled "
                            "with the IDE")) },
                  true);
    register_page(d, schemas + QStringLiteral("|") + T("XML Catalog"), QStringLiteral("ide/xml_catalog"),
                  { browse(QStringLiteral("file"), T("Catalog property file:"), QString()) }, true);
    // 289–294. TODO(capture): the explanation text under the SQL / CSS mapping tables is cut off in the captures;
    // dialect combo items, Stylelint "Run for files" placeholder and the Tailwind configuration JSON are not readable.
    register_page(d, k_lf + T("SQL Dialects"), QStringLiteral("ide/sql_dialects"),
                  { combo(QStringLiteral("global"), T("Global SQL Dialect:"), { QString() }, QString()),
                    combo(QStringLiteral("project"), T("Project SQL Dialect:"), { QString() }, QString()),
                    table({ QStringLiteral("add"), QStringLiteral("remove") }, { T("Path"), T("SQL Dialect") }, {},
                          T("New Mapping  Alt+Insert"), 300) },
                  false);
    register_page(d, k_lf + T("SQL Resolution Scopes"), QStringLiteral("ide/sql_scopes"),
                  { combo(QStringLiteral("project"), T("Project mapping:"), { QString() }, QString()),
                    table({ QStringLiteral("add"), QStringLiteral("remove") }, { T("Path"), T("Resolution Scope") }, {},
                          T("New Mapping  Alt+Insert"), 300) },
                  false);
    const QString css = k_lf + T("Style Sheets");
    register_group(d, css, QString());
    register_page(d, css + QStringLiteral("|") + T("Dialects"), QStringLiteral("ide/css_dialects"),
                  { combo(QStringLiteral("project"), T("Project CSS Dialect:"), { QString() }, QString()),
                    table({ QStringLiteral("add"), QStringLiteral("remove") }, { T("Path"), T("CSS Dialect") }, {},
                          T("New Mapping  Alt+Insert"), 300) },
                  false);
    register_page(d, css + QStringLiteral("|") + T("Stylelint"), QStringLiteral("ide/stylelint"),
                  { check(QStringLiteral("enable"), T("Enable"), false),
                    disabled(combo(QStringLiteral("package"), T("Stylelint package:"), {}, QString(), 1)),
                    disabled(combo(QStringLiteral("config"), T("Configuration file:"), { T("Auto-detect") },
                                   T("Auto-detect"), 1)),
                    disabled(field(QStringLiteral("files"), T("Run for files:"), QString(), QString(), 1,
                                   T("Use a glob pattern, for example, **/*.{css,html}"))),
                    check(QStringLiteral("fix_on_save"), T("Run stylelint --fix on save"), false, 1, {}, true) },
                  false);
    register_page(d, css + QStringLiteral("|") + T("Tailwind CSS"), QStringLiteral("ide/tailwind"),
                  { trailing(combo(QStringLiteral("server"), T("Language Server:"),
                                   { QStringLiteral("@tailwindcss/language-server (Default)") },
                                   QStringLiteral("@tailwindcss/language-server (Default)")),
                             QStringLiteral("0.16.0")),
                    trailing(text(T("Configuration:"), 0, false), QString()), link(T("See available options ↗")),
                    editor(QStringLiteral("config"), QString(), 420) },
                  false);
    // 295–298
    const QString ts = k_lf + T("TypeScript");
    {
        const QString node = detected(QStringLiteral("node"));
        register_page(d, ts, QStringLiteral("ide/typescript"),
                      { combo(QStringLiteral("node"), T("Node runtime:"),
                              { node.isEmpty() ? T("Project node") : T("Project  node (%1)").arg(node) },
                              node.isEmpty() ? T("Project node") : T("Project  node (%1)").arg(node)),
                        combo(QStringLiteral("typescript"), T("TypeScript:"), { T("Bundled") }, T("Bundled")),
                        check(QStringLiteral("service"), T("TypeScript language service"), true),
                        check(QStringLiteral("project_errors"), T("Show project errors"), true, 1),
                        check(QStringLiteral("suggestions"), T("Show suggestions"), true, 1),
                        check(QStringLiteral("type_engine"), T("Enable service-powered type engine"), true, 1),
                        check(QStringLiteral("recompile"), T("Recompile on changes"), false, 1),
                        field(QStringLiteral("options"), T("Options:"), QString(), QString(), 1),
                        section(T("Language Services Memory")),
                        radios(QStringLiteral("memory"), QString(),
                               { T("Automatically increase memory, if available"), T("Set memory limit:") }, 1, 1,
                               { T("When more memory is required, 1024 MB will be added and LS will restart. Max limit "
                                   "is 7949 MB"),
                                 QString() }),
                        field(QStringLiteral("memory_limit"), T("Memory limit (MB):"), QStringLiteral("3072"), QString(), 2),
                        link(T("Add 1024 MB"), 2),
                        text(T("The setting applies to all TS language services running on <b>node</b>. ") +
                                 a(T("Learn more about LS memory and troubleshooting. ↗")),
                             1, false) },
                      true);
    }
    register_page(d, ts + QStringLiteral("|") + T("Angular"), QStringLiteral("ide/angular"),
                  { section(T("WebStorm Angular TypeScript Plugin")),
                    radios(QStringLiteral("plugin"), QString(), { T("Disabled"), T("Auto") }, 1, 1,
                           { T("Select this option to turn language service off. Only the internal IDE inspections "
                               "will be used."),
                             T("Select this option to enable WebStorm custom Angular TypeScript Plugin when possible. "
                               "WebStorm will use TypeScript language server inspections to analyze template "
                               "expressions. If \"Enable service-powered type engine\" options is enabled, the type "
                               "evaluation will also happen within TypeScript Language Service.") }),
                    section(QString()),
                    check(QStringLiteral("type_engine"), T("Enable service-powered type engine"), true, 1) },
                  true);
    register_page(d, ts + QStringLiteral("|") + T("TSLint"), QStringLiteral("ide/tslint"),
                  { radios(QStringLiteral("mode"), QString(),
                           { T("Disable TSLint"), T("Automatic TSLint configuration"), T("Manual TSLint configuration") },
                           0) },
                  true);
    register_page(d, ts + QStringLiteral("|") + T("Vue"), QStringLiteral("ide/vue"),
                  { section(T("Vue Service")),
                    radios(QStringLiteral("service"), QString(), { T("Disabled"), T("Auto") }, 1, 1,
                           { T("Select this option to turn both the Vue language service and the Vue TypeScript plugin "
                               "off.Only the internal IDE inspections will be used."),
                             T("Select this option to use the Vue TypeScript plugin in Vue projects. The latest bundled "
                               "version will be used in Vue 3 projects while version 3.0.x will be used in Vue 2 "
                               "projects. The internal IDE inspections still will be used.") }),
                    section(QString()),
                    check(QStringLiteral("type_engine"), T("Enable service-powered type engine"), true, 1) },
                  true);
    // 299 / 300. TODO(capture): the project file tree on the left of XSLT File Associations.
    register_page(d, k_lf + T("XSLT"), QStringLiteral("ide/xslt"),
                  { check(QStringLiteral("show_associated"), T("Show associated files in project view"), true) }, false);
    register_page(d, k_lf + T("XSLT File Associations"), QStringLiteral("ide/xslt_associations"),
                  { text(T("Project XSLT Files:"), 0, false), text(T("Associated Files:"), 0, false),
                    list({ QStringLiteral("add"), QStringLiteral("remove") }, {}, T("No associated files"), 420) },
                  true);
}

// =============================================================================================================
// Tools

void tools_before_external(c_settings_dialog* d)
{
    // 322. TODO(capture): the CSV format editor (quotation table, preview grid) is not legible in the capture; only
    // the clearly readable controls are transcribed.
    register_page(d, k_tools + T("CSV Formats"), QStringLiteral("ide/csv"),
                  { list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("copy") },
                         { QStringLiteral("CSV"), QStringLiteral("TSV"), T("Pipe-separated"), T("Semicolon-separated") },
                         QString(), 120),
                    combo(QStringLiteral("value_sep"), T("Value separator:"), { T("Comma") }, T("Comma")),
                    combo(QStringLiteral("row_sep"), T("Row separator:"), { T("Newline") }, T("Newline")),
                    combo(QStringLiteral("null"), T("Null value text:"), { T("Empty string") }, T("Empty string")),
                    check(QStringLiteral("row_prefix"), T("Add row prefix/suffix"), false),
                    text(T("Quotation:"), 0, false),
                    combo(QStringLiteral("quote"), T("Quote values:"), { T("When needed") }, T("When needed")),
                    check(QStringLiteral("trim"), T("Trim whitespaces"), false),
                    check(QStringLiteral("first_row"), T("First row is header"), false),
                    check(QStringLiteral("first_column"), T("First column is header"), false) },
                  false);
    // 323–332. TODO(capture): two-column layouts and the Data Editor and Viewer sub-sections are only partly legible.
    const QString db = k_tools + T("Database");
    register_group(d, db,
                   T("Specify query files behavior, configure data views, and extraction options. Add custom parameter "
                     "patterns in SQL queries and specify SQL dialects mapping for files."));
    const QString qe = db + QStringLiteral("|") + T("Query Execution");
    register_page(d, qe, QStringLiteral("ide/db_query"),
                  { list({ QStringLiteral("add"), QStringLiteral("remove") },
                         { T("Execute  Ctrl+Enter"), T("Execute (2)"), T("Execute (3)") }, QString(), 110),
                    value(T("Shortcut:"), QStringLiteral("Ctrl+Enter")),
                    combo(QStringLiteral("inside"), T("When caret inside statement execute:"), { T("Ask what to execute") },
                          T("Ask what to execute")),
                    combo(QStringLiteral("outside"), T("When caret outside statement execute:"), { T("Nothing") },
                          T("Nothing")),
                    combo(QStringLiteral("selection"), T("For selection execute:"), { T("Exactly as separate statements") },
                          T("Exactly as separate statements")),
                    check(QStringLiteral("new_tab"), T("Open results in new tab"), false),
                    combo(QStringLiteral("split"), T("Split a script for execution in Generic and ANSI SQL dialects:"),
                          { T("Into valid ANSI SQL statements or by separator") },
                          T("Into valid ANSI SQL statements or by separator")),
                    check(QStringLiteral("review_params"), T("Review parameters before execution"), false),
                    check(QStringLiteral("show_time"), T("Show query execution time in the editor after query completion"),
                          false),
                    check(QStringLiteral("unsafe"), T("Show warning before running potentially unsafe queries"), false) },
                  false);
    register_page(d, qe + QStringLiteral("|") + T("Output and Results"), QStringLiteral("ide/db_output"),
                  { section(T("Output")), check(QStringLiteral("timestamp"), T("Show timestamp for query output"), false, 1),
                    check_with(QStringLiteral("dbms_output"), T("Enable DBMS_OUTPUT"), false,
                               T("Applicable for Oracle and IBM Db2 only"), 1),
                    section(T("Results")),
                    radios(QStringLiteral("location"), T("Show results in:"),
                           { T("Editor"), T("Services tool window"), T("Database Output tool window") }, 0, 1,
                           { T("Show results inline below each query"),
                             T("Show results alongside sessions and query consoles"),
                             T("Show results in a dedicated tool window") }),
                    combo(QStringLiteral("open_window"), T("Open tool window after query execution:"), { T("All output") },
                          T("All output"), 1,
                          T("Choose when the tool window opens automatically after you run a query")),
                    check(QStringLiteral("focus"), T("Move focus to the tool window in window mode"), false, 1),
                    check(QStringLiteral("activate_pane"), T("Activate the output pane only for the selected file"), false, 1),
                    combo(QStringLiteral("title_marker"), T("Result title marker in comments:"), { T("Comment beginning") },
                          T("Comment beginning"), 1,
                          T("Text after this prefix in a comment above the query becomes the result tab title")),
                    section(T("Sessions")),
                    check(QStringLiteral("services_tab"), T("Open a new Services tab for each session"), false, 1),
                    check(QStringLiteral("internal"), T("Show internal sessions in the Services tool window"), false, 1) },
                  false);
    register_page(d, qe + QStringLiteral("|") + T("User Parameters"), QStringLiteral("ide/db_parameters"),
                  { check(QStringLiteral("consoles"), T("Enable in query consoles and SQL files"), true),
                    check(QStringLiteral("literals"), T("Enable in string literals with SQL injection"), true),
                    check(QStringLiteral("inside"), T("Substitute inside SQL strings"), false),
                    text(T("Parameter patterns:"), 0, false),
                    table({ QStringLiteral("add"), QStringLiteral("remove") }, { T("Pattern"), T("Scope"), T("Languages") },
                          { { QStringLiteral("#name#"), T("everywhere"), QStringLiteral("XML") },
                            { QStringLiteral("$a.b.c$?"), T("everywhere"), T("All excl. SQL") },
                            { QStringLiteral("#a.b.c#?"), T("everywhere"), T("All excl. SQL") },
                            { QStringLiteral("%(name)s"), T("everywhere"), QStringLiteral("Python") },
                            { QStringLiteral("%name"), T("everywhere"), QStringLiteral("JAVA, PHP, Python") },
                            { QString(), T("everywhere"), QStringLiteral("PostgreSQL") },
                            { QStringLiteral("${name}"), T("everywhere"), QString() },
                            { QStringLiteral("$(name)"), T("everywhere"), QString() } },
                          {}, 260) },
                  false);
    register_page(d, db + QStringLiteral("|") + T("Data Editor and Viewer"), QStringLiteral("ide/db_data_editor"),
                  { section(T("Limitations")),
                    check(QStringLiteral("limit_page"), T("Limit page size to:"), true, 1),
                    field(QStringLiteral("page_size"), T("Page size:"), QStringLiteral("500"), QString(), 2),
                    field(QStringLiteral("prefetch"), T("Result set prefetch size:"), QStringLiteral("100"), QString(), 1),
                    field(QStringLiteral("filter_history"), T("Filter history size:"), QStringLiteral("10"), QString(), 1),
                    field(QStringLiteral("max_bytes"), T("Maximum number of bytes loaded per value:"),
                          QStringLiteral("204800"), QString(), 1),
                    section(T("Controls Customization")),
                    check(QStringLiteral("paging"), T("Enable paging in in-editor results by default"), false, 1),
                    combo(QStringLiteral("pagination"), T("Position of the grid pagination control:"),
                          { T("Grid bottom (floating)") }, T("Grid bottom (floating)"), 1),
                    check(QStringLiteral("quick_actions"), T("Show the quick actions popup toolbar for cells"), false, 1),
                    section(T("Data Presentation")),
                    combo(QStringLiteral("transpose"), T("Automatically transpose tables:"), { T("Never") }, T("Never"), 1),
                    check(QStringLiteral("local_filter"), T("Enable local filter by default"), false, 1),
                    check(QStringLiteral("immediate_completion"), T("Enable immediate completion in grid text cells"), false,
                          1),
                    check(QStringLiteral("geometry_hex"), T("Show geometry values as hex strings"), false, 1),
                    check(QStringLiteral("array_text"), T("Edit array values as text"), false, 1),
                    section(T("Data Sorting")),
                    check(QStringLiteral("order_by"), T("Sort via ORDER BY"), false, 1),
                    radios(QStringLiteral("pk_sort"), T("Sort tables by numeric primary key:"),
                           { T("Ascending"), T("Descending") }, 0, 1),
                    section(T("Data Modification")),
                    check(QStringLiteral("submit_immediately"), T("Submit changes immediately"), false, 1),
                    check(QStringLiteral("join_editing"), T("Enable editing for queries with JOIN clauses"), false, 1),
                    check(QStringLiteral("dml_preview"),
                          T("Show DML preview before submitting changes for queries with JOIN clauses"), false, 1),
                    section(T("URL Click Settings")), text(T("Allow opening:"), 1, false),
                    check(QStringLiteral("https"), T("Secure links (HTTPS)"), false, 2),
                    check(QStringLiteral("http"), T("Standard links (HTTP)"), false, 2),
                    check(QStringLiteral("local_links"), T("Local file links"), false, 2) },
                  false);
    register_page(d, db + QStringLiteral("|") + T("Database Explorer"), QStringLiteral("ide/db_explorer"),
                  { section(T("Filter")), check(QStringLiteral("remember_filter"), T("Remember whether the filter is ON"), false, 1),
                    section(T("Colors")),
                    check(QStringLiteral("colors"), T("Show database colors"), true, 1,
                          T("Select where to show colors assigned to data sources and database objects")),
                    check(QStringLiteral("color_tool_window"), T("Database tool window"), true, 2),
                    check(QStringLiteral("color_tabs"), T("Editor tab headers"), true, 2),
                    check(QStringLiteral("color_backgrounds"), T("Editor backgrounds"), true, 2),
                    check(QStringLiteral("color_toolbars"), T("Editor toolbars"), true, 2) },
                  false);
    {
        const QStringList ask = { T("Ask every time") };
        register_page(d, db + QStringLiteral("|") + T("AI Tools"), QStringLiteral("ide/db_ai"),
                      { section(T("Permissions")),
                        text(T("Controls whether AI tools can read or modify data and schema in all databases without "
                               "confirmation"),
                             1),
                        combo(QStringLiteral("read_schema"), T("Read database schemas"), ask, ask.first(), 1,
                              T("Improves query generation quality. Note: this also results in higher quota consumption.")),
                        combo(QStringLiteral("introspect"), T("Introspect unselected database schemas"), ask, ask.first(), 1,
                              T("Allows AI tools to load metadata for schemas that are not currently selected")),
                        combo(QStringLiteral("modify_schema"), T("Modify database schemas"), ask, ask.first(), 1,
                              T("For example, by running CREATE, ALTER, or DROP statements")),
                        combo(QStringLiteral("read_data"), T("Read database data"), ask, ask.first(), 1,
                              T("For example, by running SELECT queries")),
                        combo(QStringLiteral("modify_data"), T("Modify database data"), ask, ask.first(), 1,
                              T("For example, by running INSERT, UPDATE, or DELETE statements or calling routines")) },
                      false);
    }
    register_page(d, db + QStringLiteral("|") + T("Query Files and Consoles"), QStringLiteral("ide/db_files"),
                  { section(T("Query Files Presentation")),
                    check(QStringLiteral("ds_name"), T("Show data source name in file tree"), false, 1),
                    check(QStringLiteral("search_path_color"), T("Use attached search path color in file tree"), false, 1),
                    check(QStringLiteral("ds_icon"), T("Use attached data source icon for query files"), false, 1),
                    section(T("Query Consoles")),
                    trailing(field(QStringLiteral("console_name"), T("Default file name:"), QStringLiteral("console"),
                                   QString(), 1),
                             QString()),
                    link(T("Reset"), 1), section(T("Editor Tab Display Names")),
                    text(T("Customize how query console names are displayed in editor tab headers"), 1),
                    field(QStringLiteral("template"), T("Template:"), QStringLiteral("$NAME$ [$DATASOURCE$]"), QString(), 1,
                          QStringLiteral("$NAME$ $DATASOURCE$ $SEARCH_PATH$ $DATABASE$ $SCHEMA$")),
                    value(T("Preview:"), QStringLiteral("query.sql [PostgreSQL]"), 1),
                    check(QStringLiteral("template_files"), T("Use this template for query files"), false, 1) },
                  false);
    register_page(d, db + QStringLiteral("|") + T("Other"), QStringLiteral("ide/db_other"),
                  { section(T("Modify Object")),
                    check(QStringLiteral("confirm_cancel"), T("Confirm cancellation for dialogs that modify schema"), false, 1),
                    check(QStringLiteral("single_tab"), T("Open Modify, DDL, and Data in a single editor tab"), false, 1),
                    section(T("Refactoring")),
                    check(QStringLiteral("preview"), T("Show preview of valid script when updating source text"), false, 1),
                    section(T("DDL Mappings")),
                    check(QStringLiteral("dump_ddl"), T("Suggest dumping DDL for new mappings"), false, 1),
                    section(T("Code Generation")),
                    combo(QStringLiteral("context_templates"), T("Generate context templates:"),
                          { T("Append to existing console") }, T("Append to existing console"), 1),
                    section(T("Virtual Foreign Keys")),
                    table({ QStringLiteral("add"), QStringLiteral("remove") }, { T("Column pattern"), T("Target column pattern") },
                          {}, QString(), 120, 1),
                    section(T("SQL Resolution")),
                    combo(QStringLiteral("resolve_mode"), T("Default resolve mode for consoles:"), { T("Playground") },
                          T("Playground"), 1),
                    section(T("Editor")),
                    field(QStringLiteral("delimiter"), T("Statement delimiter:"), QString(), QString(), 1) },
                  false);
    // 333. TODO(capture): Diagrams is a two-column page whose category tree is only partly legible.
    register_page(d, k_tools + T("Diagrams"), QStringLiteral("ide/diagrams"),
                  { text(T("Select categories that will be enabled on showing the diagram"), 0, false),
                    section(T("Appearance")),
                    combo(QStringLiteral("node_style"), T("Node item style:"), { T("With types aligned") },
                          T("With types aligned"), 1),
                    field(QStringLiteral("shorten"), T("Shorten node items on length:"), QStringLiteral("60"), QString(), 1),
                    check(QStringLiteral("grid"), T("Show grid by default"), false, 1),
                    check(QStringLiteral("animations"), T("Enable animations"), false, 1),
                    check(QStringLiteral("syntax"), T("Enable node items syntax highlighting"), false, 1),
                    section(T("Layout")),
                    combo(QStringLiteral("layout"), T("Default layout:"), { T("Hierarchic Compact") },
                          T("Hierarchic Compact"), 1),
                    combo(QStringLiteral("switch_layout"), T("Layout on category switch:"), { T("With light layouter") },
                          T("With light layouter"), 1),
                    field(QStringLiteral("duration"), T("Layout animation duration:"), QStringLiteral("1500"), QString(), 1),
                    check(QStringLiteral("fit"), T("Fit content after layout"), false, 1),
                    check(QStringLiteral("relayout"), T("Do relayout when new elements were added"), false, 1) },
                  false);
    // 334 / 335
    register_page(d, k_tools + T("Diff & Merge"), QStringLiteral("ide/diff"),
                  { section(T("Diff")),
                    radios(QStringLiteral("context"), T("Context lines:"),
                           { QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("4"), QStringLiteral("8"),
                             T("Disable") },
                           2, 1),
                    check(QStringLiteral("next_file"), T("Go to the next file after reaching last change"), true, 1),
                    combo(QStringLiteral("history"), T("Include diffs in navigation history:"), { T("Until the diff is closed") },
                          T("Until the diff is closed"), 1),
                    section(T("Merge")),
                    check(QStringLiteral("auto_apply"), T("Automatically apply non-conflicting changes"), false, 1),
                    check(QStringLiteral("imports"), T("Automatically resolve conflicts in import statements"), false, 1),
                    check(QStringLiteral("gutter"), T("Highlight modified lines in gutter"), true, 1) },
                  false);
    register_page(d, k_tools + T("Diff & Merge") + QStringLiteral("|") + T("External Diff Tools"),
                  QStringLiteral("ide/external_diff"),
                  { check(QStringLiteral("enable"), T("Enable external tools"), false),
                    text(T("Configure external tools:"), 1),
                    disabled(list({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit") }, {},
                                  T("Nothing to show"), 180, 1)),
                    text(T("Configure external diff/merge tools associated with a file type:"), 1),
                    disabled(table({ QStringLiteral("add"), QStringLiteral("remove") },
                                   { T("File Type"), T("Diff Tool"), T("Merge Tool") },
                                   { { T("Default"), T("Built-in"), T("Built-in") } }, {}, 180, 1)) },
                  false);
}

void tools_before_terminal(c_settings_dialog* d)
{
    // 337 / 338
    register_page(d, k_tools + T("Features Suggester"), QStringLiteral("ide/features_suggester"),
                  { text(T("Configure suggestions for actions. It will suggest the following actions in cases where their "
                           "application can be effective."),
                         0, false),
                    check(QStringLiteral("enabled"), T("Show suggestions for the following actions:"), false),
                    check(QStringLiteral("comment"), T("Comment with line comments"), false, 1),
                    check(QStringLiteral("introduce"), T("Introduce variables"), false, 1),
                    check(QStringLiteral("paste_history"), T("Paste from history"), false, 1),
                    check(QStringLiteral("quick_evaluate"), T("Quick Evaluate"), false, 1),
                    check(QStringLiteral("surround"), T("Surround with"), false, 1),
                    check(QStringLiteral("unwrap"), T("Unwrap"), false, 1),
                    check(QStringLiteral("structure"), T("File structure"), false, 1),
                    check(QStringLiteral("completion"), T("Show the completion popup"), false, 1),
                    check(QStringLiteral("lookup"), T("Choose a lookup item and replace"), false, 1),
                    check(QStringLiteral("run_to_cursor"), T("Run to cursor"), false, 1),
                    check(QStringLiteral("edit_breakpoint"), T("Edit a breakpoint"), false, 1),
                    check(QStringLiteral("mute"), T("Mute breakpoints"), false, 1) },
                  false);
    register_page(d, k_tools + T("Features Trainer"), QStringLiteral("ide/features_trainer"),
                  { combo(QStringLiteral("language"), T("Learning main programming language"), { QStringLiteral("C/C++") },
                          QStringLiteral("C/C++")),
                    button(T("Reset Lessons Progress")),
                    check(QStringLiteral("notifications"), T("Show notifications on new lessons"), true) },
                  false);
    // 339. TODO(capture): the upper part of the page was still loading in the capture.
    register_page(d, k_tools + T("HTTP Client"), QStringLiteral("ide/http_client"),
                  { expand(QStringLiteral("methods"), T("Custom HTTP methods:"), QString(), QString(), 0,
                           T("Comma-separated list of custom HTTP methods")) },
                  true);
    register_page(d, k_tools + T("Remote SSH External Tools"), QStringLiteral("ide/remote_ssh_tools"),
                  { centered(T("No external tools configured")) }, false);
    // 341
    register_page(d, k_tools + T("Rsync"), QStringLiteral("ide/rsync"),
                  { browse(QStringLiteral("executable"), T("Rsync executable path:"), QStringLiteral("rsync")),
                    trailing(expand(QStringLiteral("options"), T("Rsync options:"), QStringLiteral("-zar"), QString(), 0,
                                    a(T("Rsync Options List")) + QStringLiteral(" ↗")),
                             QString()),
                    text(T("Restore Defaults")),
                    browse(QStringLiteral("shell"), T("Shell executable path:"), QStringLiteral("ssh"), QString(), 0,
                           T("Rsync will use this executable when connecting via SSH")),
                    button(T("Test Connection")),
                    text(T("Recommended setup is Cygwin with rsync and OpenSSH packages installed.<br>Full paths are "
                           "necessary.")) },
                  false);
    // 342 / 343 / 344
    register_page(d, k_tools + T("SSH Configurations"), QStringLiteral("ide/ssh_configurations"),
                  { master({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("copy") }, T("Nothing to show"),
                           T("Add SSH configuration")) },
                  false);
    {
        row_t connection = radios(QStringLiteral("connection"), QString(), { T("Current Vagrant"), T("SSH configuration") },
                                  1, 1);
        register_page(d, k_tools + T("SSH Terminal"), QStringLiteral("ide/ssh_terminal"),
                      { section(T("Connection settings")), connection,
                        trailing(combo(QStringLiteral("configuration"), QString(),
                                       { T("Select SSH configuration on every run") },
                                       T("Select SSH configuration on every run"), 2),
                                 a(T("Set up Configurations"))),
                        combo(QStringLiteral("encoding"), T("Default encoding:"), { QStringLiteral("UTF-8") },
                              QStringLiteral("UTF-8")) },
                      true);
    }
    register_page(d, k_tools + T("Startup Tasks"), QStringLiteral("ide/startup_tasks"),
                  { text(T("To be started on project opening:"), 0, false),
                    table({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit") },
                          { T("Run Configuration"), T("Shared") }, {}, T("Add run configurations with the + button"), 520),
                    link(T("Run tasks and tools via run configurations")) },
                  true);
}

void tools_after_terminal(c_settings_dialog* d)
{
    // 346
    register_page(d, k_tools + T("Web Browsers and Preview"), QStringLiteral("ide/browsers"),
                  { checkable(table({ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("edit"),
                                      QStringLiteral("move_up"), QStringLiteral("move_down"), QStringLiteral("copy") },
                                    { T("Name"), T("Family"), T("Path") },
                                    { { QStringLiteral("Chrome"), QStringLiteral("Chrome"), QStringLiteral("chrome") },
                                      { QStringLiteral("Firefox"), QStringLiteral("Firefox"), QStringLiteral("firefox") },
                                      { QStringLiteral("!Safari"), QStringLiteral("Safari"), QStringLiteral("safari") },
                                      { QStringLiteral("!Opera"), QStringLiteral("Chrome"), QStringLiteral("opera") },
                                      { QStringLiteral("!Internet Explorer"), QStringLiteral("Internet Explorer"),
                                        QStringLiteral("iexplore") },
                                      { QStringLiteral("Edge"), QStringLiteral("Chrome"), QStringLiteral("msedge") } },
                                    {}, 240)),
                    combo(QStringLiteral("default"), T("Default Browser:"), { T("System default") }, T("System default")),
                    section(T("Show browser popup in the editor")),
                    check(QStringLiteral("popup_html"), T("For HTML files"), true, 1),
                    check(QStringLiteral("popup_xml"), T("For XML files"), false, 1),
                    section(T("Reload behavior")),
                    combo(QStringLiteral("reload_browser"), T("Reload page in browser:"), { T("On Save") }, T("On Save"), 1),
                    combo(QStringLiteral("reload_preview"), T("Reload page in built-in preview:"), { T("On Save") },
                          T("On Save"), 1),
                    section(T("Built-in Server")),
                    with_help(spin(QStringLiteral("port"), T("Port:"), 63342, 1)),
                    check(QStringLiteral("external"), T("Can accept external connections"), false, 1, {}, true),
                    check(QStringLiteral("unsigned"), T("Allow unsigned requests"), false, 1) },
                  false);
    // 347
    register_page(d, k_tools + T("XPath Viewer"), QStringLiteral("ide/xpath"),
                  { section(T("Settings")),
                    check(QStringLiteral("scroll"), T("Scroll first hit into visible area"), true, 1),
                    check(QStringLiteral("context"), T("Use node at cursor as context node"), true, 1),
                    check(QStringLiteral("start_tag"), T("Highlight only start tag instead of whole tag content"), true, 1),
                    check(QStringLiteral("stripes"), T("Add error stripe markers for each result"), true, 1),
                    section(T("Colors")),
                    field(QStringLiteral("highlight"), T("Highlight color:"), QStringLiteral("FFD578"), QString(), 1),
                    field(QStringLiteral("context_color"), T("Context node color:"), QStringLiteral("C2FFD4"), QString(), 1) },
                  false);
}

} // namespace ts_ide::extra_pages
