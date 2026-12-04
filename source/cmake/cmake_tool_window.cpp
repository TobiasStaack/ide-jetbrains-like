/**
 * @file cmake/cmake_tool_window.cpp
 * @brief Implementation of c_cmake_tool_window.
 */
#include "cmake/cmake_tool_window.h"
#include "cmake/cmake_service.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "views/console_view.h"
#include "widgets/help_tooltip.h"
#include "widgets/tool_window.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMenu>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTabBar>
#include <QTextBlock>
#include <QUrl>
#include <QVBoxLayout>

namespace ts_ide
{

c_cmake_tool_window::c_cmake_tool_window(c_cmake_service* service, c_tool_window* frame)
    : QWidget(frame), m_service(service)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_tabs = new QTabBar(frame);
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(false);
    on_theme_changed(m_tabs,
                     [=]()
                     {
                         m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 0px 8px; margin: 0px 2px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; }
        QTabBar::tab:selected { background: %2; border-color: %3; }
        QTabBar::tab:hover:!selected { background: %4; }
    )")
                                                   .arg(get_palette().text.name(), get_palette().tab_selected.name(),
                                                        get_palette().tab_selected_border.name(),
                                                        css_colour(get_palette().button_hover)));
                     });
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    frame->add_header_widget(m_tabs);
    // The reference CMakeOutputConsole: a panel with the CMake toolbar ("CMakeOutputLeft") and the console toolbar
    // ("CMakeOutputCenter"), both vertical, with a right border (IdeBorderFactory.createBorder(SideBorder.RIGHT)),
    // west of the console editor.
    auto* row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    layout->addLayout(row, 1);
    auto* left = new c_action_toolbar(Qt::Vertical, this);
    auto* center = new c_action_toolbar(Qt::Vertical, this);
    for (c_action_toolbar* toolbar : { left, center })
    {
        toolbar->set_button_gaps(2, 1); // ActionToolbarImpl default ActionButtonBorder(2, 1).
        row->addWidget(toolbar, 0, Qt::AlignTop);
    }
    auto* border = new QWidget(this);
    border->setFixedWidth(1);
    border->setAutoFillBackground(true);
    on_theme_changed(border,
                     [border]()
                     {
                         QPalette palette = border->palette();
                         palette.setColor(QPalette::Window, get_palette().separator);
                         border->setPalette(palette);
                     });
    row->addWidget(border);
    m_pages = new QStackedWidget(this);
    row->addWidget(m_pages, 1);
    frame->set_content(this);

    // CMakeProjectActionsProvider: reload (AllIcons.Actions.Refresh), stop (AllIcons.Actions.Suspend, enabled only
    // while reloading), then EditCMakeCacheAction (AllIcons.FileTypes.Config) and the GearPlain popup group.
    c_action_button* reload = left->add_action(QStringLiteral("refresh"), tr("Reload CMake Project"));
    m_stop = left->add_action(QStringLiteral("stop"), tr("Stop CMake Project Reload"));
    left->add_separator();
    m_cache = left->add_action(QStringLiteral("ft_config"), tr("Open CMakeCache File"));
    c_action_button* gear = left->add_action(QStringLiteral("settings"), QString());

    // ConsoleViewImpl.createConsoleActions(): previous / next occurrence, soft wraps, scroll to the end, print,
    // clear. The occurrence texts name errors while the output has errors, warnings otherwise.
    m_previous = center->add_action(QStringLiteral("up"), tr("Previous Warning"));
    m_next = center->add_action(QStringLiteral("down"), tr("Next Warning"));
    m_wrap = center->add_action(QStringLiteral("soft_wrap"), tr("Soft-Wrap"));
    m_wrap->setCheckable(true);
    m_scroll = center->add_action(QStringLiteral("scroll_down"), tr("Scroll to the End"));
    m_scroll->setCheckable(true);
    m_scroll->setChecked(m_scroll_to_end);
    c_action_button* print = center->add_action(QStringLiteral("print"), tr("Print"));
    m_clear = center->add_action(QStringLiteral("delete"), tr("Clear All"));

    connect(reload, &QAbstractButton::clicked, m_service, &c_cmake_service::reload_project);
    connect(m_stop, &QAbstractButton::clicked, m_service, &c_cmake_service::stop);
    connect(m_cache, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString file = cache_file();
                if (QFile::exists(file))
                {
                    emit location_activated(file, 1, 1);
                }
            });
    connect(gear, &QAbstractButton::clicked, this, [this, gear]() { show_gear_menu(gear); });
    connect(m_previous, &QAbstractButton::clicked, this, [this]() { step_message(false); });
    connect(m_next, &QAbstractButton::clicked, this, [this]() { step_message(true); });
    connect(m_wrap, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_soft_wrap = on;
                for (c_console_view* c : m_consoles)
                {
                    c->setLineWrapMode(m_soft_wrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
                }
            });
    connect(m_scroll, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_scroll_to_end = on;
                c_console_view* c = current_console();
                if (on && c)
                {
                    c->verticalScrollBar()->setValue(c->verticalScrollBar()->maximum());
                }
            });
    connect(print, &QAbstractButton::clicked, this,
            [this]()
            {
                // QtPrintSupport is not linked; export the console text instead.
                c_console_view* c = current_console();
                const QString file =
                    c ? QFileDialog::getSaveFileName(this, tr("Print"), QStringLiteral("cmake-output.txt")) : QString();
                QFile out(file);
                if (!file.isEmpty() && out.open(QIODevice::WriteOnly | QIODevice::Text))
                {
                    out.write(c->toPlainText().toUtf8());
                }
            });
    connect(m_clear, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_console_view* c = current_console())
                {
                    c->clear();
                }
                update_actions();
            });
    connect(m_service, &c_cmake_service::configure_started, this, &c_cmake_tool_window::update_actions,
            Qt::QueuedConnection);
    connect(m_service, &c_cmake_service::configure_finished, this, &c_cmake_tool_window::update_actions,
            Qt::QueuedConnection);

    connect(m_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                if (index >= 0)
                {
                    m_pages->setCurrentWidget(console(m_tabs->tabText(index)));
                }
                update_actions();
            });
    connect(m_tabs, &QTabBar::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                menu.addAction(tr("Select Next Tab"), this, [this]()
                               { m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % qMax(1, m_tabs->count())); });
                menu.addAction(tr("Select Previous Tab"), this,
                               [this]()
                               {
                                   const int n = qMax(1, m_tabs->count());
                                   m_tabs->setCurrentIndex((m_tabs->currentIndex() + n - 1) % n);
                               });
                menu.exec(m_tabs->mapToGlobal(pos));
            });

    connect(m_service, &c_cmake_service::profiles_changed, this, &c_cmake_tool_window::rebuild_tabs);
    connect(m_service, &c_cmake_service::output_cleared, this,
            [this](const QString& profile) { console(profile)->clear(); });
    connect(m_service, &c_cmake_service::configure_started, this,
            [this](const QString& profile)
            {
                const int i = [this, &profile]()
                {
                    for (int t = 0; t < m_tabs->count(); ++t)
                    {
                        if (m_tabs->tabText(t) == profile)
                        {
                            return t;
                        }
                    }
                    return -1;
                }();
                if (i >= 0)
                {
                    m_tabs->setTabIcon(i, QIcon());
                    m_tabs->setCurrentIndex(i);
                }
            });
    connect(m_service, &c_cmake_service::configure_output, this, &c_cmake_tool_window::append);
    connect(m_service, &c_cmake_service::configure_finished, this,
            [this](const QString& profile, bool ok)
            {
                for (int t = 0; t < m_tabs->count(); ++t)
                {
                    if (m_tabs->tabText(t) == profile)
                    {
                        // The reference tab icon: AllIcons.General.BalloonError (new UI status/error).
                        m_tabs->setTabIcon(t, ok ? QIcon() : c_icon_painter::svg_icon(QStringLiteral("error")));
                    }
                }
                if (!ok)
                {
                    emit attention_requested();
                }
            });
    rebuild_tabs();
    update_actions();
}

void c_cmake_tool_window::update_actions()
{
    m_stop->setEnabled(m_service->is_configuring());
    m_cache->setEnabled(QFile::exists(cache_file()));
    c_console_view* c = current_console();
    bool errors = false;
    bool messages = false;
    if (c)
    {
        const QString text = c->toPlainText();
        errors = text.contains(QLatin1String("CMake Error"));
        messages = errors || text.contains(QLatin1String("CMake Warning"));
    }
    const QString kind = errors ? tr("Error") : tr("Warning");
    m_previous->setProperty("action_text", tr("Previous %1").arg(kind));
    m_next->setProperty("action_text", tr("Next %1").arg(kind));
    c_help_tooltip::install(m_previous, tr("Previous %1").arg(kind), QStringLiteral("Ctrl+Alt+Up"));
    c_help_tooltip::install(m_next, tr("Next %1").arg(kind), QStringLiteral("Ctrl+Alt+Down"));
    m_previous->setEnabled(messages);
    m_next->setEnabled(messages);
    m_clear->setEnabled(c && !c->document()->isEmpty());
}

QString c_cmake_tool_window::current_profile() const
{
    return m_tabs->currentIndex() >= 0 ? m_tabs->tabText(m_tabs->currentIndex()) : QString();
}

QString c_cmake_tool_window::cache_file() const
{
    for (const cmake_profile_t* p : m_service->project().enabled())
    {
        if (p->name == current_profile())
        {
            return p->build_path(m_service->source_directory()) + QStringLiteral("/CMakeCache.txt");
        }
    }
    return QString();
}

void c_cmake_tool_window::show_gear_menu(QWidget* anchor)
{
    // The reference popup group (AllIcons.General.GearPlain): settings, project root, generated files, profile
    // toggles, then the cache / build directory reloads.
    const QString profile = current_profile();
    QMenu menu(this);
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("settings")), tr("CMake Settings"), this,
                   &c_cmake_tool_window::settings_requested);
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("edit_folder")), tr("Change Project Root"), this,
                   [this]()
                   {
                       const QString dir = QFileDialog::getExistingDirectory(this, tr("Change Project Root"),
                                                                             m_service->source_directory());
                       if (!dir.isEmpty())
                       {
                           m_service->change_project_root(dir);
                       }
                   });
    menu.addAction(tr("Show Generated Files in File Manager"), this,
                   [this]()
                   {
                       const QString cache = cache_file();
                       if (!cache.isEmpty())
                       {
                           QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(cache).path()));
                       }
                   });
    menu.addSeparator();
    if (!profile.isEmpty())
    {
        QAction* disable = menu.addAction(tr("Disable This Profile"), this,
                                          [this, profile]() { m_service->set_profile_enabled(profile, false); });
        disable->setEnabled(m_service->project().enabled().size() > 1);
    }
    // The reference "Enable Profile" group lists the disabled profiles and enables the chosen one.
    QMenu* enable = menu.addMenu(tr("Enable Profile"));
    for (const cmake_profile_t& p : m_service->project().profiles)
    {
        if (!p.enabled)
        {
            const QString name = p.name;
            enable->addAction(name, this, [this, name]() { m_service->set_profile_enabled(name, true); });
        }
    }
    enable->menuAction()->setEnabled(!enable->isEmpty());
    menu.addSeparator();
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("force_refresh")), tr("Reset Cache and Reload Project"),
                   m_service, &c_cmake_service::reset_cache_and_reload);
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("delete")), tr("Clean Build Directories and Reload Project"),
                   m_service, &c_cmake_service::clean_build_dirs_and_reload);
    menu.exec(anchor->mapToGlobal(QPoint(anchor->width(), 0)));
}

void c_cmake_tool_window::rebuild_tabs()
{
    const QSignalBlocker block(m_tabs);
    while (m_tabs->count() > 0)
    {
        m_tabs->removeTab(0);
    }
    const QString current = m_service->current_profile_name();
    for (const cmake_profile_t* p : m_service->project().enabled())
    {
        const int i = m_tabs->addTab(p->name);
        if (m_service->failed(p->name))
        {
            m_tabs->setTabIcon(i, c_icon_painter::svg_icon(QStringLiteral("error")));
        }
        console(p->name);
        if (p->name == current)
        {
            m_tabs->setCurrentIndex(i);
        }
    }
    if (m_tabs->currentIndex() >= 0)
    {
        m_pages->setCurrentWidget(console(m_tabs->tabText(m_tabs->currentIndex())));
    }
}

c_console_view* c_cmake_tool_window::console(const QString& profile)
{
    if (c_console_view* c = m_consoles.value(profile))
    {
        return c;
    }
    auto* c = new c_console_view(m_pages);
    c->set_base_directory(m_service->source_directory());
    c->setLineWrapMode(m_soft_wrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    c->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(c, &c_console_view::location_activated, this, &c_cmake_tool_window::location_activated);
    connect(c, &QWidget::customContextMenuRequested, this,
            [this, c](const QPoint& pos)
            {
                QMenu menu(this);
                menu.addAction(c_icon_painter::make_icon(e_icon::copy), tr("Copy"), c, &QPlainTextEdit::copy);
                menu.addAction(c_icon_painter::make_icon(e_icon::diff), tr("Compare with Clipboard"), this,
                               [c]()
                               {
                                   const bool same = QApplication::clipboard()->text() == c->toPlainText();
                                   c->appendPlainText(same ? tr("\n[Clipboard content is identical]\n")
                                                           : tr("\n[Clipboard content differs]\n"));
                               });
                menu.addSeparator();
                menu.addAction(c_icon_painter::make_icon(e_icon::remove), tr("Clear All"), c, &QPlainTextEdit::clear);
                menu.exec(c->mapToGlobal(pos));
            });
    m_consoles.insert(profile, c);
    m_pages->addWidget(c);
    const QString existing = m_service->output(profile);
    if (!existing.isEmpty())
    {
        append(profile, existing, m_service->failed(profile));
    }
    else if (!m_service->is_configuring())
    {
        // The reference empty console: cmake.console.noOutput.
        c->append_text(tr("[No previous CMake output available]"));
    }
    return c;
}

void c_cmake_tool_window::append(const QString& profile, const QString& text, bool error)
{
    c_console_view* c = console(profile);
    c->set_base_directory(m_service->source_directory());
    const palette_t& pal = get_palette();
    const QColor red(0xf7, 0x54, 0x64);
    const QColor yellow(0xd6, 0xae, 0x58);
    // Colour per line like the reference: "CMake Error ..." blocks red, warnings yellow, rest normal.
    static thread_local QHash<c_console_view*, QColor> block_color;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString& line = lines[i];
        if (line.startsWith(QLatin1String("CMake Error")))
        {
            block_color[c] = red;
        }
        else if (line.startsWith(QLatin1String("CMake Warning")))
        {
            block_color[c] = yellow;
        }
        else if (!line.isEmpty() && !line.startsWith(QLatin1Char(' ')))
        {
            block_color[c] = QColor();
        }
        QColor color = block_color.value(c);
        if (!color.isValid() && error && line.startsWith(QLatin1Char('[')))
        {
            color = red;
        }
        c->append_text(line, color);
        if (line.startsWith(QLatin1String("CMake Error")))
        {
            // Profile badge like the reference' grey "Debug" chip.
            c->append_text(QStringLiteral("  ") + profile, pal.text_muted);
        }
        if (i + 1 < lines.size())
        {
            c->append_text(QStringLiteral("\n"));
        }
    }
    if (m_scroll_to_end)
    {
        c->verticalScrollBar()->setValue(c->verticalScrollBar()->maximum());
    }
    update_actions();
    if (error)
    {
        emit attention_requested();
    }
}

void c_cmake_tool_window::step_message(bool forward)
{
    c_console_view* c = current_console();
    if (!c)
    {
        return;
    }
    QTextBlock block = c->textCursor().block();
    block = forward ? block.next() : block.previous();
    while (block.isValid())
    {
        if (block.text().startsWith(QLatin1String("CMake Error")) ||
            block.text().startsWith(QLatin1String("CMake Warning")))
        {
            QTextCursor cursor(block);
            c->setTextCursor(cursor);
            c->centerCursor();
            return;
        }
        block = forward ? block.next() : block.previous();
    }
}

c_console_view* c_cmake_tool_window::current_console() const
{
    return qobject_cast<c_console_view*>(m_pages->currentWidget());
}

} // namespace ts_ide
