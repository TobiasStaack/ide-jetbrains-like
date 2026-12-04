/**
 * @file core/theme.h
 * @brief Colour palette, icon identifiers and global style helpers that mimic
 *        the IntelliJ IDEA "Islands Dark" theme.
 */
#pragma once

#include <QColor>
#include <QFont>
#include <QString>

namespace ts_ide
{

/**
 * @brief Identifies every vector icon the IDE can draw.
 *
 * Icons are painted procedurally by c_icon_painter so the application
 * does not depend on any external image resources.
 */
enum class e_icon
{
    none,             ///< No icon; nothing is drawn.
    app_logo,         ///< Square application logo in the top-left corner.
    hamburger,        ///< Four horizontal lines (main menu).
    home,             ///< House outline used in the breadcrumb.
    folder,           ///< Folder outline (projects / open).
    plus,             ///< Plus sign (new).
    branch,           ///< VCS branch symbol (clone repository / git tool window).
    remote,           ///< Signal arcs (connect to remote).
    search,           ///< Magnifier glass.
    gear,             ///< Settings cog.
    chevron_down,     ///< Small downward chevron.
    chevron_up,       ///< Small upward chevron.
    chevron_right,    ///< Small right chevron (tree expander, breadcrumb separator).
    close,            ///< Filled circle with an X (close window).
    close_small,      ///< Plain small X (close tab).
    bell,             ///< Notification bell.
    dots_h,           ///< Three horizontal dots.
    dots_v,           ///< Three vertical dots (kebab menu).
    minus,            ///< Horizontal line (minimise panel).
    terminal,         ///< Terminal window with prompt.
    markdown,         ///< "M↓" markdown badge.
    plugin,           ///< Plug symbol.
    moon,             ///< Crescent moon (theme switch).
    keyboard,         ///< Keyboard outline (keymap).
    run,              ///< Play triangle.
    debug,            ///< Bug symbol.
    sparkle,          ///< Eight-armed star (AI session).
    database,         ///< Stacked cylinder.
    structure,        ///< Structure tool window glyph.
    services,         ///< Services tool window glyph (play in circle).
    problems,         ///< Exclamation mark in a circle.
    agent,            ///< Agent sessions glyph (stacked lines).
    locate,           ///< Crosshair (select opened file).
    expand_all,       ///< Double chevron pointing outwards.
    collapse_all,     ///< Double chevron pointing inwards.
    info,             ///< "i" in a filled circle.
    check,            ///< Check mark.
    file_cpp,         ///< C++ source file badge.
    file_h,           ///< C/C++ header file badge.
    file_text,        ///< Plain text file (lines).
    file_json,        ///< JSON / generic structured file.
    file_ignore,      ///< Ignore file (circle with slash).
    file_generic,     ///< Unknown file type.
    library,          ///< External libraries (books).
    scratch,          ///< Scratches and consoles.
    project_root,     ///< Folder with blue module square.
    hammer,           ///< Build hammer.
    stop,             ///< Filled square (stop process).
    reformat,         ///< Reformat code.
    rerun,            ///< Rerun process.
    rebuild,          ///< Rebuild project.
    push,             ///< VCS push.
    update,           ///< VCS update / pull.
    fetch,            ///< VCS fetch.
    diff,             ///< Show diff.
    revert,           ///< Rollback changes.
    refresh,          ///< Refresh / reload.
    add_file,         ///< New file.
    new_folder,       ///< New directory.
    copy,             ///< Copy.
    cut,              ///< Cut.
    paste,            ///< Paste.
    remove,           ///< Delete / remove.
    undo,             ///< Undo.
    redo,             ///< Redo.
    history,          ///< Local history.
    edit,             ///< Edit (pencil).
    error,            ///< Error status.
    warning,          ///< Warning status.
    find,             ///< Find.
    replace,          ///< Replace.
    save,             ///< Save.
    help,             ///< Help (question mark).
    exit,             ///< Exit.
    split,            ///< Split editor.
    symbol_class,     ///< Structure: class.
    symbol_method,    ///< Structure: method.
    symbol_function,  ///< Structure: function.
    symbol_field,     ///< Structure: field / variable.
    symbol_enum,      ///< Structure: enum.
    symbol_interface, ///< Structure: interface / type.
    symbol_package    ///< Structure: namespace / package.
};

/**
 * @brief All colours used by the user interface.
 *
 * Values were sampled from screenshots of IntelliJ IDEA 2026.3 with the
 * "Islands Dark" theme.
 */
struct palette_t
{
    QColor window_bg { 0x26, 0x28, 0x2c };      ///< Outer frame / gutter colour.
    QColor island_bg { 0x19, 0x1a, 0x1c };      ///< Rounded "island" panel colour.
    QColor button_bg { 0x26, 0x28, 0x2c };      ///< Normal flat button fill.
    QColor button_hover    { 255, 255, 255, 23 }; ///< toolbar-bg-hovered (core-bg-transparent-hovered, #FFFFFF17).
    QColor button_pressed  { 255, 255, 255, 41 }; ///< toolbar-bg-pressed (core-bg-transparent-pressed, #FFFFFF29).
    QColor separator { 0x33, 0x35, 0x3b };      ///< Thin divider lines.
    QColor text { 0xd1, 0xd3, 0xd9 };           ///< Primary text colour.
    QColor text_muted { 0x9f, 0xa2, 0xa8 };     ///< Placeholder / secondary text.
    QColor text_disabled { 0x4c, 0x4f, 0x56 };  ///< Disabled menu entries.
    QColor icon { 0xc3, 0xc5, 0xcb };           ///< Default icon stroke colour.
    QColor accent { 0x38, 0x71, 0xe1 };         ///< Blue accent (selected tool, buttons).
    QColor link { 0x71, 0xa1, 0xfe };           ///< Hyperlink text.
    QColor badge { 0xf5, 0x7e, 0x84 };          ///< Red notification badge.
    QColor selection { 0x2a, 0x43, 0x71 };      ///< Focused selection (tree, menu).
    QColor selection_idle { 0x33, 0x35, 0x3b }; ///< Selection without focus.
    QColor menu_bg { 0x26, 0x28, 0x2c };        ///< Popup menu background.
    QColor menu_border { 0x33, 0x35, 0x3b };    ///< Popup menu border.
    QColor field_border { 0x40, 0x43, 0x4a };   ///< Text field, combo box, spin box and button border.
    QColor tooltip_bg { 0x33, 0x35, 0x3b };     ///< Tooltip background.
    QColor tab_selected { 0x23, 0x35, 0x58 };   ///< Selected tab fill (tabbed panes).
    QColor tab_selected_border { 0x2e, 0x4d, 0x89 }; ///< Selected tab border (tabbed panes).
    QColor banner_bg { 0x23, 0x35, 0x58 };      ///< Editor notification banner fill.
    QColor banner_border { 0x2e, 0x4d, 0x89 };  ///< Editor notification banner border.
    QColor success { 0x6d, 0xb0, 0x83 };        ///< Green check / run icon.
    QColor project_badge { 0xc9, 0x8a, 0x1b };  ///< Orange "TI" project badge.

    QColor editor_text { 0xbc, 0xbe, 0xc4 };     ///< Default source text.
    QColor line_number { 0x4b, 0x50, 0x59 };     ///< Gutter line numbers.
    QColor line_number_cur { 0xa1, 0xa3, 0xab }; ///< Gutter number of the caret line.
    QColor current_line { 0x1f, 0x20, 0x24 };    ///< Caret line highlight.
    QColor text_selection { 0x21, 0x42, 0x83 };  ///< Selected text background.

    QColor syn_keyword { 0xcf, 0x8e, 0x6d };  ///< Language keywords.
    QColor syn_string { 0x6a, 0xab, 0x73 };   ///< String / include literals.
    QColor syn_number { 0x2a, 0xac, 0xb8 };   ///< Numeric literals.
    QColor syn_comment { 0x7a, 0x7e, 0x85 };  ///< Line / block comments.
    QColor syn_doc { 0x5f, 0x82, 0x6b };      ///< Doxygen comment body.
    QColor syn_doc_tag { 0x67, 0xa3, 0x7c };  ///< Doxygen tags (\@brief ...).
    QColor syn_preproc { 0xb3, 0xae, 0x60 };  ///< Preprocessor directives.
    QColor syn_type { 0x16, 0xba, 0xac };     ///< Class / type names.
    QColor syn_function { 0x56, 0xa8, 0xf5 }; ///< Function declarations.
    QColor syn_macro { 0x90, 0x8b, 0x25 };    ///< Upper-case macros.
};

/**
 * @brief Returns the global, immutable palette instance.
 * @return Reference to the single palette_t used by every widget.
 */
inline const palette_t& get_palette()
{
    static const palette_t palette {};
    return palette;
}

/**
 * @brief Loads the bundled Inter / JetBrains Mono fonts from the Qt resource system.
 *
 * Must be called once after the QApplication has been created.
 */
void load_fonts();

/**
 * @brief Returns the proportional UI font (Inter, 13 px).
 * @return UI font.
 */
QFont ui_font();

/**
 * @brief Returns the monospace editor font (JetBrains Mono, 13 px).
 * @return Editor font.
 */
QFont editor_font();

/**
 * @brief Builds the application-wide Qt style sheet (menus, trees, scroll bars, tabs ...).
 * @return Style sheet text.
 */
QString build_style_sheet();

} // namespace ts_ide
