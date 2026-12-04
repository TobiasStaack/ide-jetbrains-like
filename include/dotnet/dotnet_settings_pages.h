/**
 * @file dotnet/dotnet_settings_pages.h
 * @brief Settings pages of the .NET support without a counterpart in the other languages: Code Style › C# ›
 *        File Layout, Code Cleanup profiles and the C# inlay hints pages.
 */
#pragma once

#include <QString>
#include <QStringList>

#include <vector>

namespace ts_ide
{

class c_settings_dialog;

/**
 * @brief One Code Cleanup profile.
 */
struct code_cleanup_profile_t
{
    QString name;          ///< Profile name ("Built-in: Full Cleanup").
    bool built_in = false; ///< Built-in profiles are read-only.
    QStringList tasks;     ///< Enabled task identifiers (see code_cleanup_tasks()).
};

/**
 * @brief Task identifiers and texts of a Code Cleanup profile, in the reference order.
 * @return Pairs of identifier and text; identifiers starting with '#' are group captions.
 */
const std::vector<std::pair<QString, QString>>& code_cleanup_tasks();

/**
 * @brief Loads the Code Cleanup profiles (built-in ones first).
 * @return Profiles.
 */
std::vector<code_cleanup_profile_t> load_code_cleanup_profiles();

/**
 * @brief Name of the profile used by "Code Cleanup" without asking (Settings › Editor › Code Cleanup).
 * @return Profile name.
 */
QString default_code_cleanup_profile();

/**
 * @brief "dotnet format" invocations that carry out a profile.
 * @param profile Profile.
 * @return One argument list (after "dotnet format") per subcommand, in execution order.
 */
std::vector<QStringList> code_cleanup_commands(const code_cleanup_profile_t& profile);

/**
 * @brief Registers the .NET settings pages.
 * @param dialog Settings dialog.
 */
void register_dotnet_settings_pages(c_settings_dialog* dialog);

} // namespace ts_ide
