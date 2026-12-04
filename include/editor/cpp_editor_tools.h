/**
 * @file editor/cpp_editor_tools.h
 * @brief Text-based C/C++ editor tooling of the reference: Surround With (Ctrl+Alt+T), Unwrap/Remove
 *        (Ctrl+Shift+Delete) and live templates (Ctrl+J, Tab expansion with tab stops).
 */
#pragma once

#include <QString>
#include <vector>

class QWidget;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief Text-based "Introduce" refactorings that clangd does not offer.
 */
enum class e_cpp_introduce
{
    constant,   ///< Introduce Constant (static constexpr auto at file scope).
    type_alias, ///< Introduce Typedef (using alias).
    define      ///< Introduce Define (#define after the includes).
};

/**
 * @brief One live template.
 */
struct cpp_live_template_t
{
    QString abbreviation; ///< Text typed before Tab / chosen in Ctrl+J.
    QString description;  ///< Description shown in the Ctrl+J popup.
    QString text;         ///< Body; "$NAME:default$" are variables, "$END$" is the final caret, "\t" is one indent.
};

/**
 * @brief Returns the built-in C/C++ live templates.
 * @return Templates sorted by abbreviation.
 */
const std::vector<cpp_live_template_t>& cpp_live_templates();

/**
 * @brief Shows the "Surround With" popup for the selection (or the caret line).
 * @param editor Editor.
 * @param parent Popup owner.
 */
void cpp_surround_with(c_code_editor* editor, QWidget* parent);

/**
 * @brief Shows the "Unwrap/Remove" popup for the statements enclosing the caret.
 * @param editor Editor.
 * @param parent Popup owner.
 * @return False if there is nothing to unwrap at the caret.
 */
bool cpp_unwrap_remove(c_code_editor* editor, QWidget* parent);

/**
 * @brief "Insert Live Template" (Ctrl+J): expands the abbreviation before the caret or shows the template list.
 * @param editor Editor.
 * @param parent Popup owner.
 */
void cpp_insert_live_template(c_code_editor* editor, QWidget* parent);

/**
 * @brief Inserts a template at the caret, replacing the selection, and starts its tab-stop session.
 * @param editor   Editor.
 * @param entry    Template.
 * @param replace  Number of characters before the caret to replace (the typed abbreviation).
 */
void cpp_expand_template(c_code_editor* editor, const cpp_live_template_t& entry, int replace);

/**
 * @brief Introduces a constant, type alias or macro for the selected expression and replaces the selection.
 * @param editor Editor.
 * @param kind   What to introduce.
 * @param parent Parent of the name prompt.
 * @param error  Receives the error text.
 * @return False on error.
 */
bool cpp_introduce(c_code_editor* editor, e_cpp_introduce kind, QWidget* parent, QString& error);

/**
 * @brief Copy of C/C++ text with comments, string and character literals blanked (same length, newlines kept), for
 *        brace matching without a parser.
 * @param text Text.
 * @return Masked text.
 */
QString cpp_code_mask(const QString& text);

/**
 * @brief Returns the live templates that surround the selection ($SELECTION$).
 * @return Templates.
 */
const std::vector<cpp_live_template_t>& cpp_surround_templates();

/**
 * @brief "Surround with Live Template" (Ctrl+Alt+J) popup for the selection (or the caret line).
 * @param editor Editor.
 * @param parent Popup owner.
 */
void cpp_surround_with_live_template(c_code_editor* editor, QWidget* parent);

/**
 * @brief Enables Tab expansion of live template abbreviations and tab-stop navigation on an editor.
 * @param editor Editor (C/C++ files only; other files are ignored at key time).
 */
void cpp_install_live_templates(c_code_editor* editor);

} // namespace ts_ide
