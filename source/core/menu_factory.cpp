/**
 * @file core/menu_factory.cpp
 * @brief Implementation of c_menu_factory.
 */
#include "core/menu_factory.h"
#include "core/icon_painter.h"
#include "core/user_prefs.h"

#include <QAction>
#include <QHash>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QWidget>

namespace ts_ide
{

/// Property name storing the e_menu_state of an action.
static const char* const k_state_property = "ts_menu_state";
static const char* const k_id_property = "ts_menu_id";
/// Property name marking actions inserted for a dynamic placeholder.
static const char* const k_dynamic_property = "ts_menu_dynamic";
/// Property name storing the e_menu_state visibility rule of an action.
static const char* const k_visible_property = "ts_menu_visible";
static const char* const k_text_property = "ts_menu_text";
static const char* const k_default_property = "ts_menu_default_shortcut";

/** @brief Menu label with the effective (keymap) shortcut after a tab. */
static QString menu_label(const QString& id, const QString& text, const QString& default_shortcut)
{
    // Only the primary shortcut is shown; an empty primary keeps alternative bindings hidden from the menu.
    const QStringList shortcuts = keymap::shortcuts(id, default_shortcut);
    return shortcuts.isEmpty() || shortcuts.first().isEmpty() ? text : text + QLatin1Char('\t') + shortcuts.first();
}

/**
 * @brief Converts a shortcut in the reference notation into one QKeySequence parses.
 * @param shortcut Shortcut text, e.g. "Ctrl+NumPad +".
 * @return The key sequence.
 */
static QKeySequence key_sequence(QString shortcut)
{
    // The reference writes keypad keys as "NumPad +"; Qt uses the "Num+" modifier prefix.
    shortcut.replace(QLatin1String("NumPad "), QLatin1String("Num+"));
    return QKeySequence(shortcut);
}

c_menu_factory::c_menu_factory(action_handler_t handler, state_query_t query, QObject* parent)
    : QObject(parent), m_handler(std::move(handler)), m_query(std::move(query))
{
}

void c_menu_factory::populate(QMenu* menu, const std::vector<menu_entry_t>& entries)
{
    menu->setSeparatorsCollapsible(true);
    for (const menu_entry_t& entry : entries)
    {
        if (entry.text.isEmpty())
        {
            menu->addSeparator();
            continue;
        }

        QAction* action = nullptr;
        if (entry.id.startsWith(QLatin1String("dynamic:")))
        {
            // Invisible anchor; the provider's entries are inserted before it whenever the menu opens.
            QAction* anchor = menu->addAction(QString());
            anchor->setVisible(false);
            const QString id = entry.id;
            const std::vector<menu_entry_t> fallback = entry.children; // Static entries; also carry the shortcuts.
            connect(menu, &QMenu::aboutToShow, this,
                    [this, menu, anchor, id, fallback]()
                    {
                        for (QAction* old : menu->actions())
                        {
                            if (old->property(k_dynamic_property).toString() == id)
                            {
                                menu->removeAction(old);
                                old->deleteLater();
                            }
                        }
                        QMenu scratch;
                        populate(&scratch, m_dynamic ? m_dynamic(id) : fallback);
                        for (QAction* fresh : scratch.actions())
                        {
                            fresh->setParent(menu);
                            if (fresh->menu())
                            {
                                fresh->menu()->setParent(menu, fresh->menu()->windowFlags());
                            }
                            fresh->setProperty(k_dynamic_property, id);
                            scratch.removeAction(fresh);
                            menu->insertAction(anchor, fresh);
                            const QVariant state = fresh->property(k_state_property);
                            if (state.isValid() && m_query)
                            {
                                fresh->setEnabled(m_query(static_cast<e_menu_state>(state.toInt())));
                            }
                        }
                    });
            continue;
        }
        if (entry.id == QLatin1String("tools.external_tools"))
        {
            // Tools > External Tools: filled from Settings > Tools > External Tools every time it opens.
            QMenu* child = menu->addMenu(entry.text);
            connect(child, &QMenu::aboutToShow, this,
                    [this, child]()
                    {
                        child->clear();
                        QHash<QString, QMenu*> groups;
                        for (const external_tool_t& tool : external_tools::load())
                        {
                            if (!tool.enabled)
                            {
                                continue;
                            }
                            QMenu* target = child;
                            if (!tool.group.isEmpty() && tool.group != tr("External Tools"))
                            {
                                QMenu*& group = groups[tool.group];
                                if (!group)
                                {
                                    group = child->addMenu(tool.group);
                                }
                                target = group;
                            }
                            const QString id = QStringLiteral("external_tool:") + tool.name;
                            QAction* run = target->addAction(menu_label(id, tool.name, QString()));
                            run->setToolTip(tool.description);
                            connect(run, &QAction::triggered, this,
                                    [this, id]()
                                    {
                                        if (m_handler)
                                        {
                                            m_handler(id);
                                        }
                                    });
                        }
                        if (child->isEmpty())
                        {
                            child->addAction(tr("No external tools configured"))->setEnabled(false);
                        }
                        child->addSeparator();
                        QAction* configure = child->addAction(tr("Configure External Tools..."));
                        connect(configure, &QAction::triggered, this,
                                [this]()
                                {
                                    if (m_handler)
                                    {
                                        m_handler(QStringLiteral("settings.external_tools"));
                                    }
                                });
                    });
            action = child->menuAction();
        }
        else if (!entry.children.empty())
        {
            QMenu* child = menu->addMenu(entry.text);
            populate(child, entry.children);
            action = child->menuAction();
        }
        else
        {
            // Text after '\t' is rendered right-aligned as shortcut hint by QMenu.
            action = menu->addAction(menu_label(entry.id, entry.text, entry.shortcut));
            action->setProperty(k_id_property, entry.id);
            action->setProperty(k_text_property, entry.text);
            action->setProperty(k_default_property, entry.shortcut);
            const QString id = entry.id;
            connect(action, &QAction::triggered, this,
                    [this, id]()
                    {
                        if (m_handler)
                        {
                            m_handler(id);
                        }
                    });
        }

        if (!entry.svg.isEmpty())
        {
            action->setIcon(c_icon_painter::svg_icon(entry.svg));
        }
        else if (entry.icon != e_icon::none)
        {
            action->setIcon(c_icon_painter::make_icon(entry.icon));
        }
        action->setProperty(k_state_property, static_cast<int>(entry.state));
        if (entry.visible_when != e_menu_state::always)
        {
            action->setProperty(k_visible_property, static_cast<int>(entry.visible_when));
        }
    }

    // Re-evaluate enablement every time the menu opens.
    connect(menu, &QMenu::aboutToShow, this,
            [this, menu]()
            {
                for (QAction* action : menu->actions())
                {
                    const QVariant text = action->property(k_text_property);
                    if (text.isValid())
                    {
                        action->setText(menu_label(action->property(k_id_property).toString(), text.toString(),
                                                   action->property(k_default_property).toString()));
                    }
                    const QVariant state = action->property(k_state_property);
                    if (state.isValid() && m_query)
                    {
                        action->setEnabled(m_query(static_cast<e_menu_state>(state.toInt())));
                    }
                    // Context-dependent reference entries are hidden instead of disabled.
                    const QVariant visible = action->property(k_visible_property);
                    if (visible.isValid() && m_query)
                    {
                        action->setVisible(m_query(static_cast<e_menu_state>(visible.toInt())));
                    }
                }
            });
}

QMenu* c_menu_factory::create_menu(const std::vector<menu_entry_t>& entries, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    populate(menu, entries);
    return menu;
}

void c_menu_factory::populate_menu_bar(QMenuBar* bar)
{
    for (const top_menu_t& top : main_menus())
    {
        QMenu* menu = bar->addMenu(top.title);
        populate(menu, top.entries);
    }
}

void c_menu_factory::set_dynamic_provider(dynamic_provider_t provider)
{
    m_dynamic = std::move(provider);
}

void c_menu_factory::bind_shortcuts(QWidget* window)
{
    for (const QPointer<QAction>& action : std::as_const(m_bound))
    {
        if (action)
        {
            window->removeAction(action);
            action->deleteLater();
        }
    }
    m_bound.clear();
    QSet<QString> used = { QStringLiteral("Ctrl+Z"),      QStringLiteral("Ctrl+Shift+Z"), QStringLiteral("Ctrl+X"),
                           QStringLiteral("Ctrl+C"),      QStringLiteral("Ctrl+V"),       QStringLiteral("Ctrl+A"),
                           QStringLiteral("Delete"),      QStringLiteral("Tab"),          QStringLiteral("Shift+Tab"),
                           QStringLiteral("Shift+Shift"), QStringLiteral("Ctrl+Ctrl"),    QStringLiteral("Alt+Left"),
                           QStringLiteral("Alt+Right") };
    for (const top_menu_t& top : main_menus())
    {
        bind_entries(window, top.entries, used);
    }
    // External tools with a shortcut assigned in the keymap.
    for (const external_tool_t& tool : external_tools::load())
    {
        const QString id = QStringLiteral("external_tool:") + tool.name;
        for (const QString& shortcut : keymap::shortcuts(id, QString()))
        {
            if (shortcut.isEmpty() || used.contains(shortcut))
            {
                continue;
            }
            used.insert(shortcut);
            auto* action = new QAction(window);
            action->setShortcut(QKeySequence(shortcut));
            action->setShortcutContext(Qt::WindowShortcut);
            connect(action, &QAction::triggered, this,
                    [this, id]()
                    {
                        if (m_handler)
                        {
                            m_handler(id);
                        }
                    });
            window->addAction(action);
            m_bound.append(action);
        }
    }
    if (!m_rebind_connected)
    {
        m_rebind_connected = true;
        QPointer<QWidget> target(window);
        auto rebind = [this, target]()
        {
            if (target)
            {
                bind_shortcuts(target);
            }
        };
        connect(c_prefs_notifier::instance(), &c_prefs_notifier::keymap_changed, this, rebind);
        connect(c_prefs_notifier::instance(), &c_prefs_notifier::external_tools_changed, this, rebind);
    }
}

void c_menu_factory::bind_entries(QWidget* window, const std::vector<menu_entry_t>& entries, QSet<QString>& used)
{
    for (const menu_entry_t& entry : entries)
    {
        if (!entry.children.empty())
        {
            bind_entries(window, entry.children, used);
            continue;
        }
        if (entry.id.isEmpty())
        {
            continue;
        }
        for (const QString& shortcut : keymap::shortcuts(entry.id, entry.shortcut))
        {
            if (shortcut.isEmpty() || used.contains(shortcut))
            {
                continue;
            }
            used.insert(shortcut);
            auto* action = new QAction(window);
            action->setShortcut(key_sequence(shortcut));
            action->setShortcutContext(Qt::WindowShortcut);
            const QString id = entry.id;
            const e_menu_state state = entry.state;
            const e_menu_state visible = entry.visible_when;
            connect(action, &QAction::triggered, this,
                    [this, id, state, visible]()
                    {
                        if (m_handler && (!m_query || (m_query(state) && m_query(visible))))
                        {
                            m_handler(id);
                        }
                    });
            window->addAction(action);
            m_bound.append(action);
        }
    }
}

} // namespace ts_ide
