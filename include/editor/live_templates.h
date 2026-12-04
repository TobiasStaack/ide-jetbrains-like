/**
 * @file editor/live_templates.h
 * @brief Live template groups for every language (the reference Settings › Editor › Live Templates): built-in
 *        groups per language, user edits stored in the config directory, the file context of each group and the
 *        settings pages. Expansion is done by the engine in editor/cpp_editor_tools.
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

class QWidget;

namespace ts_ide
{

/**
 * @brief One live template of a group.
 */
struct live_template_t
{
    QString group;        ///< Group name ("C/C++", "Java", ...).
    QString abbreviation; ///< Abbreviation expanded with Tab.
    QString description;  ///< Description.
    QString text;         ///< Body: "$NAME:default$" variables, "$END$", "$SELECTION$", "\t" for one indent.
    bool enabled = true;  ///< Unchecked templates are not expanded.
};

/**
 * @brief Returns the group names in the reference order.
 * @return Group names.
 */
QStringList live_template_groups();

/**
 * @brief Returns the file extensions a group applies to (its context).
 * @param group Group name.
 * @return Lower case suffixes; "CMakeLists.txt" style names are matched by full name.
 */
QStringList live_template_context(const QString& group);

/**
 * @brief Returns the built-in templates.
 * @return Templates of every group.
 */
QList<live_template_t> default_live_templates();

/**
 * @brief Returns the effective templates (built-ins merged with the user's edits).
 * @return Templates of every group.
 */
QList<live_template_t> live_templates();

/**
 * @brief Stores the effective templates (only differences to the built-ins are written).
 * @param templates Templates of every group.
 */
void save_live_templates(const QList<live_template_t>& templates);

/**
 * @brief Returns the enabled templates usable in a file.
 * @param path     File path.
 * @param surround True for templates containing $SELECTION$, false for the others.
 * @return Templates sorted by abbreviation.
 */
QList<live_template_t> live_templates_for_file(const QString& path, bool surround);

/**
 * @brief Creates the Live Templates settings page: a check tree of groups and templates with the template
 *        editor (abbreviation, description, text) below it.
 * @param only_group Show only this group (the C/C++ page), or every group when empty.
 * @return Page widget.
 */
QWidget* create_live_templates_page(const QString& only_group);

} // namespace ts_ide
