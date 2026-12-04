/**
 * @file editor/reformat_options.cpp
 * @brief Implementation of the last-run reformat options.
 */
#include "editor/reformat_options.h"
#include "editor/syntax_highlighter.h"

#include <QSettings>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns the application settings.
 * @return Settings object.
 */
QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

// The reference's PropertiesComponent keys (LastRunReformatCodeOptionsProvider).
const QString k_optimize_imports = QStringLiteral("LayoutCode.optimizeImports");
const QString k_rearrange_entries = QStringLiteral("LayoutCode.rearrangeEntries");
const QString k_code_cleanup = QStringLiteral("LayoutCode.codeCleanup");
const QString k_process_changed_text = QStringLiteral("LayoutCode.processChangedText");
const QString k_do_not_keep_line_breaks = QStringLiteral("LayoutCode.doNotKeepLineBreaks");

/**
 * @brief Reads a boolean option.
 * @param key Key.
 * @return Stored value, false if unset.
 */
bool get(const QString& key)
{
    return store().value(key, false).toBool();
}

/**
 * @brief Writes a boolean option.
 * @param key   Key.
 * @param value Value.
 */
void set(const QString& key, bool value)
{
    store().setValue(key, value);
}

} // namespace

namespace last_run_reformat_options
{

bool optimize_imports()
{
    return get(k_optimize_imports);
}
void save_optimize_imports(bool value)
{
    set(k_optimize_imports, value);
}
bool rearrange_code(const QString& language)
{
    return get(k_rearrange_entries + language);
}
void save_rearrange_code(const QString& language, bool value)
{
    set(k_rearrange_entries + language, value);
}
bool last_rearrange_code()
{
    return get(k_rearrange_entries);
}
void save_last_rearrange_code(bool value)
{
    set(k_rearrange_entries, value);
}
bool code_cleanup()
{
    return get(k_code_cleanup);
}
void save_code_cleanup(bool value)
{
    set(k_code_cleanup, value);
}
bool do_not_keep_line_breaks()
{
    return get(k_do_not_keep_line_breaks);
}
void save_do_not_keep_line_breaks(bool value)
{
    set(k_do_not_keep_line_breaks, value);
}
void save_process_vcs_changed_text(bool value)
{
    set(k_process_changed_text, value);
}

e_text_range_type text_range_type()
{
    return get(k_process_changed_text) ? e_text_range_type::vcs_changed_text : e_text_range_type::whole_file;
}

layout_code_options_t last_run_options(const QString& language)
{
    layout_code_options_t options;
    options.range = text_range_type();
    options.optimize_imports = optimize_imports();
    options.rearrange_code = rearrange_code(language);
    return options;
}

} // namespace last_run_reformat_options

QString language_display_name(const QString& file_path)
{
    switch (c_syntax_highlighter::detect_language(file_path))
    {
    case e_language::cpp:
        return QStringLiteral("C/C++");
    case e_language::java:
        return QStringLiteral("Java");
    case e_language::javascript:
        return QStringLiteral("JavaScript");
    case e_language::python:
        return QStringLiteral("Python");
    case e_language::go:
        return QStringLiteral("Go");
    case e_language::rust:
        return QStringLiteral("Rust");
    case e_language::csharp:
        return QStringLiteral("C#");
    case e_language::shell:
        return QStringLiteral("Shell Script");
    case e_language::cmake:
        return QStringLiteral("CMake");
    case e_language::json:
        return QStringLiteral("JSON");
    case e_language::markdown:
        return QStringLiteral("Markdown");
    case e_language::xml:
        return QStringLiteral("XML");
    case e_language::yaml:
        return QStringLiteral("YAML");
    case e_language::makefile:
        return QStringLiteral("Makefile");
    default:
        return QStringLiteral("Plain text");
    }
}

} // namespace ts_ide
