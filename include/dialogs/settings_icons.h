/**
 * @file dialogs/settings_icons.h
 * @brief JetBrains-style SVG icons and icon buttons for settings pages (list toolbars, field buttons, status lines).
 */
#pragma once

#include <QIcon>
#include <QString>

class QLabel;
class QToolButton;
class QWidget;

namespace ts_ide::settings_icons
{

/**
 * @brief Loads ":/icons/<name>.svg" tinted with the theme icon colour (keeps coloured icons like "success").
 * @param name Resource base name ("add", "remove", "move_up", "browse_folder" ...).
 * @param size Logical size in px.
 * @return Icon (normal + disabled state).
 */
QIcon icon(const QString& name, int size = 16);

/**
 * @brief Flat 22 px toolbar button showing an SVG icon (list toolbars: + − copy ↑ ↓).
 * @param parent Parent widget.
 * @param name   Icon resource name.
 * @param tip    Tooltip (shortcut in parentheses like JetBrains: "Add (Alt+Insert)").
 * @return Button.
 */
QToolButton* tool_button(QWidget* parent, const QString& name, const QString& tip);

/**
 * @brief Small square button at the right edge of a field (browse folder, expand, edit list).
 * @param parent Parent widget.
 * @param name   Icon resource name.
 * @param tip    Tooltip.
 * @return Button.
 */
QToolButton* field_button(QWidget* parent, const QString& name, const QString& tip);

/**
 * @brief Maps a legacy text glyph (+ − ⧉ ↑ ↓ 📁 ⤢ 📄 ⟲ ↶) to the matching icon resource name.
 * @param glyph Button text.
 * @return Icon name or empty.
 */
QString glyph_icon(const QString& glyph);

/**
 * @brief Gives a button showing a legacy glyph the matching SVG icon (no-op for other texts).
 * @param button Button.
 */
void apply_glyph_icon(QToolButton* button);

/**
 * @brief Sets a "✓ Version: 4.4.2" style status line (green check / red cross icon + text) on a rich-text label.
 * @param label Label.
 * @param ok    Success state.
 * @param text  Text after the icon.
 */
void set_status(QLabel* label, bool ok, const QString& text);

} // namespace ts_ide::settings_icons
