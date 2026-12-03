/**
 * @file dialogs/settings_spec_page.h
 * @brief Builds a settings page from a compact text transcription of a reference page.
 *
 * Used for pages whose content is transcribed 1:1 from reference screenshots and only stored (no IDE behaviour).
 * Syntax, one element per line; two leading spaces = one indentation level (24 px):
 *
 * | Line                         | Result                                                         |
 * |------------------------------|----------------------------------------------------------------|
 * | `## Title`                   | titled separator                                               |
 * | `[x] Text` / `[ ] Text`      | check box (checked / unchecked)                                |
 * | `(o) Text` / `( ) Text`      | radio button; consecutive radios form one group                |
 * | `text: Paragraph`            | plain wrapped label                                            |
 * | `-- Comment`                 | grey comment line                                              |
 * | `grid N: a ¦ b ¦ …`          | check boxes in N columns (segments use the inline syntax)      |
 * | `table: A ¦ B ; Empty text`  | list toolbar (+ − ✎) and table with columns / empty text       |
 * | `row: a ¦ b`                 | row of the previous table                                      |
 * | `code: …`                    | one line of a read-only code block (consecutive lines join)    |
 * | anything else                | inline row: segments separated by ` ¦ `                        |
 *
 * Inline segments: `Label:` (label), `[x] T`, `(o) T`, `<Value>` / `<A|*B|C>` (combo, * = current),
 * `[[text]]` (text field), `{12}` (number field), `~grey~` (comment), `@Link@` (link), `?` (help icon),
 * otherwise plain text.
 */
#pragma once

#include <QString>

#include <functional>

class QWidget;

namespace ts_ide::spec_page
{

/** @brief Called for every value widget with a stable key (for storing the value). */
using binder_t = std::function<void(QWidget* widget, const QString& key)>;

/**
 * @brief Builds a page.
 * @param spec       Transcription (see file comment).
 * @param key_prefix Prefix of the stored keys (e.g. the page path).
 * @param bind       Binder for value widgets.
 * @return Page widget.
 */
QWidget* build(const QString& spec, const QString& key_prefix, const binder_t& bind);

} // namespace ts_ide::spec_page
