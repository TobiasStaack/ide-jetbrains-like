/**
 * @file dialogs/settings_pages_misc.h
 * @brief reference settings pages transcribed 1:1 from reference 2026.3 (Build, Execution, Deployment; Languages &
 *        Frameworks other than C/C++; Tools). They store their values; the IDE uses only some of them.
 */
#pragma once

#include <QString>

namespace ts_ide
{
class c_settings_dialog;
}

namespace ts_ide::extra_pages
{

/** @brief Build, Execution, Deployment › Toolchains › Custom Compiler. */
void custom_compiler(c_settings_dialog* dialog, const QString& project_root);

/** @brief Build, Execution, Deployment › CMake › Python Integration. */
void cmake_children(c_settings_dialog* dialog);

/** @brief Build, Execution, Deployment › Meson. */
void meson(c_settings_dialog* dialog, const QString& project_root);

/** @brief Build, Execution, Deployment › Python Interpreter, Build Tools (+ Make, Cargo). */
void after_makefile(c_settings_dialog* dialog);

/** @brief Build, Execution, Deployment › Coverage … Run Targets. */
void after_build_tools(c_settings_dialog* dialog);

/** @brief Languages & Frameworks pages after C/C++ (QML … XSLT File Associations). */
void languages(c_settings_dialog* dialog);

/** @brief Tools › CSV Formats, Database (+children), Diagrams, Diff & Merge (+ External Diff Tools). */
void tools_before_external(c_settings_dialog* dialog);

/** @brief Tools › Features Suggester … Startup Tasks. */
void tools_before_terminal(c_settings_dialog* dialog);

/** @brief Tools › Web Browsers and Preview, XPath Viewer. */
void tools_after_terminal(c_settings_dialog* dialog);

} // namespace ts_ide::extra_pages
