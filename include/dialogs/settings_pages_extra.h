/**
 * @file dialogs/settings_pages_extra.h
 * @brief Keymap, Plugins, Version Control, Tools and Advanced Settings pages (JetBrains layout).
 */
#pragma once

#include <QString>

namespace ts_ide
{

class c_settings_dialog;

namespace settings_pages
{
/** @brief Registers every page of this module (call once from the dialog constructor). */
void register_extra_pages(c_settings_dialog* dialog, const QString& project_root);

void register_keymap_page(c_settings_dialog* dialog);                                ///< settings_pages_keymap.cpp
void register_plugins_page(c_settings_dialog* dialog);                               ///< settings_pages_plugins.cpp
void register_vcs_pages(c_settings_dialog* dialog, const QString& project_root);     ///< settings_pages_vcs.cpp
void register_tools_pages(c_settings_dialog* dialog, const QString& project_root);   ///< settings_pages_tools.cpp
void register_advanced_page(c_settings_dialog* dialog);                              ///< settings_pages_advanced.cpp
} // namespace settings_pages

} // namespace ts_ide
