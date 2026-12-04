/**
 * @file widgets/run_widget_popup.cpp
 * @brief Implementation of the run widget popup rows and c_run_widget_history.
 */
#include "widgets/run_widget_popup.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <map>
#include <set>

namespace ts_ide
{

namespace
{

/**
 * @brief Translates a text in the run widget context.
 * @param text Source text.
 * @return Translated text.
 */
QString tr_run(const char* text)
{
    return QCoreApplication::translate("run_widget", text);
}

/**
 * @brief One executor of the reference (Executor.EXECUTOR_EXTENSION_NAME order in the reference build).
 */
struct executor_t
{
    const char* id;            ///< Executor id passed to the handler.
    const char* configuration; ///< Start text for a named configuration ("%1" = quoted name).
    const char* current_file;  ///< Start text for the current file.
    bool in_toolbar;           ///< Shown as a toolbar button / inline action, so popups leave it out.
};

/** @brief Executors in the order the reference lists them. */
const executor_t c_executors[] = {
    { "run", QT_TRANSLATE_NOOP("run_widget", "Run %1"), QT_TRANSLATE_NOOP("run_widget", "Run"), true },
    { "debug", QT_TRANSLATE_NOOP("run_widget", "Debug %1"), QT_TRANSLATE_NOOP("run_widget", "Debug"), true },
    { "coverage", QT_TRANSLATE_NOOP("run_widget", "Run %1 with Coverage"),
      QT_TRANSLATE_NOOP("run_widget", "Run with Coverage"), false },
    { "valgrind", QT_TRANSLATE_NOOP("run_widget", "Run %1 with Valgrind Memcheck"),
      QT_TRANSLATE_NOOP("run_widget", "Run Valgrind Memcheck"), false },
    { "profile", QT_TRANSLATE_NOOP("run_widget", "Profile %1"), QT_TRANSLATE_NOOP("run_widget", "Profile"), false },
};

/**
 * @brief Quotes a configuration name like the reference start texts ('name').
 * @param name Name.
 * @return Quoted name.
 */
QString quoted(const QString& name)
{
    return QStringLiteral("'%1'").arg(name);
}

/**
 * @brief Inline Run and Debug buttons of a popup row (the reference RunSpecifiedConfigExecutorAction inlines).
 * @param name    Configuration name ("" = current file).
 * @param handler Callbacks.
 * @return Inline actions.
 */
std::vector<list_popup_inline_t> run_debug_inlines(const QString& name, const run_widget_handler_t& handler)
{
    std::vector<list_popup_inline_t> result;
    const QString target = name.isEmpty() ? QString() : quoted(name);
    list_popup_inline_t run;
    run.icon = c_icon_painter::make_icon(e_icon::run, &palette_t::run_widget_run);
    run.tooltip = name.isEmpty() ? tr_run("Run") : tr_run("Run %1").arg(target);
    run.on_triggered = [handler, name]() { handler.execute(name, QStringLiteral("run")); };
    result.push_back(run);
    list_popup_inline_t debug;
    debug.icon = c_icon_painter::make_icon(e_icon::debug, &palette_t::run_widget_icon);
    debug.tooltip = name.isEmpty() ? tr_run("Debug") : tr_run("Debug %1").arg(target);
    debug.on_triggered = [handler, name]() { handler.execute(name, QStringLiteral("debug")); };
    result.push_back(debug);
    return result;
}

/**
 * @brief Rows of the configuration sub-popup and the More popup (the reference SelectConfigAction default children).
 * @param config    Configuration.
 * @param handler   Callbacks.
 * @param with_pin  Adds Pin / Unpin (the run configuration popup only).
 * @param is_pinned Current pin state.
 * @return Rows.
 */
std::vector<list_popup_item_t> configuration_actions(const run_widget_config_t& config,
                                                     const run_widget_handler_t& handler, bool with_pin, bool is_pinned)
{
    std::vector<list_popup_item_t> rows;
    const QString name = config.name;
    for (const executor_t& executor : c_executors)
    {
        if (executor.in_toolbar)
        {
            continue;
        }
        list_popup_item_t row;
        row.text = tr_run(executor.configuration).arg(quoted(name));
        const QString id = QString::fromLatin1(executor.id);
        row.on_triggered = [handler, name, id]() { handler.execute(name, id); };
        rows.push_back(row);
    }
    rows.push_back(list_popup_item_t::make_separator(tr_run("Configuration")));
    list_popup_item_t edit;
    edit.text = tr_run("Edit…");
    edit.on_triggered = [handler, name]() { handler.edit(name); };
    rows.push_back(edit);
    if (config.temporary)
    {
        list_popup_item_t save;
        save.text = tr_run("Save Configuration");
        save.on_triggered = [handler, name]() { handler.save_temporary(name); };
        rows.push_back(save);
    }
    list_popup_item_t remove;
    remove.text = tr_run("Delete");
    remove.on_triggered = [handler, name]() { handler.remove(name); };
    rows.push_back(remove);
    if (with_pin)
    {
        list_popup_item_t pin;
        pin.text = is_pinned ? tr_run("Unpin") : tr_run("Pin");
        pin.on_triggered = [handler, name]() { handler.toggle_pin(name); };
        rows.push_back(pin);
    }
    return rows;
}

/**
 * @brief Rows of the "Current File" sub-popup and the More popup without a selection.
 * @param handler Callbacks.
 * @return Rows.
 */
std::vector<list_popup_item_t> current_file_actions(const run_widget_handler_t& handler)
{
    std::vector<list_popup_item_t> rows;
    for (const executor_t& executor : c_executors)
    {
        if (executor.in_toolbar)
        {
            continue;
        }
        list_popup_item_t row;
        row.text = tr_run(executor.current_file);
        const QString id = QString::fromLatin1(executor.id);
        row.on_triggered = [handler, id]() { handler.execute(QString(), id); };
        rows.push_back(row);
    }
    rows.push_back(list_popup_item_t::make_separator());
    list_popup_item_t parameters;
    parameters.text = tr_run("Run with Parameters…");
    parameters.on_triggered = handler.run_current_file_with_parameters;
    rows.push_back(parameters);
    return rows;
}

/**
 * @brief One configuration row of the run configuration popup (the reference createRunConfigurationWithInlines).
 * @param config    Configuration.
 * @param handler   Callbacks.
 * @param is_pinned Pin state.
 * @return Row.
 */
list_popup_item_t configuration_row(const run_widget_config_t& config, const run_widget_handler_t& handler,
                                    bool is_pinned)
{
    list_popup_item_t row;
    row.text = config.name;
    // The reference draws temporary configurations with a translucent icon.
    row.icon = c_icon_painter::svg_icon(config.type_icon, 16, config.temporary ? 0.5 : 1.0);
    row.perform_group = true;
    const QString name = config.name;
    row.on_triggered = [handler, name]() { handler.select(name); };
    row.inline_actions = run_debug_inlines(name, handler);
    row.children = [config, handler, is_pinned]() { return configuration_actions(config, handler, true, is_pinned); };
    return row;
}

/**
 * @brief Finds a configuration by name.
 * @param state State.
 * @param name  Name.
 * @return Configuration or nullptr.
 */
const run_widget_config_t* find_config(const run_widget_state_t& state, const QString& name)
{
    for (const run_widget_config_t& c : state.configurations)
    {
        if (c.name == name)
        {
            return &c;
        }
    }
    return nullptr;
}

} // namespace

std::vector<list_popup_item_t> run_configurations_popup_items(const run_widget_state_t& state,
                                                              const run_widget_handler_t& handler)
{
    std::vector<list_popup_item_t> rows;
    std::set<QString> shown;

    // "Pinned" block.
    std::vector<const run_widget_config_t*> pinned;
    for (const QString& name : state.pinned)
    {
        if (const run_widget_config_t* c = find_config(state, name))
        {
            pinned.push_back(c);
        }
    }
    if (!pinned.empty())
    {
        rows.push_back(list_popup_item_t::make_separator(tr_run("Pinned")));
        for (const run_widget_config_t* c : pinned)
        {
            list_popup_item_t row = configuration_row(*c, handler, true);
            row.hint = c->folder;
            rows.push_back(row);
            shown.insert(c->name);
        }
        rows.push_back(list_popup_item_t::make_separator());
    }

    // "Recent Configurations" block with the "All Configurations" toggle once the list is long enough.
    std::vector<const run_widget_config_t*> recents;
    for (const QString& name : state.history)
    {
        if (static_cast<int>(recents.size()) >= std::max(state.recent_limit, 0))
        {
            break;
        }
        if (state.pinned.contains(name))
        {
            continue;
        }
        if (const run_widget_config_t* c = find_config(state, name))
        {
            recents.push_back(c);
        }
    }
    const int count = static_cast<int>(state.configurations.size());
    const bool with_toggle = (!recents.empty() || !pinned.empty()) && count >= state.recent_limit;
    if (with_toggle)
    {
        rows.push_back(list_popup_item_t::make_separator(tr_run("Recent Configurations")));
        for (const run_widget_config_t* c : recents)
        {
            list_popup_item_t row = configuration_row(*c, handler, false);
            row.hint = c->folder;
            rows.push_back(row);
            shown.insert(c->name);
        }
        rows.push_back(list_popup_item_t::make_separator());
        list_popup_item_t toggle;
        toggle.text = tr_run("All Configurations");
        toggle.hint = QString::number(count);
        toggle.icon = c_icon_painter::svg_icon(state.all_expanded ? QStringLiteral("chevron_down")
                                                                  : QStringLiteral("chevron_right"));
        toggle.keep_open = true;
        toggle.on_triggered = handler.toggle_all;
        rows.push_back(toggle);
    }

    // One block per configuration type, folders as sub-popups, a separator after each block. Behind the toggle,
    // the blocks are hidden unless it is expanded; configurations already shown above stay out of the list.
    if (!with_toggle || state.all_expanded)
    {
        std::vector<QString> type_order;
        std::map<QString, std::vector<const run_widget_config_t*>> by_type;
        for (const run_widget_config_t& c : state.configurations)
        {
            if (by_type.find(c.type_name) == by_type.end())
            {
                type_order.push_back(c.type_name);
            }
            by_type[c.type_name].push_back(&c);
        }
        for (const QString& type : type_order)
        {
            std::vector<QString> folder_order;
            std::map<QString, std::vector<run_widget_config_t>> folders;
            bool any = false;
            for (const run_widget_config_t* c : by_type[type])
            {
                if (c->folder.isEmpty())
                {
                    if (with_toggle && shown.count(c->name))
                    {
                        continue;
                    }
                    rows.push_back(configuration_row(*c, handler, state.pinned.contains(c->name)));
                    any = true;
                }
                else
                {
                    if (folders.find(c->folder) == folders.end())
                    {
                        folder_order.push_back(c->folder);
                    }
                    folders[c->folder].push_back(*c);
                }
            }
            for (const QString& folder : folder_order)
            {
                list_popup_item_t row;
                row.text = folder;
                row.icon = c_icon_painter::svg_icon(QStringLiteral("folder"));
                const std::vector<run_widget_config_t> members = folders[folder];
                const QStringList pins = state.pinned;
                row.children = [members, handler, pins]()
                {
                    std::vector<list_popup_item_t> result;
                    for (const run_widget_config_t& c : members)
                    {
                        result.push_back(configuration_row(c, handler, pins.contains(c.name)));
                    }
                    return result;
                };
                rows.push_back(row);
                any = true;
            }
            if (any)
            {
                rows.push_back(list_popup_item_t::make_separator());
            }
        }
    }

    if (state.show_current_file)
    {
        list_popup_item_t current;
        current.text = tr_run("Current File");
        current.perform_group = true;
        current.on_triggered = [handler]() { handler.select(QString()); };
        current.inline_actions = run_debug_inlines(QString(), handler);
        current.children = [handler]() { return current_file_actions(handler); };
        rows.push_back(current);
    }
    if (!rows.empty() && !rows.back().separator)
    {
        rows.push_back(list_popup_item_t::make_separator());
    }
    list_popup_item_t edit;
    edit.text = tr_run("Edit Configurations…");
    edit.on_triggered = [handler]() { handler.edit(QString()); };
    rows.push_back(edit);
    return rows;
}

std::vector<list_popup_item_t> profile_popup_items(const run_widget_state_t& state, const run_widget_handler_t& handler)
{
    std::vector<list_popup_item_t> rows;
    rows.push_back(list_popup_item_t::make_separator(tr_run("CMake Profiles")));
    for (const QString& profile : state.profiles)
    {
        list_popup_item_t row;
        // The reference trims profile names in the middle to 40 characters.
        row.text = profile.size() > 40 ? profile.left(19) + QStringLiteral("…") + profile.right(20) : profile;
        row.checked = profile == state.current_profile;
        row.on_triggered = [handler, profile]() { handler.select_profile(profile); };
        list_popup_inline_t settings;
        settings.icon = c_icon_painter::svg_icon(QStringLiteral("settings"));
        settings.tooltip = tr_run("Open Settings");
        settings.on_triggered = [handler, profile]() { handler.open_profile_settings(profile); };
        row.inline_actions.push_back(settings);
        rows.push_back(row);
    }
    rows.push_back(list_popup_item_t::make_separator());
    list_popup_item_t edit;
    edit.text = tr_run("Edit %1…").arg(tr_run("CMake Profiles"));
    edit.on_triggered = [handler]() { handler.open_profile_settings(QString()); };
    rows.push_back(edit);
    return rows;
}

std::vector<list_popup_item_t> more_popup_items(const run_widget_state_t& state, const run_widget_handler_t& handler)
{
    if (const run_widget_config_t* c = find_config(state, state.selected))
    {
        return configuration_actions(*c, handler, false, false);
    }
    if (state.show_current_file)
    {
        return current_file_actions(handler);
    }
    return {};
}

void c_run_widget_history::load(const QString& project_root)
{
    m_root = project_root;
    m_history.clear();
    m_pinned.clear();
    m_all_expanded = false;
    if (project_root.isEmpty())
    {
        return;
    }
    QFile file(QDir(project_root).filePath(QStringLiteral(".tside/run_widget.json")));
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue& v : root.value(QStringLiteral("history")).toArray())
    {
        m_history << v.toString();
    }
    for (const QJsonValue& v : root.value(QStringLiteral("pinned")).toArray())
    {
        m_pinned << v.toString();
    }
    m_all_expanded = root.value(QStringLiteral("allConfigurationsExpanded")).toBool();
}

void c_run_widget_history::register_start(const QString& name)
{
    if (name.isEmpty())
    {
        return;
    }
    m_history.removeAll(name);
    m_history.prepend(name);
    while (m_history.size() > 50)
    {
        m_history.removeLast();
    }
    save();
}

void c_run_widget_history::toggle_pin(const QString& name)
{
    if (m_pinned.contains(name))
    {
        m_pinned.removeAll(name);
    }
    else
    {
        m_pinned << name;
    }
    save();
}

void c_run_widget_history::toggle_all()
{
    m_all_expanded = !m_all_expanded;
    save();
}

void c_run_widget_history::retain(const QStringList& existing)
{
    const QStringList history = m_history;
    const QStringList pinned = m_pinned;
    m_history.erase(std::remove_if(m_history.begin(), m_history.end(),
                                   [&existing](const QString& n) { return !existing.contains(n); }),
                    m_history.end());
    m_pinned.erase(std::remove_if(m_pinned.begin(), m_pinned.end(),
                                  [&existing](const QString& n) { return !existing.contains(n); }),
                   m_pinned.end());
    if (history != m_history || pinned != m_pinned)
    {
        save();
    }
}

void c_run_widget_history::save() const
{
    if (m_root.isEmpty())
    {
        return;
    }
    QDir(m_root).mkpath(QStringLiteral(".tside"));
    QJsonObject root;
    root.insert(QStringLiteral("history"), QJsonArray::fromStringList(m_history));
    root.insert(QStringLiteral("pinned"), QJsonArray::fromStringList(m_pinned));
    root.insert(QStringLiteral("allConfigurationsExpanded"), m_all_expanded);
    QSaveFile file(QDir(m_root).filePath(QStringLiteral(".tside/run_widget.json")));
    if (file.open(QIODevice::WriteOnly))
    {
        file.write(QJsonDocument(root).toJson());
        file.commit();
    }
}

} // namespace ts_ide
