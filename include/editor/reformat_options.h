/**
 * @file editor/reformat_options.h
 * @brief Options of a "Reformat Code" run and the remembered options of the last run (the reference's
 *        LayoutCodeOptions and LastRunReformatCodeOptionsProvider).
 */
#pragma once

#include <QString>

namespace ts_ide
{

/**
 * @brief Which text a reformat run processes.
 */
enum class e_text_range_type
{
    whole_file,       ///< The whole file.
    selected_text,    ///< The editor selection.
    vcs_changed_text, ///< Lines changed since the last revision.
};

/**
 * @brief Options of one reformat run.
 */
struct layout_code_options_t
{
    e_text_range_type range = e_text_range_type::whole_file; ///< Processed text.
    bool optimize_imports = false;                           ///< Optimize imports first.
    bool rearrange_code = false;                             ///< Rearrange entries.
    bool code_cleanup = false;                               ///< Apply code cleanup.
    bool do_not_keep_line_breaks = false;                    ///< Recompute kept line breaks.
};

/**
 * @brief The options of the last reformat dialog run, stored in QSettings under the reference's keys.
 */
namespace last_run_reformat_options
{

/** @return Last "Optimize imports" state. */
bool optimize_imports();

/**
 * @brief Stores the "Optimize imports" state.
 * @param value New state.
 */
void save_optimize_imports(bool value);

/**
 * @brief Returns the last "Rearrange code" state of a language (file dialog).
 * @param language Language display name.
 * @return Stored state.
 */
bool rearrange_code(const QString& language);

/**
 * @brief Stores the "Rearrange code" state of a language (file dialog).
 * @param language Language display name.
 * @param value    New state.
 */
void save_rearrange_code(const QString& language, bool value);

/** @return Last "Rearrange entries" state of the directory and files dialogs. */
bool last_rearrange_code();

/**
 * @brief Stores the "Rearrange entries" state of the directory and files dialogs.
 * @param value New state.
 */
void save_last_rearrange_code(bool value);

/** @return Last "Code cleanup" state. */
bool code_cleanup();

/**
 * @brief Stores the "Code cleanup" state.
 * @param value New state.
 */
void save_code_cleanup(bool value);

/** @return VCS changed text if the last run processed only changed text, else the whole file. */
e_text_range_type text_range_type();

/**
 * @brief Stores whether the last run processed only VCS changed text.
 * @param value New state.
 */
void save_process_vcs_changed_text(bool value);

/** @return Last "Do not keep line breaks" state. */
bool do_not_keep_line_breaks();

/**
 * @brief Stores the "Do not keep line breaks" state.
 * @param value New state.
 */
void save_do_not_keep_line_breaks(bool value);

/**
 * @brief Returns the options a plain "Reformat Code" (Ctrl+Alt+L) run uses: the stored scope, optimize imports
 *        and rearrange state (code cleanup and line breaks are not carried over, as in the reference).
 * @param language Language display name.
 * @return Options.
 */
layout_code_options_t last_run_options(const QString& language);

} // namespace last_run_reformat_options

/**
 * @brief Display name of a file's language, used for the per-language rearrange key.
 * @param file_path File path.
 * @return Name such as "C/C++" or "Python".
 */
QString language_display_name(const QString& file_path);

} // namespace ts_ide
