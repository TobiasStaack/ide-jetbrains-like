/**
 * @file core/theme.h
 * @brief Colour palette, icon identifiers and global style helpers that mimic
 *        the themes of the reference (Islands Dark, Islands Light, Darcula …).
 */
#pragma once

#include <QColor>
#include <QFont>
#include <QObject>
#include <QString>

#include <functional>
#include <vector>

class QListWidgetItem;
class QPoint;
class QTableWidgetItem;
class QTreeWidgetItem;
class QWidget;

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
 * @brief Identifies every theme of Settings › Appearance › Theme, in the order of the reference.
 */
enum class e_theme
{
    islands_dark,            ///< "Islands Dark" (the default).
    islands_light,           ///< "Islands Light".
    islands_darcula,         ///< "Islands Darcula".
    dark,                    ///< "Dark" (new UI without islands).
    light,                   ///< "Light" (new UI without islands).
    light_with_light_header, ///< "Light with Light Header".
    darcula,                 ///< "Darcula" (classic).
    intellij_light,          ///< "IntelliJ Light" (classic).
    high_contrast            ///< "High Contrast".
};

/**
 * @brief Static description of one theme.
 */
struct theme_info_t
{
    e_theme theme; ///< Theme identifier.
    QString id;    ///< Stable id stored in the preferences ("islands_dark" …).
    QString name;  ///< Display name shown in the Theme combo and the Quick Switch popup.
    bool dark;     ///< Whether the theme is dark (selects the icon variants).
};

/**
 * @brief All colours used by the user interface.
 *
 * The defaults are the "Islands Dark" values, sampled from screenshots of the reference 2026.3 and resolved from its
 * theme JSON and editor colour scheme files. make_palette() fills the other themes.
 */
struct palette_t
{
    bool dark { true };                    ///< Whether the theme is dark (selects the icon variants).
    bool islands { true };                 ///< Whether the theme uses the Islands layout; otherwise tool windows and
                                           ///< the editor touch and are split by divider lines.
    QColor window_bg { 0x26, 0x28, 0x2c }; ///< Outer frame / gutter colour (MainWindow.background).
    QColor island_bg { 0x19, 0x1a, 0x1c }; ///< Rounded "island" panel colour (ToolWindow.background).
    QColor button_bg { 0x26, 0x28, 0x2c };      ///< Normal flat button fill.
    QColor button_hover    { 255, 255, 255, 23 }; ///< toolbar-bg-hovered (core-bg-transparent-hovered, #FFFFFF17).
    QColor button_pressed  { 255, 255, 255, 41 }; ///< toolbar-bg-pressed (core-bg-transparent-pressed, #FFFFFF29).
    QColor action_focus_border { 0x38, 0x71, 0xe1 }; ///< ActionButton.focusedBorderColor (keyboard focus ring).
    QColor row_hover { 255, 255, 255, 16 };       ///< Hovered tree / list row (Tree.hoverBackground).
    QColor row_hover_idle { 255, 255, 255, 16 };  ///< Hovered row of an unfocused view (Tree.hoverInactiveBackground).
    QColor search_match_bg { 0xba, 0x97, 0x52 };  ///< Speed search match fill (SearchMatch.startBackground).
    QColor drop_area_bg { 255, 255, 255, 0x10 };  ///< Editor split drop placeholder (DragAndDrop.areaBackground).
    QColor drop_border { 0x38, 0x71, 0xe1 };      ///< Drop target outline (DragAndDrop.borderColor).
    QColor drop_row_bg { 0x35, 0x73, 0xf0, 0x26 }; ///< Drop target row fill (DragAndDrop.rowBackground).
    QColor separator { 0x33, 0x35, 0x3b };        ///< Thin divider lines (Separator.separatorColor).
    QColor divider { 0x19, 0x1a, 0x1c, 0 };       ///< Lines between tool windows and the editor without islands.
    QColor island_border { 0, 0, 0, 0 };          ///< 1 px island outline (High Contrast: Island.borderColor).
    qreal island_radius { 10 };                   ///< Island corner radius (Island.arc / 2).
    QColor text { 0xd1, 0xd3, 0xd9 };           ///< Primary text colour.
    QColor text_muted { 0x9f, 0xa2, 0xa8 };     ///< Placeholder / secondary text.
    QColor text_disabled { 0x4c, 0x4f, 0x56 };  ///< Disabled menu entries.
    QColor accelerator { 0x73, 0x76, 0x7c };    ///< Menu shortcut text (MenuItem.acceleratorForeground).
    QColor icon { 0xc3, 0xc5, 0xcb };           ///< Default icon stroke colour.
    QColor accent { 0x38, 0x71, 0xe1 };         ///< Blue accent (selected tool, buttons).
    QColor focus_ring { 0x38, 0x71, 0xe1 };     ///< Keyboard focus outline of form controls (Component.focusColor).
    QColor focus_border { 0x19, 0x1a, 0x1c };   ///< Field border inside the focus ring (Component.focusedBorderColor).
    QColor button_focus_border { 0x19, 0x1a, 0x1c }; ///< Button.focusedBorderColor.
    QColor default_focus_border { 0x19, 0x1a, 0x1c }; ///< Button.default.focusedBorderColor.
    QColor button_fill { 0x19, 0x1a, 0x1c, 0 };   ///< Dialog button fill (Button.startBackground).
    QColor button_border { 0x40, 0x43, 0x4a };    ///< Dialog button border (Button.startBorderColor).
    QColor default_border { 0x38, 0x71, 0xe1 };   ///< Default button border (Button.default.startBorderColor).
    QColor default_text { 0xff, 0xff, 0xff };     ///< Default button text (Button.default.foreground).
    QColor tab_underline { 0x38, 0x71, 0xe1 };    ///< Selected tab underline (TabbedPane.underlineColor).
    QColor tab_disabled_underline { 0x7a, 0x7a, 0x7a }; ///< TabbedPane.disabledUnderlineColor.
    QColor tab_hover { 255, 255, 255, 23 };       ///< Hovered tab (TabbedPane.hoverColor).
    int tab_underline_height { 3 };               ///< TabbedPane.tabSelectionHeight.
    QColor button_disabled_border { 0x43, 0x45, 0x4a }; ///< Disabled button border (Button.disabledBorderColor).
    QColor error_focus { 0xc5, 0x4e, 0x58 };      ///< Focused error outline (Component.errorFocusColor).
    QColor error_inactive { 0x6d, 0x31, 0x36 };   ///< Unfocused error outline (Component.inactiveErrorFocusColor).
    QColor warning_focus { 0xa5, 0x69, 0x06 };    ///< Focused warning outline (Component.warningFocusColor).
    QColor warning_inactive { 0x58, 0x3e, 0x21 }; ///< Unfocused warning outline (Component.inactiveWarningFocusColor).
    qreal button_radius { 4 };                    ///< Button corner radius (Button.arc / 2).
    qreal field_radius { 4 };                     ///< Field corner radius (Component.arc / 2).
    QColor link { 0x71, 0xa1, 0xfe };           ///< Hyperlink text.
    QColor link_pressed { 0x71, 0xa1, 0xfe };   ///< Pressed hyperlink text (Link.pressedForeground).
    QColor badge { 0xf5, 0x7e, 0x84 };          ///< Red notification badge.
    QColor error { 0xf7, 0x54, 0x64 };          ///< Error text (scheme CONSOLE_ERROR_OUTPUT foreground).
    QColor warning { 0xf2, 0xc5, 0x5c };        ///< Warning icons (scheme WARNING_ATTRIBUTES effect colour).
    QColor selection { 0x2a, 0x43, 0x71 };      ///< Focused selection (tree, menu).
    QColor selection_idle { 0x33, 0x35, 0x3b }; ///< Selection without focus.
    QColor selection_text { 0xd1, 0xd3, 0xd9 };      ///< Text of a focused selected row (Tree.selectionForeground).
    QColor selection_text_idle { 0xd1, 0xd3, 0xd9 }; ///< Text of a selected row without focus
                                                     ///< (Tree.selectionInactiveForeground).
    QColor accelerator_selected { 0xbb, 0xbb, 0xbb }; ///< Shortcut text of an armed menu or popup row
                                                      ///< (MenuItem.acceleratorSelectionForeground).
    QColor info_text { 0x73, 0x76, 0x7c };            ///< Grey context help / type text (Label.infoForeground).
    QColor completion_text { 0xbc, 0xbe, 0xc4 };      ///< Completion item text (CompletionPopup.foreground).
    QColor completion_match { 0x53, 0x8a, 0xf9 };     ///< Matched prefix (CompletionPopup.matchForeground).
    QColor completion_selection { 0x2a, 0x43, 0x71 }; ///< Selected completion row
                                                      ///< (CompletionPopup.selectionBackground).
    QColor completion_selection_idle { 0x33, 0x35, 0x3b }; ///< Selected completion row without focus
                                                           ///< (CompletionPopup.selectionInactiveBackground).
    QColor completion_bg { 0x27, 0x28, 0x2b };   ///< Completion popup (scheme LOOKUP_COLOR, else CompletionPopup.background).
    QColor advertiser_fg { 0x73, 0x76, 0x7c };   ///< Popup footer text (Popup.Advertiser.foreground).
    QColor advertiser_bg { 0x26, 0x28, 0x2c };   ///< Popup footer fill (Popup.Advertiser.background).
    QColor advertiser_border { 0x26, 0x28, 0x2c }; ///< Popup footer top line (Popup.Advertiser.borderColor).
    QColor menu_bg { 0x26, 0x28, 0x2c };        ///< Popup menu background.
    QColor menu_border { 0x33, 0x35, 0x3b };    ///< Popup menu border.
    QColor popup_bg { 0x26, 0x28, 0x2c };       ///< Popup.background (new UI progress dialog body).
    QColor popup_border { 0x33, 0x35, 0x3b };   ///< Popup.borderColor.
    QColor popup_header_bg { 0x26, 0x28, 0x2c }; ///< Popup.Header.activeBackground (progress dialog title).
    QColor progress_track { 0x40, 0x43, 0x4a };  ///< ProgressBar.trackColor (remainder of the bar).
    QColor progress_fill { 0x38, 0x71, 0xe1 };   ///< ProgressBar.progressColor (done part of the bar).
    QColor progress_start { 0x92, 0xb7, 0xff };  ///< ProgressBar.indeterminateStartColor.
    QColor progress_end { 0x36, 0x6a, 0xce };    ///< ProgressBar.indeterminateEndColor.
    QColor field_border { 0x40, 0x43, 0x4a };   ///< Text field, combo box, spin box and button border.
    QColor tooltip_bg { 0x33, 0x35, 0x3b };     ///< Tooltip background.
    QColor tooltip_text { 0xd1, 0xd3, 0xd9 };   ///< Tooltip text.
    QColor tooltip_border { 0x33, 0x35, 0x3b }; ///< Tooltip border.
    QColor tab_selected { 0x23, 0x35, 0x58 };   ///< Selected tab fill (tabbed panes).
    QColor tab_selected_border { 0x2e, 0x4d, 0x89 }; ///< Selected tab border (tabbed panes).
    QColor banner_bg { 0x23, 0x35, 0x58 };      ///< Editor notification banner fill.
    QColor banner_border { 0x2e, 0x4d, 0x89 };  ///< Editor notification banner border.
    QColor success { 0x6d, 0xb0, 0x83 };        ///< Green check / run icon.
    QColor project_badge { 0xc9, 0x8a, 0x1b };  ///< Orange "TI" project badge.
    QColor header_bg { 0x26, 0x28, 0x2c };      ///< Main toolbar background (MainToolbar.background).
    QColor header_text { 0xd1, 0xd3, 0xd9 };    ///< Main toolbar text (dark header of the "Light" theme).
    QColor run_widget_fg { 0xd1, 0xd3, 0xd9 };  ///< Run configuration selector text (RunWidget.foreground).
    QColor run_widget_icon { 0xc3, 0xc5, 0xcb }; ///< Debug / more icons of the run widget (RunWidget.iconColor).
    QColor run_widget_run { 0x4e, 0x9d, 0x6c };  ///< Idle run icon (RunWidget.runIconColor).

    QColor stripe_selected_bg { 0x38, 0x71, 0xe1 };        ///< ToolWindow.Button.selectedBackground (focused tool).
    QColor stripe_selected_fg { 0xff, 0xff, 0xff };        ///< ToolWindow.Button.selectedForeground; invalid: no tint.
    QColor stripe_separator { 255, 255, 255, 0x21 };       ///< ToolWindow.Stripe.separatorColor.
    QColor stripe_dnd_separator { 0x38, 0x71, 0xe1 };      ///< ToolWindow.Stripe.DragAndDrop.separatorColor.
    QColor stripe_drop_bg { 0x36, 0x71, 0xe5, 0x80 };      ///< ToolWindow.Button.DragAndDrop.buttonDropBackground.
    QColor stripe_drop_border { 0x38, 0x71, 0xe1 };        ///< ToolWindow.Button.DragAndDrop.buttonDropBorderColor.
    QColor stripe_floating_bg { 0x40, 0x43, 0x4a };        ///< ToolWindow.Button.DragAndDrop.buttonFloatingBackground.
    QColor dnd_area_bg { 0x36, 0x6a, 0xcf, 0x4d };         ///< ToolWindow.DragAndDrop.areaBackground.
    QColor etab_selected_bg { 0x23, 0x35, 0x58 };          ///< EditorTabs.underlinedTabBackground.
    QColor etab_selected_border { 0x2e, 0x4d, 0x89 };      ///< EditorTabs.underlinedBorderColor (Islands only).
    QColor etab_inactive_bg { 0x26, 0x28, 0x2c };          ///< EditorTabs.inactiveUnderlinedTabBackground (Islands).
    QColor etab_inactive_border { 0x40, 0x43, 0x4a };      ///< EditorTabs.inactiveUnderlinedTabBorderColor (Islands).
    QColor etab_hover { 255, 255, 255, 0x17 };             ///< EditorTabs.hoverBackground.
    QColor etab_hover_inactive { 255, 255, 255, 0x17 };    ///< EditorTabs.hoverInactiveBackground.
    QColor etab_underline { 0x38, 0x71, 0xe1 };            ///< EditorTabs.underlineColor (without Islands).
    QColor etab_underline_inactive { 0x40, 0x43, 0x4a };   ///< EditorTabs.inactiveUnderlineColor (without Islands).
    int etab_underline_height { 4 };                       ///< EditorTabs.underlineHeight (without Islands).
    qreal etab_underline_arc { 4 };                        ///< EditorTabs.underlineArc (without Islands).
    qreal etab_unselected_alpha { 0.75 }; ///< EditorTabs.unselectedAlpha: icon opacity of a dimmed tab.
    qreal etab_unselected_blend { 0.7 };  ///< EditorTabs.unselectedBlend: title share blended over the background.
    QColor status_widget_fg { 0x9f, 0xa2, 0xa8 };          ///< StatusBar.Widget.foreground.
    QColor status_widget_hover_fg { 0xd1, 0xd3, 0xd9 };    ///< StatusBar.Widget.hoverForeground.
    QColor status_widget_hover_bg { 255, 255, 255, 0x17 }; ///< StatusBar.Widget.hoverBackground.
    QColor status_widget_pressed_bg { 255, 255, 255, 0x17 }; ///< StatusBar.Widget.pressedBackground.
    QColor crumb_selection_inactive_bg { 255, 255, 255, 0x17 }; ///< StatusBar.Breadcrumbs.selectionInactiveBackground.

    QColor editor_bg { 0x19, 0x1a, 0x1c };       ///< Editor background (scheme TEXT background).
    QColor editor_text { 0xbc, 0xbe, 0xc4 };     ///< Default source text.
    QColor line_number { 0x4b, 0x50, 0x59 };     ///< Gutter line numbers.
    QColor line_number_cur { 0xa1, 0xa3, 0xab }; ///< Gutter number of the caret line.
    QColor current_line { 0x1f, 0x20, 0x24 };    ///< Caret line highlight.
    QColor text_selection { 0x21, 0x42, 0x83 };  ///< Selected text background.
    QColor caret { 0xce, 0xd0, 0xd6 };           ///< Caret colour.
    QColor whitespace { 0x6f, 0x73, 0x7a };      ///< Rendered whitespace and indent guides.
    QColor usage_bg { 0x37, 0x3b, 0x39 };        ///< Identifier under caret background.
    QColor usage_stripe { 0x5b, 0x78, 0x6a };    ///< Identifier under caret error-stripe mark.
    QColor search_bg { 0x2d, 0x54, 0x3f };       ///< Find result background.
    QColor error_stripe { 0xd6, 0x4d, 0x5b };    ///< Error mark in the error stripe.
    QColor warning_stripe { 0xc2, 0x9e, 0x4a };  ///< Warning mark in the error stripe.
    QColor diff_added_bg { 0x29, 0x44, 0x36 };   ///< Inserted lines in diffs.
    QColor diff_deleted_bg { 0x48, 0x4a, 0x4a }; ///< Deleted lines in diffs.
    QColor coverage_full { 0x37, 0x52, 0x39 };    ///< Editor scheme LINE_FULL_COVERAGE (gutter stripe).
    QColor coverage_partial { 0x5e, 0x4d, 0x33 }; ///< Editor scheme LINE_PARTIAL_COVERAGE (gutter stripe).
    QColor coverage_none { 0x5e, 0x38, 0x38 };    ///< Editor scheme LINE_NONE_COVERAGE (gutter stripe).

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

    QColor vcs_modified { 0x70, 0xae, 0xff }; ///< File status: modified.
    QColor vcs_added { 0x73, 0xbd, 0x79 };    ///< File status: added.
    QColor vcs_deleted { 0x6f, 0x73, 0x7a };  ///< File status: deleted.
    QColor vcs_unknown { 0xe8, 0x8f, 0x89 };  ///< File status: unversioned.
    QColor vcs_ignored { 0xd6, 0x9a, 0x6b };  ///< File status: ignored or excluded.
    QColor vcs_merged { 0xcf, 0x84, 0xcf };   ///< File status: merged with conflicts.

    QColor log_head { 0xf5, 0xd2, 0x73 };           ///< Log reference icon: HEAD (VersionControl.GitLog.headIconColor).
    QColor log_local { 0x5f, 0xad, 0x65 };          ///< Log reference icon: local branch.
    QColor log_remote { 0xb5, 0x89, 0xec };         ///< Log reference icon: remote branch.
    QColor log_tag { 0x86, 0x8a, 0x91 };            ///< Log reference icon: tag and other references.
    QColor log_reference_text { 0x6f, 0x73, 0x7a }; ///< Log reference label text (VersionControl.Log.Commit.Reference).
    QColor log_current_branch_bg { 0x1d, 0x23, 0x36 }; ///< Log rows of the current branch (currentBranchBackground).
    /// Log row hover (VersionControl.Log.Commit.hoveredBackground); a translucent value is mixed into the row
    /// background with weight alpha / 255, like the reference.
    QColor log_hover { 0xff, 0xff, 0xff, 0xed };
    qreal log_graph_saturation { 0.6 };                ///< Saturation of the log graph colours.
    qreal log_graph_brightness { 0.6 };                ///< Brightness of the log graph colours.
};

/**
 * @brief Emits theme_changed() after a theme was applied at runtime.
 */
class c_theme_notifier : public QObject
{
    Q_OBJECT

public:
    /** @return Process-wide instance. */
    static c_theme_notifier* instance();

signals:
    /** @brief The active palette, the application style sheet and the icon variants changed. */
    void theme_changed();
};

/**
 * @brief Returns a counter that grows with every theme switch.
 * @return Generation of the active theme; caches of theme-dependent pixmaps compare it to know when to rebuild.
 */
int theme_generation();

/**
 * @brief Runs a refresh function now and again after every theme switch while @p context lives.
 *
 * Widgets that build style sheets, palettes, icons or cached pixmaps from the palette put that code into one
 * function and register it here, so a theme switch rebuilds exactly what a fresh start builds.
 *
 * @param context Object that owns the refresh; the connection ends when it is destroyed.
 * @param refresh Function that (re)applies the theme-dependent state.
 */
void on_theme_changed(QObject* context, const std::function<void()>& refresh);

/**
 * @brief Sets the foreground of a tree item to a palette colour that follows theme switches.
 * @param item   Tree item.
 * @param column Column.
 * @param role   Palette field of the colour.
 */
void set_themed_foreground(QTreeWidgetItem* item, int column, QColor palette_t::* role);

/**
 * @brief Sets the foreground of a list item to a palette colour that follows theme switches.
 * @param item List item.
 * @param role Palette field of the colour.
 */
void set_themed_foreground(QListWidgetItem* item, QColor palette_t::* role);

/**
 * @brief Sets the foreground of a table item to a palette colour that follows theme switches.
 * @param item Table item.
 * @param role Palette field of the colour.
 */
void set_themed_foreground(QTableWidgetItem* item, QColor palette_t::* role);

/**
 * @brief Returns the palette of the active theme.
 * @return Reference to the single palette_t used by every widget; its values change when a theme is applied.
 */
const palette_t& get_palette();

/**
 * @brief Returns the text colour of a row fragment, like the reference SimpleColoredComponent in a tree or list cell:
 *        a selected row paints every fragment (also grey and file status colours) in the selection foreground
 *        where the theme defines one that differs from the normal text (white in IntelliJ Light).
 * @param normal   Colour of the fragment in an unselected row.
 * @param selected Whether the row is selected.
 * @param focused  Whether the view has the focus (State_Active).
 * @return Colour to paint the fragment with.
 */
QColor row_text_color(const QColor& normal, bool selected, bool focused);

/**
 * @brief Tells whether an item view paints its selection as focused, like the reference RenderingUtil.isFocused():
 *        the view must own the keyboard focus, unless it sets the "ts_always_focused" property (popup lists whose
 *        focus stays in a search field, the reference ALWAYS_PAINT_SELECTION_AS_FOCUSED).
 * @param view Item view or its viewport; may be null.
 * @return True for the focused selection colours.
 */
bool view_has_focus(const QWidget* view);

/**
 * @brief Builds the palette the main toolbar (title bar) paints with.
 * @param pal Palette of the theme.
 * @return pal itself, or for a header that differs from the frame (the dark header of "Light") a dark palette
 *         with the MainToolbar.* colours.
 */
palette_t make_header_palette(const palette_t& pal);

/**
 * @brief While an instance lives, get_palette() returns the header palette (see make_header_palette()).
 */
class c_header_palette_scope
{
public:
    /** @brief Activates the header palette. */
    c_header_palette_scope();

    /** @brief Restores the previous palette. */
    ~c_header_palette_scope();

    c_header_palette_scope(const c_header_palette_scope&) = delete;
    c_header_palette_scope& operator=(const c_header_palette_scope&) = delete;
};

/**
 * @brief Paints a widget and all its current and future descendants with the header palette.
 * @param header Main toolbar widget.
 */
void install_header_palette(QWidget* header);

/**
 * @brief Lists every available theme in the order of the reference's Theme combo.
 * @return Theme descriptions.
 */
const std::vector<theme_info_t>& themes();

/**
 * @brief Builds the palette of a theme.
 * @param theme Theme to build.
 * @return Fully resolved palette.
 */
palette_t make_palette(e_theme theme);

/**
 * @brief Looks a theme up by its stored id.
 * @param id Theme id ("islands_dark" …); unknown ids fall back to Islands Dark.
 * @return Theme identifier.
 */
e_theme theme_from_id(const QString& id);

/**
 * @brief Returns the active theme.
 * @return Theme whose palette get_palette() returns.
 */
e_theme active_theme();

/**
 * @brief Returns the theme stored in the user preferences.
 * @return Stored theme (Islands Dark when nothing is stored).
 */
e_theme stored_theme();

/**
 * @brief Activates a theme: sets the palette, the application QPalette and style sheet, emits
 *        c_theme_notifier::theme_changed() so widgets rebuild their theme-dependent state, and repaints once.
 * @param theme Theme to activate.
 * @param store Whether to also store the theme in the user preferences.
 */
void apply_theme(e_theme theme, bool store = true);

/**
 * @brief Shows the reference's Quick Switch Scheme popup (View › Quick Switch Scheme, Ctrl+`) with the theme list;
 *        choosing a theme applies and stores it.
 * @param parent Parent widget of the popup.
 * @param pos    Global position of the popup's top-left corner.
 */
void show_theme_switcher(QWidget* parent, const QPoint& pos);

/**
 * @brief Formats a colour for a style sheet.
 * @param color Colour to format.
 * @return "#rrggbb" for opaque colours, "rgba(r,g,b,a)" otherwise.
 */
QString css_colour(const QColor& color);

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
