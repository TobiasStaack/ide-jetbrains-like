/**
 * @file dialogs/settings_pages_plugins.cpp
 * @brief Settings › Plugins (reference 2026.3 layout): search, "Bundled" / "Suggested" list with toggles and a detail
 * pane.
 *
 * "Plugins" are the IDE's bundled modules: the core components (always on) and one language server integration
 * per language, which can be switched off (c_lsp_manager then does not start it).
 */
#include "core/icon_painter.h"
#include "core/theme.h"
#include "core/user_prefs.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_extra.h"
#include "lsp/lsp_manager.h"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>

#include <memory>

namespace ts_ide::settings_pages
{

namespace
{

/** @brief One entry of the list. */
struct plugin_t
{
    QString key;             ///< Identifier (LSP key or "core.*").
    QString name;            ///< Display name.
    QString version;         ///< Version / status line.
    QString vendor;          ///< Vendor.
    QString description;     ///< HTML description.
    bool toggleable = false; ///< Can be disabled.
    bool installed = true;   ///< Installed (else "Install" button in Marketplace).
    QString install_hint;    ///< How to install.
};

enum e_role
{
    role_index = Qt::UserRole + 1, ///< Index into the plugin vector (-1 = section header).
    role_header_count              ///< Count shown next to a section header.
};

/** @brief Shared page state. */
struct plugins_state_t
{
    std::vector<plugin_t> plugins;
    QStringList disabled; ///< Working copy of the disabled keys.
};

QColor avatar_color(const QString& key)
{
    static const QColor colors[] = { QColor(0x3d, 0x7d, 0xd8), QColor(0x6b, 0xa5, 0x5c), QColor(0xc9, 0x8a, 0x1b),
                                     QColor(0xb0, 0x5c, 0xc9), QColor(0xd2, 0x5f, 0x5f), QColor(0x2a, 0xac, 0xb8) };
    return colors[qHash(key) % 6];
}

/** @brief Row painter: 40 px avatar, bold name, grey version, toggle switch or Install button on the right. */
class c_plugin_delegate : public QStyledItemDelegate
{
public:
    c_plugin_delegate(plugins_state_t* state, QObject* parent) : QStyledItemDelegate(parent), m_state(state) {}

    std::function<void(int)> toggled; ///< Called with the plugin index when the switch is clicked.
    std::function<void(int)> install; ///< Called when "Install" is clicked.

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        return QSize(300, index.data(role_index).toInt() < 0 ? 34 : 56);
    }

    static QRect switch_rect(const QRect& row) { return QRect(row.right() - 40, row.center().y() - 8, 28, 16); }
    static QRect button_rect(const QRect& row) { return QRect(row.right() - 84, row.center().y() - 12, 72, 24); }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRect r = option.rect;
        const int idx = index.data(role_index).toInt();
        if (idx < 0)
        {
            QFont f = option.font;
            f.setBold(true);
            p->setFont(f);
            p->setPen(pal.text);
            const QString title = index.data(Qt::DisplayRole).toString();
            const int w = QFontMetrics(f).horizontalAdvance(title);
            p->drawText(r.adjusted(8, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, title);
            p->setFont(option.font);
            p->setPen(pal.text_muted);
            p->drawText(r.adjusted(8 + w + 8, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                        index.data(role_header_count).toString());
            p->restore();
            return;
        }
        const plugin_t& plugin = m_state->plugins[static_cast<size_t>(idx)];
        if (option.state & QStyle::State_Selected)
        {
            QPainterPath path;
            path.addRoundedRect(QRectF(r.adjusted(4, 2, -4, -2)), 6, 6);
            p->fillPath(path, pal.selection);
        }
        // Avatar.
        const QRect icon(r.left() + 12, r.center().y() - 16, 32, 32);
        QPainterPath ip;
        ip.addRoundedRect(QRectF(icon), 7, 7);
        p->fillPath(ip, avatar_color(plugin.key));
        QFont af = option.font;
        af.setBold(true);
        af.setPixelSize(13);
        p->setFont(af);
        p->setPen(Qt::white);
        QString initials;
        for (const QString& word : plugin.name.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        {
            if (initials.size() < 2 && word.at(0).isLetterOrNumber())
            {
                initials += word.at(0).toUpper();
            }
        }
        p->drawText(icon, Qt::AlignCenter, initials);
        // Text.
        const bool enabled = !plugin.toggleable || !m_state->disabled.contains(plugin.key);
        QFont nf = option.font;
        nf.setBold(true);
        p->setFont(nf);
        p->setPen(enabled ? pal.text : pal.text_muted);
        const QRect text_rect(icon.right() + 12, r.top() + 9, r.width() - 150, 18);
        p->drawText(text_rect, Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(nf).elidedText(plugin.name, Qt::ElideRight, text_rect.width()));
        p->setFont(option.font);
        p->setPen(pal.text_muted);
        p->drawText(text_rect.translated(0, 20), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(option.font).elidedText(plugin.version, Qt::ElideRight, text_rect.width()));
        // Right control.
        if (!plugin.installed)
        {
            const QRect b = button_rect(r);
            QPainterPath bp;
            bp.addRoundedRect(QRectF(b).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            p->setPen(QColor(0x4e, 0x51, 0x57));
            p->drawPath(bp);
            p->setPen(pal.text);
            p->drawText(b, Qt::AlignCenter, QObject::tr("Install"));
        }
        else
        {
            const QRect s = switch_rect(r);
            QPainterPath sp;
            sp.addRoundedRect(QRectF(s), 8, 8);
            const bool on = enabled;
            p->fillPath(sp, on ? pal.accent : QColor(0x4e, 0x51, 0x57));
            p->setBrush(on ? Qt::white : QColor(0xb4, 0xb8, 0xbf));
            p->setPen(Qt::NoPen);
            const int d = 12;
            p->drawEllipse(QRect(on ? s.right() - d - 2 : s.left() + 2, s.center().y() - d / 2 + 1, d, d));
        }
        p->restore();
    }

    bool editorEvent(QEvent* event, QAbstractItemModel*, const QStyleOptionViewItem& option,
                     const QModelIndex& index) override
    {
        if (event->type() != QEvent::MouseButtonRelease)
        {
            return false;
        }
        const int idx = index.data(role_index).toInt();
        if (idx < 0)
        {
            return false;
        }
        const auto* me = static_cast<QMouseEvent*>(event);
        const plugin_t& plugin = m_state->plugins[static_cast<size_t>(idx)];
        if (!plugin.installed && button_rect(option.rect).contains(me->position().toPoint()) && install)
        {
            install(idx);
            return true;
        }
        if (plugin.installed && plugin.toggleable &&
            switch_rect(option.rect).adjusted(-4, -4, 4, 4).contains(me->position().toPoint()) && toggled)
        {
            toggled(idx);
            return true;
        }
        return false;
    }

private:
    plugins_state_t* m_state;
};

std::vector<plugin_t> collect_plugins()
{
    std::vector<plugin_t> list;
    const QString version =
        QStringLiteral("%1 · bundled")
            .arg(QCoreApplication::applicationVersion().isEmpty() ? QStringLiteral("1.0")
                                                                  : QCoreApplication::applicationVersion());
    auto core = [&](const char* key, const char* name, const char* description)
    {
        plugin_t p;
        p.key = QString::fromLatin1(key);
        p.name = QString::fromUtf8(name);
        p.version = version;
        p.vendor = QStringLiteral("TS IDE");
        p.description = QString::fromUtf8(description);
        list.push_back(p);
    };
    core("core.cmake", "CMake",
         "<p>CMake project model: toolchains, CMake profiles, File API targets, the CMake tool window and "
         "CMake Application run configurations.</p>");
    core("core.cpp", "C/C++ Language Support",
         "<p>C and C++ editing: syntax highlighting, Generate (Alt+Insert), Switch Header/Source, Show Assembly "
         "and the C/C++ settings pages.</p>");
    core("core.git", "Git", "<p>Git integration: commit tool window, log, branches popup, push, update and diff.</p>");
    core("core.terminal", "Terminal",
         "<p>Embedded terminal emulator (ConPTY on Windows, a pseudo terminal on Linux).</p>");
    core("core.run", "Run Configurations",
         "<p>Run/Debug configurations for native, CMake, Python, Node.js, Java, Cargo, Go, .NET and shell "
         "targets.</p>");
    core("core.markdown", "Markdown", "<p>Markdown editing support.</p>");
    for (const lsp_server_t& server : c_lsp_manager::servers())
    {
        plugin_t p;
        p.key = server.key;
        p.name = server.display_name;
        p.vendor = QStringLiteral("Language Server Protocol");
        p.toggleable = true;
        p.install_hint = server.install_hint;
        bool found = false;
        QString path;
        for (const QStringList& candidate : server.commands)
        {
            path = QStandardPaths::findExecutable(candidate.first());
            if (!path.isEmpty())
            {
                found = true;
                break;
            }
        }
        p.installed = found;
        p.version = found ? QStringLiteral("Language server · ") + QDir::toNativeSeparators(path)
                          : QObject::tr("Language server · not installed");
        QStringList commands;
        for (const QStringList& c : server.commands)
        {
            commands << c.join(QLatin1Char(' ')).toHtmlEscaped();
        }
        p.description =
            QStringLiteral("<p>Code insight (completion, diagnostics, navigation, find usages) for <b>%1</b> files "
                           "through the language server protocol.</p>"
                           "<h3>Command</h3><p><code>%2</code></p>"
                           "<h3>Install</h3><p><code>%3</code></p>")
                .arg(server.extensions.join(QStringLiteral(", ")).toHtmlEscaped(),
                     commands.join(QStringLiteral("</code><br><code>")), server.install_hint.toHtmlEscaped());
        list.push_back(p);
    }
    return list;
}

} // namespace

void register_plugins_page(c_settings_dialog* dialog)
{
    const palette_t& pal = get_palette();
    auto state = std::make_shared<plugins_state_t>();
    state->plugins = collect_plugins();
    state->disabled = plugins::disabled();

    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    // Header: search · gear (reference 2026.3 has no Marketplace / Installed tabs any more).
    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 8);
    auto* search = new QLineEdit(page);
    search->setPlaceholderText(QObject::tr("Search all plugins"));
    search->setClearButtonEnabled(true);
    search->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    header->addWidget(search, 1);
    auto* gear = new QToolButton(page);
    gear->setIcon(c_icon_painter::make_icon(e_icon::gear));
    gear->setAutoRaise(true);
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* gear_menu = new QMenu(gear);
    gear_menu->addAction(QObject::tr("Manage Plugin Repositories..."))->setEnabled(false);
    gear_menu->addAction(QObject::tr("HTTP Proxy Settings..."))->setEnabled(false);
    gear_menu->addSeparator();
    gear_menu->addAction(QObject::tr("Install Plugin from Disk..."))->setEnabled(false);
    gear_menu->addSeparator();
    QAction* disable_all = gear_menu->addAction(QObject::tr("Disable All Downloaded Plugins"));
    QAction* enable_all = gear_menu->addAction(QObject::tr("Enable All Downloaded Plugins"));
    gear->setMenu(gear_menu);
    header->addWidget(gear);
    v->addLayout(header);

    // Body: list (≈345 px) | separator | details.
    auto* body = new QHBoxLayout();
    body->setSpacing(0);
    auto* list = new QListWidget(page);
    list->setFixedWidth(345);
    list->setFrameShape(QFrame::NoFrame);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setMouseTracking(true);
    auto* delegate = new c_plugin_delegate(state.get(), list);
    list->setItemDelegate(delegate);
    body->addWidget(list);
    auto* vline = new QFrame(page);
    vline->setFixedWidth(1);
    on_theme_changed(vline,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         vline->setStyleSheet(QStringLiteral("background: %1;").arg(pal.separator.name()));
                     });
    body->addWidget(vline);

    auto* details = new QWidget(page);
    auto* dv = new QVBoxLayout(details);
    dv->setContentsMargins(16, 4, 4, 0);
    dv->setSpacing(6);
    auto* name = new QLabel(details);
    QFont nf = name->font();
    nf.setPixelSize(20);
    nf.setBold(true);
    name->setFont(nf);
    dv->addWidget(name);
    auto* vendor = new QLabel(details);
    on_theme_changed(vendor,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         vendor->setStyleSheet(QStringLiteral("color: %1;").arg(pal.link.name()));
                     });
    dv->addWidget(vendor);
    auto* action_row = new QHBoxLayout();
    auto* action = new QPushButton(details);
    action_row->addWidget(action);
    auto* version = new QLabel(details);
    on_theme_changed(version,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         version->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    action_row->addWidget(version, 1);
    dv->addLayout(action_row);
    auto* detail_tabs = new QTabBar(details);
    detail_tabs->addTab(QObject::tr("Overview"));
    detail_tabs->addTab(QObject::tr("What's New"));
    detail_tabs->addTab(QObject::tr("Reviews"));
    detail_tabs->setTabEnabled(2, false);
    detail_tabs->addTab(QObject::tr("Additional Info"));
    detail_tabs->setDrawBase(false);
    detail_tabs->setExpanding(false);
    dv->addWidget(detail_tabs);
    auto* browser = new QTextBrowser(details);
    browser->setFrameShape(QFrame::NoFrame);
    browser->setOpenExternalLinks(true);
    dv->addWidget(browser, 1);
    auto* empty = new QLabel(QObject::tr("Select a plugin to see its details"), page);
    empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(empty,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         empty->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    auto* right = new QStackedWidget(page);
    right->addWidget(empty);
    right->addWidget(details);
    body->addWidget(right, 1);
    v->addLayout(body, 1);

    // --- Behaviour ---
    auto current_index = [list]() { return list->currentItem() ? list->currentItem()->data(role_index).toInt() : -1; };

    auto show_details = [=]()
    {
        const int idx = current_index();
        if (idx < 0)
        {
            right->setCurrentIndex(0);
            return;
        }
        right->setCurrentIndex(1);
        const plugin_t& p = state->plugins[static_cast<size_t>(idx)];
        name->setText(p.name);
        vendor->setText(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                            .arg(pal.link.name(), QObject::tr("Plugin homepage ↗")));
        version->setText(p.version);
        const bool on = !state->disabled.contains(p.key);
        if (!p.installed)
        {
            action->setText(QObject::tr("Install"));
            action->setEnabled(true);
        }
        else
        {
            action->setText(on ? QObject::tr("Disable") : QObject::tr("Enable"));
            action->setEnabled(p.toggleable);
        }
        switch (detail_tabs->currentIndex())
        {
        case 1:
            browser->setHtml(QObject::tr("<p>No change notes for this version.</p>"));
            break;
        case 3:
            browser->setHtml(QStringLiteral("<p><b>%1</b> %2</p><p><b>%3</b> %4</p>")
                                 .arg(QObject::tr("Vendor:"), p.vendor.toHtmlEscaped(), QObject::tr("Status:"),
                                      p.installed ? (on ? QObject::tr("Enabled") : QObject::tr("Disabled"))
                                                  : QObject::tr("Not installed")));
            break;
        default:
            browser->setHtml(QStringLiteral("<h3>%1</h3>%2").arg(p.name.toHtmlEscaped(), p.description));
            break;
        }
    };

    auto populate = [=]()
    {
        const int keep = current_index();
        list->clear();
        const QString text = search->text().trimmed();
        auto matches = [&](const plugin_t& p)
        {
            return text.isEmpty() || p.name.contains(text, Qt::CaseInsensitive) ||
                   p.key.contains(text, Qt::CaseInsensitive);
        };
        auto add_section = [&](const QString& title, const std::vector<int>& indices)
        {
            if (indices.empty())
            {
                return;
            }
            auto* h = new QListWidgetItem(title, list);
            h->setData(role_index, -1);
            h->setData(role_header_count, QString::number(indices.size()));
            h->setFlags(Qt::ItemIsEnabled);
            for (int i : indices)
            {
                auto* item = new QListWidgetItem(state->plugins[static_cast<size_t>(i)].name, list);
                item->setData(role_index, i);
                if (i == keep)
                {
                    list->setCurrentItem(item);
                }
            }
        };
        std::vector<int> bundled, suggested;
        for (size_t i = 0; i < state->plugins.size(); ++i)
        {
            const plugin_t& p = state->plugins[i];
            if (!matches(p))
            {
                continue;
            }
            (p.installed ? bundled : suggested).push_back(static_cast<int>(i));
        }
        add_section(QObject::tr("Bundled"), bundled);
        add_section(QObject::tr("Suggested"), suggested);
        if (!list->currentItem())
        {
            for (int i = 0; i < list->count(); ++i)
            {
                if (list->item(i)->data(role_index).toInt() >= 0)
                {
                    list->setCurrentRow(i);
                    break;
                }
            }
        }
        show_details();
    };

    auto toggle = [=](int idx)
    {
        const QString key = state->plugins[static_cast<size_t>(idx)].key;
        if (state->disabled.contains(key))
        {
            state->disabled.removeAll(key);
        }
        else
        {
            state->disabled << key;
        }
        list->viewport()->update();
        show_details();
    };
    auto install = [=](int idx)
    {
        const plugin_t& p = state->plugins[static_cast<size_t>(idx)];
        QApplication::clipboard()->setText(p.install_hint);
        browser->setHtml(QObject::tr("<p>The install command was copied to the clipboard:</p><p><code>%1</code></p>"
                                     "<p>Run it in a terminal, then reopen Settings.</p>")
                             .arg(p.install_hint.toHtmlEscaped()));
    };
    delegate->toggled = toggle;
    delegate->install = install;
    QObject::connect(action, &QPushButton::clicked, page,
                     [=]()
                     {
                         const int idx = current_index();
                         if (idx < 0)
                         {
                             return;
                         }
                         if (!state->plugins[static_cast<size_t>(idx)].installed)
                         {
                             install(idx);
                         }
                         else
                         {
                             toggle(idx);
                         }
                     });
    QObject::connect(list, &QListWidget::currentRowChanged, page, [=]() { show_details(); });
    QObject::connect(detail_tabs, &QTabBar::currentChanged, page, [=]() { show_details(); });
    QObject::connect(search, &QLineEdit::textChanged, page, [=]() { populate(); });
    QObject::connect(disable_all, &QAction::triggered, page,
                     [=]()
                     {
                         for (const plugin_t& p : state->plugins)
                         {
                             if (p.toggleable && !state->disabled.contains(p.key))
                             {
                                 state->disabled << p.key;
                             }
                         }
                         list->viewport()->update();
                         show_details();
                     });
    QObject::connect(enable_all, &QAction::triggered, page,
                     [=]()
                     {
                         state->disabled.clear();
                         list->viewport()->update();
                         show_details();
                     });
    populate();

    settings_page_options_t o;
    for (const plugin_t& p : state->plugins)
    {
        o.keywords << p.name;
    }
    o.fingerprint = [state]()
    {
        QStringList d = state->disabled;
        d.sort();
        return d.join(QLatin1Char(','));
    };
    o.apply = [state]() { plugins::set_disabled(state->disabled); };
    o.revert = [=]()
    {
        state->disabled = plugins::disabled();
        list->viewport()->update();
        show_details();
    };
    dialog->register_page(QObject::tr("Plugins"), page, o);
}

} // namespace ts_ide::settings_pages
