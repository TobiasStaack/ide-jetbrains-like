/**
 * @file core/user_prefs.h
 * @brief Global IDE preferences edited on the Keymap, Plugins, Version Control, Tools and Advanced Settings pages,
 *        plus the hooks the rest of the IDE reads them through.
 */
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <vector>

namespace ts_ide
{

/**
 * @brief Emits change notifications for preferences that live objects must re-read (keymap, external tools …).
 */
class c_prefs_notifier : public QObject
{
    Q_OBJECT

public:
    /** @return Process-wide instance. */
    static c_prefs_notifier* instance();

signals:
    /** @brief Keyboard shortcuts changed (menus re-label, window shortcuts re-bind). */
    void keymap_changed();

    /** @brief The external tool list changed. */
    void external_tools_changed();
};

/**
 * @brief Keymap: per-action shortcut overrides on top of the defaults from the menu model.
 */
namespace keymap
{
/**
 * @brief Effective shortcuts of an action.
 * @param id              Action id.
 * @param default_shortcut Shortcut from the menu model (may be empty).
 * @return Shortcuts in display order (may be empty).
 */
QStringList shortcuts(const QString& id, const QString& default_shortcut);

/**
 * @brief Replaces the shortcuts of an action.
 * @param id        Action id.
 * @param shortcuts New shortcuts.
 */
void set_shortcuts(const QString& id, const QStringList& shortcuts);

/**
 * @brief Removes the override of an action (back to the default).
 * @param id Action id.
 */
void reset(const QString& id);

/** @return Whether an action has a user override. */
bool is_modified(const QString& id);

/** @return All overrides as id → shortcuts ("" list = none). */
QHash<QString, QStringList> overrides();

/** @brief Replaces all overrides at once (Apply). */
void set_overrides(const QHash<QString, QStringList>& overrides);

/** @return Name of the active keymap ("Windows", "macOS", "Default for XWin" …). */
QString active_keymap();

/** @brief Changes the active keymap name. */
void set_active_keymap(const QString& name);
} // namespace keymap

/**
 * @brief Bundled "plugins" (language support modules) that can be switched off.
 */
namespace plugins
{
/** @return Whether the plugin with the given key is enabled. */
bool enabled(const QString& key);

/** @return Keys of disabled plugins. */
QStringList disabled();

/** @brief Stores the disabled plugin keys. */
void set_disabled(const QStringList& keys);
} // namespace plugins

/**
 * @brief Version control settings.
 */
namespace vcs
{
/** @return Git executable to run (custom path or "git"). */
QString git_executable();

/** @return Auto-detected git path (empty if not on PATH). */
QString detected_git();

/** @return Protected branch patterns of Settings › Version Control › Git (the reference
 * FORCE_PUSH_PROHIBITED_PATTERNS). */
QStringList protected_branch_patterns();
} // namespace vcs

/**
 * @brief One entry of Tools › External Tools.
 */
struct external_tool_t
{
    QString name;              ///< Name shown in the menu.
    QString group;             ///< Group (sub-menu) name.
    QString description;       ///< Description.
    QString program;           ///< Program.
    QString arguments;         ///< Arguments (macros allowed).
    QString working_directory; ///< Working directory (macros allowed).
    bool enabled = true;       ///< Shown in menus.
    bool synchronize = true;   ///< Synchronize files after execution.
    bool open_console = true;  ///< Open console for tool output.
};

namespace external_tools
{
/** @return Configured tools. */
std::vector<external_tool_t> load();

/** @brief Stores the tools and notifies listeners. */
void save(const std::vector<external_tool_t>& tools);
} // namespace external_tools

/**
 * @brief Tools › Terminal settings used by c_pty / the terminal tool window.
 */
namespace terminal
{
/** @return Custom shell path (empty = default). */
QString shell_path();

/** @return Default tab name ("Local"). */
QString tab_name();

/** @return Start directory (empty = project root). */
QString start_directory();

/** @return Extra environment "KEY=value;KEY2=value2". */
QString environment();

/** @return Whether a finished session closes its tab. */
bool close_on_exit();

/** @return Whether selecting text copies it to the clipboard. */
bool copy_on_selection();

/** @return Whether middle click pastes. */
bool paste_on_middle_click();

/** @return Audible bell. */
bool audible_bell();
} // namespace terminal

/**
 * @brief Tools › Actions on Save.
 */
namespace actions_on_save
{
/** @return Reformat code on save. */
bool reformat();

/** @return Optimize imports on save (not implemented by the formatter yet). */
bool optimize_imports();
} // namespace actions_on_save

/**
 * @brief Version Control › Commit.
 */
namespace commit_prefs
{
/** @return Clear the commit message after a successful commit. */
bool clear_initial_message();

/** @return Reformat staged files before commit. */
bool reformat_code();

/** @return Warn about TODO comments in the committed changes. */
bool check_todo();
} // namespace commit_prefs

/**
 * @brief Advanced Settings (generic key/value store under "advanced/").
 */
namespace advanced
{
/** @return Value of an advanced setting. */
QVariant value(const QString& key, const QVariant& fallback);
} // namespace advanced

} // namespace ts_ide
