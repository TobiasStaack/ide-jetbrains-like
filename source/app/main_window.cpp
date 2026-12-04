/**
 * @file app/main_window.cpp
 * @brief Implementation of c_main_window.
 */
#include "app/main_window.h"
#include "app/ide_view.h"
#include "app/projects_panel.h"
#include "app/welcome_panel.h"
#include "cmake/cmake_service.h"
#include "core/icon_painter.h"
#include "core/menu_factory.h"
#include "dialogs/new_project_dialog.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_appearance.h"
#include "views/search_everywhere.h"
#include "widgets/flat_button.h"
#include "widgets/status_bar.h"
#include "widgets/title_bar.h"

#include "vcs/git_service.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QWindow>
#include <functional>

namespace ts_ide
{

/// Width of the invisible resize grip in pixels, measured from the window edge.
static constexpr int k_border = 5;

/// Width of the painted frame border (Window.undecorated.border insets) in pixels.
static constexpr int c_frame_border = 1;

/// Frame border colour, the same for active and inactive windows (Window.undecorated.border).
static constexpr QRgb c_frame_border_color = 0x5A5D63;

c_main_window::c_main_window(QWidget* parent) : QWidget(parent)
{
    setWindowTitle(QStringLiteral("TS IDE"));
    setWindowFlag(Qt::FramelessWindowHint, true);
    setMouseTracking(true);
    setAcceptDrops(true);
    resize(1400, 1000);
    // The project gradient is blended into the frame colour of the theme; rebuild it when the theme changes.
    connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, this,
            [this]()
            {
                m_gradient = QImage();
                m_gradient_center = -1;
            });

    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    m_recent_projects = store.value(QStringLiteral("recent_projects")).toStringList();
    m_recent_projects.erase(std::remove_if(m_recent_projects.begin(), m_recent_projects.end(),
                                           [](const QString& path) { return !QFileInfo(path).isDir(); }),
                            m_recent_projects.end());

    auto* root = new QVBoxLayout(this);
    m_root_layout = root;
    update_frame_margins();
    root->setSpacing(0);

    {
        // The title bar is the reference's main toolbar, which has its own colours in the "Light" theme.
        const c_header_palette_scope header;
        m_title = new c_title_bar(this);
    }
    install_header_palette(m_title);
    root->addWidget(m_title);

    m_status = new c_status_bar(this);
    m_pages = new QStackedWidget(this);
    root->addWidget(m_pages, 1);
    root->addWidget(m_status);

    // --- Welcome page ---
    auto* welcome = new QWidget(m_pages);
    auto* body = new QHBoxLayout(welcome);
    body->setContentsMargins(4, 0, 4, 0);
    body->setSpacing(5);
    auto* left_strip = new QVBoxLayout();
    left_strip->setSpacing(6);
    auto* projects_tool = new c_flat_button(e_icon::folder, {}, e_button_style::selected, welcome);
    projects_tool->setFixedSize(30, 30);
    auto* more_tools = new c_flat_button(e_icon::dots_h, {}, e_button_style::ghost, welcome);
    more_tools->setFixedSize(30, 30);
    auto* terminal_tool = new c_flat_button(e_icon::terminal, {}, e_button_style::ghost, welcome);
    terminal_tool->setFixedSize(30, 30);
    terminal_tool->setToolTip(tr("Terminal"));
    left_strip->addWidget(projects_tool);
    left_strip->addWidget(more_tools);
    left_strip->addStretch(1);
    left_strip->addWidget(terminal_tool);
    left_strip->addSpacing(6);
    body->addLayout(left_strip);

    m_projects = new c_projects_panel(welcome);
    m_projects->setFixedWidth(455);
    m_projects->set_recent_projects(m_recent_projects);
    body->addWidget(m_projects);
    auto* welcome_panel = new c_welcome_panel(welcome);
    body->addWidget(welcome_panel, 1);
    auto* right_strip = new QVBoxLayout();
    auto* bell = new c_flat_button(e_icon::bell, {}, e_button_style::ghost, welcome);
    bell->setFixedSize(30, 30);
    right_strip->addWidget(bell);
    right_strip->addStretch(1);
    body->addLayout(right_strip);
    m_pages->addWidget(welcome);

    // --- IDE page ---
    m_ide = new c_ide_view(m_status, m_pages);
    m_pages->addWidget(m_ide);

    // --- Menus ---
    m_menus = new c_menu_factory(
        [this](const QString& id) { dispatch(id); }, [this](e_menu_state state)
        { return m_pages->currentWidget() == m_ide ? m_ide->is_enabled(state) : state == e_menu_state::always; }, this);
    // Dynamic main menu groups: the reference RunnerActions ("Run '<configuration>'") and $LRU (recent projects).
    m_menus->set_dynamic_provider(
        [this](const QString& id)
        {
            std::vector<menu_entry_t> entries;
            const auto entry =
                [](const QString& action, const QString& text, const QString& shortcut, e_menu_state state, e_icon icon)
            { return menu_entry_t { action, text, shortcut, state, icon, {}, {} }; };
            if (id == QLatin1String("dynamic:recent_projects"))
            {
                for (const QString& path : std::as_const(m_recent_projects))
                {
                    QString name = QFileInfo(path).fileName();
                    name.replace(QLatin1Char('&'), QLatin1String("&&"));
                    entries.push_back(entry(QStringLiteral("file.open_recent:") + path, name, QString(),
                                            e_menu_state::always, e_icon::none));
                }
            }
            else if (id == QLatin1String("dynamic:run_configurations"))
            {
                QString name = m_ide->configurations().selected();
                if (name.isEmpty())
                {
                    name = tr("Current File");
                }
                name.replace(QLatin1Char('&'), QLatin1String("&&"));
                entries.push_back(entry(QStringLiteral("run.run"), tr("&Run '%1'").arg(name),
                                        QStringLiteral("Shift+F10"), e_menu_state::needs_project, e_icon::run));
                entries.push_back(entry(QStringLiteral("run.debug"), tr("&Debug '%1'").arg(name),
                                        QStringLiteral("Shift+F9"), e_menu_state::needs_project, e_icon::debug));
                entries.push_back(entry(QStringLiteral("run.coverage"), tr("Run '%1' with Co&verage").arg(name),
                                        QString(), e_menu_state::needs_project, e_icon::none));
                entries.push_back(entry(QStringLiteral("run.valgrind"), tr("Run '%1' with Valgrind Memcheck").arg(name),
                                        QString(), e_menu_state::never, e_icon::none));
            }
            return entries;
        });
    m_menus->populate_menu_bar(m_title->menu_bar());
    m_menus->bind_shortcuts(this);
    m_ide->set_menu_factory(m_menus);

    m_search = new c_search_everywhere(this);
    connect(m_search, &c_search_everywhere::file_chosen, this,
            [this](const QString& path, int line)
            {
                if (m_pages->currentWidget() != m_ide)
                {
                    show_ide(QString());
                }
                m_ide->open_file(path, line);
            });
    connect(m_search, &c_search_everywhere::action_chosen, this, &c_main_window::dispatch);
    m_search->set_symbol_provider([this](const QString& query, std::function<void(const QJsonArray&)> done)
                                  { m_ide->query_workspace_symbols(query, std::move(done)); });

    // --- Title bar ---
    connect(m_title, &c_title_bar::minimize_requested, this, &QWidget::showMinimized);
    connect(m_title, &c_title_bar::maximize_requested, this,
            [this]() { isMaximized() ? showNormal() : showMaximized(); });
    connect(m_title, &c_title_bar::close_requested, this, &QWidget::close);
    connect(m_title, &c_title_bar::search_requested, this,
            [this]() { dispatch(QStringLiteral("navigate.search_everywhere")); });
    connect(m_title, &c_title_bar::gear_requested, this,
            [this](const QPoint& pos)
            {
                QMenu* menu = m_menus->create_menu(gear_menu(), this);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                menu->popup(pos - QPoint(menu->sizeHint().width() - 36, 0));
            });
    connect(m_title, &c_title_bar::project_menu_requested, this, &c_main_window::show_project_menu);
    connect(m_title, &c_title_bar::vcs_menu_requested, m_ide, &c_ide_view::show_vcs_menu);
    connect(m_title, &c_title_bar::run_config_menu_requested, m_ide, &c_ide_view::show_run_config_menu);
    connect(m_title, &c_title_bar::run_requested, this, [this]() { dispatch(QStringLiteral("run.run")); });
    connect(m_title, &c_title_bar::rerun_requested, this, [this]() { dispatch(QStringLiteral("run.rerun")); });
    connect(m_title, &c_title_bar::debug_requested, this, [this]() { dispatch(QStringLiteral("run.debug")); });
    connect(m_title, &c_title_bar::stop_requested, this, [this]() { dispatch(QStringLiteral("run.stop")); });
    connect(m_title, &c_title_bar::build_requested, this, [this]() { dispatch(QStringLiteral("build.build")); });
    connect(m_title, &c_title_bar::more_requested, m_ide, &c_ide_view::show_run_more_menu);
    connect(m_title, &c_title_bar::profile_menu_requested, m_ide, &c_ide_view::show_profile_menu);

    // --- Workspace ---
    connect(m_ide, &c_ide_view::branch_changed, m_title, &c_title_bar::set_branch);
    connect(m_ide, &c_ide_view::run_configuration_changed, m_title, &c_title_bar::set_run_configuration);
    connect(m_ide, &c_ide_view::settings_page_requested, this, [this](const QString& page) { open_settings(page); });
    connect(m_ide, &c_ide_view::run_configuration_icon_changed, m_title, &c_title_bar::set_run_configuration_icon);
    connect(m_ide, &c_ide_view::run_profile_changed, m_title, &c_title_bar::set_profile);
    connect(m_ide, &c_ide_view::run_build_visible_changed, m_title, &c_title_bar::set_build_visible);
    connect(m_ide, &c_ide_view::running_changed, m_title, &c_title_bar::set_running);
    connect(m_ide, &c_ide_view::search_requested, this,
            [this](int scope)
            {
                m_search->set_root(m_ide->project_root());
                m_search->popup(static_cast<e_search_scope>(scope));
            });
    connect(m_ide, &c_ide_view::unhandled_action, this, &c_main_window::dispatch);
    connect(m_status, &c_status_bar::breadcrumb_clicked, this,
            [this](const QString& path)
            {
                if (QFileInfo(path).isFile())
                {
                    m_ide->open_file(path);
                }
                else
                {
                    m_ide->reveal_in_project(path);
                }
            });
    connect(m_status, &c_status_bar::branch_clicked, this,
            [this]() { m_ide->show_vcs_menu(m_status->mapToGlobal(QPoint(m_status->width() - 300, -10))); });
    connect(m_status, &c_status_bar::caret_clicked, this, [this]() { dispatch(QStringLiteral("navigate.line")); });

    // --- Welcome screen ---
    connect(m_projects, &c_projects_panel::open_requested, this, [this]() { dispatch(QStringLiteral("file.open")); });
    connect(m_projects, &c_projects_panel::new_requested, this,
            [this](const QPoint& pos)
            {
                QMenu* menu = m_menus->create_menu(welcome_new_menu(), this);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                menu->popup(pos);
            });
    connect(m_projects, &c_projects_panel::clone_requested, this, [this]() { dispatch(QStringLiteral("vcs.clone")); });
    connect(m_projects, &c_projects_panel::recent_activated, this, &c_main_window::open_path);
    connect(m_projects, &c_projects_panel::recent_removed, this,
            [this](const QString& path)
            {
                m_recent_projects.removeAll(path);
                QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"))
                    .setValue(QStringLiteral("recent_projects"), m_recent_projects);
                m_projects->set_recent_projects(m_recent_projects);
            });
    connect(welcome_panel, &c_welcome_panel::new_markdown_requested, this,
            [this]() { dispatch(QStringLiteral("file.new_markdown")); });
    connect(welcome_panel, &c_welcome_panel::open_file_requested, this,
            [this]() { dispatch(QStringLiteral("file.open_file")); });
    connect(welcome_panel, &c_welcome_panel::open_terminal_requested, this,
            [this]()
            {
                show_ide(QString());
                m_ide->activate_tool(e_tool_window::terminal);
            });
    connect(terminal_tool, &QAbstractButton::clicked, welcome_panel, &c_welcome_panel::open_terminal_requested);
    connect(welcome_panel, &c_welcome_panel::plugins_requested, this, [this]() { open_settings(tr("Plugins")); });
    connect(welcome_panel, &c_welcome_panel::theme_requested, this,
            [this](const QPoint& pos)
            {
                // The popup opens above the welcome screen's theme button.
                show_theme_switcher(this, pos - QPoint(0, 30 + 26 * static_cast<int>(themes().size())));
            });
    connect(welcome_panel, &c_welcome_panel::keymap_requested, this,
            [this](const QPoint& pos)
            {
                QMenu menu(this);
                QAction* kde = menu.addAction(QStringLiteral("KDE"));
                kde->setCheckable(true);
                kde->setChecked(true);
                menu.addSeparator();
                menu.addAction(tr("Show Keymap..."), this, [this]() { open_settings(tr("Keymap")); });
                menu.exec(pos - QPoint(0, menu.sizeHint().height()));
            });

    qApp->installEventFilter(this);
    show_welcome();
}

void c_main_window::open_path(const QString& path)
{
    const QFileInfo info(path);
    if (info.isDir())
    {
        show_ide(info.absoluteFilePath());
    }
    else if (info.isFile())
    {
        if (m_pages->currentWidget() != m_ide)
        {
            show_ide(QString());
        }
        m_ide->open_file(info.absoluteFilePath());
    }
    else
    {
        QMessageBox::warning(this, tr("Open"), tr("%1 does not exist").arg(path));
    }
}

QStringList c_main_window::dropped_paths(const QDropEvent* event)
{
    QStringList paths;
    if (event->mimeData() == nullptr || !event->mimeData()->hasUrls())
    {
        return paths;
    }
    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile() && QFileInfo::exists(url.toLocalFile()))
        {
            paths.append(QFileInfo(url.toLocalFile()).absoluteFilePath());
        }
    }
    return paths;
}

void c_main_window::dragEnterEvent(QDragEnterEvent* event)
{
    if (dropped_paths(event).isEmpty())
    {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
}

void c_main_window::dragMoveEvent(QDragMoveEvent* event)
{
    if (dropped_paths(event).isEmpty())
    {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
}

void c_main_window::dropEvent(QDropEvent* event)
{
    const QStringList paths = dropped_paths(event);
    if (paths.isEmpty())
    {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    // Like the reference, a dropped folder opens as a project first and dropped files then open in its editor.
    const auto folder = std::find_if(paths.begin(), paths.end(), [](const QString& p) { return QFileInfo(p).isDir(); });
    if (folder != paths.end())
    {
        open_path(*folder);
    }
    for (const QString& path : paths)
    {
        if (QFileInfo(path).isFile())
        {
            open_path(path);
        }
    }
}

void c_main_window::show_ide(const QString& root)
{
    if (m_pages->currentWidget() == m_ide && !m_ide->close_all_editors())
    {
        return;
    }
    m_pages->setCurrentWidget(m_ide);
    m_ide->open_project(root);
    m_search->set_root(root);
    m_title->set_project(root.isEmpty() ? tr("Light Edit") : QFileInfo(root).fileName());
    // The reference's frame title is "<project> – <file>" without the product name; ide_view adds the file part.
    setWindowTitle(root.isEmpty() ? QStringLiteral("TS IDE") : QFileInfo(root).fileName());
    if (!root.isEmpty())
    {
        remember_project(root);
    }
}

void c_main_window::show_welcome()
{
    if (m_pages->currentWidget() == m_ide && !m_ide->close_all_editors())
    {
        return;
    }
    m_pages->setCurrentIndex(0);
    m_title->set_project(QString());
    m_status->set_location(QString(), QString());
    m_status->set_file_info_visible(false);
    m_status->set_branch(QString());
    m_status->show_message(QString());
    m_status->setVisible(true);
    m_projects->set_recent_projects(m_recent_projects);
    setWindowTitle(QStringLiteral("Welcome to TS IDE")); // The reference's welcome frame title.
}

void c_main_window::remember_project(const QString& root)
{
    m_recent_projects.removeAll(root);
    m_recent_projects.prepend(root);
    while (m_recent_projects.size() > 20)
    {
        m_recent_projects.removeLast();
    }
    QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"))
        .setValue(QStringLiteral("recent_projects"), m_recent_projects);
    m_projects->set_recent_projects(m_recent_projects);
}

void c_main_window::open_settings(const QString& page)
{
    c_settings_dialog dialog(m_ide->settings(), m_ide->project_root(), this);
    if (!page.isEmpty())
    {
        dialog.select_page(page);
    }
    connect(&dialog, &c_settings_dialog::applied, this,
            [this](const ide_settings_t& settings)
            {
                settings.save(m_ide->project_root());
                m_ide->apply_settings(settings);
            });
    connect(&dialog, &c_settings_dialog::cmake_settings_changed, m_ide->cmake(), &c_cmake_service::reload_settings);
    dialog.exec();
}

void c_main_window::create_new_file(const QString& suffix)
{
    const QString start = m_ide->project_root().isEmpty() ? QDir::homePath() : m_ide->project_root();
    const QString path =
        QFileDialog::getSaveFileName(this, tr("New File"), QDir(start).filePath(QStringLiteral("untitled.") + suffix));
    if (path.isEmpty())
    {
        return;
    }
    QSaveFile file(path);
    if (!QFileInfo::exists(path) && file.open(QIODevice::WriteOnly))
    {
        file.commit();
    }
    open_path(path);
}

namespace
{

/**
 * @brief Initials of a project name as IntelliJ shows them in the project avatar ("rr_internal" -> "RI").
 */
QString project_initials(const QString& name)
{
    const QStringList parts = name.split(QRegularExpression(QStringLiteral("[-_ .]")), Qt::SkipEmptyParts);
    const QString initials = parts.size() >= 2 ? QString(parts[0].at(0)) + parts[1].at(0) : name.left(2);
    return initials.toUpper();
}

/**
 * @brief Avatar colour derived from the project path (stable per project, like IntelliJ's palette).
 */
QColor project_color(const QString& path)
{
    static const QColor colors[] = { QColor(0xc9, 0x8a, 0x1b), QColor(0x5d, 0x9b, 0x47), QColor(0x3d, 0x8e, 0xb9),
                                     QColor(0x95, 0x5a, 0xe0), QColor(0xd2, 0x5c, 0x8b), QColor(0x2f, 0x9c, 0x8f),
                                     QColor(0xc7, 0x5a, 0x3c), QColor(0x6b, 0x77, 0xd1) };
    return colors[qHash(path) % (sizeof(colors) / sizeof(colors[0]))];
}

/**
 * @brief Calls a function when the watched widget is clicked with the left mouse button.
 */
class c_click_filter : public QObject
{
public:
    c_click_filter(QObject* parent, std::function<void()> on_click) : QObject(parent), m_on_click(std::move(on_click))
    {
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
        {
            m_on_click();
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_on_click; ///< Click handler.
};

/**
 * @brief Menu row of the project widget popup: avatar, bold name, grey path and an optional branch line.
 */
class c_project_row : public QWidget
{
public:
    c_project_row(const QString& path, const QString& branch, bool current, QWidget* parent)
        : QWidget(parent), m_path(path), m_branch(branch), m_current(current)
    {
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover);
        setFixedHeight(branch.isEmpty() ? 40 : 54);
        setMinimumWidth(340);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        const palette_t& p = get_palette();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (underMouse())
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(p.selection);
            painter.drawRoundedRect(QRectF(rect()).adjusted(4, 1, -4, -1), 4, 4);
        }
        const QRectF avatar(14, (height() - 26) / 2.0, 26, 26);
        painter.setPen(Qt::NoPen);
        painter.setBrush(project_color(m_path));
        painter.drawRoundedRect(avatar, 5, 5);
        QFont font = ui_font();
        font.setPixelSize(11);
        painter.setFont(font);
        painter.setPen(QColor(0xff, 0xff, 0xff, 235));
        painter.drawText(avatar, Qt::AlignCenter, project_initials(QFileInfo(m_path).fileName()));
        const int x = 50;
        int y = (height() - (m_branch.isEmpty() ? 32 : 46)) / 2;
        font.setPixelSize(13);
        font.setBold(m_current);
        painter.setFont(font);
        painter.setPen(p.text);
        painter.drawText(QRect(x, y, width() - x - 10, 16), Qt::AlignLeft | Qt::AlignVCenter,
                         QFileInfo(m_path).fileName());
        font.setBold(false);
        font.setPixelSize(12);
        painter.setFont(font);
        painter.setPen(p.text_muted);
        const QString shown =
            QFontMetrics(font).elidedText(QDir::toNativeSeparators(m_path), Qt::ElideMiddle, width() - x - 10);
        painter.drawText(QRect(x, y + 16, width() - x - 10, 16), Qt::AlignLeft | Qt::AlignVCenter, shown);
        if (!m_branch.isEmpty())
        {
            c_icon_painter::draw(painter, QRectF(x, y + 33, 12, 12), e_icon::branch, p.text_muted);
            painter.drawText(QRect(x + 16, y + 31, width() - x - 26, 16), Qt::AlignLeft | Qt::AlignVCenter, m_branch);
        }
    }

    void enterEvent(QEnterEvent* /*event*/) override { update(); }
    void leaveEvent(QEvent* /*event*/) override { update(); }

private:
    QString m_path;   ///< Project directory.
    QString m_branch; ///< Current git branch (empty = none / unknown).
    bool m_current;   ///< The open project.
};

} // namespace

void c_main_window::show_project_menu(const QPoint& global_pos)
{
    // Same structure as IntelliJ/the reference project widget popup.
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(c_icon_painter::make_icon(e_icon::plus), tr("New Project..."), this,
                    [this]() { dispatch(QStringLiteral("file.new_project")); });
    menu->addAction(c_icon_painter::make_icon(e_icon::folder), tr("Open..."), this,
                    [this]() { dispatch(QStringLiteral("file.open")); });
    menu->addAction(c_icon_painter::make_icon(e_icon::branch), tr("Clone Repository..."), this,
                    [this]() { dispatch(QStringLiteral("vcs.clone")); });
    auto add_row = [this, menu](const QString& path, const QString& branch, bool current)
    {
        auto* action = new QWidgetAction(menu);
        auto* row = new c_project_row(path, branch, current, menu);
        action->setDefaultWidget(row);
        menu->addAction(action);
        // Clicking a row opens the project (the rows are plain widgets inside the menu).
        row->setCursor(Qt::PointingHandCursor);
        row->installEventFilter(new c_click_filter(row,
                                                   [this, menu, path, current]()
                                                   {
                                                       menu->close();
                                                       if (!current)
                                                       {
                                                           open_path(path);
                                                       }
                                                   }));
    };
    if (!m_ide->project_root().isEmpty())
    {
        menu->addSection(tr("Open Projects"));
        add_row(m_ide->project_root(), m_ide->git() ? m_ide->git()->current_branch() : QString(), true);
    }
    QStringList recent;
    for (const QString& path : m_recent_projects)
    {
        if (path != m_ide->project_root() && QFileInfo(path).isDir())
        {
            recent << path;
        }
    }
    if (!recent.isEmpty())
    {
        menu->addSection(tr("Recent Projects"));
        for (const QString& path : recent)
        {
            add_row(path, QString(), false);
        }
    }
    menu->popup(global_pos);
}

void c_main_window::dispatch(const QString& id)
{
    if (id.isEmpty())
    {
        return;
    }

    if (id == QLatin1String("file.open"))
    {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Open File or Project"),
                                                              m_ide->project_root().isEmpty() ? QDir::homePath()
                                                                                              : m_ide->project_root());
        if (!dir.isEmpty())
        {
            open_path(dir);
        }
    }
    else if (id == QLatin1String("file.open_file"))
    {
        const QString file = QFileDialog::getOpenFileName(
            this, tr("Open File"), m_ide->project_root().isEmpty() ? QDir::homePath() : m_ide->project_root());
        if (!file.isEmpty())
        {
            open_path(file);
        }
    }
    else if (id.startsWith(QLatin1String("file.open_recent:")))
    {
        open_path(id.mid(int(sizeof("file.open_recent:")) - 1));
    }
    else if (id == QLatin1String("file.new_project"))
    {
        c_new_project_dialog dialog(this);
        if (dialog.exec() == QDialog::Accepted)
        {
            open_path(dialog.project_path());
        }
    }
    else if (id == QLatin1String("vcs.clone"))
    {
        c_clone_dialog dialog(this);
        if (dialog.exec() == QDialog::Accepted)
        {
            open_path(dialog.cloned_path());
        }
    }
    else if (id == QLatin1String("file.new_file"))
    {
        if (m_pages->currentWidget() == m_ide && !m_ide->project_root().isEmpty())
        {
            m_ide->handle_action(QStringLiteral("tree.new_file"));
        }
        else
        {
            create_new_file(QStringLiteral("txt"));
        }
    }
    else if (id == QLatin1String("file.new_markdown"))
    {
        create_new_file(QStringLiteral("md"));
    }
    else if (id == QLatin1String("file.settings"))
    {
        open_settings();
    }
    else if (id == QLatin1String("view.quick_switch_scheme"))
    {
        // The reference centres the Quick Switch popup on the frame.
        show_theme_switcher(this, mapToGlobal(rect().center() - QPoint(100, 120)));
    }
    else if (id == QLatin1String("file.plugins"))
    {
        open_settings(tr("Plugins"));
    }
    else if (id == QLatin1String("file.toolchains"))
    {
        open_settings(tr("Languages & Frameworks"));
    }
    else if (id == QLatin1String("help.keymap"))
    {
        open_settings(tr("Keymap"));
    }
    else if (id == QLatin1String("settings.external_tools"))
    {
        open_settings(tr("External Tools"));
    }
    else if (id == QLatin1String("file.recent_projects") || id == QLatin1String("file.close_project"))
    {
        show_welcome();
    }
    else if (id == QLatin1String("file.exit"))
    {
        close();
    }
    else if (id == QLatin1String("help.about"))
    {
        QMessageBox::about(this, tr("About TS IDE"),
                           tr("<b>TS IDE</b><br>An IntelliJ-style IDE written in C++17 / Qt %1.<br><br>"
                              "Build &amp; run: C, C++, Java, Kotlin, Python, JavaScript, TypeScript, Go, Rust, C#, "
                              "Shell, Ruby, PHP, Lua.<br>Version control: Git.")
                               .arg(QString::fromLatin1(qVersion())));
    }
    else if (id == QLatin1String("help.help"))
    {
        dispatch(QStringLiteral("help.keymap"));
    }
    else if (id == QLatin1String("navigate.search_everywhere") || id == QLatin1String("navigate.file") ||
             id == QLatin1String("navigate.text"))
    {
        m_search->set_root(m_pages->currentWidget() == m_ide ? m_ide->project_root() : QString());
        const e_search_scope scope = id == QLatin1String("navigate.file")   ? e_search_scope::files
                                     : id == QLatin1String("navigate.text") ? e_search_scope::text
                                                                            : e_search_scope::all;
        m_search->popup(scope);
    }
    else if (id == QLatin1String("view.terminal") && m_pages->currentWidget() != m_ide)
    {
        show_ide(QString());
        m_ide->activate_tool(e_tool_window::terminal);
    }
    else if (m_pages->currentWidget() == m_ide)
    {
        if (!m_ide->handle_action(id))
        {
            m_status->show_message(tr("Action not available: %1").arg(id));
        }
    }
}

QImage c_main_window::gradient_texture(int center, int right, int height) const
{
    // RecentProject.Color2.MainToolbarGradientStart (the orange project badge), blended into the frame background
    // at 85 % like the reference.
    // Without islands the gradient only covers the main toolbar.
    const QColor main = get_palette().islands ? get_palette().window_bg : get_palette().header_bg;
    const QColor project(0x5e, 0x47, 0x24);
    const auto blend = [](const QColor& a, const QColor& b, double t)
    {
        return QColor(qRound(a.red() + (b.red() - a.red()) * t), qRound(a.green() + (b.green() - a.green()) * t),
                      qRound(a.blue() + (b.blue() - a.blue()) * t));
    };
    const QColor center_color = blend(main, project, 0.85);
    const int width = center + right;
    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y)
    {
        const double fade = (y + 0.5) / height;
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < width; ++x)
        {
            const double px = x + 0.5;
            const QColor horizontal = px < center ? blend(main, center_color, px / center)
                                                  : blend(center_color, main, qMin(1.0, (px - center) / right));
            line[x] = blend(horizontal, main, fade).rgb();
        }
    }
    return image;
}

void c_main_window::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    const palette_t& pal = get_palette();
    painter.fillRect(rect(), pal.window_bg);
    const QRect header = m_title ? m_title->geometry() : QRect();
    painter.fillRect(header, pal.header_bg);
    if (!pal.islands)
    {
        // Without islands a divider line separates the main toolbar from the tool windows.
        painter.fillRect(QRect(header.left(), header.bottom(), header.width(), 1), pal.divider);
    }
    // The reference paints the project gradient behind every frame component (toolbar, stripes, status bar and the
    // gaps between the islands), 600 x 300 px in Islands, centred on the project widget.
    const int badge = m_title ? m_title->gradient_center_x() : -1;
    if (badge < 0 || m_pages->currentWidget() != m_ide)
    {
        paint_frame_border(painter);
        return;
    }
    const int center = m_title->mapTo(this, QPoint(badge, 0)).x();
    if (m_gradient.isNull() || m_gradient_center != center)
    {
        m_gradient = gradient_texture(center, 600, 300);
        m_gradient_center = center;
    }
    // An inactive frame shows the gradient at Island.inactiveAlpha over the plain background.
    painter.setOpacity(isActiveWindow() ? 1.0 : 0.5);
    if (!pal.islands)
    {
        painter.setClipRect(header.adjusted(0, 0, 0, -1));
    }
    painter.drawImage(0, 0, m_gradient);
    painter.setClipping(false);
    paint_frame_border(painter);
}

void c_main_window::paint_frame_border(QPainter& painter) const
{
    if (!has_frame_border())
    {
        return;
    }
    painter.setOpacity(1.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(c_frame_border_color));
    const QRect r = rect();
    painter.drawRect(0, 0, r.width(), c_frame_border);
    painter.drawRect(0, r.height() - c_frame_border, r.width(), c_frame_border);
    painter.drawRect(0, 0, c_frame_border, r.height());
    painter.drawRect(r.width() - c_frame_border, 0, c_frame_border, r.height());
}

bool c_main_window::has_frame_border() const
{
    // The reference drops the undecorated border while the frame is maximized or in full screen.
    return !(windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen));
}

void c_main_window::update_frame_margins()
{
    const int margin = has_frame_border() ? c_frame_border : 0;
    m_root_layout->setContentsMargins(margin, margin, margin, margin);
}

void c_main_window::closeEvent(QCloseEvent* event)
{
    // Settings › System Settings › Confirm before exiting the IDE.
    if (ide_option(QStringLiteral("system/confirm_exit"), true).toBool())
    {
        QMessageBox box(QMessageBox::Question, tr("Confirm Exit"), tr("Are you sure you want to exit TS IDE?"),
                        QMessageBox::NoButton, this);
        QPushButton* exit_button = box.addButton(tr("Exit"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        auto* dont_ask = new QCheckBox(tr("Don't ask again"), &box);
        box.setCheckBox(dont_ask);
        box.setDefaultButton(exit_button);
        box.exec();
        if (box.clickedButton() != exit_button)
        {
            event->ignore();
            return;
        }
        if (dont_ask->isChecked())
        {
            QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"))
                .setValue(QStringLiteral("system/confirm_exit"), false);
        }
    }
    if (m_pages->currentWidget() == m_ide && !m_ide->close_all_editors())
    {
        event->ignore();
        return;
    }
    event->accept();
}

void c_main_window::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::WindowStateChange)
    {
        update_frame_margins();
        update();
    }
    if (event->type() == QEvent::ActivationChange)
    {
        update(); // The project gradient is dimmed while the window is inactive.
    }
    if (event->type() == QEvent::ActivationChange && !isActiveWindow() && m_pages->currentWidget() == m_ide &&
        m_ide->settings().autosave && !QApplication::activeModalWidget() && !QApplication::activePopupWidget())
    {
        m_ide->save_all();
    }
    QWidget::changeEvent(event);
}

Qt::Edges c_main_window::edges_at(const QPoint& pos) const
{
    Qt::Edges edges;
    if (isMaximized())
    {
        return edges;
    }
    if (pos.x() <= k_border)
    {
        edges |= Qt::LeftEdge;
    }
    if (pos.x() >= width() - k_border)
    {
        edges |= Qt::RightEdge;
    }
    if (pos.y() <= k_border)
    {
        edges |= Qt::TopEdge;
    }
    if (pos.y() >= height() - k_border)
    {
        edges |= Qt::BottomEdge;
    }
    return edges;
}

void c_main_window::mousePressEvent(QMouseEvent* event)
{
    const Qt::Edges edges = edges_at(event->position().toPoint());
    if (event->button() == Qt::LeftButton && edges && windowHandle())
    {
        windowHandle()->startSystemResize(edges);
        return;
    }
    QWidget::mousePressEvent(event);
}

void c_main_window::mouseMoveEvent(QMouseEvent* event)
{
    const Qt::Edges edges = edges_at(event->position().toPoint());
    if ((edges & Qt::LeftEdge && edges & Qt::TopEdge) || (edges & Qt::RightEdge && edges & Qt::BottomEdge))
    {
        setCursor(Qt::SizeFDiagCursor);
    }
    else if ((edges & Qt::RightEdge && edges & Qt::TopEdge) || (edges & Qt::LeftEdge && edges & Qt::BottomEdge))
    {
        setCursor(Qt::SizeBDiagCursor);
    }
    else if (edges & (Qt::LeftEdge | Qt::RightEdge))
    {
        setCursor(Qt::SizeHorCursor);
    }
    else if (edges & (Qt::TopEdge | Qt::BottomEdge))
    {
        setCursor(Qt::SizeVerCursor);
    }
    else
    {
        unsetCursor();
    }
    QWidget::mouseMoveEvent(event);
}

bool c_main_window::eventFilter(QObject* watched, QEvent* event)
{
    // Double Shift: two Shift presses within 400 ms with no other key in between.
    if (event->type() == QEvent::KeyPress)
    {
        auto* key = static_cast<QKeyEvent*>(event);
        // The same key event is delivered to several widgets while it propagates; count it once.
        static quint64 last_timestamp = 0;
        if (key->isAutoRepeat() || key->timestamp() == last_timestamp)
        {
            return false;
        }
        last_timestamp = key->timestamp();
        if (key->key() == Qt::Key_Shift && isActiveWindow())
        {
            if (m_shift_clean && m_shift_timer.isValid() && m_shift_timer.elapsed() < 400)
            {
                m_shift_clean = false;
                dispatch(QStringLiteral("navigate.search_everywhere"));
                return false;
            }
            m_shift_clean = true;
            m_shift_timer.restart();
        }
        else
        {
            m_shift_clean = false;
        }
    }
    else if (event->type() == QEvent::MouseButtonPress)
    {
        m_shift_clean = false;
        // The resize grip extends over the children along the edges, as the frame border is only 1 px wide.
        auto* mouse = static_cast<QMouseEvent*>(event);
        auto* widget = qobject_cast<QWidget*>(watched);
        if (mouse->button() == Qt::LeftButton && widget && widget != this && widget->window() == this && windowHandle())
        {
            const Qt::Edges edges = edges_at(mapFromGlobal(mouse->globalPosition().toPoint()));
            if (edges)
            {
                windowHandle()->startSystemResize(edges);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace ts_ide
