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
static const char* const k_text_property = "ts_menu_text";
static const char* const k_default_property = "ts_menu_default_shortcut";

/** @brief Menu label with the effective (keymap) shortcut after a tab. */
static QString menu_label(const QString& id, const QString& text, const QString& default_shortcut)
{
    const QStringList shortcuts = keymap::shortcuts(id, default_shortcut);
    return shortcuts.isEmpty() ? text : text + QLatin1Char('\t') + shortcuts.first();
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

        if (entry.icon != e_icon::none)
        {
            action->setIcon(c_icon_painter::make_icon(entry.icon));
        }
        action->setProperty(k_state_property, static_cast<int>(entry.state));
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
            action->setShortcut(QKeySequence(shortcut));
            action->setShortcutContext(Qt::WindowShortcut);
            const QString id = entry.id;
            const e_menu_state state = entry.state;
            connect(action, &QAction::triggered, this,
                    [this, id, state]()
                    {
                        if (m_handler && (!m_query || m_query(state)))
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
