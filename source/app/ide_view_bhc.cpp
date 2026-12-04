/**
 * @file app/ide_view_bhc.cpp
 * @brief c_ide_view integration of the Build, Hierarchy and Coverage tool windows.
 */
#include "app/ide_view.h"
#include "app/tool_window_layout.h"
#include "cmake/cmake_service.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "lsp/lsp_manager.h"
#include "run/coverage_runner.h"
#include "run/run_service.h"
#include "views/build_view.h"
#include "views/coverage_view.h"
#include "views/hierarchy_view.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QPointer>
#include <QSettings>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QUrl>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns whether a run session is a build (its output belongs to the Build tool window).
 * @param title Session title.
 * @return True for Build / Rebuild / Clean sessions.
 */
bool is_build_session(const QString& title)
{
    return title == QObject::tr("Build") || title == QObject::tr("Rebuild") || title == QObject::tr("Clean") ||
           title.startsWith(QObject::tr("Build ")) || title.startsWith(QObject::tr("Rebuild "));
}

} // namespace

void c_ide_view::build_bhc_windows()
{
    // --- Build: "Sync" (CMake configure) and "Build Output" like the reference BuildContentManager ---
    m_build_window = new c_tool_window(tr("Build"), false, this);
    m_build_window->add_tab(tr("Sync"));
    m_build_window->add_tab(tr("Build Output"));
    m_build_pages = new QStackedWidget(m_build_window);
    m_sync_view = new c_build_history(true, m_build_pages);
    m_build_view = new c_build_history(false, m_build_pages);
    m_build_pages->addWidget(m_sync_view);
    m_build_pages->addWidget(m_build_view);
    m_build_pages->setCurrentWidget(m_build_view);
    m_build_window->set_content(m_build_pages);
    m_build_window->set_current_tab(1);
    connect(m_build_window, &c_tool_window::tab_changed, m_build_pages,
            [this](int index) { m_build_pages->setCurrentIndex(index == 0 ? 0 : 1); });
    auto current_history = [this]() { return static_cast<c_build_history*>(m_build_pages->currentWidget()); };
    auto current_build = [current_history]() { return current_history()->current(); };
    // The reference BuildView toolbar: Rerun, Stop, Filters (Show Warnings / Show Successful Steps), Pin, Previous /
    // Next Occurrence, Expand / Collapse.
    c_flat_button* rerun = m_build_window->add_action(e_icon::rerun, tr("Rerun"));
    c_flat_button* stop = m_build_window->add_action(e_icon::stop, tr("Stop"), QStringLiteral("Ctrl+F2"));
    c_flat_button* filters = m_build_window->add_action(e_icon::refresh, tr("Filters"));
    filters->set_svg(QStringLiteral("show"));
    c_flat_button* pin = m_build_window->add_action(e_icon::refresh, tr("Pin Active Tool Window Tab"));
    pin->set_svg(QStringLiteral("pin"));
    pin->setCheckable(true);
    c_flat_button* previous =
        m_build_window->add_action(e_icon::chevron_up, tr("Previous Occurrence"), QStringLiteral("Ctrl+Alt+Up"));
    c_flat_button* next =
        m_build_window->add_action(e_icon::chevron_down, tr("Next Occurrence"), QStringLiteral("Ctrl+Alt+Down"));
    c_flat_button* expand =
        m_build_window->add_action(e_icon::expand_all, tr("Expand All"), QStringLiteral("Ctrl+NumPad +"));
    c_flat_button* collapse =
        m_build_window->add_action(e_icon::collapse_all, tr("Collapse All"), QStringLiteral("Ctrl+NumPad -"));
    // The reference filter states "build.toolwindow.show.warnings / successful.steps.selection.state".
    const auto apply_filters = [this]()
    {
        QSettings settings;
        const bool warnings = settings.value(QStringLiteral("build/show_warnings"), true).toBool();
        const bool successful = settings.value(QStringLiteral("build/show_successful_steps"), false).toBool();
        m_build_view->set_filters(warnings, successful);
        m_sync_view->set_filters(warnings, successful);
    };
    apply_filters();
    auto update_build_actions = [this, stop, pin, current_build, current_history]()
    {
        stop->setEnabled(current_build()->is_running() || m_cmake->is_configuring());
        const QSignalBlocker blocker(pin);
        pin->setChecked(current_history()->is_pinned());
        pin->set_svg(pin->isChecked() ? QStringLiteral("pin_selected") : QStringLiteral("pin"));
    };
    connect(rerun, &QAbstractButton::clicked, this,
            [this, current_history]()
            {
                if (current_history() == m_sync_view)
                {
                    m_cmake->reload_project();
                }
                else
                {
                    handle_action(QStringLiteral("build.build"));
                }
            });
    connect(stop, &QAbstractButton::clicked, this,
            [this, current_history]()
            {
                if (current_history() == m_sync_view)
                {
                    m_cmake->stop();
                    return;
                }
                for (c_run_session* session : m_runner->sessions())
                {
                    if (session->is_running() && is_build_session(session->title()))
                    {
                        session->stop();
                    }
                }
            });
    connect(filters, &QAbstractButton::clicked, this,
            [filters, apply_filters]()
            {
                QMenu menu(filters);
                QSettings settings;
                auto add = [&menu, &settings, apply_filters](const QString& text, const QString& key, bool fallback)
                {
                    QAction* action = menu.addAction(text);
                    action->setCheckable(true);
                    action->setChecked(settings.value(key, fallback).toBool());
                    QObject::connect(action, &QAction::toggled, &menu,
                                     [key, apply_filters](bool on)
                                     {
                                         QSettings().setValue(key, on);
                                         apply_filters();
                                     });
                };
                add(tr("Show Warnings"), QStringLiteral("build/show_warnings"), true);
                add(tr("Show Successful Steps"), QStringLiteral("build/show_successful_steps"), false);
                menu.exec(filters->mapToGlobal(QPoint(0, filters->height())));
            });
    connect(pin, &QAbstractButton::toggled, this, [current_history](bool on) { current_history()->set_pinned(on); });
    connect(previous, &QAbstractButton::clicked, this, [current_build]() { current_build()->select_adjacent(-1); });
    connect(next, &QAbstractButton::clicked, this, [current_build]() { current_build()->select_adjacent(1); });
    connect(expand, &QAbstractButton::clicked, this, [current_build]() { current_build()->expand_all(); });
    connect(collapse, &QAbstractButton::clicked, this, [current_build]() { current_build()->collapse_all(); });
    for (c_build_history* history : { m_build_view, m_sync_view })
    {
        connect(history, &c_build_history::location_activated, this, &c_ide_view::open_file);
        connect(history, &c_build_history::state_changed, this, update_build_actions);
    }
    connect(m_build_pages, &QStackedWidget::currentChanged, this, update_build_actions);
    update_build_actions();
    connect(m_build_window, &c_tool_window::options_requested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::build));
                menu.exec(pos);
            });
    // Build sessions of the run service (CMake and the other build systems) are mirrored into "Build Output".
    connect(m_runner, &c_run_service::session_created, this,
            [this](c_run_session* session)
            {
                if (!is_build_session(session->title()))
                {
                    return;
                }
                m_build_view->new_run()->attach(session);
                m_build_window->set_current_tab(1);
                m_build_pages->setCurrentWidget(m_build_view);
                // After the Run console page so the Build tool window ends up in front, like the reference.
                QTimer::singleShot(0, this, [this]() { m_layout->show_tool(static_cast<int>(e_tool_window::build)); });
            });
    // CMake configure output goes to "Sync".
    auto sync_run = std::make_shared<QPointer<c_build_view>>();
    connect(m_cmake, &c_cmake_service::configure_started, m_sync_view,
            [this, sync_run](const QString& profile)
            {
                *sync_run = m_sync_view->new_run();
                (*sync_run)->start(tr("Sync '%1'").arg(profile));
            });
    connect(m_cmake, &c_cmake_service::configure_output, m_sync_view,
            [sync_run](const QString&, const QString& text, bool error)
            {
                if (*sync_run)
                {
                    (*sync_run)->append_output(text, error);
                }
            });
    connect(m_cmake, &c_cmake_service::configure_finished, m_sync_view,
            [sync_run](const QString&, bool success)
            {
                if (*sync_run)
                {
                    (*sync_run)->finish(success);
                }
            });

    // --- Hierarchy: one tab per hierarchy; a new hierarchy replaces the selected tab unless it is pinned ---
    m_hierarchy_window = new c_tool_window(tr("Hierarchy"), false, this);
    m_hierarchy_pages = new QStackedWidget(m_hierarchy_window);
    m_hierarchy_window->set_content(m_hierarchy_pages);
    m_hierarchy_tabs = new QTabBar(m_hierarchy_window);
    m_hierarchy_tabs->setDocumentMode(true);
    m_hierarchy_tabs->setExpanding(false);
    m_hierarchy_window->add_header_widget(m_hierarchy_tabs);
    m_hierarchy_tabs->setVisible(false); // Shown once a hierarchy gives the tab its title.
    connect(m_hierarchy_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                if (index >= 0 && index < m_hierarchy_pages->count())
                {
                    m_hierarchy_pages->setCurrentIndex(index);
                    m_hierarchy = static_cast<c_hierarchy_view*>(m_hierarchy_pages->widget(index));
                }
            });
    connect(m_hierarchy_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                QWidget* page = m_hierarchy_pages->widget(index);
                m_hierarchy_tabs->removeTab(index);
                m_hierarchy_pages->removeWidget(page);
                page->deleteLater();
                if (m_hierarchy_pages->count() == 0)
                {
                    m_hierarchy = nullptr;
                    m_hierarchy_tabs->setVisible(false);
                    bhc_hierarchy_target();
                }
            });
    bhc_hierarchy_target();
    connect(m_hierarchy_window, &c_tool_window::options_requested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::hierarchy));
                menu.exec(pos);
            });

    // --- Coverage: the last "Run with Coverage" suite plus the editor gutter stripes ---
    m_coverage_window = new c_tool_window(tr("Coverage"), false, this);
    m_coverage = new c_coverage_view(m_coverage_window);
    m_coverage_window->set_content(m_coverage);
    m_coverage_runner = new c_coverage_runner(m_runner, m_cmake, this);
    // The reference CoverageView actions: Generate Coverage Report, Import External Coverage Report, filters,
    // autoscroll, plus Hide Coverage.
    c_flat_button* generate = m_coverage_window->add_action(e_icon::refresh, tr("Generate Coverage Report…"));
    generate->set_svg(QStringLiteral("export"));
    c_flat_button* import = m_coverage_window->add_action(e_icon::refresh, tr("Import External Coverage Report…"));
    import->set_svg(QStringLiteral("download"));
    connect(generate, &QAbstractButton::clicked, this,
            [this]()
            {
                if (!m_coverage->has_report())
                {
                    notify(tr("No coverage results."), false);
                    return;
                }
                const QString directory = QFileDialog::getExistingDirectory(
                    this, tr("Generate Coverage Report"), QDir(m_root).filePath(QStringLiteral("coverage-report")));
                if (directory.isEmpty())
                {
                    return;
                }
                QString error;
                const QString index = write_coverage_html(m_coverage->report(), m_root, directory, &error);
                if (index.isEmpty())
                {
                    notify(error, true);
                    return;
                }
                QDesktopServices::openUrl(QUrl::fromLocalFile(index));
            });
    connect(import, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString path = QFileDialog::getOpenFileName(
                    this, tr("Import External Coverage Report"), m_root,
                    tr("Coverage reports (*.json *.json.gz *.info *.lcov);;All files (*)"));
                if (path.isEmpty())
                {
                    return;
                }
                QString error;
                const coverage_report_t report = import_coverage_report(path, m_root, &error);
                if (report.files.empty())
                {
                    notify(error, true);
                    return;
                }
                m_coverage->set_report(report);
                activate_tool(e_tool_window::coverage);
            });
    c_flat_button* hide_full = m_coverage_window->add_action(e_icon::refresh, tr("Hide Fully Covered Files"));
    hide_full->set_svg(QStringLiteral("filter"));
    hide_full->setCheckable(true);
    hide_full->setChecked(m_coverage->hide_fully_covered());
    c_flat_button* autoscroll = m_coverage_window->add_action(e_icon::refresh, tr("Navigate with Single Click"));
    autoscroll->set_svg(QStringLiteral("autoscroll_to_source"));
    autoscroll->setCheckable(true);
    autoscroll->setChecked(m_coverage->autoscroll());
    c_flat_button* hide = m_coverage_window->add_action(e_icon::close, tr("Hide Coverage"));
    connect(hide_full, &QAbstractButton::toggled, m_coverage, &c_coverage_view::set_hide_fully_covered);
    connect(autoscroll, &QAbstractButton::toggled, m_coverage, &c_coverage_view::set_autoscroll);
    connect(hide, &QAbstractButton::clicked, m_coverage, &c_coverage_view::clear);
    connect(m_coverage, &c_coverage_view::location_activated, this, &c_ide_view::open_file);
    connect(m_coverage, &c_coverage_view::report_changed, this,
            [this]()
            {
                for (c_code_editor* editor : m_editors->editors())
                {
                    editor->set_coverage(m_coverage->editor_marks(editor->file_path()));
                }
            });
    connect(m_editors, &c_editor_area::editor_created, this,
            [this](c_code_editor* editor) { editor->set_coverage(m_coverage->editor_marks(editor->file_path())); });
    connect(m_coverage_runner, &c_coverage_runner::notification, this,
            [this](const QString& text, bool error) { notify(text, error); });
    connect(m_coverage_runner, &c_coverage_runner::report_ready, this,
            [this](const coverage_report_t& report)
            {
                m_coverage->set_report(report);
                activate_tool(e_tool_window::coverage);
            });
    connect(m_coverage_window, &c_tool_window::options_requested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::coverage));
                menu.exec(pos);
            });
}

c_hierarchy_view* c_ide_view::bhc_hierarchy_target()
{
    if (m_hierarchy && !m_hierarchy->is_pinned())
    {
        return m_hierarchy;
    }
    auto* view = new c_hierarchy_view(m_hierarchy_pages);
    view->set_lsp(m_lsp);
    view->set_project(m_root);
    m_hierarchy_pages->addWidget(view);
    const int index = m_hierarchy_tabs->addTab(QString());
    connect(view, &c_hierarchy_view::title_changed, this,
            [this, view](const QString& title)
            {
                const int tab = m_hierarchy_pages->indexOf(view);
                if (tab >= 0)
                {
                    m_hierarchy_tabs->setTabText(tab, title);
                    m_hierarchy_tabs->setVisible(true);
                }
            });
    connect(view, &c_hierarchy_view::location_activated, this,
            [this, view](const QString& file, int line, int column, bool focus)
            {
                open_file(file, line, column);
                if (!focus)
                {
                    view->setFocus();
                }
            });
    connect(view, &c_hierarchy_view::message, this, [this](const QString& text, bool error) { notify(text, error); });
    connect(view, &c_hierarchy_view::close_requested, this,
            [this, view]()
            {
                const int tab = m_hierarchy_pages->indexOf(view);
                if (tab >= 0)
                {
                    emit m_hierarchy_tabs->tabCloseRequested(tab);
                }
                m_layout->hide_tool(static_cast<int>(e_tool_window::hierarchy));
            });
    // The reference content tab close button (closeSmall), shown once there is something to close.
    auto* close = new c_flat_button(e_icon::close_small, {}, e_button_style::ghost, m_hierarchy_tabs);
    close->setFixedSize(16, 16);
    close->setToolTip(tr("Close"));
    m_hierarchy_tabs->setTabButton(index, QTabBar::RightSide, close);
    connect(close, &QAbstractButton::clicked, this,
            [this, view]()
            {
                const int tab = m_hierarchy_pages->indexOf(view);
                if (tab >= 0)
                {
                    emit m_hierarchy_tabs->tabCloseRequested(tab);
                }
            });
    m_hierarchy_tabs->setCurrentIndex(index);
    m_hierarchy_pages->setCurrentWidget(view);
    m_hierarchy = view;
    return view;
}

void c_ide_view::bhc_project_opened()
{
    m_build_view->set_base_directory(m_root);
    m_sync_view->set_base_directory(m_root);
    m_build_view->clear();
    m_sync_view->clear();
    for (int i = 0; i < m_hierarchy_pages->count(); ++i)
    {
        static_cast<c_hierarchy_view*>(m_hierarchy_pages->widget(i))->set_project(m_root);
    }
    m_coverage->set_project(m_root);
    m_coverage->clear();
    m_coverage_runner->set_root(m_root);
}

bool c_ide_view::handle_bhc_action(const QString& id)
{
    const e_hierarchy_kind kind = id == QLatin1String("navigate.call_hierarchy")     ? e_hierarchy_kind::call
                                  : id == QLatin1String("navigate.method_hierarchy") ? e_hierarchy_kind::method
                                                                                     : e_hierarchy_kind::type;
    if (id == QLatin1String("navigate.type_hierarchy") || id == QLatin1String("navigate.call_hierarchy") ||
        id == QLatin1String("navigate.method_hierarchy"))
    {
        c_code_editor* editor = m_editors->current_editor();
        if (!editor)
        {
            return true;
        }
        bhc_hierarchy_target()->show_hierarchy(kind, editor);
        activate_tool(e_tool_window::hierarchy);
        return true;
    }
    if (id == QLatin1String("run.coverage"))
    {
        c_code_editor* editor = m_editors->current_editor();
        if (editor && QFileInfo(editor->file_path()).suffix().compare(QLatin1String("py"), Qt::CaseInsensitive) == 0)
        {
            save_all();
            m_coverage_runner->run_python(editor->file_path());
            return true;
        }
        save_all();
        m_coverage_runner->run_cmake_target();
        return true;
    }
    if (id == QLatin1String("view.build"))
    {
        activate_tool(e_tool_window::build, true);
        return true;
    }
    if (id == QLatin1String("view.hierarchy"))
    {
        activate_tool(e_tool_window::hierarchy, true);
        return true;
    }
    if (id == QLatin1String("view.coverage"))
    {
        activate_tool(e_tool_window::coverage, true);
        return true;
    }
    return false;
}

} // namespace ts_ide
