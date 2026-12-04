/**
 * @file core/menu_model.h
 * @brief Declarative description of every menu (main menu bar, gear menu, context menus).
 *
 * The entries were transcribed from IntelliJ IDEA 2026.3. Menus are described as
 * plain data and turned into QMenu objects by c_menu_factory.
 */
#pragma once

#include "core/theme.h"

#include <QString>
#include <vector>

namespace ts_ide
{

/**
 * @brief When a menu entry is enabled.
 */
enum class e_menu_state
{
    always,        ///< Always enabled.
    needs_project, ///< Enabled only while a project is open.
    needs_editor,  ///< Enabled only while a file is open in the editor.
    never,         ///< Always disabled (feature not available).
    in_repo,       ///< Shown only while the open project is a Git repository (like the reference VCS groups).
    no_repo        ///< Shown only while the open project is not under version control.
};

/**
 * @brief One entry of a menu: an action, a separator or a sub-menu.
 */
struct menu_entry_t
{
    QString id;                                ///< Action identifier dispatched to the handler (may be empty).
    QString text;                              ///< Visible label; '&' marks the mnemonic. Empty = separator.
    QString shortcut;                          ///< Shortcut text shown on the right (and bound if registered).
    e_menu_state state = e_menu_state::always; ///< Enablement rule.
    e_icon icon = e_icon::none;                ///< Optional leading icon.
    std::vector<menu_entry_t> children;        ///< Sub-menu entries (non-empty = sub-menu).
    QString svg;                               ///< Optional bundled SVG icon name; takes precedence over icon.
    e_menu_state visible_when = e_menu_state::always; ///< Visibility rule (the reference hides context actions).
};

/**
 * @brief A top-level menu of the menu bar.
 */
struct top_menu_t
{
    QString title;                     ///< Menu bar title, e.g. "&File".
    std::vector<menu_entry_t> entries; ///< Entries of the drop-down.
};

/**
 * @brief Returns the complete main menu bar (File … Help).
 * @return Top-level menus in display order.
 */
const std::vector<top_menu_t>& main_menus();

/**
 * @brief Returns the entries of the title-bar settings (gear) drop-down.
 * @return Gear menu entries.
 */
const std::vector<menu_entry_t>& gear_menu();

/**
 * @brief Returns the context menu of the project tree.
 * @return Project tree context menu entries.
 */
const std::vector<menu_entry_t>& project_context_menu();

/**
 * @brief Returns every entry the code editor's popup menu can show (defined in editor/editor_context_menu.cpp).
 * @return Editor context menu entries.
 */
const std::vector<menu_entry_t>& editor_context_menu();

/**
 * @brief Returns the "New" drop-down shown on the welcome screen.
 * @return Welcome "New" menu entries.
 */
const std::vector<menu_entry_t>& welcome_new_menu();

} // namespace ts_ide
