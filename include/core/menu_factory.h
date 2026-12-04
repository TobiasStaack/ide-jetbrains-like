/**
 * @file core/menu_factory.h
 * @brief Turns declarative menu_entry_t data into live QMenu / QMenuBar objects.
 */
#pragma once

#include "core/menu_model.h"

#include <QAction>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <functional>

class QMenu;
class QMenuBar;
class QWidget;

namespace ts_ide
{

/**
 * @brief Builds menus and dispatches triggered actions to a single handler.
 */
class c_menu_factory : public QObject
{
    Q_OBJECT

public:
    /// Callback invoked with the action id of a triggered entry.
    using action_handler_t = std::function<void(const QString& id)>;
    /// Callback deciding whether entries with the given state are enabled.
    using state_query_t = std::function<bool(e_menu_state state)>;
    /// Callback returning the current entries of a dynamic placeholder (id "dynamic:<name>").
    using dynamic_provider_t = std::function<std::vector<menu_entry_t>(const QString& id)>;
    /// Callback refining the state of one action like the reference's AnAction.update(); it may only narrow the
    /// enabled and visible flags computed from the entry's e_menu_state rules.
    using action_query_t = std::function<void(const QString& id, bool& enabled, bool& visible)>;

    /**
     * @brief Creates the factory.
     * @param handler Action dispatcher.
     * @param query   Enablement query evaluated each time a menu is shown.
     * @param parent  QObject parent.
     */
    c_menu_factory(action_handler_t handler, state_query_t query, QObject* parent = nullptr);

    /**
     * @brief Fills a menu with the given entries (recursively).
     * @param menu    Target menu; existing actions are kept.
     * @param entries Entries to append.
     */
    void populate(QMenu* menu, const std::vector<menu_entry_t>& entries);

    /**
     * @brief Creates a stand-alone popup menu.
     * @param entries Entries of the menu.
     * @param parent  Parent widget (owner of the menu).
     * @return Newly created menu.
     */
    QMenu* create_menu(const std::vector<menu_entry_t>& entries, QWidget* parent);

    /**
     * @brief Fills a menu bar with all main menus.
     * @param bar Target menu bar.
     */
    void populate_menu_bar(QMenuBar* bar);

    /**
     * @brief Registers window-wide keyboard shortcuts for every main-menu entry with an id.
     *
     * Shortcuts the editor handles natively (Ctrl+C, Tab, ...) are skipped.
     * @param window Widget that receives the shortcut actions.
     */
    void bind_shortcuts(QWidget* window);

    /**
     * @brief Sets the provider of dynamic entries (Run configurations, Recent Projects).
     *
     * Entries whose id starts with "dynamic:" are placeholders; each time their menu opens, the provider's entries
     * are inserted in their place, like the reference's dynamic action groups.
     * @param provider Provider callback.
     */
    void set_dynamic_provider(dynamic_provider_t provider);

    /**
     * @brief Sets the per-action update callback (the reference's AnAction.update() logic).
     *
     * It runs after the e_menu_state rules every time a menu opens and before a shortcut fires.
     * @param query Update callback.
     */
    void set_action_query(action_query_t query);

    /**
     * @brief Computes the state of one action from its rules and the per-action update callback.
     * @param id      Action id.
     * @param state   Enablement rule.
     * @param visible Visibility rule.
     * @param enabled Receives whether the action is enabled.
     * @param shown   Receives whether the action is visible.
     */
    void action_state(const QString& id, e_menu_state state, e_menu_state visible, bool& enabled, bool& shown) const;

protected:
    /**
     * @brief Disables a shortcut action whose rule does not hold before Qt matches the key, so the key reaches the
     *        focused widget, like the reference IdeKeyEventDispatcher.
     * @param watched Object receiving the event.
     * @param event   Event.
     * @return Always false; the event is not consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /**
     * @brief Recursively registers shortcuts of an entry list.
     * @param window  Widget receiving the actions.
     * @param entries Entries to scan.
     * @param used    Shortcuts already bound (to avoid ambiguities).
     */
    void bind_entries(QWidget* window, const std::vector<menu_entry_t>& entries, QSet<QString>& used);

    action_handler_t m_handler; ///< Action dispatcher.
    QList<QPointer<QAction>> m_bound; ///< Window shortcut actions created by bind_shortcuts().
    bool m_rebind_connected = false;  ///< Keymap change notifications are connected.
    state_query_t m_query;      ///< Enablement query.
    dynamic_provider_t m_dynamic; ///< Provider of dynamic entries.
    action_query_t m_action_query;                        ///< Per-action update callback.
    QHash<QAction*, std::function<bool()>> m_bound_rules; ///< Enablement rule of each shortcut action.
    bool m_key_filter_installed = false; ///< The application event filter for shortcut keys is installed.
};

} // namespace ts_ide
