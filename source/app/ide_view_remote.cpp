/**
 * @file app/ide_view_remote.cpp
 * @brief c_ide_view: Pull Requests, Merge Requests, File Transfer and Remote Host tool windows and the
 *        Tools › Deployment actions.
 */
#include "app/ide_view.h"
#include "app/tool_window_layout.h"
#include "core/icon_painter.h"
#include "deployment/deployment_views.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "vcs/review_view.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QDesktopServices>
#include <QMenu>
#include <QUrl>

namespace ts_ide
{

void c_ide_view::build_remote_tools()
{
    // --- Pull Requests / Merge Requests: the reference GHPRToolWindowFactory and GitLabToolWindowFactory ---
    auto make_review = [this](e_review_host host, c_tool_window** window, c_review_view** view)
    {
        const bool github = host == e_review_host::github;
        *window = new c_tool_window(github ? tr("Pull Requests") : tr("Merge Requests"), false, this);
        *view = new c_review_view(host, *window);
        (*window)->set_content(*view);
        (*window)->add_header_widget((*view)->tab_bar());
        c_review_view* v = *view;
        // Title actions: "Create Pull Request…" / "Create Merge Request…" and the list refresh.
        c_flat_button* create =
            (*window)->add_action(e_icon::plus, github ? tr("Create Pull Request…") : tr("Create Merge Request…"));
        connect(create, &QAbstractButton::clicked, v,
                [v, github]()
                {
                    // Opens the web compare page; nothing is created until the user submits it there.
                    c_review_service* s = v->service();
                    if (s->repository().isEmpty())
                    {
                        return;
                    }
                    const QString base = QStringLiteral("https://%1/%2").arg(s->remote_host(), s->repository());
                    QDesktopServices::openUrl(QUrl(github ? base + QStringLiteral("/compare")
                                                          : base + QStringLiteral("/-/merge_requests/new")));
                });
        c_flat_button* refresh = (*window)->add_action(e_icon::refresh, github ? tr("Refresh") : tr("Refresh List"));
        connect(refresh, &QAbstractButton::clicked, v, &c_review_view::refresh);
        connect(*window, &c_tool_window::options_requested, v,
                [v, github](const QPoint& pos)
                {
                    QMenu menu(v);
                    QAction* remote = menu.addAction(github ? tr("Switch Remote") : tr("Switch Project"));
                    remote->setEnabled(false);
                    if (!v->service()->repository().isEmpty())
                    {
                        menu.addSection(v->service()->remote_host() + QLatin1Char('/') + v->service()->repository());
                    }
                    menu.exec(pos);
                });
        connect(v, &c_review_view::terminal_requested, this,
                [this](const QStringList& command, const QString& title)
                {
                    add_terminal(m_root, command, title);
                    activate_tool(e_tool_window::terminal);
                });
        connect(v, &c_review_view::notify, this, [this](const QString& text, bool error) { notify(text, error); });
    };
    make_review(e_review_host::github, &m_pull_requests_window, &m_pull_requests);
    make_review(e_review_host::gitlab, &m_merge_requests_window, &m_merge_requests);

    // --- File Transfer: the reference FileTransferToolWindow console ---
    m_file_transfer_window = new c_tool_window(tr("File Transfer"), false, this);
    auto* transfer = new c_file_transfer_view(m_file_transfer_window);
    m_file_transfer_window->set_content(transfer);
    connect(m_file_transfer_window, &c_tool_window::options_requested, transfer,
            [transfer](const QPoint& pos)
            {
                QMenu menu(transfer);
                menu.addAction(c_icon_painter::make_icon(e_icon::remove), QObject::tr("Clear All"), transfer,
                               &c_file_transfer_view::clear);
                menu.exec(pos);
            });

    // --- Remote Host: the reference WebServerToolWindowPanel ---
    m_remote_host_window = new c_tool_window(tr("Remote Host"), false, this);
    m_remote_host = new c_remote_host_view(m_remote_host_window);
    m_remote_host_window->set_content(m_remote_host);
    c_flat_button* refresh = m_remote_host_window->add_action(e_icon::refresh, tr("Refresh"));
    connect(refresh, &QAbstractButton::clicked, m_remote_host, &c_remote_host_view::refresh);
    c_flat_button* locate = m_remote_host_window->add_action(e_icon::locate, tr("Select Opened File in Remote Host"));
    connect(locate, &QAbstractButton::clicked, this,
            [this]()
            {
                if (c_code_editor* editor = m_editors->current_editor())
                {
                    m_remote_host->select_local(editor->file_path());
                }
            });
    c_flat_button* collapse = m_remote_host_window->add_action(e_icon::collapse_all, tr("Collapse All"), tr("Ctrl+-"));
    connect(collapse, &QAbstractButton::clicked, m_remote_host, &c_remote_host_view::collapse_all);
    connect(m_remote_host_window, &c_tool_window::options_requested, m_remote_host,
            &c_remote_host_view::show_view_options);
    connect(m_remote_host, &c_remote_host_view::open_local, this, [this](const QString& path) { open_file(path); });

    // Automatic Upload and "Edit Remote File" upload on save.
    connect(m_editors, &c_editor_area::file_saved, c_deployment_service::instance(), &c_deployment_service::file_saved);

    // Transfer results show up in the File Transfer tool window, like the reference.
    connect(c_deployment_service::instance(), &c_deployment_service::log_added, this,
            [this](const transfer_log_t& entry)
            {
                if (entry.kind == 2)
                {
                    notify(entry.text, true);
                }
            });
}

bool c_ide_view::handle_remote_action(const QString& id)
{
    if (id == QLatin1String("remote.set_project"))
    {
        m_pull_requests->set_project(m_root);
        m_merge_requests->set_project(m_root);
        // The reference factories register the tool windows only for projects with a matching remote.
        m_layout->set_available(static_cast<int>(e_tool_window::pull_requests),
                                !m_pull_requests->service()->repository().isEmpty());
        m_layout->set_available(static_cast<int>(e_tool_window::merge_requests),
                                !m_merge_requests->service()->repository().isEmpty());
        c_deployment_service::instance()->set_project(m_root);
        return true;
    }
    if (id == QLatin1String("remote.refresh_reviews"))
    {
        m_pull_requests->refresh();
        m_merge_requests->refresh();
        return true;
    }
    if (id == QLatin1String("view.pull_requests"))
    {
        activate_tool(e_tool_window::pull_requests, true);
        return true;
    }
    if (id == QLatin1String("view.merge_requests"))
    {
        activate_tool(e_tool_window::merge_requests, true);
        return true;
    }
    if (id == QLatin1String("view.file_transfer"))
    {
        activate_tool(e_tool_window::file_transfer, true);
        return true;
    }
    if (id == QLatin1String("view.remote_host") || id == QLatin1String("deploy.browse"))
    {
        activate_tool(e_tool_window::remote_host, id == QLatin1String("view.remote_host"));
        return true;
    }
    if (id == QLatin1String("deploy.configuration"))
    {
        emit settings_page_requested(tr("Build, Execution, Deployment") + QStringLiteral("|") + tr("Deployment"));
        return true;
    }
    if (id == QLatin1String("deploy.options"))
    {
        emit settings_page_requested(tr("Build, Execution, Deployment") + QStringLiteral("|") + tr("Deployment") +
                                     QStringLiteral("|") + tr("Options"));
        return true;
    }
    if (!id.startsWith(QLatin1String("deploy.")))
    {
        return false;
    }
    c_code_editor* editor = m_editors->current_editor();
    const QString path = editor && !editor->file_path().isEmpty() ? editor->file_path() : m_root;
    const bool handled = run_deployment_action(this, id, path);
    if (handled)
    {
        // Show the transfer log like the reference does for every deployment operation.
        activate_tool(e_tool_window::file_transfer);
    }
    return handled;
}

} // namespace ts_ide
