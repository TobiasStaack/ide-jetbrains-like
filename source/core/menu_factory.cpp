/**
 * @file core/menu_factory.cpp
 * @brief Implementation of c_menu_factory.
 */
#include "ts_ide/core/menu_factory.h"
#include "ts_ide/core/icon_painter.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QWidget>

namespace ts_ide
{

/// Property name storing the e_menu_state of an action.
static const char* const k_state_property = "ts_menu_state";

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
        if (!entry.children.empty())
        {
            QMenu* child = menu->addMenu(entry.text);
            populate(child, entry.children);
            action = child->menuAction();
        }
        else
        {
            // Text after '\t' is rendered right-aligned as shortcut hint by QMenu.
            const QString label =
                entry.shortcut.isEmpty() ? entry.text : entry.text + QLatin1Char('\t') + entry.shortcut;
            action = menu->addAction(label);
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
    // Keys the text editor implements itself must not be stolen at window level.
    QSet<QString> used = { QStringLiteral("Ctrl+Z"),      QStringLiteral("Ctrl+Shift+Z"), QStringLiteral("Ctrl+X"),
                           QStringLiteral("Ctrl+C"),      QStringLiteral("Ctrl+V"),       QStringLiteral("Ctrl+A"),
                           QStringLiteral("Delete"),      QStringLiteral("Tab"),          QStringLiteral("Shift+Tab"),
                           QStringLiteral("Shift+Shift"), QStringLiteral("Ctrl+Ctrl"),    QStringLiteral("Alt+Left"),
                           QStringLiteral("Alt+Right") };
    for (const top_menu_t& top : main_menus())
    {
        bind_entries(window, top.entries, used);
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
        if (entry.id.isEmpty() || entry.shortcut.isEmpty() || used.contains(entry.shortcut))
        {
            continue;
        }

        used.insert(entry.shortcut);
        auto* action = new QAction(window);
        action->setShortcut(QKeySequence(entry.shortcut));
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
    }
}

} // namespace ts_ide
