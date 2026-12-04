/**
 * @file cmake/cmake_tool_window.cpp
 * @brief Implementation of c_cmake_tool_window.
 */
#include "cmake/cmake_tool_window.h"
#include "cmake/cmake_service.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "views/console_view.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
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
    layout->setContentsMargins(0, 0, 0, 4);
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
    m_pages = new QStackedWidget(this);
    layout->addWidget(m_pages, 1);
    frame->set_content(this);

    c_flat_button* reload = frame->add_left_action(e_icon::refresh, tr("Reload CMake Project"));
    c_flat_button* stop = frame->add_left_action(e_icon::stop, tr("Stop"));
    c_flat_button* previous = frame->add_left_action(e_icon::chevron_up, tr("Previous Message"));
    c_flat_button* next = frame->add_left_action(e_icon::chevron_down, tr("Next Message"));
    c_flat_button* settings = frame->add_left_action(e_icon::gear, tr("CMake Settings"));
    c_flat_button* wrap = frame->add_left_action(e_icon::reformat, tr("Soft-Wrap"));
    c_flat_button* scroll = frame->add_left_action(e_icon::expand_all, tr("Scroll to End"));
    c_flat_button* print = frame->add_left_action(e_icon::save, tr("Save Output..."));
    c_flat_button* options = frame->add_left_action(e_icon::dots_v, tr("Options"));
    c_flat_button* clear = frame->add_left_action(e_icon::remove, tr("Clear All"));

    connect(reload, &QAbstractButton::clicked, m_service, &c_cmake_service::reload_project);
    connect(stop, &QAbstractButton::clicked, m_service, &c_cmake_service::stop);
    connect(previous, &QAbstractButton::clicked, this, [this]() { step_message(false); });
    connect(next, &QAbstractButton::clicked, this, [this]() { step_message(true); });
    connect(settings, &QAbstractButton::clicked, this, &c_cmake_tool_window::settings_requested);
    connect(wrap, &QAbstractButton::clicked, this,
            [this]()
            {
                m_soft_wrap = !m_soft_wrap;
                for (c_console_view* c : m_consoles)
                {
                    c->setLineWrapMode(m_soft_wrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
                }
            });
    connect(scroll, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_console_view* c = current_console())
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
                    c ? QFileDialog::getSaveFileName(this, tr("Save Output"), QStringLiteral("cmake-output.txt"))
                      : QString();
                QFile out(file);
                if (!file.isEmpty() && out.open(QIODevice::WriteOnly | QIODevice::Text))
                {
                    out.write(c->toPlainText().toUtf8());
                }
            });
    connect(clear, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_console_view* c = current_console())
                {
                    c->clear();
                }
            });
    connect(
        options, &QAbstractButton::clicked, this,
        [this, options]()
        {
            const QString profile = m_tabs->currentIndex() >= 0 ? m_tabs->tabText(m_tabs->currentIndex()) : QString();
            QMenu menu(this);
            menu.addAction(c_icon_painter::make_icon(e_icon::gear), tr("CMake Settings"), this,
                           &c_cmake_tool_window::settings_requested);
            menu.addAction(tr("Change Project Root..."), this,
                           [this]()
                           {
                               const QString dir = QFileDialog::getExistingDirectory(this, tr("Change Project Root"),
                                                                                     m_service->source_directory());
                               if (!dir.isEmpty())
                               {
                                   m_service->change_project_root(dir);
                               }
                           });
            menu.addAction(tr("Show Generated Files in Explorer"), this,
                           [this]()
                           {
                               if (const cmake_profile_t* p = m_service->current_profile())
                               {
                                   QDesktopServices::openUrl(
                                       QUrl::fromLocalFile(p->build_path(m_service->source_directory())));
                               }
                           });
            QAction* disable = menu.addAction(tr("Disable This Profile"), this,
                                              [this, profile]() { m_service->disable_profile(profile); });
            disable->setEnabled(!profile.isEmpty() && m_service->project().enabled().size() > 1);
            menu.addSeparator();
            menu.addAction(tr("Reset Cache and Reload Project"), m_service, &c_cmake_service::reset_cache_and_reload);
            menu.addAction(tr("Clean Build Directories and Reload Project"), m_service,
                           &c_cmake_service::clean_build_dirs_and_reload);
            menu.exec(options->mapToGlobal(QPoint(options->width(), 0)));
        });

    connect(m_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                if (index >= 0)
                {
                    m_pages->setCurrentWidget(console(m_tabs->tabText(index)));
                }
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
                        m_tabs->setTabIcon(t, ok ? QIcon() : c_icon_painter::make_icon(e_icon::error));
                    }
                }
                if (!ok)
                {
                    emit attention_requested();
                }
            });
    rebuild_tabs();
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
            m_tabs->setTabIcon(i, c_icon_painter::make_icon(e_icon::error));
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
