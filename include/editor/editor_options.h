/**
 * @file editor/editor_options.h
 * @brief Editor options edited in Settings › Editor (fonts, caret, whitespace, soft wraps, tabs, code style,
 *        file templates) and their persistence.
 */
#pragma once

#include <QFont>
#include <QMap>
#include <QString>
#include <QStringList>

namespace ts_ide
{

/**
 * @brief All values of the Editor settings group that the editor itself honours (others are stored only).
 */
struct editor_options_t
{
    // Font
    QString font_family = QStringLiteral("JetBrains Mono"); ///< Editor font family.
    double font_size = 13.0;                               ///< Size in points as shown by TS IDE (px here).
    double line_height = 1.2;                              ///< Line height factor.
    bool ligatures = false;                                ///< Enable ligatures.

    // General
    bool ctrl_wheel_zoom = false;                         ///< Change font size with Ctrl+Mouse Wheel.
    bool soft_wrap = true;                                ///< Soft-wrap files matching soft_wrap_patterns.
    QString soft_wrap_patterns = QStringLiteral("*.md; *.txt; *.rst; *.adoc"); ///< Patterns.
    bool smooth_scrolling = true;                         ///< Enable smooth scrolling.
    int vertical_scroll_offset = 1;                       ///< Vertical scroll offset (lines).
    QString strip_trailing = QStringLiteral("Modified lines"); ///< None / Modified lines / All.
    bool strip_trailing_enabled = true;                   ///< Remove trailing spaces on save.
    bool keep_caret_line_spaces = true;                   ///< Keep trailing spaces on caret line.
    bool remove_trailing_blank_lines = false;             ///< Remove trailing blank lines at EOF.
    bool ensure_newline_at_eof = false;                   ///< Ensure every saved file ends with a line break.

    // Appearance
    bool caret_blinking = true;     ///< Caret blinking.
    int caret_blink_ms = 500;       ///< Blink period.
    bool block_caret = false;       ///< Use block caret.
    bool line_numbers = true;       ///< Show line numbers.
    bool show_whitespaces = false;  ///< Show whitespaces.
    bool indent_guides = true;      ///< Show indent guides.
    bool hard_wrap_guide = true;    ///< Show hard wrap and visual guides.

    // Editor tabs
    QString tab_placement = QStringLiteral("Top"); ///< Top / Bottom / Left / Right / None.
    bool tab_show_icon = true;                     ///< Show file icon.
    bool tab_show_extension = true;                ///< Show file extension.
    bool tab_mark_modified = false;                ///< Mark modified (*).
    int tab_limit = 30;                            ///< Tab limit.

    // Code Style (General + C/C++ Tabs and Indents)
    QString line_separator = QStringLiteral("System-Dependent"); ///< Line separator for new files.
    int hard_wrap_at = 120;   ///< Right margin.
    bool use_tabs = false;    ///< Indent with tab characters.
    int indent_size = 4;      ///< Indent size.
    int tab_width = 4;        ///< Tab width.
    bool clang_format = false; ///< Use Clang-Format instead of the built-in formatter.

    /**
     * @brief Loads the options (QSettings group "editor_options").
     * @return Options.
     */
    static editor_options_t load();

    /**
     * @brief Persists the options and bumps the change counter.
     */
    void save() const;

    /**
     * @brief Cached current options (reloaded after save()).
     * @return Options.
     */
    static const editor_options_t& current();

    /**
     * @brief The editor font described by these options.
     * @param zoom Extra pixels (Ctrl+wheel zoom).
     * @return Font with integer advances (see theme.cpp editor_font()).
     */
    QFont font(int zoom = 0) const;

    /**
     * @brief One indentation step as text.
     * @return Spaces or a tab.
     */
    QString indent_unit() const;

    /**
     * @brief Whether a file name matches the soft-wrap patterns.
     * @param file_name File name.
     * @return True if soft wrap applies.
     */
    bool soft_wraps(const QString& file_name) const;

    /**
     * @brief Applies the on-save cleanups (trailing spaces, blank lines, final newline).
     * @param text      Document text.
     * @param caret_line Caret block number (kept when keep_caret_line_spaces).
     * @return Cleaned text.
     */
    QString clean_on_save(const QString& text, int caret_line) const;

    /**
     * @brief Generates a .clang-format document from the code style.
     * @return YAML text.
     */
    QString clang_format_yaml() const;
};

/**
 * @brief File and Code Templates (Settings › Editor › File and Code Templates).
 *
 * A small Velocity subset is supported: $VAR / ${VAR}, #parse("Include"), #if ($VAR) … #else … #end,
 * #[[literal]]# and ## comments.
 */
namespace file_templates
{

/** @brief Template category (tab). */
enum class e_kind
{
    files,
    includes,
    code
};

/**
 * @brief Names of the templates of a tab in display order.
 * @param kind Tab.
 * @return Names.
 */
QStringList names(e_kind kind);

/**
 * @brief Built-in text of a template.
 * @param name Template name.
 * @return Text (empty if unknown).
 */
QString default_text(const QString& name);

/**
 * @brief File extension a template creates ("h", "cpp", "txt" …).
 * @param name Template name.
 * @return Extension.
 */
QString extension(const QString& name);

/**
 * @brief Current (possibly customised) text of a template.
 * @param name Template name.
 * @return Text.
 */
QString text(const QString& name);

/**
 * @brief Stores customised templates (empty map entry = reset to default).
 * @param texts Name → text.
 */
void save(const QMap<QString, QString>& texts);

/**
 * @brief Renders a template with variables. USER_NAME, DATE, TIME, YEAR, HEADER_COMMENTS are predefined.
 * @param name      Template name.
 * @param variables Additional variables.
 * @return Rendered text.
 */
QString render(const QString& name, const QMap<QString, QString>& variables);

/**
 * @brief Renders template text directly (used by the preview).
 * @param text      Template text.
 * @param variables Variables.
 * @return Rendered text.
 */
QString render_text(const QString& text, const QMap<QString, QString>& variables);

} // namespace file_templates

} // namespace ts_ide
