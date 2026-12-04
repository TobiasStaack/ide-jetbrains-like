/**
 * @file editor/editor_context_menu.h
 * @brief The code editor's right-click menu, modelled on the reference's "EditorPopupMenu" action group.
 *
 * The menu is described as menu_entry_t data that depends on the editor context (selection, Git
 * repository, runnable file) and is turned into a QMenu by c_menu_factory. Entries the reference shows
 * for a plain source file are listed in its order; features this IDE lacks are shown disabled, and
 * entries the reference hides in the given context are left out.
 */
#pragma once

#include "core/menu_model.h"

#include <QString>
#include <vector>

class QMenu;
class QWidget;

namespace ts_ide
{

class c_code_editor;
class c_menu_factory;

/**
 * @brief Context the editor popup menu is built for.
 */
struct editor_menu_context_t
{
    QString file_path;          ///< Absolute path of the edited file.
    QString project_root;       ///< Root directory of the open project (may be empty).
    QString git_root;           ///< Work tree of the Git repository containing the file (empty = none).
    QString github_url;         ///< "https://github.com/owner/repo" when the repository has a GitHub remote.
    bool has_selection = false; ///< The editor has a non-empty selection.
    bool runnable = false;      ///< The file defines an entry point the run action can start.
    bool rich_copy = true;      ///< Copy puts rich text on the clipboard ("Copy as Rich Text" is then hidden).
};

/**
 * @brief Collects the menu context of an editor.
 * @param editor       Editor the menu is opened for.
 * @param project_root Root directory of the open project.
 * @return The context.
 */
editor_menu_context_t editor_menu_context(const c_code_editor* editor, const QString& project_root);

/**
 * @brief Builds the entries of the editor popup menu for a context.
 * @param context Editor context.
 * @return Menu entries in the reference's order.
 */
std::vector<menu_entry_t> editor_context_menu_entries(const editor_menu_context_t& context);

/**
 * @brief Creates the popup menu of an editor, wiring the actions this module implements itself.
 *
 * Every other entry is dispatched through the factory's action handler.
 * @param factory      Menu factory (dispatcher of shared action ids).
 * @param editor       Editor the menu is opened for.
 * @param project_root Root directory of the open project.
 * @param parent       Parent widget of the menu.
 * @return Newly created menu; the caller shows it (it deletes itself when closed).
 */
QMenu* create_editor_context_menu(c_menu_factory& factory, c_code_editor* editor, const QString& project_root,
                                  QWidget* parent);

} // namespace ts_ide
