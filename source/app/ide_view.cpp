/**
 * @file app/ide_view.cpp
 * @brief Implementation of c_ide_view.
 */
#include "app/ide_view.h"
#include "analysis/run_page_tools.h"
#include "app/cpp_actions.h"
#include "app/tool_window_layout.h"
#include "cmake/cmake_profiles.h"
#include "cmake/cmake_service.h"
#include "cmake/cmake_tool_window.h"
#include "core/icon_painter.h"
#include "core/menu_factory.h"
#include "core/project_capabilities.h"
#include "core/user_prefs.h"
#include "database/database_tools.h"
#include "debug/debug_service.h"
#include "debug/debug_view.h"
#include "deployment/deployment_views.h"
#include "dialogs/new_cpp_dialogs.h"
#include "dialogs/reformat_dialogs.h"
#include "dotnet/dotnet_integration.h"
#include "editor/code_editor.h"
#include "editor/code_formatter.h"
#include "editor/editor_area.h"
#include "editor/editor_context_menu.h"
#include "editor/find_bar.h"
#include "editor/platform_actions.h"
#include "editor/reformat_runner.h"
#include "editor/syntax_highlighter.h"
#include "lsp/code_insight.h"
#include "lsp/lsp_client.h"
#include "lsp/lsp_manager.h"
#include "run/run_configurations_dialog.h"
#include "run/run_field_dialogs.h"
#include "run/run_launch.h"
#include "terminal/terminal_view.h"
#include "vcs/commit_view.h"
#include "vcs/git_log_view.h"
#include "vcs/git_operations.h"
#include "vcs/git_service.h"
#include "views/bookmarks_view.h"
#include "views/build_tool_view.h"
#include "views/console_view.h"
#include "views/problems_view.h"
#include "views/project_menu.h"
#include "views/project_view.h"
#include "views/services_view.h"
#include "views/structure_view.h"
#include "views/todo_view.h"
#include "views/typescript_view.h"
#include "views/usages_view.h"
#include "web/npm_view.h"
#include "web/web_linters.h"
#include "web/web_tooling.h"
#include "widgets/action_state.h"
#include "widgets/flat_button.h"
#include "widgets/list_popup.h"
#include "widgets/progress_dialog.h"
#include "widgets/status_bar.h"
#include "widgets/svg_stripe_button.h"
#include "widgets/tool_window.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Copies a file or directory recursively.
 * @param from Source.
 * @param to   Destination (must not exist).
 * @return True on success.
 */
bool copy_recursively(const QString& from, const QString& to)
{
    const QFileInfo info(from);
    if (info.isFile())
    {
        return QFile::copy(from, to);
    }
    if (!QDir().mkpath(to))
    {
        return false;
    }
    for (const QFileInfo& child : QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
    {
        if (!copy_recursively(child.absoluteFilePath(), QDir(to).filePath(child.fileName())))
        {
            return false;
        }
    }
    return true;
}

} // namespace

c_ide_view::c_ide_view(c_status_bar* status_bar, QWidget* parent) : QWidget(parent), m_status(status_bar)
{
    m_git = new c_git_service(this);
    m_runner = new c_run_service(this);
    m_cmake = new c_cmake_service(m_runner, this);
    m_settings = ide_settings_t::load(QString());

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(5);

    build_tool_windows();
    build_tool_strips();

    m_horizontal = new QSplitter(Qt::Horizontal, this);
    m_horizontal->setHandleWidth(5);
    m_horizontal->setProperty("island_gap", true);
    m_horizontal->setChildrenCollapsible(false);
    m_horizontal->addWidget(m_layout->left_area());
    m_horizontal->addWidget(m_editors);
    m_horizontal->addWidget(m_layout->right_area());
    m_horizontal->setStretchFactor(1, 1);
    m_horizontal->setSizes({ 455, 900, 300 });

    m_vertical = new QSplitter(Qt::Vertical, this);
    m_vertical->setHandleWidth(5);
    m_vertical->setProperty("island_gap", true);
    m_vertical->setChildrenCollapsible(false);
    m_vertical->addWidget(m_horizontal);
    m_vertical->addWidget(m_layout->bottom_area());
    m_vertical->setStretchFactor(0, 1);
    m_vertical->setSizes({ 640, 320 });

    root->addWidget(m_layout->left_stripe());
    root->addWidget(m_vertical, 1);
    root->addWidget(m_layout->right_stripe());
    const auto apply_layout_mode = [this, root]()
    {
        const palette_t& pal = get_palette();
        root->setSpacing(pal.islands ? 5 : 1);
        setAutoFillBackground(!pal.islands);
        QPalette view_palette = palette();
        view_palette.setColor(QPalette::Window, pal.divider);
        setPalette(view_palette);
        for (QWidget* stripe : { m_layout->left_stripe(), m_layout->right_stripe() })
        {
            stripe->setAutoFillBackground(!pal.islands);
            QPalette stripe_palette = stripe->palette();
            stripe_palette.setColor(QPalette::Window, pal.window_bg);
            stripe->setPalette(stripe_palette);
        }
    };
    apply_layout_mode();
    connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, this, apply_layout_mode);

    connect_services();
    apply_settings(m_settings);

    auto* vcs_timer = new QTimer(this);
    vcs_timer->setInterval(5000);
    connect(vcs_timer, &QTimer::timeout, this,
            [this]()
            {
                if (!m_root.isEmpty() && isVisible())
                {
                    m_git->refresh();
                }
            });
    vcs_timer->start();
}

c_ide_view::~c_ide_view()
{
    release_view_states(this);
}

void c_ide_view::build_tool_windows()
{
    m_project_window = new c_tool_window(tr("Project"), true, this);
    m_tree = new c_project_view(m_project_window);
    m_project_window->set_content(m_tree);
    c_flat_button* new_file =
        m_project_window->add_action(e_icon::plus, tr("New File or Directory\u2026"), QStringLiteral("Alt+Insert"));
    new_file->set_dropdown_corner(true);
    c_flat_button* locate = m_project_window->add_action(e_icon::locate, tr("Select Opened File (Alt+F1, 1)"));
    c_flat_button* expand =
        m_project_window->add_action(e_icon::expand_all, tr("Expand Selected"), QStringLiteral("Ctrl+NumPad +"),
                                     tr("Press %1 to expand all nodes").arg(QStringLiteral("Ctrl+Shift+NumPad +")));
    c_flat_button* collapse =
        m_project_window->add_action(e_icon::collapse_all, tr("Collapse All"), QStringLiteral("Ctrl+NumPad -"));
    connect(new_file, &QAbstractButton::clicked, this,
            [this, new_file]()
            {
                if (!m_menus)
                {
                    return;
                }
                const std::vector<menu_entry_t> entries = project_tree_menu(project_menu_context_t());
                QMenu* menu = m_menus->create_menu(entries.front().children, this);
                menu->exec(new_file->mapToGlobal(QPoint(0, new_file->height())));
                menu->deleteLater();
            });
    connect(locate, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_code_editor* editor = m_editors->current_editor())
                {
                    m_tree->reveal(editor->file_path());
                }
            });
    connect(expand, &QAbstractButton::clicked, m_tree, &c_project_view::expand_selected);
    connect(collapse, &QAbstractButton::clicked, m_tree, &c_project_view::collapse_all_nodes);
    auto update_project_actions = [this, new_file, locate, expand, collapse]()
    {
        const bool selection = !m_tree->selectedItems().isEmpty();
        new_file->setEnabled(selection);
        expand->setEnabled(selection);
        collapse->setEnabled(m_tree->topLevelItemCount() > 0);
        locate->setEnabled(m_editors && m_editors->current_editor() != nullptr);
        m_project_window->set_action_available(locate, !m_autoscroll_from_source);
    };
    m_update_project_actions = update_project_actions;
    bind_view_state(m_tree, update_project_actions);
    connect(m_project_window, &c_tool_window::options_requested, this, &c_ide_view::show_project_options);
    update_project_actions();
    connect(m_tree, &c_project_view::file_activated, this, [this](const QString& path) { open_file(path); });
    connect(m_tree, &c_project_view::context_menu_requested, this, &c_ide_view::show_tree_menu);
    connect(m_tree, &c_project_view::files_transferred, m_git, &c_git_service::refresh);
    connect(m_tree, &c_project_view::paths_moved, this,
            [this](const QHash<QString, QString>& moves)
            {
                for (c_code_editor* editor : m_editors->editors())
                {
                    const QString path = editor->file_path();
                    for (auto it = moves.constBegin(); it != moves.constEnd(); ++it)
                    {
                        if (path == it.key() || path.startsWith(it.key() + QLatin1Char('/')))
                        {
                            editor->set_file_path(it.value() + path.mid(it.key().size()));
                            emit editor->document()->modificationChanged(editor->document()->isModified());
                            break;
                        }
                    }
                }
            });

    m_commit_window = new c_tool_window(tr("Commit"), false, this);
    m_commit = new c_commit_view(m_git, m_commit_window);
    m_commit_window->set_content(m_commit);
    connect(m_commit, &c_commit_view::open_file_requested, this, [this](const QString& path) { open_file(path); });

    m_structure_window = new c_tool_window(tr("Structure"), false, this);
    m_structure = new c_structure_view(m_structure_window);
    m_structure_window->set_content(m_structure);
    m_structure->set_lsp_provider([this]() { return m_lsp; });
    c_flat_button* view_options = m_structure_window->add_action(e_icon::none, tr("View Options"));
    view_options->set_svg(QStringLiteral("view_options"));
    connect(view_options, &QAbstractButton::clicked, this,
            [this, view_options]()
            {
                QMenu menu(this);
                m_structure->fill_view_options(&menu);
                menu.exec(view_options->mapToGlobal(QPoint(0, view_options->height())));
            });
    connect(m_structure_window, &c_tool_window::options_requested, this,
            [this](const QPoint& global_pos)
            {
                QMenu menu(this);
                m_structure->fill_options(&menu);
                menu.addSeparator();
                m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::structure));
                menu.exec(global_pos);
            });
    connect(m_structure, &c_structure_view::action_requested, this, [this](const QString& id) { handle_action(id); });

    m_run_window = new c_tool_window(tr("Run"), false, this);
    auto* run_page = new QWidget(m_run_window);
    auto* run_layout = new QVBoxLayout(run_page);
    run_layout->setContentsMargins(0, 0, 0, 4);
    run_layout->setSpacing(0);
    m_run_tabs = new QTabBar(run_page);
    m_run_tabs->setDocumentMode(true);
    m_run_tabs->setTabsClosable(true);
    m_run_tabs->setExpanding(false);
    m_run_tabs->setDrawBase(false);
    on_theme_changed(m_run_tabs,
                     [=]()
                     {
                         m_run_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 4px 8px; margin: 0px 2px 4px 2px;
                       border: 1px solid transparent; border-radius: 6px; }
        QTabBar::tab:selected { background: %2; }
        QTabBar::tab:hover:!selected { background: %3; }
    )")
                                                       .arg(get_palette().text.name(), get_palette().selection.name(),
                                                            css_colour(get_palette().button_hover)));
                     });
    m_run_pages = new QStackedWidget(run_page);
    run_layout->addWidget(m_run_tabs);
    run_layout->addWidget(m_run_pages, 1);
    m_run_window->set_content(run_page);
    c_flat_button* rerun = m_run_window->add_left_action(e_icon::rerun, tr("Rerun (Ctrl+F5)"));
    c_flat_button* stop = m_run_window->add_left_action(e_icon::stop, tr("Stop (Ctrl+F2)"));
    c_flat_button* edit = m_run_window->add_left_action(e_icon::gear, tr("Edit Configurations..."));
    connect(rerun, &QAbstractButton::clicked, this, [this]() { handle_action(QStringLiteral("run.rerun")); });
    connect(stop, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_run_session* session = current_session())
                {
                    session->stop();
                }
            });
    connect(edit, &QAbstractButton::clicked, this, [this]() { edit_configurations(); });
    connect(m_run_tabs, &QTabBar::currentChanged, m_run_pages, &QStackedWidget::setCurrentIndex);
    const auto update_run_actions = [this, rerun, stop = QPointer<c_flat_button>(stop)]()
    {
        const c_run_session* session = current_session();
        rerun->setEnabled(session && !session->is_starting());
        if (stop)
        {
            stop->setEnabled(session && session->is_running() && !session->is_starting());
        }
    };
    connect(m_run_tabs, &QTabBar::currentChanged, rerun, update_run_actions);
    connect(this, &c_ide_view::run_actions_changed, rerun, update_run_actions);
    update_run_actions();
    connect(m_run_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                auto* session = m_run_tabs->tabData(index).value<c_run_session*>();
                QWidget* page = m_run_pages->widget(index);
                m_run_tabs->removeTab(index);
                m_run_pages->removeWidget(page);
                page->deleteLater();
                if (session)
                {
                    m_runner->close_session(session);
                }
                if (m_run_tabs->count() == 0)
                {
                    m_layout->hide_tool(static_cast<int>(e_tool_window::run));
                }
            });

    m_terminal_window = new c_tool_window(tr("Terminal"), false, this);
    m_terminals = new QStackedWidget(m_terminal_window);
    m_terminal_window->set_content(m_terminals);
    m_terminal_tabs = new QTabBar(m_terminal_window);
    m_terminal_tabs->setDocumentMode(true);
    m_terminal_tabs->setTabsClosable(true);
    m_terminal_tabs->setExpanding(false);
    m_terminal_tabs->setDrawBase(false);
    m_terminal_tabs->setMovable(true);
    m_terminal_tabs->setUsesScrollButtons(false);
    m_terminal_tabs->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    on_theme_changed(m_terminal_tabs,
                     [=]()
                     {
                         m_terminal_tabs->setStyleSheet(
                             QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 0px 4px 0px 8px; margin: 0px 2px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; }
        QTabBar::tab:selected { background: %2; border-color: %3; }
        QTabBar::tab:hover:!selected { background: %4; }
        QTabBar::close-button { image: url(:/icons/close_small%5.svg); subcontrol-position: right; margin-left: 4px; }
        QTabBar::close-button:hover { background: %4; border-radius: 3px; }
    )")
                                 .arg(get_palette().text.name(), get_palette().tab_selected.name(),
                                      get_palette().tab_selected_border.name(), css_colour(get_palette().button_hover),
                                      get_palette().dark ? QString() : QStringLiteral("_light")));
                     });
    m_terminal_window->add_header_widget(m_terminal_tabs);
    c_flat_button* add = m_terminal_window->add_left_action(e_icon::plus, tr("New Tab (Ctrl+Shift+T)"));
    c_flat_button* more = m_terminal_window->add_left_action(e_icon::chevron_down, tr("Options"));
    connect(add, &QAbstractButton::clicked, this, [this]() { add_terminal(m_root); });
    connect(more, &QAbstractButton::clicked, this,
            [this, more]()
            {
                QMenu* menu = new QMenu(this);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                menu->setProperty("ts_list_popup", true);
                QFile shells(QStringLiteral("/etc/shells"));
                QStringList paths;
                if (shells.open(QIODevice::ReadOnly | QIODevice::Text))
                {
                    for (const QByteArray& raw : shells.readAll().split('\n'))
                    {
                        paths << QString::fromLocal8Bit(raw).trimmed();
                    }
                }
                static const QStringList order = { QStringLiteral("bash"),   QStringLiteral("zsh"),
                                                   QStringLiteral("fish"),   QStringLiteral("nu"),
                                                   QStringLiteral("pwsh"),   QStringLiteral("xonsh"),
                                                   QStringLiteral("elvish"), QStringLiteral("ksh"),
                                                   QStringLiteral("tcsh") };
                for (const QString& wanted : order)
                {
                    QStringList matches;
                    for (const QString& path : std::as_const(paths))
                    {
                        if (!path.startsWith(QLatin1Char('#')) && QFileInfo(path).fileName() == wanted &&
                            QFileInfo(path).isExecutable())
                        {
                            matches << path;
                        }
                    }
                    std::sort(matches.begin(), matches.end(), [](const QString& a, const QString& b)
                              { return a.startsWith(QLatin1String("/bin/")) > b.startsWith(QLatin1String("/bin/")); });
                    for (const QString& path : std::as_const(matches))
                    {
                        menu->addAction(QStringLiteral("%1 (%2)").arg(wanted, path), this,
                                        [this, path, wanted]() { add_terminal(m_root, { path }, wanted); });
                    }
                }
                menu->addAction(tr("New SSH Session..."), this,
                                [this]()
                                {
                                    bool ok = false;
                                    const QString target = QInputDialog::getText(this, tr("New SSH Session"),
                                                                                 tr("Host (user@host[:port]):"),
                                                                                 QLineEdit::Normal, QString(), &ok)
                                                               .trimmed();
                                    if (!ok || target.isEmpty())
                                    {
                                        return;
                                    }
                                    QStringList command = { QStringLiteral("ssh") };
                                    QString host = target;
                                    if (const qsizetype colon = host.lastIndexOf(QLatin1Char(':')); colon > 0)
                                    {
                                        command << QStringLiteral("-p") << host.mid(colon + 1);
                                        host = host.left(colon);
                                    }
                                    command << host;
                                    add_terminal(m_root, command, host);
                                });
                menu->addSeparator();
                menu->addAction(c_icon_painter::make_icon(e_icon::gear), tr("Settings"), this,
                                [this]() { emit unhandled_action(QStringLiteral("file.settings")); });
                if (!menu->actions().isEmpty())
                {
                    menu->setActiveAction(menu->actions().first());
                }
                menu->popup(more->mapToGlobal(QPoint(0, more->height() + 2)));
            });
    connect(m_terminal_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                if (index < 0)
                {
                    return;
                }
                if (QWidget* page = m_terminal_tabs->tabData(index).value<QWidget*>())
                {
                    m_terminals->setCurrentWidget(page);
                }
            });
    connect(m_terminal_tabs, &QTabBar::tabCloseRequested, this, &c_ide_view::close_terminal);
    auto* new_tab = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")), m_terminal_window);
    new_tab->setContext(Qt::WidgetWithChildrenShortcut);
    connect(new_tab, &QShortcut::activated, this, [this]() { add_terminal(m_root); });

    m_problems_window = new c_tool_window(tr("Problems"), false, this);
    m_problems_window->add_tab(tr("File"));
    m_problems_window->add_tab(tr("Project Errors"));
    m_problems = new c_problems_view(m_problems_window);
    m_problems_stack = new QStackedWidget(m_problems_window);
    auto* problems_split = new QSplitter(Qt::Horizontal, m_problems_stack);
    problems_split->addWidget(m_problems);
    problems_split->addWidget(m_problems->create_preview(problems_split));
    m_problems_stack->addWidget(problems_split);
    m_problems_window->set_content(m_problems_stack);
    connect(m_problems_window, &c_tool_window::tab_changed, this,
            [this](int tab)
            {
                m_problems_stack->setCurrentIndex(tab >= 2 ? 1 : 0);
                if (tab < 2)
                {
                    m_problems->set_file_scope(tab == 0);
                }
            });
    connect(m_problems, &c_problems_view::location_activated, this,
            [this](const QString& path, int line, int column) { open_file(path, line, column); });
    c_flat_button* problem_options = m_problems_window->add_left_action(e_icon::none, tr("Options"));
    problem_options->set_svg(QStringLiteral("group_by"));
    c_flat_button* quick_fixes = m_problems_window->add_left_action(e_icon::none, tr("Show Quick Fixes (Alt+Enter)"));
    quick_fixes->set_svg(QStringLiteral("intention_bulb"));
    c_flat_button* problem_preview = m_problems_window->add_left_action(e_icon::none, tr("Show Preview"));
    problem_preview->set_svg(QStringLiteral("preview_details"));
    problem_preview->setCheckable(true);
    problem_preview->setChecked(m_problems->preview());
    connect(problem_preview, &QAbstractButton::toggled, m_problems, &c_problems_view::set_preview);
    connect(quick_fixes, &QAbstractButton::clicked, m_problems, &c_problems_view::show_quick_fixes);
    connect(m_problems, &c_problems_view::quick_fixes_requested, this,
            [this](const QString& path, int line, int column)
            {
                open_file(path, line, column);
                m_insight->handle_action(QStringLiteral("code.quick_fix"));
            });
    bind_view_state(m_problems, [this, quick_fixes]() { quick_fixes->setEnabled(m_problems->can_show_quick_fixes()); });
    c_flat_button* expand_problems = m_problems_window->add_left_action(e_icon::expand_all, tr("Expand All"));
    c_flat_button* collapse_problems = m_problems_window->add_left_action(e_icon::collapse_all, tr("Collapse All"));
    connect(problem_options, &QAbstractButton::clicked, this,
            [this, problem_options]()
            {
                QMenu menu(this);
                m_problems->fill_options(&menu);
                menu.exec(problem_options->mapToGlobal(QPoint(problem_options->width(), 0)));
            });
    connect(expand_problems, &QAbstractButton::clicked, m_problems, &QTreeWidget::expandAll);
    connect(collapse_problems, &QAbstractButton::clicked, m_problems, &QTreeWidget::collapseAll);
    bind_tree_expander(m_problems, expand_problems, collapse_problems);

    m_git_window = new c_tool_window(tr("Git"), false, this);
    const int log_tab = m_git_window->add_tab(tr("Log"));
    auto console_tab = std::make_shared<int>(m_git_window->add_tab(tr("Console"), true));
    auto* git_pages = new QStackedWidget(m_git_window);
    m_git_log = new c_git_log_view(m_git, git_pages);
    m_git_ops = new c_git_operations(m_git, this);
    connect(m_git_log, &c_git_log_view::commit_message_requested, this,
            [this](const QString& message)
            {
                activate_tool(e_tool_window::commit);
                m_commit->set_commit_message(message);
            });
    git_pages->addWidget(m_git_log);
    m_git_window->set_content(git_pages);
    auto git_tab_pages = std::make_shared<QHash<int, c_git_log_view*>>();
    auto show_git_tab = [this, git_pages, git_tab_pages, log_tab, console_tab](int tab)
    {
        if (tab == log_tab || tab == *console_tab)
        {
            git_pages->setCurrentWidget(m_git_log);
            m_git_log->show_page(tab == *console_tab ? 1 : 0);
        }
        else if (c_git_log_view* page = git_tab_pages->value(tab))
        {
            git_pages->setCurrentWidget(page);
        }
    };
    connect(m_git_window, &c_tool_window::tab_changed, this, show_git_tab);
    m_git_window->set_tab_actions(tr("Open New Git Log Tab"),
                                  [this, console_tab, show_git_tab]()
                                  {
                                      const auto row = [](const QString& text, std::function<void()> run)
                                      {
                                          list_popup_item_t item;
                                          item.text = text;
                                          item.enabled = bool(run);
                                          item.on_triggered = std::move(run);
                                          return item;
                                      };
                                      std::vector<list_popup_item_t> items;
                                      items.push_back(row(tr("Open New Git Log Editor Tab"), {}));
                                      items.push_back(row(tr("Show History"), {}));
                                      items.push_back(row(tr("Show VCS Console Tab"),
                                                          [this, console_tab, show_git_tab]()
                                                          {
                                                              if (*console_tab < 0)
                                                              {
                                                                  *console_tab =
                                                                      m_git_window->add_tab(tr("Console"), true);
                                                              }
                                                              m_git_window->set_current_tab(*console_tab);
                                                              show_git_tab(*console_tab);
                                                          }));
                                      items.push_back(list_popup_item_t::make_separator());
                                      items.push_back(row(tr("Settings"), {}));
                                      return items;
                                  });
    connect(m_git_window, &c_tool_window::new_tab_requested, this,
            [this, git_pages, git_tab_pages, show_git_tab]()
            {
                int number = 1;
                QSet<QString> used;
                for (c_git_log_view* page : std::as_const(*git_tab_pages))
                {
                    used.insert(page->objectName());
                }
                while (used.contains(QStringLiteral("Log-%1").arg(number)))
                {
                    ++number;
                }
                const QString name = QStringLiteral("Log-%1").arg(number);
                auto* page = new c_git_log_view(m_git, git_pages);
                page->setObjectName(name);
                git_pages->addWidget(page);
                const int tab = m_git_window->add_tab(name, true);
                git_tab_pages->insert(tab, page);
                m_git_window->set_current_tab(tab);
                show_git_tab(tab);
                page->reload();
            });
    connect(m_git_window, &c_tool_window::tab_close_requested, this,
            [this, git_tab_pages, log_tab, console_tab](int tab)
            {
                if (tab == log_tab)
                {
                    return;
                }
                if (tab == *console_tab)
                {
                    *console_tab = -1;
                }
                if (c_git_log_view* page = git_tab_pages->take(tab))
                {
                    page->deleteLater();
                }
                m_git_window->remove_tab(tab);
            });

    m_find_window = new c_tool_window(tr("Find"), false, this);
    m_usages = new c_usages_view(m_find_window);
    m_find_window->set_content(m_usages);
    c_flat_button* rerun_search = m_find_window->add_left_action(e_icon::rerun, tr("Rerun (Ctrl+Shift+F9)"));
    c_flat_button* previous_result =
        m_find_window->add_left_action(e_icon::chevron_up, tr("Previous Occurrence (Ctrl+Alt+Up)"));
    c_flat_button* next_result =
        m_find_window->add_left_action(e_icon::chevron_down, tr("Next Occurrence (Ctrl+Alt+Down)"));
    c_flat_button* group_results = m_find_window->add_left_action(e_icon::none, tr("View Options"));
    group_results->set_svg(QStringLiteral("view_options"));
    c_flat_button* expand_results = m_find_window->add_left_action(e_icon::expand_all, tr("Expand All"));
    c_flat_button* collapse_results = m_find_window->add_left_action(e_icon::collapse_all, tr("Collapse All"));
    connect(previous_result, &QAbstractButton::clicked, this, [this]() { m_usages->step(false); });
    connect(next_result, &QAbstractButton::clicked, this, [this]() { m_usages->step(true); });
    connect(expand_results, &QAbstractButton::clicked, m_usages, &QTreeWidget::expandAll);
    connect(collapse_results, &QAbstractButton::clicked, m_usages, &QTreeWidget::collapseAll);
    m_usages->bind_occurrence_buttons(previous_result, next_result);
    connect(rerun_search, &QAbstractButton::clicked, m_usages, &c_usages_view::rerun);
    connect(m_usages, &c_usages_view::rerun_changed, rerun_search,
            [this, rerun_search]() { rerun_search->setEnabled(m_usages->can_rerun()); });
    rerun_search->setEnabled(m_usages->can_rerun());
    connect(group_results, &QAbstractButton::clicked, this,
            [this, group_results]()
            {
                QMenu menu(this);
                menu.addSection(tr("Group By"));
                m_usages->fill_group_options(&menu);
                menu.exec(group_results->mapToGlobal(QPoint(0, group_results->height())));
            });
    connect(m_usages, &c_usages_view::location_activated, this,
            [this](const QString& path, int line, int column) { open_file(path, line, column); });

    m_cmake_window = new c_tool_window(tr("CMake"), false, this);
    auto* cmake_view = new c_cmake_tool_window(m_cmake, m_cmake_window);
    connect(cmake_view, &c_cmake_tool_window::settings_requested, this,
            [this]() { emit settings_page_requested(tr("CMake")); });
    connect(cmake_view, &c_cmake_tool_window::location_activated, this,
            [this](const QString& path, int line, int column) { open_file(path, line, column); });
    connect(m_cmake, &c_cmake_service::configure_finished, this,
            [this](const QString&, bool ok)
            {
                if (!ok)
                {
                    activate_tool(e_tool_window::cmake);
                }
                publish_selection();
            });
    connect(m_cmake, &c_cmake_service::configure_started, this,
            [this]()
            {
                if (!m_layout->is_slot_busy(static_cast<int>(e_tool_window::cmake)))
                {
                    activate_tool(e_tool_window::cmake);
                }
            });
    connect(m_cmake, &c_cmake_service::profiles_changed, this, [this]() { publish_selection(); });
    connect(m_cmake, &c_cmake_service::notification, this,
            [this](const QString& text, bool error) { notify(text, error); });

    c_run_configuration_store::set_cmake_target_provider(
        [this]()
        {
            QStringList names;
            for (const cmake_target_t& t : m_cmake->targets())
            {
                if (t.type != QLatin1String("UTILITY") && t.type != QLatin1String("INTERFACE_LIBRARY"))
                {
                    names << t.name;
                }
            }
            return names;
        });
    connect(m_cmake, &c_cmake_service::targets_changed, this, [this]() { sync_cmake_configurations(); });
    set_macro_provider(
        [this]()
        {
            std::vector<macro_t> macros;
            const cmake_profile_t* p = m_cmake->current_profile();
            const QString build_dir = p ? p->build_path(m_root) : QString();
            const run_configuration_t* c = m_configs.find(m_configs.selected());
            const cmake_target_t t = c ? m_cmake->target(c->extra) : cmake_target_t {};
            c_code_editor* editor = m_editors->current_editor();
            const QString file = editor ? editor->file_path() : QString();
            macros.push_back(
                { QStringLiteral("CMakeCurrentBuildDir"), tr("Current CMake build directory"), build_dir });
            macros.push_back({ QStringLiteral("CMakeCurrentBuildTypeName"), tr("Current CMake build type name"),
                               p ? p->build_type : QString() });
            macros.push_back({ QStringLiteral("CMakeCurrentExecutableName"), tr("Current CMake executable name"),
                               QFileInfo(t.artifact).fileName() });
            macros.push_back(
                { QStringLiteral("CMakeCurrentGenerationDir"), tr("Current CMake generation directory"), build_dir });
            macros.push_back(
                { QStringLiteral("CMakeCurrentProductFile"), tr("Current CMake product file"), t.artifact });
            macros.push_back({ QStringLiteral("CMakeCurrentTargetName"), tr("Current CMake target name"), t.name });
            macros.push_back({ QStringLiteral("ProjectFileDir"), tr("The directory of the project file"), m_root });
            macros.push_back(
                { QStringLiteral("ProjectName"), tr("The name of the current project"), QFileInfo(m_root).fileName() });
            macros.push_back({ QStringLiteral("FilePath"), tr("File path"), file });
            macros.push_back({ QStringLiteral("FileDir"), tr("File directory"), QFileInfo(file).absolutePath() });
            macros.push_back({ QStringLiteral("FileName"), tr("File name"), QFileInfo(file).fileName() });
            macros.push_back(
                { QStringLiteral("ClipboardContent"), tr("Clipboard content"), QApplication::clipboard()->text() });
            return macros;
        });

    m_notify_window = new c_tool_window(tr("Notifications"), false, this);
    m_notifications = new QListWidget(m_notify_window);
    m_notifications->setWordWrap(true);
    m_notifications->setFrameShape(QFrame::NoFrame);
    m_notify_window->set_content(m_notifications);
    c_flat_button* clear_notifications = m_notify_window->add_action(e_icon::close_small, tr("Clear All"));
    connect(clear_notifications, &QAbstractButton::clicked, m_notifications, &QListWidget::clear);
    bind_view_state(m_notifications,
                    [this, clear_notifications]() { clear_notifications->setEnabled(m_notifications->count() > 0); });

    m_bookmarks_window = new c_tool_window(tr("Bookmarks"), false, this);
    m_bookmarks = new c_bookmarks_view(m_bookmarks_window);
    m_bookmarks_window->set_content(m_bookmarks);
    c_flat_button* create_list =
        m_bookmarks_window->add_action(e_icon::plus, tr("Create Bookmark List\u2026"), QStringLiteral("Alt+Insert"));
    c_flat_button* edit_bookmark = m_bookmarks_window->add_action(e_icon::edit, tr("Edit"), QStringLiteral("F2"));
    c_flat_button* locate_bookmark = m_bookmarks_window->add_action(e_icon::locate, tr("Select Opened File"));
    c_flat_button* expand_bookmarks =
        m_bookmarks_window->add_action(e_icon::expand_all, tr("Expand All"), QStringLiteral("Ctrl+NumPad +"));
    c_flat_button* collapse_bookmarks =
        m_bookmarks_window->add_action(e_icon::collapse_all, tr("Collapse All"), QStringLiteral("Ctrl+NumPad -"));
    connect(create_list, &QAbstractButton::clicked, m_bookmarks, &c_bookmarks_view::create_list);
    connect(edit_bookmark, &QAbstractButton::clicked, m_bookmarks, &c_bookmarks_view::edit_selected);
    connect(expand_bookmarks, &QAbstractButton::clicked, m_bookmarks, &QTreeWidget::expandAll);
    connect(collapse_bookmarks, &QAbstractButton::clicked, m_bookmarks, &QTreeWidget::collapseAll);
    connect(locate_bookmark, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_code_editor* editor = m_editors->current_editor())
                {
                    int line = 0;
                    int column = 0;
                    editor->caret_position(line, column);
                    m_bookmarks->select_location(editor->file_path(), line + 1);
                }
            });
    connect(m_bookmarks, &c_bookmarks_view::location_activated, this,
            [this](const QString& path, int line) { open_file(path, std::max(line, 1), 1); });
    connect(m_bookmarks_window, &c_tool_window::options_requested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                m_bookmarks->add_options(&menu);
                m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::bookmarks));
                menu.exec(pos);
            });

    m_todo_window = new c_tool_window(tr("TODO"), false, this);
    m_todo_window->add_tab(tr("Project"));
    m_todo_window->add_tab(tr("Current File"));
    m_todo = new c_todo_view(m_todo_window);
    m_todo_window->set_content(m_todo);
    connect(m_todo_window, &c_tool_window::tab_changed, m_todo,
            [this](int index) { m_todo->set_current_file_scope(index == 1); });
    connect(m_todo, &c_todo_view::location_activated, this, &c_ide_view::open_file);
    build_remote_tools();

    const auto run_in_console = [this](const QString& title, const QString& command, const QString& directory)
    {
        save_all();
        m_runner->execute(title, command, directory);
        activate_tool(e_tool_window::run);
    };
    m_gradle_window = new c_tool_window(tr("Gradle"), false, this);
    m_gradle = new c_build_tool_view(e_build_tool::gradle, m_gradle_window);
    m_gradle_window->set_content(m_gradle);
    m_gradle->install_actions(m_gradle_window);
    m_maven_window = new c_tool_window(tr("Maven"), false, this);
    m_maven = new c_build_tool_view(e_build_tool::maven, m_maven_window);
    m_maven_window->set_content(m_maven);
    m_maven->install_actions(m_maven_window);
    for (c_build_tool_view* view : { m_gradle, m_maven })
    {
        connect(view, &c_build_tool_view::run_requested, this, run_in_console);
        connect(view, &c_build_tool_view::file_requested, this, [this](const QString& path) { open_file(path); });
    }
    m_typescript_window = new c_tool_window(tr("TypeScript"), false, this);
    m_typescript_window->add_tab(tr("Current File"));
    m_typescript_window->add_tab(tr("Project Errors"));
    m_typescript = new c_typescript_view(m_typescript_window);
    m_typescript_window->set_content(m_typescript);
    m_typescript->install_actions(m_typescript_window);
    connect(m_typescript_window, &c_tool_window::tab_changed, m_typescript,
            [this](int index) { m_typescript->set_project_scope(index == 1); });
    connect(m_typescript, &c_typescript_view::location_activated, this, &c_ide_view::open_file);
    m_npm_window = new c_tool_window(QStringLiteral("npm"), false, this);
    m_npm = new c_npm_view(m_npm_window);
    m_npm_window->set_content(m_npm);
    m_npm->install_actions(m_npm_window);
    connect(m_npm, &c_npm_view::location_requested, this,
            [this](const QString& path, int line) { open_file(path, line); });
    connect(m_npm, &c_npm_view::run_requested, this,
            [this](const QString& path, const QString& script)
            {
                run_web_configuration(
                    web_tooling::configuration_for(path, { e_web_marker::npm_script, script }, m_root), path);
            });
    connect(m_npm, &c_npm_view::edit_requested, this,
            [this](const QString& path, const QString& script)
            {
                if (!m_root.isEmpty())
                {
                    m_configs.set_temporary(
                        web_tooling::configuration_for(path, { e_web_marker::npm_script, script }, m_root));
                    edit_configurations();
                }
            });

    m_dotnet = new c_dotnet_integration(m_runner, this);
    m_dotnet->attach_project_view(m_project_window, m_tree);
    m_nuget_window = m_dotnet->create_nuget_window(this);
    m_unit_tests_window = m_dotnet->create_unit_tests_window(this);
    connect(m_dotnet, &c_dotnet_integration::notification, this,
            [this](const QString& text, bool error) { notify(text, error); });
    connect(m_dotnet, &c_dotnet_integration::nuget_requested, this, [this]() { activate_tool(e_tool_window::nuget); });
    connect(m_dotnet, &c_dotnet_integration::open_requested, this,
            [this](const QString& path, int line) { open_file(path, line, 1); });

    m_services_window = new c_tool_window(tr("Services"), false, this);
    m_services_window->set_content(new c_services_view(m_services_window));

    m_database = new c_database_tools(this);
    m_database->set_editor_opener([this](const QString& path) { return m_editors->open_file(path); });
    m_database->set_page_opener([this](const QString& key, const std::function<QWidget*()>& create, const QString& svg)
                                { return m_editors->open_page(key, create, svg); });
    connect(m_database, &c_database_tools::activate_requested, this,
            [this](c_database_tools::e_window window)
            {
                activate_tool(window == c_database_tools::e_window::explorer ? e_tool_window::database
                              : window == c_database_tools::e_window::output ? e_tool_window::database_output
                                                                             : e_tool_window::database_changes);
            });
    connect(m_database->explorer_window(), &c_tool_window::options_requested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                m_database->add_explorer_options(&menu);
                m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::database));
                menu.exec(pos);
            });

    build_debug_window();

    m_editors = new c_editor_area(this);
    const auto update_bookmark_actions = [this, edit_bookmark, locate_bookmark]()
    {
        edit_bookmark->setEnabled(m_bookmarks->can_edit_selected());
        c_code_editor* editor = m_editors ? m_editors->current_editor() : nullptr;
        const bool locate = editor && m_bookmarks->contains_file(editor->file_path());
        locate_bookmark->setEnabled(locate);
        m_bookmarks_window->set_action_available(locate_bookmark, locate);
    };
    bind_view_state(m_bookmarks, update_bookmark_actions);
    bind_tree_expander(m_bookmarks, expand_bookmarks, collapse_bookmarks);
    connect(m_bookmarks, &c_bookmarks_view::bookmarks_changed, this, update_bookmark_actions);
    connect(m_editors, &c_editor_area::current_editor_changed, this, update_bookmark_actions);
    connect(m_editors, &c_editor_area::current_editor_changed, m_remote_host,
            &c_remote_host_view::update_header_actions);
    connect(m_editors, &c_editor_area::file_saved, c_deployment_service::instance(), &c_deployment_service::file_saved);
    connect(m_editors, &c_editor_area::file_saved, m_todo, &c_todo_view::file_saved);
    connect(m_editors, &c_editor_area::editor_created, m_database, &c_database_tools::attach_editor);
    m_find = new c_find_bar(m_editors);
    m_editors->insert_top_widget(m_find);
    m_platform = new c_platform_actions(m_editors, m_root);
    connect(m_platform, &c_platform_actions::search_requested, this, &c_ide_view::search_requested);
    m_platform->set_selection_range_provider(
        [this](c_code_editor* editor, int position, std::function<void(const QVector<QPair<int, int>>&)> done)
        {
            c_lsp_client* client = editor->file_path().isEmpty() ? nullptr : m_lsp->client_for(editor->file_path());
            if (client == nullptr || !client->is_ready() || !client->supports(QStringLiteral("selectionRangeProvider")))
            {
                done({});
                return;
            }
            const QTextBlock block = editor->document()->findBlock(position);
            const QJsonObject params {
                { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(editor->file_path()) } } },
                { "positions", QJsonArray { QJsonObject { { "line", block.blockNumber() },
                                                          { "character", position - block.position() } } } }
            };
            QPointer<c_code_editor> guard = editor;
            client->request(
                QStringLiteral("textDocument/selectionRange"), params,
                [guard, done](const QJsonValue& result, const QString&)
                {
                    QVector<QPair<int, int>> ranges;
                    if (!guard)
                    {
                        return;
                    }
                    const auto offset = [&guard](const QJsonObject& pos)
                    {
                        const QTextBlock line = guard->document()->findBlockByNumber(pos.value("line").toInt());
                        return line.isValid()
                                   ? line.position() + qMin(pos.value("character").toInt(), line.length() - 1)
                                   : guard->document()->characterCount() - 1;
                    };
                    QJsonObject range = result.toArray().first().toObject();
                    while (!range.isEmpty())
                    {
                        const QJsonObject r = range.value("range").toObject();
                        ranges.append({ offset(r.value("start").toObject()), offset(r.value("end").toObject()) });
                        range = range.value("parent").toObject();
                    }
                    done(ranges);
                });
        });
    m_web_linters =
        new c_web_linters(m_editors, [this](const QString& text, bool error) { notify(text, error); }, this);
    {
        auto* prettier = new QAction(tr("Reformat with Prettier"), this);
        prettier->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+Shift+P")));
        prettier->setShortcutContext(Qt::WindowShortcut);
        addAction(prettier);
        connect(prettier, &QAction::triggered, this,
                [this]() { m_web_linters->reformat_with_prettier(m_editors->current_editor()); });
    }
    connect(m_editors, &c_editor_area::current_editor_changed, this, &c_ide_view::on_editor_changed);
    connect(m_editors, &c_editor_area::caret_moved, m_status, &c_status_bar::set_caret);
    connect(m_status, &c_status_bar::settings_page_requested, this, &c_ide_view::settings_page_requested);
    connect(m_status, &c_status_bar::indent_detection_changed, this,
            [this]()
            {
                for (c_code_editor* editor : m_editors->editors())
                {
                    editor->detect_indent();
                }
            });
    connect(
        m_editors, &c_editor_area::editor_context_menu_requested, this,
        [this](const QPoint& pos)
        {
            if (m_menus)
            {
                QMenu* menu = create_editor_context_menu(*m_menus, m_editors->current_editor(), m_root, this);
                c_code_editor* editor = m_editors->current_editor();
                static const QStringList prettier_suffixes = { "js",  "ts",   "jsx", "tsx",     "cjs",  "cts",  "mjs",
                                                               "mts", "json", "vue", "css",     "scss", "less", "html",
                                                               "md",  "yaml", "yml", "graphql", "astro" };
                if (editor && prettier_suffixes.contains(QFileInfo(editor->file_path()).suffix().toLower()))
                {
                    menu->addSeparator();
                    menu->addAction(tr("Reformat with Prettier") + QStringLiteral("\tCtrl+Alt+Shift+P"), this,
                                    [this]() { m_web_linters->reformat_with_prettier(m_editors->current_editor()); });
                }
                menu->popup(pos);
            }
        });
    connect(m_editors, &c_editor_area::file_saved, this,
            [this](const QString& path)
            {
                m_git->refresh();
                m_lsp->saved(path);
                m_cmake->file_saved(path);
            });

    m_lsp = new c_lsp_manager(this);
    m_insight = new c_code_insight(m_editors, m_lsp, this);
    m_insight->set_callbacks([this](const QString& path, int line, int column) { open_file(path, line, column); },
                             [this](const QString& text, bool error) { notify(text, error); },
                             [this](const QString& title, const std::vector<location_t>& locations, bool hierarchy)
                             {
                                 c_code_editor* editor = m_editors->current_editor();
                                 std::function<void()> rerun;
                                 if (!hierarchy && editor)
                                 {
                                     const QString path = editor->file_path();
                                     int line = 0;
                                     int column = 0;
                                     editor->caret_position(line, column);
                                     rerun = [this, path, line, column]()
                                     {
                                         open_file(path, line + 1, column + 1);
                                         m_insight->handle_action(QStringLiteral("edit.find_usages"));
                                     };
                                 }
                                 m_usages->set_rerun(rerun);
                                 m_usages->show_results(title, locations, m_root, hierarchy);
                                 activate_tool(e_tool_window::find);
                             });
    connect(m_editors, &c_editor_area::editor_created, m_insight, &c_code_insight::attach);
    build_bhc_windows();
    connect(m_editors, &c_editor_area::editor_created, this,
            [this](c_code_editor* editor)
            {
                connect(editor, &c_code_editor::inspection_clicked, this,
                        [this]() { activate_tool(e_tool_window::problems); });
                connect(editor, &c_code_editor::banner_action_clicked, this,
                        [this, editor]()
                        {
                            if (!m_dotnet->banner_for(editor->file_path()).isEmpty())
                            {
                                m_dotnet->show_setup_instructions(this);
                                return;
                            }
                            fix_target_membership(editor);
                        });
                update_target_banner(editor);
            });
    connect(m_cmake, &c_cmake_service::configure_finished, this,
            [this](const QString&, bool)
            {
                for (c_code_editor* editor : m_editors->editors())
                {
                    update_target_banner(editor);
                }
            });
    connect(m_lsp, &c_lsp_manager::diagnostics_changed, this,
            [this](const QString& path)
            {
                const std::vector<diagnostic_t> list = m_lsp->diagnostics(path);
                for (c_code_editor* editor : m_editors->editors())
                {
                    if (editor->file_path() == path)
                    {
                        editor->set_diagnostics(list);
                    }
                }
                std::vector<problem_t> problems;
                for (const diagnostic_t& d : list)
                {
                    if (d.severity > 2)
                    {
                        continue;
                    }
                    problem_t p;
                    p.file = path;
                    p.line = d.line + 1;
                    p.column = d.column + 1;
                    p.error = d.severity == 1;
                    p.message = d.message;
                    problems.push_back(p);
                }
                m_problems->set_analysis_problems(path, problems);
            });
    connect(m_lsp, &c_lsp_manager::server_missing, this,
            [this](const QString& server, const QString& hint)
            {
                if (server.contains(QLatin1String("(Java)")) || server.startsWith(QLatin1String("Kotlin")))
                {
                    return;
                }
                notify(tr("%1 is not installed: code completion, navigation and error highlighting are unavailable for "
                          "these files. Install with: %2")
                           .arg(server, hint),
                       true);
            });
    connect(m_lsp, &c_lsp_manager::log_message, this, [this](const QString& text, bool error) { notify(text, error); });
    connect(m_lsp, &c_lsp_manager::progress, this,
            [this](const QString& text) { m_status->show_message(text, text.isEmpty() ? 1 : 0); });
    connect(m_editors, &c_editor_area::run_marker_clicked, this,
            [this](const QString& path, const QPoint& pos)
            {
                QMenu* menu = new QMenu(this);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                c_code_editor* marker_editor = m_editors->current_editor();
                if (marker_editor && (java_test_marker_menu(path, marker_editor, pos) ||
                                      cpp_test_marker_menu(path, marker_editor, pos) ||
                                      dotnet_test_marker_menu(path, marker_editor, pos)))
                {
                    delete menu;
                    return;
                }
                const run_configuration_t web =
                    marker_editor
                        ? web_tooling::configuration_for(
                              path,
                              web_tooling::marker_at(path, marker_editor->document(), marker_editor->run_marker_line()),
                              m_root)
                        : run_configuration_t();
                if (!web.name.isEmpty())
                {
                    menu->addAction(c_icon_painter::make_icon(e_icon::run), tr("Run '%1'").arg(web.name), this,
                                    [this, web, path]() { run_web_configuration(web, path); });
                    menu->addAction(c_icon_painter::make_icon(e_icon::edit), tr("Modify Run Configuration..."), this,
                                    [this, web]()
                                    {
                                        if (!m_root.isEmpty())
                                        {
                                            m_configs.set_temporary(web);
                                            edit_configurations();
                                        }
                                    });
                    menu->popup(pos);
                    return;
                }
                menu->addAction(c_icon_painter::make_icon(e_icon::run),
                                tr("Run '%1'\tCtrl+Shift+F10").arg(QFileInfo(path).fileName()), this,
                                [this, path]() { run_file(path); });
                menu->addAction(c_icon_painter::make_icon(e_icon::edit), tr("Modify Run Configuration..."), this,
                                [this, path]()
                                {
                                    const run_configuration_t c = c_run_configuration_store::for_file(path, m_root);
                                    if (c.name.isEmpty() || m_root.isEmpty())
                                    {
                                        return;
                                    }
                                    m_configs.set_temporary(c);
                                    edit_configurations();
                                });
                menu->popup(pos);
            });
}

void c_ide_view::build_tool_strips()
{
    m_layout = new c_tool_window_layout(this);
    connect(m_layout, &c_tool_window_layout::changed, this, &c_ide_view::sync_strip_buttons);

    auto add_tool = [this](e_tool_window tool, const QString& key, c_tool_window* window, e_tool_slot slot, e_icon icon,
                           const QString& tip)
    {
        auto* button = new c_flat_button(icon, {}, e_button_style::toggle, this);
        button->setFixedSize(30, 30);
        button->set_icon_size(20);
        button->setToolTip(tip);
        button->setProperty("tool_icon", static_cast<int>(icon));
        button->setCheckable(true);
        m_strip_buttons.insert(static_cast<int>(tool), button);
        connect(button, &QAbstractButton::clicked, this, [this, tool]() { activate_tool(tool, true); });
        m_layout->add_tool(static_cast<int>(tool), key, window, button, slot);
    };

    add_tool(e_tool_window::project, QStringLiteral("project"), m_project_window, e_tool_slot::left, e_icon::folder,
             tr("Project (Alt+1)"));
    add_tool(e_tool_window::commit, QStringLiteral("commit"), m_commit_window, e_tool_slot::left, e_icon::check,
             tr("Commit (Alt+0)"));
    add_tool(e_tool_window::structure, QStringLiteral("structure"), m_structure_window, e_tool_slot::left_split,
             e_icon::structure, tr("Structure (Alt+7)"));
    add_tool(e_tool_window::find, QStringLiteral("find"), m_find_window, e_tool_slot::bottom, e_icon::search,
             tr("Find (Alt+3)"));
    add_tool(e_tool_window::run, QStringLiteral("run"), m_run_window, e_tool_slot::bottom, e_icon::services,
             tr("Run (Alt+4)"));
    add_tool(e_tool_window::terminal, QStringLiteral("terminal"), m_terminal_window, e_tool_slot::bottom,
             e_icon::terminal, tr("Terminal (Alt+F12)"));
    add_tool(e_tool_window::problems, QStringLiteral("problems"), m_problems_window, e_tool_slot::bottom,
             e_icon::problems, tr("Problems (Alt+6)"));
    add_tool(e_tool_window::git, QStringLiteral("git"), m_git_window, e_tool_slot::bottom, e_icon::branch,
             tr("Git (Alt+9)"));
    add_tool(e_tool_window::notifications, QStringLiteral("notifications"), m_notify_window, e_tool_slot::right,
             e_icon::bell, tr("Notifications"));
    auto add_svg_tool = [this](e_tool_window tool, const QString& key, c_tool_window* window, e_tool_slot slot,
                               const QString& svg, const QString& tip, bool on_stripe)
    {
        auto* button = new c_svg_stripe_button(svg, this);
        button->setFixedSize(30, 30);
        button->setToolTip(tip);
        button->setProperty("tool_svg", svg);
        button->setCheckable(true);
        m_strip_buttons.insert(static_cast<int>(tool), button);
        connect(button, &QAbstractButton::clicked, this, [this, tool]() { activate_tool(tool, true); });
        m_layout->add_tool(static_cast<int>(tool), key, window, button, slot, on_stripe);
    };
    add_svg_tool(e_tool_window::bookmarks, QStringLiteral("bookmarks"), m_bookmarks_window, e_tool_slot::left_split,
                 QStringLiteral("bookmarks"), tr("Bookmarks (Alt+2)"), false);
    add_svg_tool(e_tool_window::cmake, QStringLiteral("cmake"), m_cmake_window, e_tool_slot::bottom,
                 QStringLiteral("cmake_tool_window"), tr("CMake"), true);
    add_svg_tool(e_tool_window::services, QStringLiteral("services"), m_services_window, e_tool_slot::bottom,
                 QStringLiteral("services"), tr("Services (Alt+8)"), true);
    add_svg_tool(e_tool_window::todo, QStringLiteral("todo"), m_todo_window, e_tool_slot::bottom,
                 QStringLiteral("todo"), tr("TODO"), false);
    add_svg_tool(e_tool_window::pull_requests, QStringLiteral("pull_requests"), m_pull_requests_window,
                 e_tool_slot::left, QStringLiteral("pull_requests"), tr("Pull Requests"), false);
    add_svg_tool(e_tool_window::merge_requests, QStringLiteral("merge_requests"), m_merge_requests_window,
                 e_tool_slot::left, QStringLiteral("merge_requests"), tr("Merge Requests"), false);
    add_svg_tool(e_tool_window::file_transfer, QStringLiteral("file_transfer"), m_file_transfer_window,
                 e_tool_slot::bottom, QStringLiteral("file_transfer"), tr("File Transfer"), false);
    add_svg_tool(e_tool_window::remote_host, QStringLiteral("remote_host"), m_remote_host_window, e_tool_slot::right,
                 QStringLiteral("remote_host"), tr("Remote Host"), false);
    add_svg_tool(e_tool_window::database, QStringLiteral("database"), m_database->explorer_window(), e_tool_slot::right,
                 QStringLiteral("database"), tr("Database"), true);
    add_svg_tool(e_tool_window::database_output, QStringLiteral("database_output"), m_database->output_window(),
                 e_tool_slot::bottom, QStringLiteral("database_output"), tr("Database Output"), false);
    add_svg_tool(e_tool_window::database_changes, QStringLiteral("database_changes"), m_database->changes_window(),
                 e_tool_slot::bottom, QStringLiteral("database_changes"), tr("Database Changes"), false);
    add_svg_tool(e_tool_window::debug, QStringLiteral("debug"), m_debug_window, e_tool_slot::bottom,
                 QStringLiteral("dbg_tool"), tr("Debug (Alt+5)"), false);
    add_svg_tool(e_tool_window::build, QStringLiteral("build"), m_build_window, e_tool_slot::bottom,
                 QStringLiteral("build"), tr("Build"), false);
    add_svg_tool(e_tool_window::hierarchy, QStringLiteral("hierarchy"), m_hierarchy_window, e_tool_slot::right,
                 QStringLiteral("hierarchy"), tr("Hierarchy"), false);
    add_svg_tool(e_tool_window::coverage, QStringLiteral("coverage"), m_coverage_window, e_tool_slot::right,
                 QStringLiteral("coverage"), tr("Coverage"), false);
    add_svg_tool(e_tool_window::bytecode, QStringLiteral("bytecode"), create_bytecode_window(), e_tool_slot::right,
                 QStringLiteral("bytecode"), tr("Bytecode"), false);
    add_svg_tool(e_tool_window::gradle, QStringLiteral("gradle"), m_gradle_window, e_tool_slot::right,
                 QStringLiteral("gradle"), tr("Gradle"), true);
    add_svg_tool(e_tool_window::maven, QStringLiteral("maven"), m_maven_window, e_tool_slot::right,
                 QStringLiteral("maven"), tr("Maven"), true);
    add_svg_tool(e_tool_window::typescript, QStringLiteral("typescript"), m_typescript_window, e_tool_slot::bottom,
                 QStringLiteral("typescript"), tr("TypeScript"), true);
    add_svg_tool(e_tool_window::nuget, QStringLiteral("nuget"), m_nuget_window, e_tool_slot::bottom,
                 QStringLiteral("dn_nuget"), tr("NuGet"), true);
    add_svg_tool(e_tool_window::unit_tests, QStringLiteral("unit_tests"), m_unit_tests_window, e_tool_slot::bottom,
                 QStringLiteral("dn_unit_tests"), tr("Unit Tests"), true);
    add_svg_tool(e_tool_window::npm, QStringLiteral("npm"), m_npm_window, e_tool_slot::right, QStringLiteral("npm"),
                 QStringLiteral("npm"), true);
    apply_capabilities();
    connect(c_project_capabilities::instance(), &c_project_capabilities::changed, this,
            &c_ide_view::apply_capabilities);

    auto* more = new c_flat_button(e_icon::dots_h, {}, e_button_style::ghost, m_layout->left_stripe());
    more->setFixedSize(30, 30);
    more->set_icon_size(20);
    more->setToolTip(tr("More tool windows"));
    m_layout->add_left_extra(more);
    connect(more, &QAbstractButton::clicked, this, [this, more]() { show_more_tool_windows(more); });
    const auto update_more = [this, more]()
    {
        const QList<int> ids = m_layout->tool_ids();
        more->setVisible(std::any_of(ids.begin(), ids.end(), [this](int id)
                                     { return !m_layout->is_on_stripe(id) && m_layout->is_available(id); }));
    };
    connect(m_layout, &c_tool_window_layout::changed, more, update_more);

    m_layout->restore();
    update_more();
}

void c_ide_view::apply_capabilities()
{
    const c_project_capabilities* caps = c_project_capabilities::instance();
    const bool vcs = caps->has(e_capability::git) || (m_git && m_git->is_repository());
    const std::pair<e_tool_window, bool> rules[] = {
        { e_tool_window::commit, vcs },
        { e_tool_window::git, vcs },
        { e_tool_window::cmake, caps->has(e_capability::cmake) },
        { e_tool_window::gradle, caps->has(e_capability::gradle) },
        { e_tool_window::maven, caps->has(e_capability::maven) },
        { e_tool_window::bytecode, caps->has(e_capability::jvm) },
        { e_tool_window::typescript, caps->has(e_capability::typescript) },
        { e_tool_window::npm, caps->has(e_capability::node) },
        { e_tool_window::nuget, caps->has(e_capability::dotnet) },
        { e_tool_window::unit_tests, caps->has(e_capability::dotnet) },
        { e_tool_window::database, caps->has(e_capability::database) },
        { e_tool_window::database_output, caps->has(e_capability::database) },
        { e_tool_window::database_changes, caps->has(e_capability::database) },
    };
    for (const auto& [tool, available] : rules)
    {
        m_layout->set_available(static_cast<int>(tool), available);
    }
}

void c_ide_view::show_more_tool_windows(QWidget* more)
{
    struct entry_t
    {
        int id;           ///< Tool id.
        QString name;     ///< Stripe title.
        QString shortcut; ///< Activation shortcut text.
        int mnemonic;     ///< Shortcut digit character or INT_MAX.
    };
    std::vector<entry_t> entries;
    for (int id : m_layout->tool_ids())
    {
        if (m_layout->is_on_stripe(id) || !m_layout->is_available(id))
        {
            continue;
        }
        const QString tip = m_layout->tool_button(id)->toolTip();
        const qsizetype open = tip.lastIndexOf(QStringLiteral(" ("));
        entry_t entry { id, tip, QString(), std::numeric_limits<int>::max() };
        if (open > 0 && tip.endsWith(QLatin1Char(')')))
        {
            entry.name = tip.left(open);
            entry.shortcut = tip.mid(open + 2, tip.size() - open - 3);
        }
        static const QRegularExpression c_alt_digit(QStringLiteral("^Alt\\+([0-9])$"));
        if (const QRegularExpressionMatch match = c_alt_digit.match(entry.shortcut); match.hasMatch())
        {
            entry.mnemonic = match.captured(1).at(0).unicode();
        }
        entries.push_back(entry);
    }
    std::sort(entries.begin(), entries.end(),
              [](const entry_t& a, const entry_t& b)
              {
                  if (a.mnemonic != b.mnemonic)
                  {
                      return a.mnemonic < b.mnemonic;
                  }
                  return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
              });

    std::vector<list_popup_item_t> items;
    for (const entry_t& entry : entries)
    {
        list_popup_item_t item;
        item.text = entry.name;
        item.shortcut = entry.shortcut;
        const QWidget* button = m_layout->tool_button(entry.id);
        const QVariant icon = button->property("tool_icon");
        const QString svg = button->property("tool_svg").toString();
        if (icon.isValid())
        {
            item.icon = c_icon_painter::make_icon(static_cast<e_icon>(icon.toInt()));
        }
        else if (!svg.isEmpty())
        {
            item.icon = c_icon_painter::svg_icon(svg);
        }
        const int id = entry.id;
        item.on_triggered = [this, id]() { activate_tool(static_cast<e_tool_window>(id)); };
        items.push_back(std::move(item));
    }
    if (items.empty())
    {
        return;
    }
    auto* popup = new c_list_popup(QString(), std::move(items), true, this);
    popup->set_min_width(300);
    const QWidget* stripe = m_layout->left_stripe();
    popup->show_at(stripe->mapToGlobal(QPoint(stripe->width(), more->mapTo(stripe, QPoint(0, 0)).y())));
}

void c_ide_view::connect_services()
{
    connect(m_git, &c_git_service::state_changed, this,
            [this]()
            {
                const QString branch = m_git->is_repository() ? m_git->current_branch() : QString();
                emit branch_changed(branch);
                m_status->set_branch(branch);
                m_tree->set_vcs_changes(m_git->changes(), m_git->ignored());
                apply_capabilities();
            });
    connect(m_git, &c_git_service::notification, this,
            [this](const QString& text, bool error) { notify(text, error); });

    connect(m_runner, &c_run_service::session_created, this, &c_ide_view::add_run_page);
    connect(m_runner, &c_run_service::running_changed, this,
            [this]()
            {
                emit running_changed(m_runner->is_running());
                emit run_actions_changed();
            });
    connect(c_debug_service::instance(), &c_debug_service::session_created, this,
            [this](c_debug_session* session)
            {
                connect(session, &c_debug_session::state_changed, this, &c_ide_view::run_actions_changed);
                emit run_actions_changed();
            });
    connect(c_debug_service::instance(), &c_debug_service::session_closing, this, &c_ide_view::run_actions_changed,
            Qt::QueuedConnection);
}

void c_ide_view::open_project(const QString& root)
{
    m_root = root.isEmpty() ? QString() : QDir(root).absolutePath();
    m_settings = ide_settings_t::load(m_root);
    m_tree->set_root(m_root);
    m_bookmarks->set_project(m_root);
    m_todo->set_project(m_root);
    handle_remote_action(QStringLiteral("remote.set_project"));
    m_database->set_project(m_root);
    m_gradle->set_project(m_root);
    m_maven->set_project(m_root);
    m_typescript->set_project(m_root);
    m_npm->set_project(m_root);
    m_dotnet->set_root(m_root);
    c_project_capabilities::instance()->set_root(m_root);
    apply_capabilities();
    m_git->set_root(m_root);
    m_platform->set_root(m_root);
    m_runner->set_root(m_root);
    c_debug_service::instance()->set_root(m_root);
    m_cmake->set_root(m_root);
    m_lsp->set_root(m_root);
    bhc_project_opened();
    m_status->set_location(m_root, QString());

    while (m_terminal_tabs->count() > 0)
    {
        m_terminal_tabs->removeTab(0);
    }
    m_terminal_counter = 0;
    while (m_terminals->count() > 0)
    {
        QWidget* terminal = m_terminals->widget(0);
        m_terminals->removeWidget(terminal);
        terminal->deleteLater();
    }

    const bool has_project = !m_root.isEmpty();
    if (!has_project)
    {
        m_layout->hide_tool(static_cast<int>(e_tool_window::project));
        m_layout->hide_tool(static_cast<int>(e_tool_window::commit));
    }
    else
    {
        activate_tool(e_tool_window::project);
    }
    m_configs.load(m_root);
    sync_cmake_configurations();
    m_run_history.load(m_root);
    publish_selection();
    sync_strip_buttons();
    apply_settings(m_settings);
}

QString c_ide_view::project_root() const
{
    return m_root;
}

void c_ide_view::query_workspace_symbols(const QString& query, std::function<void(const QJsonArray&)> done)
{
    QStringList paths;
    if (c_code_editor* editor = m_editors->current_editor())
    {
        paths << editor->file_path();
    }
    for (c_code_editor* editor : m_editors->editors())
    {
        paths << editor->file_path();
    }
    for (const QString& path : paths)
    {
        c_lsp_client* client = path.isEmpty() ? nullptr : m_lsp->client_for(path);
        if (client != nullptr && client->is_ready() && client->supports(QStringLiteral("workspaceSymbolProvider")))
        {
            client->request(QStringLiteral("workspace/symbol"), QJsonObject { { "query", query } },
                            [done](const QJsonValue& result, const QString&) { done(result.toArray()); });
            return;
        }
    }
}

void c_ide_view::reveal_in_project(const QString& path)
{
    activate_tool(e_tool_window::project);
    m_tree->reveal(path);
}

void c_ide_view::open_file(const QString& path, int line, int column)
{
    c_code_editor* editor = m_editors->open_file(path);
    if (!editor)
    {
        notify(tr("Cannot open %1").arg(path), true);
        return;
    }
    if (line > 0)
    {
        editor->go_to(line, qMax(1, column));
    }
    editor->setFocus();
}

void c_ide_view::toggle_maximized_tool()
{
    if (!m_restore_horizontal.isEmpty())
    {
        m_horizontal->setSizes(m_restore_horizontal);
        m_vertical->setSizes(m_restore_vertical);
        m_restore_horizontal.clear();
        m_restore_vertical.clear();
        return;
    }
    const int id = m_layout->focused_tool();
    if (id < 0)
    {
        return;
    }
    m_restore_horizontal = m_horizontal->sizes();
    m_restore_vertical = m_vertical->sizes();
    const e_tool_slot slot = m_layout->slot_of(id);
    if (slot == e_tool_slot::bottom || slot == e_tool_slot::bottom_split)
    {
        m_vertical->setSizes({ 0, m_vertical->height() });
    }
    else if (slot == e_tool_slot::left || slot == e_tool_slot::left_split)
    {
        m_horizontal->setSizes({ m_horizontal->width(), 0, 0 });
    }
    else
    {
        m_horizontal->setSizes({ 0, 0, m_horizontal->width() });
    }
}

bool c_ide_view::tree_focused() const
{
    const QWidget* focus = QApplication::focusWidget();
    return m_tree && focus && (focus == m_tree || m_tree->isAncestorOf(focus));
}

bool c_ide_view::is_enabled(e_menu_state state) const
{
    switch (state)
    {
    case e_menu_state::always:
        return true;
    case e_menu_state::needs_project:
        return !m_root.isEmpty();
    case e_menu_state::needs_editor:
        return m_editors->current_editor() != nullptr;
    case e_menu_state::never:
        return false;
    case e_menu_state::in_repo:
        return !m_root.isEmpty() && m_git && m_git->is_repository();
    case e_menu_state::no_repo:
        return !m_root.isEmpty() && (!m_git || !m_git->is_repository());
    default:
        break;
    }
    const bool repo = !m_root.isEmpty() && m_git && m_git->is_repository();
    switch (state)
    {
    case e_menu_state::git_can_fetch:
        return repo && !m_git->remotes().isEmpty() && !m_git->is_fetch_running();
    case e_menu_state::git_not_fresh:
        return repo && !m_git->is_fresh();
    case e_menu_state::git_tracked_changes:
        return repo && m_git->has_tracked_changes();
    case e_menu_state::git_conflicts:
        return repo && m_git->has_conflicts();
    case e_menu_state::git_merging:
        return repo && m_git->repo_state() == e_repo_state::merging;
    case e_menu_state::git_merging_resolved:
        return repo && m_git->repo_state() == e_repo_state::merging && !m_git->has_conflicts();
    case e_menu_state::git_rebasing:
        return repo && m_git->repo_state() == e_repo_state::rebasing;
    case e_menu_state::git_not_rebasing:
        return repo && m_git->repo_state() != e_repo_state::rebasing;
    case e_menu_state::git_cherry_picking:
        return repo && m_git->repo_state() == e_repo_state::cherry_picking;
    case e_menu_state::git_cherry_picking_resolved:
        return repo && m_git->repo_state() == e_repo_state::cherry_picking && !m_git->has_conflicts();
    case e_menu_state::git_reverting:
        return repo && m_git->repo_state() == e_repo_state::reverting;
    case e_menu_state::git_can_rebase:
        return repo && (m_git->repo_state() == e_repo_state::normal || m_git->repo_state() == e_repo_state::detached);
    default:
        break;
    }
    const c_code_editor* editor = m_editors->current_editor();
    switch (state)
    {
    case e_menu_state::needs_selection:
        return editor && editor->textCursor().hasSelection();
    case e_menu_state::needs_identifier:
    {
        if (!editor)
        {
            return false;
        }
        const QTextCursor cursor = editor->textCursor();
        const QString line = cursor.block().text();
        const int column = cursor.positionInBlock();
        const auto is_word = [&line](int index)
        { return index >= 0 && index < line.size() && (line.at(index).isLetterOrNumber() || line.at(index) == '_'); };
        return is_word(column) || is_word(column - 1);
    }
    case e_menu_state::needs_undo:
        return editor && editor->document()->isUndoAvailable();
    case e_menu_state::needs_redo:
        return editor && editor->document()->isRedoAvailable();
    case e_menu_state::needs_file:
        if (tree_focused())
        {
            return QFileInfo(m_tree->selected_path()).isFile();
        }
        return editor && !editor->file_path().isEmpty();
    case e_menu_state::needs_cut_copy:
        if (tree_focused())
        {
            const QString selected = m_tree->selected_path();
            return !selected.isEmpty() && QDir(selected) != QDir(m_root);
        }
        return editor != nullptr;
    case e_menu_state::needs_paste:
        return tree_focused() ? !m_tree_clipboard.isEmpty() : editor != nullptr;
    case e_menu_state::needs_active_tool:
        return m_layout->active_tool() >= 0 && m_layout->is_shown(m_layout->active_tool());
    case e_menu_state::needs_side_tools:
        return m_layout->any_shown(true);
    case e_menu_state::needs_bottom_tools:
        return m_layout->any_shown(false);
    case e_menu_state::needs_focused_tool:
        return m_layout->focused_tool() >= 0;
    case e_menu_state::needs_any_tool:
        return m_layout->any_shown(true) || m_layout->any_shown(false);
    case e_menu_state::needs_tool_tabs:
    {
        const c_tool_window* window = m_layout->tool_window(m_layout->focused_tool());
        return window && window->tab_count() > 1;
    }
    case e_menu_state::needs_closable_tool_tab:
    {
        const c_tool_window* window = m_layout->tool_window(m_layout->focused_tool());
        return window && window->can_close_current_tab();
    }
    case e_menu_state::needs_last_tool:
        return m_layout->last_active_tool() >= 0 && m_layout->is_available(m_layout->last_active_tool());
    case e_menu_state::needs_next_occurrence:
        return m_usages && m_usages->has_next_occurrence();
    case e_menu_state::needs_previous_occurrence:
        return m_usages && m_usages->has_previous_occurrence();
    case e_menu_state::needs_clipboard_history:
        return !c_platform_actions::clipboard_history().isEmpty();
    case e_menu_state::needs_back:
        return m_platform && m_platform->can_go_back();
    case e_menu_state::needs_forward:
        return m_platform && m_platform->can_go_forward();
    case e_menu_state::needs_last_edit:
        return m_platform && m_platform->can_go_last_edit();
    case e_menu_state::needs_next_edit:
        return m_platform && m_platform->can_go_next_edit();
    case e_menu_state::needs_multiple_tabs:
        return m_editors->current_tab_count() > 1;
    case e_menu_state::no_editor:
        return editor == nullptr;
    case e_menu_state::in_repo_editor:
        return editor && m_git && m_git->is_repository() && !m_root.isEmpty() &&
               editor->file_path().startsWith(m_root + QLatin1Char('/'));
    case e_menu_state::needs_file_clipboard:
        return !m_tree_clipboard.isEmpty();
    default:
        break;
    }
    return false;
}

void c_ide_view::activate_tool(e_tool_window tool, bool toggle)
{
    const int id = static_cast<int>(tool);
    if (!m_layout->is_available(id))
    {
        return;
    }
    if (toggle && m_layout->is_shown(id))
    {
        m_layout->hide_tool(id);
        return;
    }
    m_layout->show_tool(id);
    switch (tool)
    {
    case e_tool_window::commit:
        m_git->refresh();
        break;
    case e_tool_window::notifications:
        m_strip_buttons.value(id)->set_badge(QColor());
        break;
    case e_tool_window::terminal:
        if (m_terminals->count() == 0)
        {
            add_terminal(m_root);
        }
        static_cast<c_terminal_view*>(m_terminals->currentWidget())->focus_input();
        break;
    case e_tool_window::git:
        m_git_log->reload();
        break;
    case e_tool_window::todo:
        m_todo->refresh();
        break;
    case e_tool_window::pull_requests:
    case e_tool_window::merge_requests:
        handle_remote_action(QStringLiteral("remote.refresh_reviews"));
        break;
    default:
        break;
    }
}

void c_ide_view::sync_strip_buttons()
{
    for (auto it = m_strip_buttons.constBegin(); it != m_strip_buttons.constEnd(); ++it)
    {
        it.value()->setChecked(m_layout->is_shown(it.key()));
    }
    m_strip_buttons.value(static_cast<int>(e_tool_window::project))->setEnabled(!m_root.isEmpty());
    m_strip_buttons.value(static_cast<int>(e_tool_window::commit))->setEnabled(!m_root.isEmpty());
}

bool c_ide_view::save_all()
{
    const int failed = m_editors->save_all();
    if (failed > 0)
    {
        notify(tr("%n file(s) could not be saved", nullptr, failed), true);
    }
    return failed == 0;
}

bool c_ide_view::close_all_editors()
{
    return m_editors->close_all();
}

void c_ide_view::apply_settings(const ide_settings_t& settings)
{
    m_settings = settings;
    m_editors->set_line_numbers_visible(settings.line_numbers);
    m_editors->apply_options();
    m_status->setVisible(settings.status_bar);
    m_layout->left_stripe()->setVisible(settings.tool_strips);
    m_layout->right_stripe()->setVisible(settings.tool_strips);
}

const ide_settings_t& c_ide_view::settings() const
{
    return m_settings;
}

void c_ide_view::set_menu_factory(c_menu_factory* factory)
{
    m_menus = factory;
}

c_git_service* c_ide_view::git() const
{
    return m_git;
}

QStringList c_ide_view::recent_files() const
{
    return m_editors->recent_files();
}

void c_ide_view::notify(const QString& text, bool error)
{
    auto* item = new QListWidgetItem(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")) +
                                     QStringLiteral("   ") + text);
    set_themed_foreground(item, error ? &palette_t::error : &palette_t::text);
    item->setIcon(c_icon_painter::make_icon(error ? e_icon::problems : e_icon::info,
                                            error ? &palette_t::error : &palette_t::icon));
    m_notifications->insertItem(0, item);
    m_status->show_message(text.section(QLatin1Char('\n'), 0, 0), 6000);
    if (!m_layout->is_shown(static_cast<int>(e_tool_window::notifications)))
    {
        m_strip_buttons.value(static_cast<int>(e_tool_window::notifications))
            ->set_badge(error ? &palette_t::badge : &palette_t::accent);
    }
}

void c_ide_view::show_vcs_menu(const QPoint& global_pos)
{
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (!m_git->is_repository())
    {
        menu->addAction(c_icon_painter::make_icon(e_icon::branch), tr("Create Git Repository..."), m_git,
                        &c_git_service::init);
        menu->addAction(tr("Clone Repository..."), this,
                        [this]() { emit unhandled_action(QStringLiteral("vcs.clone")); });
        menu->popup(global_pos);
        return;
    }

    menu->addAction(c_icon_painter::make_icon(e_icon::update), tr("Update Project...\tCtrl+T"), m_git,
                    &c_git_service::pull);
    menu->addAction(c_icon_painter::make_icon(e_icon::check), tr("Commit...\tCtrl+K"), this,
                    [this]() { activate_tool(e_tool_window::commit); });
    menu->addAction(c_icon_painter::make_icon(e_icon::push), tr("Push...\tCtrl+Shift+K"), m_git, &c_git_service::push);
    menu->addAction(c_icon_painter::make_icon(e_icon::fetch), tr("Fetch"), m_git, &c_git_service::fetch)
        ->setEnabled(is_enabled(e_menu_state::git_can_fetch));
    const std::pair<e_menu_state, std::pair<QString, QString>> state_actions[] = {
        { e_menu_state::git_merging_resolved, { tr("Commit merge"), QStringLiteral("vcs.state.merge_commit") } },
        { e_menu_state::git_merging, { tr("Abort Merge"), QStringLiteral("vcs.state.merge_abort") } },
        { e_menu_state::git_rebasing, { tr("Continue Rebase"), QStringLiteral("vcs.state.rebase_continue") } },
        { e_menu_state::git_rebasing, { tr("Skip Commit"), QStringLiteral("vcs.state.rebase_skip") } },
        { e_menu_state::git_rebasing, { tr("Abort Rebase"), QStringLiteral("vcs.state.rebase_abort") } },
        { e_menu_state::git_cherry_picking_resolved,
          { tr("Continue Cherry-Pick"), QStringLiteral("vcs.state.cherry_pick_continue") } },
        { e_menu_state::git_cherry_picking,
          { tr("Abort Cherry-Pick"), QStringLiteral("vcs.state.cherry_pick_abort") } },
        { e_menu_state::git_reverting, { tr("Abort Revert"), QStringLiteral("vcs.state.revert_abort") } },
        { e_menu_state::git_conflicts, { tr("Resolve Conflicts..."), QStringLiteral("vcs.resolve_conflicts") } },
    };
    for (const auto& [rule, action] : state_actions)
    {
        if (is_enabled(rule))
        {
            const QString id = action.second;
            menu->addAction(action.first, this, [this, id]() { handle_action(id); });
        }
    }
    menu->addSeparator();
    const bool not_fresh = is_enabled(e_menu_state::git_not_fresh);
    QAction* new_branch =
        menu->addAction(c_icon_painter::make_icon(e_icon::plus), tr("New Branch...\tCtrl+Alt+N"), this,
                        [this]()
                        {
                            bool ok = false;
                            const QString name =
                                QInputDialog::getText(this, tr("Create New Branch"), tr("New branch name:"),
                                                      QLineEdit::Normal, QString(), &ok);
                            if (ok && !name.trimmed().isEmpty())
                            {
                                m_git->create_branch(name.trimmed().replace(QLatin1Char(' '), QLatin1Char('-')));
                            }
                        });
    new_branch->setEnabled(not_fresh);
    menu->addAction(tr("New Worktree..."))->setEnabled(false);
    QAction* checkout_revision = menu->addAction(tr("Checkout Tag or Revision..."), this,
                                                 [this]()
                                                 {
                                                     bool ok = false;
                                                     const QString revision = QInputDialog::getText(
                                                         this, tr("Checkout Tag or Revision"),
                                                         tr("Enter reference (branch, tag) name or commit hash:"),
                                                         QLineEdit::Normal, QString(), &ok);
                                                     if (ok && !revision.trimmed().isEmpty())
                                                     {
                                                         m_git->checkout(revision.trimmed());
                                                     }
                                                 });
    checkout_revision->setEnabled(not_fresh);
    menu->addSeparator();

    QAction* loading = menu->addAction(tr("Loading branches…"));
    loading->setEnabled(false);
    m_git->list_branches(
        [this, menu, loading](const QStringList& local, const QStringList& remote)
        {
            menu->removeAction(loading);
            QAction* local_header = menu->addSection(tr("Local Branches"));
            Q_UNUSED(local_header);
            for (const QString& branch : local)
            {
                QAction* action = menu->addAction(c_icon_painter::make_icon(e_icon::branch), branch, this,
                                                  [this, branch]() { m_git->checkout(branch); });
                if (branch == m_git->current_branch())
                {
                    action->setCheckable(true);
                    action->setChecked(true);
                }
            }
            if (!remote.isEmpty())
            {
                QMenu* remotes = menu->addMenu(tr("Remote Branches"));
                for (const QString& branch : remote)
                {
                    remotes->addAction(branch, this, [this, branch]() { m_git->checkout(branch); });
                }
            }
        });
    menu->popup(global_pos);
}

void c_ide_view::show_run_config_menu(const QPoint& global_pos)
{
    if ((m_configs.configurations().empty() && !run_widget_state().show_current_file) ||
        (QApplication::keyboardModifiers() & Qt::ShiftModifier))
    {
        edit_configurations();
        return;
    }
    auto* popup = new c_list_popup(QString(), {}, true, this);
    QPointer<c_list_popup> guard(popup);
    auto refresh = std::make_shared<std::function<void()>>();
    *refresh = [this, guard, refresh]()
    {
        if (guard)
        {
            guard->set_items(run_configurations_popup_items(run_widget_state(), run_widget_handler(*refresh)));
        }
    };
    popup->set_items(run_configurations_popup_items(run_widget_state(), run_widget_handler(*refresh)));
    connect(popup, &QObject::destroyed, this, [refresh]() { *refresh = nullptr; });
    popup->set_min_width(270);
    popup->show_at(global_pos);
}

void c_ide_view::show_profile_menu(const QPoint& global_pos)
{
    auto* popup =
        new c_list_popup(QString(), profile_popup_items(run_widget_state(), run_widget_handler()), true, this);
    popup->show_at(global_pos);
}

void c_ide_view::show_run_more_menu(const QPoint& global_pos)
{
    std::vector<list_popup_item_t> items = more_popup_items(run_widget_state(), run_widget_handler());
    if (items.empty())
    {
        return;
    }
    auto* popup = new c_list_popup(QString(), std::move(items), false, this);
    popup->set_min_width(270);
    popup->show_at(global_pos);
}

run_widget_state_t c_ide_view::run_widget_state() const
{
    run_widget_state_t state;
    for (const run_configuration_t& c : m_configs.configurations())
    {
        run_widget_config_t item;
        item.name = c.name;
        item.type_icon = run_configuration_t::type_icon(c.type);
        item.type_name = run_configuration_t::type_name(c.type);
        item.folder = c.folder;
        item.temporary = c.temporary;
        state.configurations.push_back(item);
    }
    state.selected = m_configs.selected();
    state.pinned = m_run_history.pinned();
    state.history = m_run_history.history();
    state.all_expanded = m_run_history.all_expanded();
    const bool cmake_project = m_cmake && m_cmake->is_cmake_project();
    state.show_current_file = !cmake_project;
    if (cmake_project)
    {
        state.profiles = cmake_profiles::enabled_names(m_cmake->project());
        state.current_profile = m_cmake->current_profile_name();
    }
    return state;
}

run_widget_handler_t c_ide_view::run_widget_handler(std::function<void()> reopen)
{
    run_widget_handler_t h;
    h.select = [this](const QString& name)
    {
        m_configs.set_selected(name);
        publish_selection();
    };
    h.execute = [this](const QString& name, const QString& executor)
    {
        if (name.isEmpty())
        {
            if (executor == QLatin1String("run"))
            {
                handle_action(QStringLiteral("run.current_file"));
            }
            else
            {
                handle_action(QStringLiteral("run.current_file_") + executor);
            }
            return;
        }
        m_configs.set_selected(name);
        publish_selection();
        if (executor == QLatin1String("run"))
        {
            run_configuration(name);
        }
        else
        {
            m_run_history.register_start(name);
            handle_action(QStringLiteral("run.") + executor);
        }
    };
    h.edit = [this](const QString& name)
    {
        if (!name.isEmpty())
        {
            m_configs.set_selected(name);
        }
        edit_configurations();
    };
    h.save_temporary = [this](const QString& name)
    {
        std::vector<run_configuration_t> items = m_configs.configurations();
        for (run_configuration_t& c : items)
        {
            c.temporary = c.temporary && c.name != name;
        }
        const QString selected = m_configs.selected();
        m_configs.set_configurations(items);
        m_configs.set_selected(selected);
        publish_selection();
    };
    h.remove = [this](const QString& name)
    {
        if (QMessageBox::question(this, tr("Delete Configuration?"),
                                  tr("Delete '%1' from Configurations?").arg(name)) != QMessageBox::Yes)
        {
            return;
        }
        std::vector<run_configuration_t> items = m_configs.configurations();
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&name](const run_configuration_t& c) { return c.name == name; }),
                    items.end());
        m_configs.set_configurations(items);
        QStringList names;
        for (const run_configuration_t& c : items)
        {
            names << c.name;
        }
        m_run_history.retain(names);
        publish_selection();
    };
    h.toggle_pin = [this](const QString& name) { m_run_history.toggle_pin(name); };
    h.toggle_all = [this, reopen]()
    {
        m_run_history.toggle_all();
        if (reopen)
        {
            reopen();
        }
    };
    h.run_current_file_with_parameters = [this]()
    {
        c_code_editor* editor = m_editors->current_editor();
        if (!editor)
        {
            edit_configurations();
            return;
        }
        run_configuration_t temp = c_run_configuration_store::for_file(editor->file_path(), m_root);
        m_configs.set_temporary(temp);
        m_configs.set_selected(temp.name);
        publish_selection();
        edit_configurations();
    };
    h.select_profile = [this](const QString& profile) { m_cmake->set_current_profile(profile); };
    h.open_profile_settings = [this](const QString& ) { emit settings_page_requested(tr("CMake")); };
    return h;
}

void c_ide_view::publish_selection()
{
    const run_configuration_t* c = m_configs.find(m_configs.selected());
    const QString label =
        c ? c->name
          : (m_configs.configurations().empty() && !m_root.isEmpty() ? tr("Add Configuration") : tr("Current File"));
    const bool cmake_project = m_cmake && m_cmake->is_cmake_project();
    const bool cmake_config = c && c->type == e_config_type::cmake_application;
    if (cmake_config)
    {
        m_cmake->set_current_target(c->extra);
    }
    emit run_configuration_changed(label);
    emit run_configuration_icon_changed(c ? run_configuration_t::type_icon(c->type) : QString());
    const QString profile = cmake_project && cmake_config ? m_cmake->current_profile_name() : QString();
    emit run_profile_changed(profile, !profile.isEmpty() && m_cmake->failed(profile));
    emit run_build_visible_changed(!cmake_project || cmake_config);
    emit run_actions_changed();
}

c_cmake_service* c_ide_view::cmake() const
{
    return m_cmake;
}

const c_run_configuration_store& c_ide_view::configurations() const
{
    return m_configs;
}

void c_ide_view::edit_configurations(const e_config_type* add_type)
{
    if (m_root.isEmpty())
    {
        notify(tr("Run configurations need an open project"), true);
        return;
    }
    c_run_configurations_dialog dialog(m_configs.configurations(), m_configs.selected(), m_root, this);
    if (add_type)
    {
        dialog.add_configuration(*add_type);
    }
    QString to_run;
    connect(&dialog, &c_run_configurations_dialog::applied, this,
            [this](const std::vector<run_configuration_t>& items)
            {
                m_configs.set_configurations(items);
                publish_selection();
            });
    connect(&dialog, &c_run_configurations_dialog::run_requested, this,
            [&to_run](const QString& name) { to_run = name; });
    if (dialog.exec() == QDialog::Accepted && !dialog.selected_name().isEmpty())
    {
        m_configs.set_selected(dialog.selected_name());
    }
    publish_selection();
    if (!to_run.isEmpty())
    {
        run_configuration(to_run);
    }
}

void c_ide_view::run_configuration(const QString& name)
{
    const run_configuration_t* c = m_configs.find(name);
    if (!c)
    {
        notify(tr("Run configuration '%1' not found").arg(name), true);
        return;
    }
    m_run_history.register_start(name);
    save_all();
    if (c->type == e_config_type::compound)
    {
        if (c->compound_members.isEmpty())
        {
            notify(tr("Compound '%1' has no configurations").arg(name), true);
        }
        for (const QString& member : c->compound_members)
        {
            if (member != name)
            {
                run_configuration(member);
            }
        }
        return;
    }
    if (is_cmake_based(c->type) && m_cmake->is_cmake_project())
    {
        if (c->show_page)
        {
            m_configs.set_selected(c->name);
            edit_configurations();
            return;
        }
        if (run_cmake_configuration(*c))
        {
            if (c->activate_tool_window || c->focus_tool_window)
            {
                activate_tool(e_tool_window::run);
            }
        }
        return;
    }
    const QString build = m_settings.build_override.isEmpty() ? m_runner->build_command() : m_settings.build_override;
    QString error;
    const QString command = m_configs.command_line(*c, m_root, build, error);
    if (command.isEmpty())
    {
        notify(error.isEmpty() ? tr("Cannot run '%1'").arg(name) : error, true);
        edit_configurations();
        return;
    }
    m_runner->execute(c->name, command, c_run_configuration_store::working_directory(*c, m_root), c->allow_parallel);
}

void c_ide_view::sync_cmake_configurations()
{
    if (m_root.isEmpty() || !m_cmake->is_cmake_project() || m_cmake->targets().empty())
    {
        return;
    }
    bool added = m_configs.sync_cmake_targets(c_run_configuration_store::cmake_targets(m_root));
    const cmake_profile_t* profile = m_cmake->current_profile();
    if (profile && has_ctest_tests(profile->build_path(m_root)))
    {
        added = m_configs.ensure_all_ctest() || added;
    }
    if (added)
    {
        publish_selection();
    }
}

bool c_ide_view::run_cmake_configuration(const run_configuration_t& c)
{
    if (c.extra.isEmpty() && c.type != e_config_type::ctest)
    {
        notify(tr("Run configuration '%1': Target is not specified").arg(c.name), true);
        edit_configurations();
        return false;
    }
    if (!m_cmake->current_profile())
    {
        notify(tr("No enabled CMake profile"), true);
        return false;
    }
    QList<process_step_t> steps;
    std::function<bool(const run_configuration_t&, QStringList)> add_before = [&](const run_configuration_t& current,
                                                                                  QStringList visited) -> bool
    {
        for (const QString& task : current.before_launch)
        {
            if (task == QLatin1String("build") || task.startsWith(QLatin1String("cmake:")))
            {
                run_configuration_t single = current;
                single.before_launch = QStringList { task };
                steps << cmake_before_launch_build(single, *m_cmake);
            }
            else if (task.startsWith(QLatin1String("cmd:")))
            {
                process_step_t tool;
#ifdef _WIN32
                tool.program = QStringLiteral("cmd.exe");
                tool.arguments = { QStringLiteral("/d"), QStringLiteral("/c"), expand_macros(task.mid(4)) };
#else
                tool.program = QStringLiteral("bash");
                tool.arguments = { QStringLiteral("-lc"), expand_macros(task.mid(4)) };
#endif
                tool.label = expand_macros(task.mid(4));
                steps << tool;
            }
            else if (task.startsWith(QLatin1String("config:")))
            {
                const QString name = task.mid(7);
                const run_configuration_t* other = m_configs.find(name);
                if (!other || visited.contains(name))
                {
                    notify(tr("'%1': before-launch configuration '%2' is missing or recursive").arg(current.name, name),
                           true);
                    return false;
                }
                run_configuration(name);
            }
        }
        return true;
    };
    if (!add_before(c, { c.name }))
    {
        return false;
    }

    launch_spec_t preview;
    QString preview_error;
    resolve_cmake_launch(c, *m_cmake, m_root, QString(), preview, preview_error);
    process_step_t run;
    run.directory = preview.working_directory;
    run.environment = preview.environment;
    run.input_file = preview.input_file;
    const QString root = m_root;
    c_cmake_service* cmake = m_cmake;
    const run_configuration_t configuration = c;
    const bool external = c.external_console;
    run.prepare = [root, cmake, configuration, external](process_step_t& step, QString& error)
    {
        launch_spec_t spec;
        if (!resolve_cmake_launch(configuration, *cmake, root, QString(), spec, error))
        {
            return false;
        }
        const QString program = spec.executable;
        const QStringList arguments = spec.arguments;
        step.directory = spec.working_directory;
        step.environment = spec.environment;
        step.input_file = spec.input_file;
        step.label = QDir::toNativeSeparators(program) +
                     (arguments.isEmpty() ? QString() : QLatin1Char(' ') + arguments.join(QLatin1Char(' ')));
#ifdef _WIN32
        if (spec.run_as_admin || external)
        {
            QStringList quoted;
            for (const QString& a : arguments)
            {
                quoted << QStringLiteral("'%1'").arg(QString(a).replace(QLatin1Char('\''), QStringLiteral("''")));
            }
            const QString inner =
                external
                    ? QStringLiteral("-FilePath cmd.exe -ArgumentList '/k','\"%1\" %2'")
                          .arg(QDir::toNativeSeparators(program), arguments.join(QLatin1Char(' ')))
                    : QStringLiteral("-FilePath '%1'%2")
                          .arg(QDir::toNativeSeparators(program),
                               quoted.isEmpty() ? QString()
                                                : QStringLiteral(" -ArgumentList ") + quoted.join(QLatin1Char(',')));
            step.program = QStringLiteral("powershell.exe");
            step.arguments = { QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
                               QStringLiteral("Start-Process %1%2 -WorkingDirectory '%3'")
                                   .arg(inner, spec.run_as_admin ? QStringLiteral(" -Verb RunAs") : QString(),
                                        QDir::toNativeSeparators(step.directory)) };
            return true;
        }
#else
        if (spec.run_as_admin)
        {
            step.program = QStringLiteral("pkexec");
            step.arguments = QStringList { program } + arguments;
            return true;
        }
        if (external)
        {
            step.program = QStringLiteral("x-terminal-emulator");
            step.arguments = QStringList { QStringLiteral("-e"), program } + arguments;
            return true;
        }
#endif
        step.program = program;
        step.arguments = arguments;
        return true;
    };
    steps << run;
    if (c.type != e_config_type::ctest)
    {
        m_cmake->set_current_target(c.extra);
    }
    m_runner->execute_steps(c.name, steps, run.directory, c.allow_parallel);
    return true;
}

void c_ide_view::run_file(const QString& path)
{
    const run_configuration_t c = c_run_configuration_store::for_file(path, m_root);
    if (c.name.isEmpty())
    {
        notify(tr("Don't know how to run %1 files").arg(QFileInfo(path).suffix()), true);
        return;
    }
    if (m_root.isEmpty())
    {
        c_run_configuration_store scratch;
        scratch.set_configurations({ c });
        QString error;
        const QString command = scratch.command_line(c, QFileInfo(path).absolutePath(), QString(), error);
        if (command.isEmpty())
        {
            notify(error, true);
        }
        else
        {
            save_all();
            m_runner->execute(c.name, command, QFileInfo(path).absolutePath());
        }
        return;
    }
    m_configs.set_temporary(c);
    publish_selection();
    run_configuration(c.name);
}

void c_ide_view::run_web_configuration(const run_configuration_t& config, const QString& path)
{
    if (config.name.isEmpty())
    {
        return;
    }
    save_all();
    if (m_root.isEmpty())
    {
        c_run_configuration_store scratch;
        scratch.set_configurations({ config });
        QString error;
        const QString dir = web_tooling::package_directory(path);
        const QString command = scratch.command_line(config, dir, QString(), error);
        if (command.isEmpty())
        {
            notify(error, true);
        }
        else
        {
            m_runner->execute(config.name, command, dir);
        }
        return;
    }
    m_configs.set_temporary(config);
    publish_selection();
    run_configuration(config.name);
}

void c_ide_view::run_selected()
{
    const QString selected = m_configs.selected();
    if (!selected.isEmpty() && m_configs.find(selected))
    {
        run_configuration(selected);
        return;
    }
    c_code_editor* editor = m_editors->current_editor();
    if (!editor)
    {
        notify(tr("Open a file or add a run configuration (Run › Edit Configurations…)"), true);
        return;
    }
    run_file(editor->file_path());
}

void c_ide_view::add_run_page(c_run_session* session)
{
    auto* page = new QWidget(m_run_pages);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* console = new c_console_view(page);
    console->set_base_directory(session->directory());
    auto* input = new QLineEdit(page);
    input->setPlaceholderText(tr("Input for the running process (Enter to send)"));
    layout->addWidget(console, 1);
    layout->addWidget(input);
    install_run_page_tools(layout, console, session,
                           [this](const QString& path, int line, int column) { open_file(path, line, column); });
    const int index = m_run_pages->addWidget(page);
    m_run_tabs->insertTab(index, c_icon_painter::make_icon(e_icon::run), session->title());
    m_run_tabs->setTabData(index, QVariant::fromValue(session));
    m_run_tabs->setCurrentIndex(index);
    m_run_pages->setCurrentIndex(index);

    connect(input, &QLineEdit::returnPressed, page,
            [session, input, console]()
            {
                console->append_text(input->text() + QLatin1Char('\n'), get_palette().syn_string);
                session->send_input(input->text());
                input->clear();
            });
    connect(console, &c_console_view::location_activated, this,
            [this](const QString& path, int line, int column) { open_file(path, line, column); });
    auto tab_index = [this, page]() { return m_run_pages->indexOf(page); };
    connect(session, &c_run_session::started, page,
            [this, session, console, tab_index]()
            {
                console->clear();
                console->append_text(session->command() + QLatin1Char('\n'), get_palette().text_muted);
                m_problems->clear_problems();
                const int i = tab_index();
                if (i >= 0)
                {
                    m_run_tabs->setTabIcon(i, c_icon_painter::make_icon(e_icon::run));
                }
                m_status->show_message(tr("Running %1…").arg(session->title()), 0);
                activate_tool(e_tool_window::run);
                m_run_tabs->setCurrentIndex(i);
            });
    connect(session, &c_run_session::output, page, [console](const QString& text, bool error)
            { console->append_text(text, error ? get_palette().error : QColor()); });
    connect(session, &c_run_session::problem_found, m_problems, &c_problems_view::add_problem);
    connect(session, &c_run_session::finished, page,
            [this, session, console, tab_index](int code, qint64 ms)
            {
                console->append_text(
                    tr("\nProcess finished with exit code %1 (%2 s)\n").arg(code).arg(ms / 1000.0, 0, 'f', 1),
                    code == 0 ? get_palette().text_muted : get_palette().error);
                const int i = tab_index();
                if (i >= 0)
                {
                    m_run_tabs->setTabIcon(i, c_icon_painter::make_icon(code == 0 ? e_icon::check : e_icon::error));
                }
                m_status->show_message(code == 0 ? tr("%1: finished").arg(session->title())
                                                 : tr("%1: exit code %2").arg(session->title()).arg(code));
                int errors = 0;
                int warnings = 0;
                m_problems->counts(errors, warnings);
                if (errors + warnings > 0)
                {
                    notify(tr("%1 error(s), %2 warning(s) — see Problems").arg(errors).arg(warnings), errors > 0);
                }
                m_tree->refresh();
            });
    activate_tool(e_tool_window::run);
}

c_run_session* c_ide_view::current_session() const
{
    const int index = m_run_tabs->currentIndex();
    return index >= 0 ? m_run_tabs->tabData(index).value<c_run_session*>() : nullptr;
}

QString c_ide_view::current_cmake_target() const
{
    const run_configuration_t* c = m_configs.find(m_configs.selected());
    return c && c->type == e_config_type::cmake_application ? c->extra : QString();
}

void c_ide_view::build_target(const QString& target, bool clean_first)
{
    if (!m_cmake->is_cmake_project() || !m_settings.build_override.isEmpty())
    {
        if (clean_first)
        {
            handle_action(QStringLiteral("build.rebuild"));
        }
        else
        {
            build_project();
        }
        return;
    }
    save_all();
    const bool all = target.isEmpty() || target == QLatin1String("All targets");
    if (all)
    {
        clean_first ? m_cmake->rebuild_project() : m_cmake->build_project();
    }
    else
    {
        clean_first ? m_cmake->rebuild_target(target) : m_cmake->build_target(target);
    }
}

void c_ide_view::cmake_action(const QString& id)
{
    if (id == QLatin1String("cmake.reload"))
    {
        save_all();
        m_cmake->reload_project();
        return;
    }
    if (id == QLatin1String("cmake.change_root"))
    {
        const QString dir = QFileDialog::getExistingDirectory(
            this, tr("Change Project Root"),
            m_cmake->source_directory().isEmpty() ? m_root : m_cmake->source_directory());
        if (!dir.isEmpty())
        {
            if (!QFileInfo::exists(QDir(dir).filePath(QStringLiteral("CMakeLists.txt"))))
            {
                notify(tr("%1 does not contain CMakeLists.txt").arg(QDir::toNativeSeparators(dir)), true);
                return;
            }
            m_cmake->change_project_root(dir);
        }
        return;
    }
    if (!m_cmake->is_cmake_project())
    {
        notify(tr("This action requires a CMake project"), true);
        return;
    }
    save_all();
    if (id == QLatin1String("build.rebuild_target"))
    {
        build_target(current_cmake_target(), true);
    }
    else if (id == QLatin1String("build.rebuild_all"))
    {
        m_cmake->rebuild_project();
    }
    else if (id == QLatin1String("build.install"))
    {
        m_cmake->install();
    }
    else if (id == QLatin1String("build.clean"))
    {
        m_cmake->clean();
    }
    else if (id == QLatin1String("cmake.reset_cache"))
    {
        m_cmake->reset_cache_and_reload();
    }
    else if (id == QLatin1String("cmake.clean_reload"))
    {
        m_cmake->clean_build_dirs_and_reload();
    }
    else if (id == QLatin1String("cmake.unload"))
    {
        m_cmake->unload_project();
    }
}

void c_ide_view::show_running_list()
{
    QMenu menu(this);
    for (c_run_session* session : m_runner->sessions())
    {
        if (!session->is_running())
        {
            continue;
        }
        QMenu* sub = menu.addMenu(c_icon_painter::make_icon(e_icon::run), session->title());
        sub->addAction(tr("Show"), this, [this]() { activate_tool(e_tool_window::run); });
        sub->addAction(c_icon_painter::make_icon(e_icon::stop), tr("Stop"), session, &c_run_session::stop);
    }
    if (menu.isEmpty())
    {
        menu.addAction(tr("No running processes"))->setEnabled(false);
    }
    menu.exec(mapToGlobal(QPoint(width() / 2 - 150, 0)));
}

void c_ide_view::build_project()
{
    save_all();
    if (m_cmake->is_cmake_project() && m_settings.build_override.isEmpty())
    {
        m_cmake->build_project();
        return;
    }
    const QString command = m_settings.build_override.isEmpty() ? m_runner->build_command() : m_settings.build_override;
    if (command.isEmpty())
    {
        notify(tr("No build system detected (CMake, Meson, Make, Cargo, Maven, Gradle, npm, Go, .NET, Python)"), true);
        return;
    }
    m_runner->execute(tr("Build"), command);
}

void c_ide_view::add_terminal(const QString& directory, const QStringList& command, const QString& title)
{
    QString start = directory.isEmpty() ? QDir::homePath() : directory;
    const QString configured = terminal::start_directory();
    if (command.isEmpty() && directory == m_root && !configured.isEmpty() && QDir(configured).exists())
    {
        start = configured;
    }
    auto* terminal = new c_terminal_view(start, command, m_terminals);
    m_terminals->addWidget(terminal);
    QString name = title;
    if (name.isEmpty())
    {
        ++m_terminal_counter;
        const QString base = terminal::tab_name();
        name = m_terminal_counter == 1 ? base : QStringLiteral("%1 (%2)").arg(base).arg(m_terminal_counter);
    }
    const int index = m_terminal_tabs->addTab(name);
    m_terminal_tabs->setTabData(index, QVariant::fromValue(static_cast<QWidget*>(terminal)));
    m_terminal_tabs->setCurrentIndex(index);
    m_terminals->setCurrentWidget(terminal);
    auto index_of = [this, terminal]()
    {
        for (int i = 0; i < m_terminal_tabs->count(); ++i)
        {
            if (m_terminal_tabs->tabData(i).value<QWidget*>() == terminal)
            {
                return i;
            }
        }
        return -1;
    };
    connect(terminal, &c_terminal_view::location_activated, this,
            [this](const QString& path, int line, int column) { open_file(path, line, column); });
    connect(terminal, &c_terminal_view::new_tab_requested, this,
            [this, terminal]() { add_terminal(terminal->current_directory()); });
    connect(terminal, &c_terminal_view::close_requested, this, [this, index_of]() { close_terminal(index_of()); });
    connect(terminal, &c_terminal_view::shell_finished, this,
            [this, index_of]()
            {
                if (terminal::close_on_exit())
                {
                    QTimer::singleShot(0, this, [this, index_of]() { close_terminal(index_of()); });
                }
            });
    terminal->focus_input();
}

void c_ide_view::close_terminal(int index)
{
    if (index < 0 || index >= m_terminal_tabs->count())
    {
        return;
    }
    auto* terminal = qobject_cast<c_terminal_view*>(m_terminal_tabs->tabData(index).value<QWidget*>());
    if (terminal && terminal->has_running_command() &&
        QMessageBox::question(this, tr("Close Tab"), tr("A process is running in this terminal. Terminate it?")) !=
            QMessageBox::Yes)
    {
        return;
    }
    m_terminal_tabs->removeTab(index);
    if (terminal)
    {
        m_terminals->removeWidget(terminal);
        terminal->deleteLater();
    }
    if (m_terminal_tabs->count() == 0)
    {
        m_terminal_counter = 0;
        m_layout->hide_tool(static_cast<int>(e_tool_window::terminal));
    }
}

void c_ide_view::on_editor_changed(c_code_editor* editor)
{
    emit run_actions_changed();
    m_find->set_editor(editor);
    m_structure->set_editor(editor);
    m_problems->set_current_file(editor ? editor->file_path() : QString());
    m_todo->set_current_file(editor ? editor->file_path() : QString());
    m_typescript->set_current_file(editor ? editor->file_path() : QString());
    m_status->set_location(m_root, editor ? editor->file_path() : QString());
    m_status->set_editor(editor);
    m_status->set_file_info_visible(
        editor != nullptr,
        editor ? c_syntax_highlighter::language_name(c_syntax_highlighter::detect_language(editor->file_path()))
               : QString());
    if (editor && !m_root.isEmpty() && m_autoscroll_from_source)
    {
        m_tree->reveal(editor->file_path());
    }
    if (m_update_project_actions)
    {
        m_update_project_actions();
    }
    QStringList title_parts;
    if (!m_root.isEmpty())
    {
        title_parts << QFileInfo(m_root).fileName();
    }
    if (editor)
    {
        title_parts << QFileInfo(editor->file_path()).fileName();
    }
    window()->setWindowTitle(title_parts.isEmpty() ? QStringLiteral("TS IDE")
                                                   : title_parts.join(QStringLiteral(" \u2013 ")));
}

void c_ide_view::show_project_options(const QPoint& global_pos)
{
    QMenu menu(this);
    auto add_toggle = [](QMenu* target, const QString& text, bool checked, bool enabled)
    {
        QAction* action = target->addAction(text);
        action->setCheckable(true);
        action->setChecked(checked);
        action->setEnabled(enabled);
        return action;
    };

    QMenu* behavior = menu.addMenu(tr("Behavior"));
    add_toggle(behavior, tr("Enable Preview Tab"), false, false);
    connect(add_toggle(behavior, tr("Open Files with Single Click"), m_tree->open_files_with_single_click(), true),
            &QAction::toggled, m_tree, &c_project_view::set_open_files_with_single_click);
    connect(add_toggle(behavior, tr("Open Directories with Single Click"), m_tree->open_directories_with_single_click(),
                       true),
            &QAction::toggled, m_tree, &c_project_view::set_open_directories_with_single_click);
    connect(add_toggle(behavior, tr("Always Select Opened File"), m_autoscroll_from_source, true), &QAction::toggled,
            this,
            [this](bool enabled)
            {
                m_autoscroll_from_source = enabled;
                if (enabled && m_editors->current_editor())
                {
                    m_tree->reveal(m_editors->current_editor()->file_path());
                }
                m_update_project_actions();
            });

    QMenu* appearance = menu.addMenu(tr("Appearance"));
    appearance->addSection(tr("Show"));
    add_toggle(appearance, tr("Members"), false, false);
    add_toggle(appearance, tr("Excluded Files"), true, false);
    connect(add_toggle(appearance, tr("Scratches and Consoles"), m_tree->scratches_visible(), true), &QAction::toggled,
            m_tree, &c_project_view::set_scratches_visible);
    add_toggle(appearance, tr("File Details"), false, false);
    appearance->addSeparator();
    add_toggle(appearance, tr("Compact Directories"), false, false);
    appearance->addSeparator();
    appearance->addAction(tr("File Nesting\u2026"))->setEnabled(false);
    appearance->addSeparator();
    appearance->addAction(tr("Customize Tree Views\u2026"))->setEnabled(false);

    QMenu* sort = menu.addMenu(tr("Sort By"));
    auto* sort_group = new QActionGroup(sort);
    const QStringList sort_keys = { tr("Name"), tr("Type"), tr("Modification Time (Newest First)"),
                                    tr("Modification Time (Oldest First)") };
    for (const QString& key : sort_keys)
    {
        sort_group->addAction(add_toggle(sort, key, key == sort_keys.first(), key == sort_keys.first()));
    }
    sort->addSeparator();
    add_toggle(sort, tr("Folders Always on Top"), true, false);

    menu.addAction(tr("Edit Scopes\u2026"))->setEnabled(false);
    menu.addSeparator();
    connect(menu.addAction(tr("Speed Search\tCtrl+F or any symbol")), &QAction::triggered, m_tree,
            [this]() { m_tree->setFocus(Qt::OtherFocusReason); });
    menu.addSeparator();
    m_layout->add_window_options(&menu, static_cast<int>(e_tool_window::project));
    menu.exec(global_pos);
}

void c_ide_view::show_tree_menu(const QPoint& global_pos)
{
    if (!m_menus)
    {
        return;
    }
    if (m_dotnet->tree_menu(m_tree->selected_path(), global_pos))
    {
        return;
    }
    project_menu_context_t context;
    context.path = m_tree->selected_path().isEmpty() ? m_root : m_tree->selected_path();
    const QFileInfo info(context.path);
    context.is_directory = info.isDir();
    context.is_root = QDir(context.path) == QDir(m_root);
    context.is_cmake_file = info.fileName() == QLatin1String("CMakeLists.txt") ||
                            info.suffix().compare(QLatin1String("cmake"), Qt::CaseInsensitive) == 0;
    context.cmake_project = QFileInfo::exists(QDir(m_root).filePath(QStringLiteral("CMakeLists.txt")));
    context.has_editor = m_editors->current_editor() != nullptr;
    context.can_compare_with_editor =
        context.has_editor && info.isFile() && QFileInfo(m_editors->current_editor()->file_path()) != info;
    context.mark = m_tree->mark_of(context.path);
    if (info.isFile())
    {
        if (info.fileName() == QLatin1String("CMakeLists.txt"))
        {
            for (const cmake_declared_target_t& target : cmake_declared_targets(m_root))
            {
                if (!target.library && QFileInfo(target.cmake_file) == info)
                {
                    context.run_target = target.name;
                    break;
                }
            }
        }
        else
        {
            context.runnable_file = !c_run_configuration_store::for_file(context.path, m_root).name.isEmpty();
        }
    }
    QMenu* menu = m_menus->create_menu(project_tree_menu(context), this);
    menu->exec(global_pos);
    menu->deleteLater();
}

/**
 * @brief Runs "git diff --no-index" on two files and shows the result (the reference "Compare With...").
 */
static void compare_files(QWidget* parent, const QString& left, const QString& right, const QString& title)
{
    QProcess git;
    git.start(QStringLiteral("git"),
              { QStringLiteral("diff"), QStringLiteral("--no-index"), QStringLiteral("--"), left, right });
    git.waitForFinished(10000);
    QString diff = QString::fromUtf8(git.readAllStandardOutput());
    if (diff.isEmpty())
    {
        diff = QObject::tr("Contents are identical");
    }
    show_diff_dialog(parent, title, diff);
}

void c_ide_view::handle_tree_action(const QString& id)
{
    QString path = m_tree->selected_path();
    if (path.isEmpty())
    {
        path = m_root;
    }
    const QFileInfo info(path);
    const QString directory = info.isDir() ? path : info.absolutePath();

    const auto finish_new_files = [this](const QStringList& files)
    {
        m_tree->refresh();
        for (auto it = files.crbegin(); it != files.crend(); ++it)
        {
            open_file(*it);
        }
        if (!files.isEmpty())
        {
            m_tree->reveal(files.first());
        }
        m_git->refresh();
    };
    const auto write_new_file = [this](const QString& target, const QString& text) -> bool
    {
        if (QFileInfo::exists(target))
        {
            notify(tr("File %1 already exists").arg(QFileInfo(target).fileName()), true);
            return false;
        }
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile file(target);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            notify(tr("Cannot create %1").arg(target), true);
            return false;
        }
        file.write(text.toUtf8());
        return true;
    };

    if (id == QLatin1String("tree.new_cpp_class") || id == QLatin1String("tree.new_cpp_source") ||
        id == QLatin1String("tree.new_cpp_header"))
    {
        const e_new_cpp_kind kind = id == QLatin1String("tree.new_cpp_class")    ? e_new_cpp_kind::cpp_class
                                    : id == QLatin1String("tree.new_cpp_source") ? e_new_cpp_kind::source_file
                                                                                 : e_new_cpp_kind::header_file;
        c_new_cpp_dialog dialog(kind, directory, m_root, this);
        if (dialog.exec() != QDialog::Accepted)
        {
            return;
        }
        QString error;
        const QStringList files = dialog.create_files(error);
        if (files.isEmpty())
        {
            notify(error, true);
            return;
        }
        finish_new_files(files);
        return;
    }
    if (id == QLatin1String("tree.new_scratch"))
    {
        static const QStringList kinds = { QStringLiteral("C++ (.cpp)"),        QStringLiteral("C (.c)"),
                                           QStringLiteral("Plain text (.txt)"), QStringLiteral("Markdown (.md)"),
                                           QStringLiteral("CMake (.cmake)"),    QStringLiteral("JSON (.json)"),
                                           QStringLiteral("Python (.py)"),      QStringLiteral("Shell Script (.sh)") };
        bool ok = false;
        const QString kind = QInputDialog::getItem(this, tr("New Scratch File"), tr("Language:"), kinds, 0, false, &ok);
        if (!ok)
        {
            return;
        }
        const QString ext = kind.section(QLatin1Char('('), 1).chopped(1);
        const QString dir =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/scratches");
        QDir().mkpath(dir);
        int n = 1;
        QString target;
        do
        {
            target = QDir(dir).filePath(
                QStringLiteral("scratch%1%2").arg(n == 1 ? QString() : QStringLiteral("_%1").arg(n), ext));
            ++n;
        } while (QFileInfo::exists(target));
        if (write_new_file(target, QString()))
        {
            open_file(target);
        }
        return;
    }
    if (id == QLatin1String("tree.new_cmakelists"))
    {
        const QString target = QDir(directory).filePath(QStringLiteral("CMakeLists.txt"));
        const QString name = QFileInfo(directory).fileName();
        const QString text = directory == m_root
                                 ? QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1)\n\n"
                                                  "set(CMAKE_CXX_STANDARD 20)\n\n")
                                       .arg(name)
                                 : QString();
        if (write_new_file(target, text))
        {
            finish_new_files({ target });
        }
        return;
    }
    if (id == QLatin1String("tree.new_markdown"))
    {
        bool ok = false;
        QString name =
            QInputDialog::getText(this, tr("New Markdown File"), tr("Name:"), QLineEdit::Normal, QString(), &ok)
                .trimmed();
        if (!ok || name.isEmpty())
        {
            return;
        }
        if (!name.endsWith(QLatin1String(".md"), Qt::CaseInsensitive))
        {
            name += QStringLiteral(".md");
        }
        const QString target = QDir(directory).filePath(name);
        if (write_new_file(target, QString()))
        {
            finish_new_files({ target });
        }
        return;
    }
    if (id == QLatin1String("tree.new_qt_ui_class"))
    {
        bool ok = false;
        const QString name =
            QInputDialog::getText(this, tr("New Qt UI Class"), tr("Class name:"), QLineEdit::Normal, QString(), &ok)
                .trimmed();
        if (!ok || name.isEmpty())
        {
            return;
        }
        const QString base = QInputDialog::getItem(
            this, tr("New Qt UI Class"), tr("Parent class:"),
            { QStringLiteral("QWidget"), QStringLiteral("QMainWindow"), QStringLiteral("QDialog") }, 0, false, &ok);
        if (!ok)
        {
            return;
        }
        const QString file = name.toLower();
        const QString guard = (QFileInfo(m_root).fileName() + QLatin1Char('_') + file + QStringLiteral("_H")).toUpper();
        const QString header = QDir(directory).filePath(file + QStringLiteral(".h"));
        const QString source = QDir(directory).filePath(file + QStringLiteral(".cpp"));
        const QString ui = QDir(directory).filePath(file + QStringLiteral(".ui"));
        const QString h_text =
            QStringLiteral(
                "#ifndef %1\n#define %1\n\n#include <%2>\n\nQT_BEGIN_NAMESPACE\nnamespace Ui { class %3; }\n"
                "QT_END_NAMESPACE\n\nclass %3 : public %2 {\nQ_OBJECT\n\npublic:\n    explicit %3(QWidget *parent "
                "= nullptr);\n    ~%3() override;\n\nprivate:\n    Ui::%3 *ui;\n};\n\n\n#endif //%1\n")
                .arg(guard, base, name);
        const QString cpp_text =
            QStringLiteral("#include \"%1.h\"\n#include \"ui_%1.h\"\n\n\n%2::%2(QWidget *parent) :\n"
                           "    %3(parent), ui(new Ui::%2) {\n    ui->setupUi(this);\n}\n\n"
                           "%2::~%2() {\n    delete ui;\n}\n")
                .arg(file, name, base);
        const QString ui_text =
            QStringLiteral(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<ui version=\"4.0\">\n  <class>%1</class>\n"
                "  <widget class=\"%2\" name=\"%1\">\n    <property name=\"geometry\">\n      <rect>\n"
                "        <x>0</x>\n        <y>0</y>\n        <width>400</width>\n        <height>300</height>\n"
                "      </rect>\n    </property>\n    <property name=\"windowTitle\">\n      <string>%1</string>\n"
                "    </property>\n  </widget>\n  <resources/>\n  <connections/>\n</ui>\n")
                .arg(name, base);
        if (write_new_file(header, h_text) && write_new_file(source, cpp_text) && write_new_file(ui, ui_text))
        {
            finish_new_files({ header, source, ui });
        }
        return;
    }
    if (id == QLatin1String("tree.cmake_reload"))
    {
        handle_action(QStringLiteral("cmake.reload"));
        return;
    }
    if (id == QLatin1String("tree.find_usages"))
    {
        if (info.isFile())
        {
            open_file(path);
            handle_action(QStringLiteral("edit.find_usages"));
        }
        return;
    }
    if (id == QLatin1String("tree.find_in_files"))
    {
        handle_action(QStringLiteral("navigate.text"));
        return;
    }
    if (id == QLatin1String("tree.replace_in_files"))
    {
        handle_action(QStringLiteral("find.replace_in_files"));
        return;
    }
    if (id == QLatin1String("tree.copy_path"))
    {
        QMenu popup(this);
        const QString rel = QDir(m_root).relativeFilePath(path);
        const QList<QPair<QString, QString>> choices = {
            { tr("Absolute Path"), QDir::toNativeSeparators(path) },
            { tr("File Name"), info.fileName() },
            { tr("Path From Content Root"), rel },
            { tr("File URI"), QUrl::fromLocalFile(path).toString() },
        };
        for (const auto& choice : choices)
        {
            QAction* action = popup.addAction(choice.first + QStringLiteral("\t") + choice.second);
            connect(action, &QAction::triggered, this,
                    [this, value = choice.second]()
                    {
                        QApplication::clipboard()->setText(value);
                        m_status->show_message(tr("Copied %1").arg(value));
                    });
        }
        popup.exec(QCursor::pos());
        return;
    }
    if (id == QLatin1String("tree.move") && path != m_root)
    {
        const QString target_dir =
            QFileDialog::getExistingDirectory(this, tr("Move %1 to").arg(info.fileName()), info.absolutePath());
        if (!target_dir.isEmpty())
        {
            const QString target = QDir(target_dir).filePath(info.fileName());
            if (!QFile::rename(path, target))
            {
                notify(tr("Cannot move %1").arg(info.fileName()), true);
            }
            m_tree->refresh();
            m_git->refresh();
        }
        return;
    }
    if (id == QLatin1String("tree.copy_to") && path != m_root)
    {
        bool ok = false;
        const QString name =
            QInputDialog::getText(this, tr("Copy"), tr("New name:"), QLineEdit::Normal, info.fileName(), &ok);
        if (ok && !name.isEmpty() && name != info.fileName())
        {
            if (!copy_recursively(path, QDir(info.absolutePath()).filePath(name)))
            {
                notify(tr("Cannot copy %1").arg(info.fileName()), true);
            }
            m_tree->refresh();
            m_git->refresh();
        }
        return;
    }
    if (id == QLatin1String("tree.run_target"))
    {
        for (const cmake_declared_target_t& target : cmake_declared_targets(m_root))
        {
            if (!target.library && QFileInfo(target.cmake_file) == info)
            {
                run_configuration(target.name);
                break;
            }
        }
        return;
    }
    if (id == QLatin1String("tree.open_external") && info.isFile())
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        return;
    }
    if (id == QLatin1String("tree.git_history"))
    {
        const QString rel = QDir(m_root).relativeFilePath(path);
        QStringList args = { QStringLiteral("log"), QStringLiteral("-p"), QStringLiteral("-n"), QStringLiteral("50") };
        if (info.isFile())
        {
            args << QStringLiteral("--follow");
        }
        args << QStringLiteral("--") << (rel.isEmpty() ? QStringLiteral(".") : rel);
        m_git->run(args, [this, rel](int, const QString& output)
                   { show_diff_dialog(this, tr("History of %1").arg(rel.isEmpty() ? m_root : rel), output); });
        return;
    }
    if (id == QLatin1String("tree.compare_with"))
    {
        const QString other = info.isDir()
                                  ? QFileDialog::getExistingDirectory(this, tr("Compare With"), info.absolutePath())
                                  : QFileDialog::getOpenFileName(this, tr("Compare With"), info.absolutePath());
        if (!other.isEmpty())
        {
            compare_files(this, path, other, tr("%1 vs %2").arg(info.fileName(), QFileInfo(other).fileName()));
        }
        return;
    }
    if (id == QLatin1String("tree.compare_editor") && info.isFile())
    {
        c_code_editor* editor = m_editors->current_editor();
        if (!editor)
        {
            return;
        }
        const QString temp = QDir(QDir::tempPath())
                                 .filePath(QStringLiteral("tside_editor_") + QFileInfo(editor->file_path()).fileName());
        QFile file(temp);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            file.write(editor->toPlainText().toUtf8());
            file.close();
            compare_files(this, path, temp,
                          tr("%1 vs editor (%2)").arg(info.fileName(), QFileInfo(editor->file_path()).fileName()));
            QFile::remove(temp);
        }
        return;
    }
    if (id.startsWith(QLatin1String("tree.mark_")))
    {
        const e_dir_mark mark = id == QLatin1String("tree.mark_sources")    ? e_dir_mark::sources
                                : id == QLatin1String("tree.mark_library")  ? e_dir_mark::library
                                : id == QLatin1String("tree.mark_excluded") ? e_dir_mark::excluded
                                                                            : e_dir_mark::none;
        m_tree->set_mark(path, mark);
        return;
    }

    if (id == QLatin1String("tree.new_file") || id == QLatin1String("tree.new_folder"))
    {
        const bool folder = id == QLatin1String("tree.new_folder");
        bool ok = false;
        const QString name = QInputDialog::getText(this, folder ? tr("New Directory") : tr("New File"),
                                                   folder ? tr("Directory name:") : tr("File name (sub/dirs allowed):"),
                                                   QLineEdit::Normal, QString(), &ok);
        if (!ok || name.trimmed().isEmpty())
        {
            return;
        }
        const QString target = QDir(directory).filePath(name.trimmed());
        if (folder)
        {
            QDir().mkpath(target);
        }
        else
        {
            QDir().mkpath(QFileInfo(target).absolutePath());
            QFile file(target);
            if (!file.exists() && file.open(QIODevice::WriteOnly))
            {
                file.close();
            }
            m_tree->refresh();
            open_file(target);
        }
        m_tree->refresh();
        m_tree->reveal(target);
        m_git->refresh();
    }
    else if (id == QLatin1String("tree.rename") && path != m_root)
    {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Rename"), tr("Rename '%1' to:").arg(info.fileName()),
                                                   QLineEdit::Normal, info.fileName(), &ok);
        if (ok && !name.isEmpty() && name != info.fileName())
        {
            const QString target = QDir(info.absolutePath()).filePath(name);
            if (!QFile::rename(path, target))
            {
                notify(tr("Cannot rename %1").arg(info.fileName()), true);
            }
            m_tree->refresh();
            m_git->refresh();
        }
    }
    else if (id == QLatin1String("tree.delete") && path != m_root)
    {
        if (QMessageBox::question(this, tr("Delete"), tr("Move '%1' to the trash?").arg(info.fileName())) ==
            QMessageBox::Yes)
        {
            if (!QFile::moveToTrash(path))
            {
                notify(tr("Cannot delete %1").arg(info.fileName()), true);
            }
            m_tree->refresh();
            m_git->refresh();
        }
    }
    else if (id == QLatin1String("tree.copy") || id == QLatin1String("tree.cut"))
    {
        m_tree_clipboard = { path };
        m_tree_cut = id == QLatin1String("tree.cut");
    }
    else if (id == QLatin1String("tree.paste") && !m_tree_clipboard.isEmpty())
    {
        for (const QString& source : m_tree_clipboard)
        {
            QString target = QDir(directory).filePath(QFileInfo(source).fileName());
            if (QFileInfo::exists(target))
            {
                target = QDir(directory).filePath(
                    QFileInfo(source).completeBaseName() + QStringLiteral("_copy") +
                    (QFileInfo(source).suffix().isEmpty() ? QString() : QLatin1Char('.') + QFileInfo(source).suffix()));
            }
            const bool ok = m_tree_cut ? QFile::rename(source, target) : copy_recursively(source, target);
            if (!ok)
            {
                notify(tr("Cannot paste %1").arg(QFileInfo(source).fileName()), true);
            }
        }
        if (m_tree_cut)
        {
            m_tree_clipboard.clear();
        }
        m_tree->refresh();
        m_git->refresh();
    }
    else if (id == QLatin1String("tree.reload"))
    {
        m_tree->refresh();
        m_editors->reload_from_disk();
    }
    else if (id == QLatin1String("tree.open_in_files"))
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
    }
    else if (id == QLatin1String("tree.open_split") && info.isFile())
    {
        open_file(path);
    }
    else if (id == QLatin1String("tree.open_terminal"))
    {
        activate_tool(e_tool_window::terminal);
        add_terminal(directory);
    }
    else if (id == QLatin1String("tree.run") && info.isFile())
    {
        run_file(path);
    }
    else if (id == QLatin1String("tree.git_diff") && info.isFile())
    {
        const QString rel = QDir(m_root).relativeFilePath(path);
        m_git->diff(rel, [this, rel](const QString& diff) { show_diff_dialog(this, rel, diff); });
    }
    else if (id == QLatin1String("tree.git_rollback") && path != m_root)
    {
        const QString rel = QDir(m_root).relativeFilePath(path);
        if (QMessageBox::question(this, tr("Rollback"), tr("Discard local changes in %1?").arg(rel)) ==
            QMessageBox::Yes)
        {
            m_git->rollback({ rel });
        }
    }
    else if (id == QLatin1String("tree.reformat"))
    {
        reformat_from_tree(path);
    }
    else if (id == QLatin1String("tree.git_add"))
    {
        m_git->run({ QStringLiteral("add"), QStringLiteral("--"), QDir(m_root).relativeFilePath(path) },
                   [this](int, const QString&) { m_git->refresh(); });
    }
}

std::vector<line_range_t> c_ide_view::vcs_changed_lines(const QString& path, const QString& text, bool* tracked) const
{
    const bool is_tracked = !path.isEmpty() && m_git->is_tracked(path);
    if (tracked)
    {
        *tracked = is_tracked;
    }
    if (!is_tracked)
    {
        return {};
    }
    QString base;
    if (!m_git->head_text(path, base))
    {
        const int lines = static_cast<int>(text.count(QLatin1Char('\n')));
        return { { 0, lines } };
    }
    return c_code_formatter::changed_ranges(base, text);
}

void c_ide_view::reformat_in_editor(c_code_editor* editor, const layout_code_options_t& options)
{
    if (m_reformat)
    {
        return;
    }
    const bool selected_text = options.range == e_text_range_type::selected_text;
    const bool changes_only = options.range == e_text_range_type::vcs_changed_text;
    format_request_t request;
    request.optimize_imports = options.optimize_imports && !selected_text;
    request.do_not_keep_line_breaks = options.do_not_keep_line_breaks;
    request.code_cleanup = options.code_cleanup;
    if (selected_text)
    {
        request.lines = editor->selected_lines();
    }
    else if (changes_only)
    {
        request.lines = vcs_changed_lines(editor->file_path(), editor->toPlainText(), nullptr);
        if (request.lines.empty())
        {
            show_reformat_hint(editor, tr("No lines were changed: no changes since the last revision"));
            return;
        }
    }

    const QString title = tr("Reformat Code");
    m_status->show_progress(title, tr("Reformatting code…"));
    auto* runner = new c_reformat_runner(this);
    m_reformat = runner;
    const QMetaObject::Connection stop =
        connect(m_status, &c_status_bar::progress_cancel_requested, runner, &c_reformat_runner::cancel);
    QPointer<c_code_editor> target(editor);
    auto changed = std::make_shared<int>(0);
    auto outcome = std::make_shared<format_result_t>();
    outcome->ok = true;
    const QString key = editor->file_path().isEmpty() ? QStringLiteral("untitled.txt") : editor->file_path();
    runner->start(
        { key },
        [target, request](const QString& path, reformat_job_t& job)
        {
            if (!target)
            {
                return false;
            }
            job.path = path;
            job.text = target->toPlainText();
            job.request = request;
            return true;
        },
        [target, runner, changed, outcome](const reformat_job_t& job, const format_result_t& result)
        {
            *outcome = result;
            if (target && result.ok && !runner->is_canceled())
            {
                *changed = target->apply_formatted_text(job.text, result.text);
            }
        });
    connect(runner, &c_reformat_runner::finished, this,
            [this, runner, stop, target, changed, outcome, selected_text, changes_only](bool canceled)
            {
                disconnect(stop);
                m_status->hide_progress();
                m_reformat = nullptr;
                runner->deleteLater();
                if (!target)
                {
                    return;
                }
                if (canceled)
                {
                    show_reformat_hint(target, tr("Formatting canceled"));
                    return;
                }
                if (!outcome->ok)
                {
                    notify(tr("Reformat failed — %1").arg(outcome->error), true);
                    return;
                }
                if (!outcome->tool.isEmpty())
                {
                    m_status->show_message(tr("Code reformatted with %1").arg(outcome->tool));
                }
                if (selected_text)
                {
                    return;
                }
                QString message;
                if (*changed == 0)
                {
                    message = changes_only ? tr("No lines were changed: changes since the last revision are already "
                                                "properly formatted")
                                           : tr("No lines changed: content is already properly formatted");
                }
                else
                {
                    message = (*changed == 1 ? tr("Formatted %1 line") : tr("Formatted %1 lines")).arg(*changed);
                    if (changes_only)
                    {
                        message += tr(" in changes since the last revision");
                    }
                }
                show_reformat_hint(target, message);
            });
}

void c_ide_view::show_reformat_hint(c_code_editor* editor, const QString& message)
{
    const QString shortcut =
        keymap::shortcuts(QStringLiteral("code.reformat_dialog"), QStringLiteral("Ctrl+Alt+Shift+L")).value(0);
    const QString html =
        QStringLiteral("<html>%1<br><span style=\"color:#808080\"><a href=\"\" style=\"color:%2; text-decoration:none\">"
                       "%3</a>%4%5</span></html>")
            .arg(message.toHtmlEscaped(), get_palette().link.name(), tr("Show"), tr(" the Reformat dialog: "),
                 shortcut.toHtmlEscaped());
    QPointer<c_code_editor> target(editor);
    editor->show_information_hint(html,
                                  [this, target]()
                                  {
                                      if (target)
                                      {
                                          target->setFocus();
                                          show_reformat_file_dialog();
                                      }
                                  });
}

void c_ide_view::show_reformat_file_dialog()
{
    c_code_editor* editor = m_editors->current_editor();
    if (!editor)
    {
        return;
    }
    const QString path = editor->file_path();
    c_layout_code_dialog::file_state_t state;
    state.file_path = path.isEmpty() ? QStringLiteral("untitled.txt") : path;
    state.text_selected = editor->textCursor().hasSelection();
    bool tracked = false;
    state.has_changes = !vcs_changed_lines(path, editor->toPlainText(), &tracked).empty();
    state.under_vcs = tracked;
    state.can_optimize = c_code_formatter::can_optimize_imports(state.file_path);
    state.can_rearrange = c_code_formatter::can_rearrange(state.file_path);
    state.can_cleanup = c_code_formatter::can_cleanup(state.file_path);
    state.keeps_line_breaks = c_code_formatter::keeps_line_breaks(state.file_path);
    c_layout_code_dialog dialog(state, window());
    if (dialog.exec() == QDialog::Accepted)
    {
        reformat_in_editor(editor, dialog.run_options());
    }
}

void c_ide_view::reformat_from_tree(const QString& path)
{
    const QFileInfo info(path);
    layout_code_options_t options;
    QStringList files;
    if (info.isFile())
    {
        c_reformat_files_dialog dialog(m_git->has_changes(path), c_code_formatter::can_optimize_imports(path),
                                       c_code_formatter::can_rearrange(path), window());
        if (dialog.exec() != QDialog::Accepted)
        {
            return;
        }
        options = dialog.run_options();
        files << path;
    }
    else
    {
        static const QStringList skipped = { QStringLiteral(".git"),         QStringLiteral("build"),
                                             QStringLiteral("node_modules"), QStringLiteral("target"),
                                             QStringLiteral(".venv"),        QStringLiteral("venv"),
                                             QStringLiteral("dist"),         QStringLiteral(".idea"),
                                             QStringLiteral("builddir") };
        const bool has_subdirs = !QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty();
        c_layout_directory_dialog dialog(tr("Directory '%1'").arg(QDir::toNativeSeparators(path)), true, has_subdirs,
                                         m_git->has_changes(path), false, window());
        if (dialog.exec() != QDialog::Accepted)
        {
            return;
        }
        options = dialog.run_options();
        const QString mask = dialog.file_mask();
        const QString scope = dialog.search_scope();
        const QStringList scopes = c_layout_directory_dialog::scope_names();
        QStringList open_files;
        for (c_code_editor* editor : m_editors->editors())
        {
            open_files << editor->file_path();
        }
        static const QRegularExpression test_dir(QStringLiteral("(^|/)(test|tests|testing|unittests?)(/|$)"),
                                                 QRegularExpression::CaseInsensitiveOption);
        const auto in_scope = [&](const QString& file)
        {
            const QString rel = QDir(m_root).relativeFilePath(file);
            if (scope == scopes.value(1))
            {
                return !test_dir.match(QFileInfo(rel).path()).hasMatch();
            }
            if (scope == scopes.value(2))
            {
                return test_dir.match(QFileInfo(rel).path()).hasMatch();
            }
            if (scope == scopes.value(3))
            {
                return open_files.contains(file);
            }
            if (scope == scopes.value(4))
            {
                return m_git->has_changes(file);
            }
            return true;
        };
        QStringList pending = { path };
        while (!pending.isEmpty())
        {
            for (const QFileInfo& child :
                 QDir(pending.takeLast()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
            {
                if (child.isDir() && !child.isSymLink() && !skipped.contains(child.fileName()))
                {
                    if (dialog.include_subdirectories())
                    {
                        pending << child.absoluteFilePath();
                    }
                }
                else if (child.isFile() &&
                         c_syntax_highlighter::detect_language(child.fileName()) != e_language::plain &&
                         (mask.isEmpty() || c_layout_directory_dialog::matches_mask(mask, child.fileName())) &&
                         in_scope(child.absoluteFilePath()))
                {
                    files << child.absoluteFilePath();
                }
            }
        }
    }

    if (m_reformat)
    {
        return;
    }
    const bool changes_only = options.range == e_text_range_type::vcs_changed_text;
    auto* dialog = new c_progress_dialog(tr("Reformat Code"), window());
    dialog->set_indeterminate(true);
    dialog->set_text(tr("Preparing…"));
    dialog->set_details(QString());
    dialog->start();
    auto* runner = new c_reformat_runner(this);
    m_reformat = runner;
    connect(dialog, &c_progress_dialog::cancel_requested, runner, &c_reformat_runner::cancel);
    connect(runner, &c_reformat_runner::file_started, dialog,
            [dialog](int index, int total, const QString& path)
            {
                if (index == 0)
                {
                    dialog->set_text(tr("Processing…"));
                }
                dialog->set_fraction(static_cast<double>(index) / total);
                dialog->set_details(QDir::toNativeSeparators(path));
            });
    auto failed = std::make_shared<int>(0);
    runner->start(
        files,
        [this, options, changes_only](const QString& file, reformat_job_t& job)
        {
            job.request.optimize_imports = options.optimize_imports;
            job.request.code_cleanup = options.code_cleanup;
            c_code_editor* open_editor = nullptr;
            for (c_code_editor* editor : m_editors->editors())
            {
                if (editor->file_path() == file)
                {
                    open_editor = editor;
                }
            }
            if (open_editor)
            {
                job.text = open_editor->toPlainText();
            }
            else
            {
                QFile original(file);
                job.text = original.open(QIODevice::ReadOnly) ? QString::fromUtf8(original.readAll()) : QString();
            }
            if (changes_only)
            {
                job.request.lines = vcs_changed_lines(file, job.text, nullptr);
                if (job.request.lines.empty())
                {
                    return false;
                }
            }
            return true;
        },
        [this, failed](const reformat_job_t& job, const format_result_t& result)
        {
            format_result_t applied = result;
            if (applied.ok && applied.text != job.text)
            {
                c_code_editor* open_editor = nullptr;
                for (c_code_editor* editor : m_editors->editors())
                {
                    if (editor->file_path() == job.path)
                    {
                        open_editor = editor;
                    }
                }
                if (open_editor)
                {
                    open_editor->apply_formatted_text(job.text, applied.text);
                }
                else
                {
                    QSaveFile out(job.path);
                    if (!out.open(QIODevice::WriteOnly) || out.write(applied.text.toUtf8()) < 0 || !out.commit())
                    {
                        applied.ok = false;
                        applied.error = tr("Cannot write %1").arg(job.path);
                    }
                }
            }
            if (!applied.ok)
            {
                ++*failed;
                notify(QFileInfo(job.path).fileName() + QStringLiteral(": ") + applied.error, true);
            }
        });
    connect(runner, &c_reformat_runner::finished, this,
            [this, runner, dialog](bool)
            {
                dialog->finish();
                dialog->deleteLater();
                m_reformat = nullptr;
                runner->deleteLater();
                m_git->refresh();
            });
}

bool c_ide_view::handle_editor_action(const QString& id)
{
    static const QStringList c_tree_edit_actions = { QStringLiteral("edit.cut"), QStringLiteral("edit.copy"),
                                                     QStringLiteral("edit.paste"), QStringLiteral("edit.delete") };
    if (tree_focused() && c_tree_edit_actions.contains(id))
    {
        handle_action(QStringLiteral("tree.") + id.mid(5));
        return true;
    }
    c_code_editor* editor = m_editors->current_editor();
    if (!editor)
    {
        return false;
    }
    if (id == QLatin1String("edit.undo"))
    {
        editor->undo();
    }
    else if (id == QLatin1String("edit.redo"))
    {
        editor->redo();
    }
    else if (id == QLatin1String("edit.cut"))
    {
        editor->cut();
    }
    else if (id == QLatin1String("edit.copy"))
    {
        editor->copy();
    }
    else if (id == QLatin1String("edit.paste"))
    {
        editor->paste();
    }
    else if (id == QLatin1String("edit.delete"))
    {
        editor->textCursor().removeSelectedText();
    }
    else if (id == QLatin1String("edit.select_all"))
    {
        editor->selectAll();
    }
    else if (id == QLatin1String("edit.find"))
    {
        m_find->open(false);
    }
    else if (id == QLatin1String("edit.replace"))
    {
        m_find->open(true);
    }
    else if (id == QLatin1String("edit.find_next"))
    {
        m_find->find_next(false);
    }
    else if (id == QLatin1String("edit.find_prev"))
    {
        m_find->find_next(true);
    }
    else if (id == QLatin1String("edit.extend_selection"))
    {
        editor->extend_selection();
    }
    else if (id == QLatin1String("edit.toggle_case"))
    {
        editor->toggle_case();
    }
    else if (id == QLatin1String("edit.join_lines"))
    {
        editor->join_lines();
    }
    else if (id == QLatin1String("edit.duplicate"))
    {
        editor->duplicate_line_or_selection();
    }
    else if (id == QLatin1String("edit.sort_lines"))
    {
        editor->sort_lines(false);
    }
    else if (id == QLatin1String("edit.reverse_lines"))
    {
        editor->sort_lines(true);
    }
    else if (id == QLatin1String("edit.indent"))
    {
        editor->indent_lines(true);
    }
    else if (id == QLatin1String("edit.unindent"))
    {
        editor->indent_lines(false);
    }
    else if (id == QLatin1String("code.comment_line"))
    {
        editor->toggle_line_comment();
    }
    else if (id == QLatin1String("code.comment_block"))
    {
        editor->toggle_block_comment();
    }
    else if (id == QLatin1String("code.reformat"))
    {
        layout_code_options_t options =
            last_run_reformat_options::last_run_options(language_display_name(editor->file_path()));
        if (editor->textCursor().hasSelection())
        {
            options.range = e_text_range_type::selected_text;
        }
        else if (options.range == e_text_range_type::vcs_changed_text)
        {
            bool tracked = false;
            vcs_changed_lines(editor->file_path(), editor->toPlainText(), &tracked);
            if (!tracked)
            {
                options.range = e_text_range_type::whole_file;
            }
        }
        reformat_in_editor(editor, options);
    }
    else if (id == QLatin1String("code.reformat_dialog"))
    {
        show_reformat_file_dialog();
    }
    else if (id == QLatin1String("code.auto_indent"))
    {
        QTextCursor cursor(editor->document());
        const QString indented = c_code_formatter::reindent(editor->toPlainText());
        cursor.beginEditBlock();
        cursor.select(QTextCursor::Document);
        cursor.insertText(indented);
        cursor.endEditBlock();
    }
    else if (id == QLatin1String("code.move_line_down"))
    {
        editor->move_lines(true);
    }
    else if (id == QLatin1String("code.move_line_up"))
    {
        editor->move_lines(false);
    }
    else if (id == QLatin1String("navigate.line"))
    {
        bool ok = false;
        const QTextCursor cursor = editor->textCursor();
        const QString target = QInputDialog::getText(
            this, tr("Go to Line:Column"), tr("[Line] [:column]:"), QLineEdit::Normal,
            QStringLiteral("%1:%2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1), &ok);
        if (ok)
        {
            editor->go_to(target.section(QLatin1Char(':'), 0, 0).toInt(),
                          qMax(1, target.section(QLatin1Char(':'), 1, 1).toInt()));
        }
    }
    else if (id == QLatin1String("view.zoom_in"))
    {
        m_editors->zoom_all(1);
    }
    else if (id == QLatin1String("view.zoom_out"))
    {
        m_editors->zoom_all(-1);
    }
    else if (id == QLatin1String("editor.close_tab"))
    {
        m_editors->close_tab(m_editors->editors().indexOf(editor));
    }
    else if (id == QLatin1String("editor.close_all"))
    {
        m_editors->close_all();
    }
    else if (id == QLatin1String("editor.next_tab"))
    {
        m_editors->cycle_tab(true);
    }
    else if (id == QLatin1String("editor.prev_tab"))
    {
        m_editors->cycle_tab(false);
    }
    else
    {
        return handle_java_action(id, editor) || handle_analysis_action(id, editor) || handle_cpp_action(id, editor);
    }
    return true;
}

bool c_ide_view::handle_action(const QString& id)
{
    if (handle_run_tool_action(id))
    {
        return true;
    }
    if (id == QLatin1String("file.project_structure"))
    {
        show_project_structure();
        return true;
    }
    if (handle_remote_action(id))
    {
        return true;
    }
    if (handle_bhc_action(id))
    {
        return true;
    }
    if (m_insight->handle_action(id))
    {
        return true;
    }
    if (id == QLatin1String("dotnet.code_cleanup"))
    {
        c_code_editor* editor = m_editors->current_editor();
        m_dotnet->code_cleanup(editor ? editor->file_path() : QString(), this);
        return true;
    }
    if ((!m_cmake || !m_cmake->is_cmake_project()) && m_dotnet->has_solution() &&
        (id.startsWith(QLatin1String("build.")) || id.startsWith(QLatin1String("dotnet."))))
    {
        save_all();
        if (m_dotnet->handle_action(id))
        {
            return true;
        }
    }
    if (id == QLatin1String("bookmarks.toggle"))
    {
        if (c_code_editor* editor = m_editors->current_editor())
        {
            int line = 0;
            int column = 0;
            editor->caret_position(line, column);
            m_bookmarks->toggle(editor->file_path(), line + 1);
        }
        return true;
    }
    if (id == QLatin1String("bookmarks.show"))
    {
        activate_tool(e_tool_window::bookmarks);
        return true;
    }
    if (id == QLatin1String("view.find"))
    {
        activate_tool(e_tool_window::find, true);
        return true;
    }
    if (id.startsWith(QLatin1String("external_tool:")))
    {
        const QString name = id.mid(int(qstrlen("external_tool:")));
        for (const external_tool_t& tool : external_tools::load())
        {
            if (tool.name != name)
            {
                continue;
            }
            if (tool.synchronize)
            {
                save_all();
            }
            process_step_t step;
            step.program = expand_macros(tool.program);
            step.arguments = QProcess::splitCommand(expand_macros(tool.arguments));
            step.directory = expand_macros(tool.working_directory);
            m_runner->execute_steps(tool.name, { step }, step.directory.isEmpty() ? m_root : step.directory, true);
            if (tool.open_console)
            {
                activate_tool(e_tool_window::run, false);
            }
            return true;
        }
        m_status->show_message(tr("External tool '%1' not found").arg(name));
        return true;
    }
    if (id.startsWith(QLatin1String("tree.")))
    {
        handle_tree_action(id);
        return true;
    }
    if (id == QLatin1String("code.reformat") && m_tree && m_tree->hasFocus())
    {
        handle_tree_action(QStringLiteral("tree.reformat"));
        return true;
    }
    if (m_platform->handle(id))
    {
        return true;
    }
    if (handle_editor_action(id))
    {
        return true;
    }

    if (id == QLatin1String("file.save_all"))
    {
        save_all();
    }
    else if (id == QLatin1String("file.save_as") && m_editors->current_editor())
    {
        c_code_editor* editor = m_editors->current_editor();
        const QString target = QFileDialog::getSaveFileName(this, tr("Save File As"), editor->file_path());
        if (!target.isEmpty())
        {
            QFile file(target);
            if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                file.write(editor->toPlainText().toUtf8());
                file.close();
                open_file(target);
                m_tree->refresh();
            }
            else
            {
                notify(tr("Cannot write %1").arg(target), true);
            }
        }
    }
    else if (id == QLatin1String("file.reload"))
    {
        m_editors->reload_from_disk();
        m_tree->refresh();
        m_git->refresh();
    }
    else if (id == QLatin1String("view.project"))
    {
        activate_tool(e_tool_window::project, true);
    }
    else if (id == QLatin1String("view.commit"))
    {
        activate_tool(e_tool_window::commit, true);
    }
    else if (id == QLatin1String("view.structure"))
    {
        activate_tool(e_tool_window::structure, true);
    }
    else if (id == QLatin1String("view.run"))
    {
        activate_tool(e_tool_window::run, true);
    }
    else if (id == QLatin1String("view.terminal"))
    {
        activate_tool(e_tool_window::terminal);
    }
    else if (id == QLatin1String("view.problems"))
    {
        activate_tool(e_tool_window::problems, true);
    }
    else if (id == QLatin1String("view.bookmarks"))
    {
        activate_tool(e_tool_window::bookmarks, true);
    }
    else if (id == QLatin1String("view.services"))
    {
        activate_tool(e_tool_window::services, true);
    }
    else if (id == QLatin1String("view.todo"))
    {
        activate_tool(e_tool_window::todo, true);
    }
    else if (id == QLatin1String("view.vcs"))
    {
        activate_tool(e_tool_window::git, true);
    }
    else if (id == QLatin1String("view.notifications"))
    {
        activate_tool(e_tool_window::notifications, true);
    }
    else if (id == QLatin1String("view.hide_tools"))
    {
        m_layout->hide_all();
    }
    else if (id == QLatin1String("window.hide_active_tool"))
    {
        m_layout->hide_tool(m_layout->active_tool());
    }
    else if (id == QLatin1String("window.hide_side_tools") || id == QLatin1String("window.hide_bottom_tools"))
    {
        m_layout->hide_area(id == QLatin1String("window.hide_side_tools"));
    }
    else if (id == QLatin1String("window.jump_last_tool"))
    {
        activate_tool(static_cast<e_tool_window>(m_layout->last_active_tool()));
    }
    else if (id == QLatin1String("window.next_tool_tab") || id == QLatin1String("window.prev_tool_tab"))
    {
        if (c_tool_window* window = m_layout->tool_window(m_layout->focused_tool()))
        {
            window->select_adjacent_tab(id == QLatin1String("window.next_tool_tab"));
        }
    }
    else if (id == QLatin1String("window.close_tool_tab"))
    {
        if (c_tool_window* window = m_layout->tool_window(m_layout->focused_tool()))
        {
            window->close_current_tab();
        }
    }
    else if (id == QLatin1String("window.maximize_tool"))
    {
        toggle_maximized_tool();
    }
    else if (id == QLatin1String("navigate.next_occurrence") || id == QLatin1String("navigate.prev_occurrence"))
    {
        m_usages->step(id == QLatin1String("navigate.next_occurrence"));
    }
    else if (id == QLatin1String("view.restore_layout"))
    {
        m_layout->reset();
        m_layout->hide_all();
        if (!m_root.isEmpty())
        {
            activate_tool(e_tool_window::project);
        }
        m_horizontal->setSizes({ 455, 900, 300 });
        m_vertical->setSizes({ 640, 320 });
    }
    else if (id == QLatin1String("view.toggle_status_bar"))
    {
        m_settings.status_bar = !m_settings.status_bar;
        apply_settings(m_settings);
        m_settings.save(m_root);
    }
    else if (id == QLatin1String("view.toggle_tool_strips"))
    {
        m_settings.tool_strips = !m_settings.tool_strips;
        apply_settings(m_settings);
        m_settings.save(m_root);
    }
    else if (id == QLatin1String("view.toggle_line_numbers"))
    {
        m_settings.line_numbers = !m_settings.line_numbers;
        apply_settings(m_settings);
        m_settings.save(m_root);
    }
    else if (id == QLatin1String("view.reset_font"))
    {
        m_editors->zoom_all(0);
    }
    else if (id == QLatin1String("navigate.search_everywhere"))
    {
        emit search_requested(0);
    }
    else if (id == QLatin1String("navigate.file"))
    {
        emit search_requested(1);
    }
    else if (id == QLatin1String("navigate.text"))
    {
        emit search_requested(3);
    }
    else if (id == QLatin1String("navigate.recent"))
    {
        QMenu menu(this);
        for (const QString& path : m_editors->recent_files())
        {
            menu.addAction(c_icon_painter::file_icon(QFileInfo(path).fileName()),
                           QFileInfo(path).fileName() + QStringLiteral("   ") +
                               QDir(m_root).relativeFilePath(QFileInfo(path).absolutePath()),
                           this, [this, path]() { open_file(path); });
        }
        if (menu.isEmpty())
        {
            menu.addAction(tr("No recent files"))->setEnabled(false);
        }
        menu.exec(mapToGlobal(QPoint(width() / 2 - 150, 120)));
    }
    else if (id == QLatin1String("build.build"))
    {
        build_target(current_cmake_target(), false);
    }
    else if (id == QLatin1String("build.project") || id == QLatin1String("build.all"))
    {
        build_project();
    }
    else if (id == QLatin1String("build.rebuild_all") || id == QLatin1String("build.rebuild_target") ||
             id == QLatin1String("build.install") || id == QLatin1String("build.clean") ||
             id.startsWith(QLatin1String("cmake.")))
    {
        cmake_action(id);
    }
    else if (id == QLatin1String("run.running_list"))
    {
        show_running_list();
    }
    else if (id == QLatin1String("run.manage_targets"))
    {
        edit_configurations();
    }
    else if (id == QLatin1String("build.rebuild"))
    {
        if (m_cmake->is_cmake_project() && m_settings.build_override.isEmpty())
        {
            save_all();
            m_cmake->rebuild_project();
            return true;
        }
        const e_build_system system = m_runner->build_system();
        QString clean;
        if (system == e_build_system::cmake)
        {
            clean = QStringLiteral("rm -rf build && ");
        }
        else if (system == e_build_system::cargo)
        {
            clean = QStringLiteral("cargo clean && ");
        }
        else if (system == e_build_system::make)
        {
            clean = QStringLiteral("make clean; ");
        }
        else if (system == e_build_system::maven)
        {
            clean = QStringLiteral("mvn -q clean && ");
        }
        else if (system == e_build_system::meson)
        {
            clean = QStringLiteral("rm -rf builddir && ");
        }
        save_all();
        const QString build =
            m_settings.build_override.isEmpty() ? m_runner->build_command() : m_settings.build_override;
        if (!build.isEmpty())
        {
            m_runner->execute(tr("Rebuild"), clean + build);
        }
    }
    else if (id == QLatin1String("run.run"))
    {
        run_selected();
    }
    else if (id == QLatin1String("run.debug"))
    {
        debug_selected();
    }
    else if (id == QLatin1String("run.toggle_bp"))
    {
        m_debug_view->trigger(QStringLiteral("debug.toggle_breakpoint"));
    }
    else if (id == QLatin1String("run.view_breakpoints"))
    {
        m_debug_view->trigger(QStringLiteral("debug.view_breakpoints"));
    }
    else if (id.startsWith(QLatin1String("debug.")))
    {
        m_debug_view->trigger(id);
    }
    else if (id == QLatin1String("run.current_file"))
    {
        if (c_code_editor* editor = m_editors->current_editor())
        {
            run_file(editor->file_path());
        }
    }
    else if (id == QLatin1String("vcs.branches") || id == QLatin1String("vcs.new_branch"))
    {
        if (id == QLatin1String("vcs.new_branch"))
        {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Create New Branch"), tr("New branch name:"),
                                                       QLineEdit::Normal, QString(), &ok);
            if (ok && !name.trimmed().isEmpty())
            {
                m_git->create_branch(name.trimmed().replace(QLatin1Char(' '), QLatin1Char('-')));
            }
        }
        else
        {
            show_vcs_menu(mapToGlobal(QPoint(width() / 2 - 150, 0)));
        }
    }
    else if ((id == QLatin1String("vcs.diff") || id == QLatin1String("editor.git_diff")) && m_editors->current_editor())
    {
        const QString rel = QDir(m_root).relativeFilePath(m_editors->current_editor()->file_path());
        m_git->diff(rel, [this, rel](const QString& diff) { show_diff_dialog(this, rel, diff); });
    }
    else if (id == QLatin1String("vcs.rollback") && m_editors->current_editor())
    {
        const QString rel = QDir(m_root).relativeFilePath(m_editors->current_editor()->file_path());
        if (QMessageBox::question(this, tr("Rollback"), tr("Discard local changes in %1?").arg(rel)) ==
            QMessageBox::Yes)
        {
            m_git->rollback({ rel });
            QTimer::singleShot(400, m_editors, &c_editor_area::reload_from_disk);
        }
    }
    else if (id == QLatin1String("vcs.rollback"))
    {
        activate_tool(e_tool_window::commit);
        m_commit->rollback_checked();
    }
    else if (id == QLatin1String("editor.copy_path") && m_editors->current_editor())
    {
        QApplication::clipboard()->setText(m_editors->current_editor()->file_path());
    }
    else if (id == QLatin1String("editor.open_in_files") && m_editors->current_editor())
    {
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(QFileInfo(m_editors->current_editor()->file_path()).absolutePath()));
    }
    else if (id == QLatin1String("run.stop"))
    {
        c_debug_session* debug = c_debug_service::instance()->current_session();
        if (debug && debug->state() != e_debug_state::terminated && !m_runner->is_running())
        {
            debug->stop();
        }
        else if (c_run_session* session = current_session(); session && session->is_running())
        {
            session->stop();
        }
        else
        {
            m_runner->stop_all();
        }
    }
    else if (id == QLatin1String("run.rerun"))
    {
        save_all();
        if (c_run_session* session = current_session())
        {
            session->start();
        }
        else
        {
            run_selected();
        }
    }
    else if (id == QLatin1String("run.edit_configurations"))
    {
        edit_configurations();
    }
    else if (id == QLatin1String("run.choose"))
    {
        show_run_config_menu(mapToGlobal(QPoint(width() / 2 - 150, 0)));
    }
    else if (id == QLatin1String("vcs.commit"))
    {
        activate_tool(e_tool_window::commit);
    }
    else if (id == QLatin1String("vcs.push"))
    {
        m_git->push();
    }
    else if (id == QLatin1String("vcs.pull"))
    {
        m_git->pull();
    }
    else if (id == QLatin1String("vcs.fetch"))
    {
        m_git->fetch();
    }
    else if (id == QLatin1String("vcs.pull_dialog"))
    {
        m_git_ops->pull();
    }
    else if (id == QLatin1String("vcs.merge"))
    {
        m_git_ops->merge();
    }
    else if (id == QLatin1String("vcs.rebase"))
    {
        m_git_ops->rebase();
    }
    else if (id == QLatin1String("vcs.new_tag"))
    {
        m_git_ops->new_tag();
    }
    else if (id == QLatin1String("vcs.reset_head"))
    {
        m_git_ops->reset_head();
    }
    else if (id == QLatin1String("vcs.stash"))
    {
        m_git_ops->stash();
    }
    else if (id == QLatin1String("vcs.unstash"))
    {
        m_git_ops->unstash();
    }
    else if (id == QLatin1String("vcs.operations_popup"))
    {
        const QRect area = geometry();
        m_git_ops->show_operations_popup(
            mapToGlobal(area.center() - QPoint(120, 150)), [this](const QString& action) { handle_action(action); },
            [this](const QString& action)
            {
                if (action == QLatin1String("vcs.fetch"))
                {
                    return is_enabled(e_menu_state::git_can_fetch);
                }
                if (action == QLatin1String("vcs.new_branch"))
                {
                    return is_enabled(e_menu_state::git_not_fresh);
                }
                if (action == QLatin1String("vcs.rollback"))
                {
                    return is_enabled(e_menu_state::git_tracked_changes);
                }
                if (action == QLatin1String("vcs.resolve_conflicts"))
                {
                    return is_enabled(e_menu_state::git_conflicts);
                }
                if (action == QLatin1String("vcs.rebase"))
                {
                    return is_enabled(e_menu_state::git_can_rebase);
                }
                return is_enabled(e_menu_state::in_repo);
            });
    }
    else if (id == QLatin1String("vcs.resolve_conflicts"))
    {
        activate_tool(e_tool_window::commit);
    }
    else if (id.startsWith(QLatin1String("vcs.state.")))
    {
        static const QHash<QString, QStringList> commands = {
            { QStringLiteral("vcs.state.merge_commit"), { QStringLiteral("commit"), QStringLiteral("--no-edit") } },
            { QStringLiteral("vcs.state.merge_abort"), { QStringLiteral("merge"), QStringLiteral("--abort") } },
            { QStringLiteral("vcs.state.rebase_abort"), { QStringLiteral("rebase"), QStringLiteral("--abort") } },
            { QStringLiteral("vcs.state.rebase_continue"),
              { QStringLiteral("-c"), QStringLiteral("core.editor=true"), QStringLiteral("rebase"),
                QStringLiteral("--continue") } },
            { QStringLiteral("vcs.state.rebase_skip"), { QStringLiteral("rebase"), QStringLiteral("--skip") } },
            { QStringLiteral("vcs.state.cherry_pick_continue"),
              { QStringLiteral("-c"), QStringLiteral("core.editor=true"), QStringLiteral("cherry-pick"),
                QStringLiteral("--continue") } },
            { QStringLiteral("vcs.state.cherry_pick_abort"),
              { QStringLiteral("cherry-pick"), QStringLiteral("--abort") } },
            { QStringLiteral("vcs.state.revert_abort"), { QStringLiteral("revert"), QStringLiteral("--abort") } },
        };
        if (commands.contains(id))
        {
            m_git->run(commands.value(id),
                       [this](int code, const QString& output)
                       {
                           if (code != 0)
                           {
                               emit m_git->notification(output.trimmed(), true);
                           }
                           m_git->refresh();
                       });
        }
    }
    else if (id == QLatin1String("vcs.init"))
    {
        m_git->init();
    }
    else
    {
        return false;
    }
    return true;
}

} // namespace ts_ide
