/**
 * @file views/project_menu.h
 * @brief Builds the project tree context menu like the reference' (depends on what was right-clicked).
 */
#pragma once

#include "core/menu_model.h"

#include <QString>
#include <vector>

namespace ts_ide
{

/**
 * @brief How a directory or file is marked ("Mark Directory As" / "Mark File As").
 */
enum class e_dir_mark
{
    none,     ///< Not marked.
    sources,  ///< Project Sources and Headers.
    library,  ///< Library Files.
    excluded  ///< Excluded.
};

/**
 * @brief What the context menu is opened on.
 */
struct project_menu_context_t
{
    QString path;               ///< Selected path (project root if nothing selected).
    bool is_directory = false;  ///< Directory or file.
    bool is_root = false;       ///< The project root itself.
    bool is_cmake_file = false; ///< CMakeLists.txt or *.cmake.
    bool cmake_project = false; ///< The project has a top-level CMakeLists.txt.
    bool runnable_file = false; ///< "Run File" applies (script / single-file program).
    bool has_editor = false;    ///< A file is open in the editor (Compare File with Editor).
    bool can_compare_with_editor = false; ///< The editor shows a different file (CompareFileWithEditorAction).
    QString run_target;         ///< Target of the run configuration TS IDE would offer ("Run 'x'").
    e_dir_mark mark = e_dir_mark::none; ///< Current mark of the path.
};

/**
 * @brief Returns the project tree context menu for a selection.
 * @param context Selection description.
 * @return Menu entries (ids start with "tree." or are global action ids).
 */
std::vector<menu_entry_t> project_tree_menu(const project_menu_context_t& context);

} // namespace ts_ide
