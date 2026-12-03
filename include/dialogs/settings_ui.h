/**
 * @file dialogs/settings_ui.h
 * @brief Building blocks for settings pages in the reference look (titled separators, grey comments,
 *        browse / expandable fields, form spacing).
 */
#pragma once

#include <QString>

class QCheckBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QWidget;

namespace ts_ide::settings_ui
{

/** @brief Height of one form row in reference settings pages (logical px). */
constexpr int k_row_height = 30;

/** @brief Left indent of a comment below a check box (indicator + gap). */
constexpr int k_checkbox_indent = 24;

/**
 * @brief Creates a form layout with the reference spacing (label column left aligned, 30 px rows).
 * @return New, unparented layout.
 */
QFormLayout* form_layout();

/**
 * @brief Section title followed by a horizontal line ("UI Options ─────────").
 * @param title  Section title.
 * @param parent Parent widget.
 * @return Widget.
 */
QWidget* titled_separator(const QString& title, QWidget* parent = nullptr);

/**
 * @brief Small grey help text shown below a control.
 * @param text   Text (rich text allowed).
 * @param parent Parent widget.
 * @param indent Left indent in px (e.g. k_checkbox_indent to align with a check box's text).
 * @return Label.
 */
QLabel* comment_label(const QString& text, QWidget* parent = nullptr, int indent = 0);

/**
 * @brief Check box with a grey comment aligned to its text.
 * @param text    Check box text.
 * @param comment Comment below.
 * @param out     Receives the check box.
 * @param parent  Parent widget.
 * @return Container widget.
 */
QWidget* checkbox_with_comment(const QString& text, const QString& comment, QCheckBox** out,
                               QWidget* parent = nullptr);

/**
 * @brief Line edit with a folder button that opens a file / directory chooser.
 * @param out          Receives the line edit.
 * @param dialog_title Title of the chooser.
 * @param directory    True to choose a directory, false for a file.
 * @param parent       Parent widget.
 * @return Container widget.
 */
QWidget* browse_field(QLineEdit** out, const QString& dialog_title, bool directory = false,
                      QWidget* parent = nullptr);

/**
 * @brief Line edit with an expand button that edits the value in a multi-line popup (like "CMake options").
 * @param out          Receives the line edit.
 * @param dialog_title Title of the popup.
 * @param parent       Parent widget.
 * @return Container widget.
 */
QWidget* expandable_field(QLineEdit** out, const QString& dialog_title, QWidget* parent = nullptr);

/**
 * @brief Applies reference spacing metrics to a settings page: page margins, 8 px between form rows,
 *        12 px label gap, at least 4 px between stacked options. Explicitly larger values are kept.
 * @param page Page root widget.
 */
void normalize_metrics(QWidget* page);

} // namespace ts_ide::settings_ui
