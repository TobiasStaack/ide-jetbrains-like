/**
 * @file core/menu_model.h
 * @brief Declarative description of every menu (main menu bar, gear menu, context menus).
 *
 * The entries were transcribed from IntelliJ IDEA 2026.3. Menus are described as
 * plain data and turned into QMenu objects by c_menu_factory.
 */
#pragma once

#include "core/project_capabilities.h"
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
    no_repo,       ///< Shown only while the open project is not under version control.
    needs_selection,         ///< Enabled only while the current editor has a selection.
    needs_identifier,        ///< Enabled only while the caret of the current editor is on an identifier.
    needs_undo,              ///< Enabled only while the current editor has undo history.
    needs_redo,              ///< Enabled only while the current editor has redo history.
    needs_file,              ///< Enabled only while a file is in context (current editor or project view selection).
    needs_clipboard_history, ///< Enabled only while the clipboard history is not empty.
    needs_back,              ///< Enabled only while navigation history allows going back.
    needs_forward,           ///< Enabled only while navigation history allows going forward.
    needs_last_edit,         ///< Enabled only while an earlier edit location exists.
    needs_next_edit,         ///< Enabled only while a later edit location exists.
    needs_multiple_tabs,     ///< Enabled only while the current editor window has more than one tab.
    no_editor,               ///< Enabled only while no editor is open (the reference hides some actions then).
    in_repo_editor,          ///< Enabled only while the current editor shows a file of a Git repository.
    needs_file_clipboard,    ///< Enabled only while the clipboard holds files (project view paste).
    git_can_fetch,           ///< Git repository with a remote and no fetch running (the reference GitFetch).
    git_not_fresh,           ///< Git repository with at least one commit (the reference fresh-repository checks).
    git_tracked_changes,     ///< Git repository with changes of tracked files (the reference RollbackAction).
    git_conflicts,           ///< Git repository with unmerged paths (the reference GitResolveConflictsAction).
    git_merging,             ///< A merge is in progress (the reference Git.MainMenu.MergeActions).
    git_merging_resolved,    ///< A merge is in progress and all conflicts are resolved (GitMergeCommitAction).
    git_rebasing,            ///< A rebase is in progress (the reference Git.MainMenu.RebaseActions).
    git_not_rebasing,        ///< Git repository without a rebase in progress (the reference GitRebase visibility).
    git_cherry_picking,      ///< A cherry-pick is in progress (the reference GRAFTING state).
    git_cherry_picking_resolved, ///< A cherry-pick is in progress without conflicts (GitCherryPickContinueAction).
    git_reverting,               ///< A revert is in progress (the reference Git.Revert.Abort).
    git_can_rebase,              ///< Repository in NORMAL or DETACHED state (the reference GitRebase enabled rule).
    needs_cut_copy,              ///< Focused editor, or focused project view with a selection below the root.
    needs_paste,                 ///< Focused editor, or focused project view with copied or cut files.
    needs_active_tool,         ///< The active or last active tool window is shown (the reference HideToolWindowAction).
    needs_side_tools,          ///< A tool window is shown in the left or right areas.
    needs_bottom_tools,        ///< A tool window is shown in the bottom areas.
    needs_focused_tool,        ///< A tool window has the focus (the reference MaximizeToolWindowAction).
    needs_last_tool,           ///< A last active tool window exists and is available (JumpToLastWindowAction).
    needs_next_occurrence,     ///< The Find results view has a next occurrence (OccurenceNavigator.hasNextOccurence).
    needs_previous_occurrence, ///< The Find results view has a previous occurrence (hasPreviousOccurence).
    needs_any_tool,            ///< A tool window is shown (the reference HideAllToolWindowsAction).
    needs_tool_tabs,           ///< The focused tool window has more than one tab (TabNavigationActionBase).
    needs_closable_tool_tab    ///< The focused tool window's selected tab is closable (CloseActiveTabAction).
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
    /// Project capability the entry needs; without it the entry is hidden, like the reference hides actions of
    /// plugins / IDEs that do not apply to the project (e.g. e_capability::cmake for "Reload CMake Project").
    e_capability capability = e_capability::none;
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
