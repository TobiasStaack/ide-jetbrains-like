/**
 * @file core/user_prefs.cpp
 * @brief Implementation of the global preference accessors.
 */
#include "core/user_prefs.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>

namespace ts_ide
{

static QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

c_prefs_notifier* c_prefs_notifier::instance()
{
    static c_prefs_notifier notifier;
    return &notifier;
}

// --- Keymap -----------------------------------------------------------------------------------------------------

namespace keymap
{
static const QString k_key = QStringLiteral("keymap/overrides");

QHash<QString, QStringList> overrides()
{
    QHash<QString, QStringList> result;
    const QJsonObject obj = QJsonDocument::fromJson(store().value(k_key).toByteArray()).object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
    {
        QStringList list;
        for (const QJsonValue& v : it.value().toArray())
        {
            list << v.toString();
        }
        result.insert(it.key(), list);
    }
    return result;
}

void set_overrides(const QHash<QString, QStringList>& map)
{
    QJsonObject obj;
    for (auto it = map.begin(); it != map.end(); ++it)
    {
        obj.insert(it.key(), QJsonArray::fromStringList(it.value()));
    }
    store().setValue(k_key, QJsonDocument(obj).toJson(QJsonDocument::Compact));
    emit c_prefs_notifier::instance()->keymap_changed();
}

QStringList shortcuts(const QString& id, const QString& default_shortcut)
{
    static QHash<QString, QStringList> cache;
    static bool loaded = false;
    if (!loaded)
    {
        cache = overrides();
        loaded = true;
        QObject::connect(c_prefs_notifier::instance(), &c_prefs_notifier::keymap_changed,
                         []() { cache = overrides(); });
    }
    if (!id.isEmpty())
    {
        const auto it = cache.constFind(id);
        if (it != cache.constEnd())
        {
            return it.value();
        }
    }
    // Menu defaults list alternative shortcuts separated by '|'; the first one is the displayed primary.
    return default_shortcut.isEmpty() ? QStringList() : default_shortcut.split(QLatin1Char('|'));
}

void set_shortcuts(const QString& id, const QStringList& list)
{
    QHash<QString, QStringList> map = overrides();
    map.insert(id, list);
    set_overrides(map);
}

void reset(const QString& id)
{
    QHash<QString, QStringList> map = overrides();
    map.remove(id);
    set_overrides(map);
}

bool is_modified(const QString& id)
{
    return overrides().contains(id);
}

QString active_keymap()
{
#ifdef Q_OS_WIN
    const QString fallback = QStringLiteral("Windows");
#elif defined(Q_OS_MACOS)
    const QString fallback = QStringLiteral("macOS");
#else
    const QString fallback = QStringLiteral("Default for XWin");
#endif
    return store().value(QStringLiteral("keymap/active"), fallback).toString();
}

void set_active_keymap(const QString& name)
{
    store().setValue(QStringLiteral("keymap/active"), name);
}
} // namespace keymap

// --- Plugins ----------------------------------------------------------------------------------------------------

namespace plugins
{
QStringList disabled()
{
    return store().value(QStringLiteral("plugins/disabled")).toStringList();
}

bool enabled(const QString& key)
{
    return !disabled().contains(key);
}

void set_disabled(const QStringList& keys)
{
    store().setValue(QStringLiteral("plugins/disabled"), keys);
}
} // namespace plugins

// --- VCS --------------------------------------------------------------------------------------------------------

namespace vcs
{
QString detected_git()
{
    return QStandardPaths::findExecutable(QStringLiteral("git"));
}

QString git_executable()
{
    const QString custom = store().value(QStringLiteral("vcs/git_path")).toString().trimmed();
    return custom.isEmpty() ? QStringLiteral("git") : custom;
}
} // namespace vcs

// --- External tools ---------------------------------------------------------------------------------------------

namespace external_tools
{
std::vector<external_tool_t> load()
{
    std::vector<external_tool_t> tools;
    const QJsonArray array = QJsonDocument::fromJson(store().value(QStringLiteral("tools/external")).toByteArray()).array();
    for (const QJsonValue& v : array)
    {
        const QJsonObject o = v.toObject();
        external_tool_t t;
        t.name = o.value(QStringLiteral("name")).toString();
        t.group = o.value(QStringLiteral("group")).toString();
        t.description = o.value(QStringLiteral("description")).toString();
        t.program = o.value(QStringLiteral("program")).toString();
        t.arguments = o.value(QStringLiteral("arguments")).toString();
        t.working_directory = o.value(QStringLiteral("working_directory")).toString();
        t.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        t.synchronize = o.value(QStringLiteral("synchronize")).toBool(true);
        t.open_console = o.value(QStringLiteral("open_console")).toBool(true);
        tools.push_back(t);
    }
    return tools;
}

void save(const std::vector<external_tool_t>& tools)
{
    QJsonArray array;
    for (const external_tool_t& t : tools)
    {
        array.append(QJsonObject { { QStringLiteral("name"), t.name },
                                   { QStringLiteral("group"), t.group },
                                   { QStringLiteral("description"), t.description },
                                   { QStringLiteral("program"), t.program },
                                   { QStringLiteral("arguments"), t.arguments },
                                   { QStringLiteral("working_directory"), t.working_directory },
                                   { QStringLiteral("enabled"), t.enabled },
                                   { QStringLiteral("synchronize"), t.synchronize },
                                   { QStringLiteral("open_console"), t.open_console } });
    }
    store().setValue(QStringLiteral("tools/external"), QJsonDocument(array).toJson(QJsonDocument::Compact));
    emit c_prefs_notifier::instance()->external_tools_changed();
}
} // namespace external_tools

// --- Terminal ---------------------------------------------------------------------------------------------------

namespace terminal
{
QString shell_path() { return store().value(QStringLiteral("terminal/shell_path")).toString().trimmed(); }
QString tab_name()
{
    const QString name = store().value(QStringLiteral("terminal/tab_name")).toString().trimmed();
    return name.isEmpty() ? QStringLiteral("Local") : name;
}
QString start_directory() { return store().value(QStringLiteral("terminal/start_directory")).toString().trimmed(); }
QString environment() { return store().value(QStringLiteral("terminal/environment")).toString(); }
bool close_on_exit() { return store().value(QStringLiteral("terminal/close_on_exit"), true).toBool(); }
bool copy_on_selection() { return store().value(QStringLiteral("terminal/copy_on_selection"), false).toBool(); }
bool paste_on_middle_click() { return store().value(QStringLiteral("terminal/paste_middle"), true).toBool(); }
bool audible_bell() { return store().value(QStringLiteral("terminal/bell"), true).toBool(); }
} // namespace terminal

// --- Actions on save / commit / advanced ------------------------------------------------------------------------

namespace actions_on_save
{
bool reformat() { return store().value(QStringLiteral("on_save/reformat"), false).toBool(); }
bool optimize_imports() { return store().value(QStringLiteral("on_save/optimize_imports"), false).toBool(); }
} // namespace actions_on_save

namespace commit_prefs
{
bool clear_initial_message() { return store().value(QStringLiteral("commit/clear_message"), false).toBool(); }
bool reformat_code() { return store().value(QStringLiteral("commit/reformat"), false).toBool(); }
bool check_todo() { return store().value(QStringLiteral("commit/check_todo"), true).toBool(); }
} // namespace commit_prefs

namespace advanced
{
QVariant value(const QString& key, const QVariant& fallback)
{
    return store().value(QStringLiteral("advanced/") + key, fallback);
}
} // namespace advanced

} // namespace ts_ide
