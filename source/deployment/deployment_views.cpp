/**
 * @file deployment/deployment_views.cpp
 * @brief Implementation of the Remote Host and File Transfer views, the Deployment page and the deployment actions.
 */
#include "deployment/deployment_views.h"
#include "cmake/cmake_settings_pages.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "dialogs/settings_dialog.h"
#include "vcs/commit_view.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextBlock>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_path_role = Qt::UserRole;       ///< Absolute remote path of a node.
constexpr int k_dir_role = Qt::UserRole + 1;    ///< True for folders.
constexpr int k_loaded_role = Qt::UserRole + 2; ///< True once the children were loaded.

/**
 * @brief Tree with the platform "Nothing to show" StatusText while empty.
 */
class c_empty_tree : public QTreeWidget
{
public:
    using QTreeWidget::QTreeWidget;

    QString empty_text = QObject::tr("Nothing to show"); ///< Text painted while empty.

protected:
    /**
     * @brief Paints the tree and the empty text.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        QTreeWidget::paintEvent(event);
        if (topLevelItemCount() > 0 || empty_text.isEmpty())
        {
            return;
        }
        QPainter painter(viewport());
        painter.setPen(get_palette().text_muted);
        painter.drawText(viewport()->rect().adjusted(8, 0, -8, 0), Qt::AlignCenter | Qt::TextWordWrap, empty_text);
    }
};

/**
 * @brief Formats a byte size like the reference ("1.2 kB").
 * @param size Bytes.
 * @return Text.
 */
QString format_size(qint64 size)
{
    if (size < 1024)
    {
        return QStringLiteral("%1 B").arg(size);
    }
    if (size < 1024 * 1024)
    {
        return QStringLiteral("%1 kB").arg(size / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 MB").arg(size / (1024.0 * 1024.0), 0, 'f', 1);
}

/**
 * @brief Maps a remote path back to its local counterpart.
 * @param s      Server.
 * @param remote Absolute remote path.
 * @return Local path or empty when outside the mapping.
 */
QString local_path_of(const deploy_server_t& s, const QString& remote)
{
    const QString root = c_deployment_service::instance()->project();
    const QString local_base = s.local_path.isEmpty() ? root : s.local_path;
    QString base =
        QDir::cleanPath((s.root.isEmpty() ? QStringLiteral("/") : s.root) + QLatin1Char('/') + s.deployment_path);
    const QString clean = QDir::cleanPath(remote);
    if (local_base.isEmpty() || !(clean == base || clean.startsWith(base == QLatin1String("/") ? base : base + '/')))
    {
        return {};
    }
    return QDir::cleanPath(local_base + QLatin1Char('/') + clean.mid(base.size()));
}

/**
 * @brief Lets the user pick a server ("Choose Server to Upload To" popup).
 * @param parent Parent widget.
 * @param title  Popup title.
 * @return Server name, or empty if cancelled / none configured.
 */
QString choose_server(QWidget* parent, const QString& title)
{
    const auto& servers = c_deployment_service::instance()->servers();
    if (servers.empty())
    {
        c_deployment_service::instance()->add_log(QObject::tr("No deployment servers configured"), 2);
        return {};
    }
    QMenu menu(parent);
    menu.addSection(title);
    for (const deploy_server_t& s : servers)
    {
        QAction* a = menu.addAction(s.name);
        a->setData(s.name);
    }
    QAction* chosen = menu.exec(QCursor::pos());
    return chosen ? chosen->data().toString() : QString();
}

/**
 * @brief Runs "Sync with Deployed": compares and offers to upload the differences.
 * @param parent Parent widget.
 * @param s      Server.
 * @param path   Local path.
 */
void sync_with(QWidget* parent, const deploy_server_t& s, const QString& path)
{
    c_deployment_service* service = c_deployment_service::instance();
    QPointer<QWidget> guard(parent);
    service->add_log(QObject::tr("Sync with deployed…") + QLatin1Char(' ') + s.name);
    service->compare(
        s, path,
        [guard, s, path, service](const QStringList& lines, const QString& error)
        {
            if (!error.isEmpty())
            {
                service->add_log(QObject::tr("%1 failed. %2").arg(QObject::tr("Sync with deployed…"), error), 2);
                return;
            }
            if (lines.isEmpty())
            {
                service->add_log(QObject::tr("Sync with %1: no differences").arg(s.name), 1);
                return;
            }
            QDialog dialog(guard);
            dialog.setWindowTitle(QObject::tr("Sync with Deployed to %1").arg(s.name));
            dialog.resize(640, 420);
            auto* layout = new QVBoxLayout(&dialog);
            auto* tree = new QTreeWidget(&dialog);
            tree->setHeaderLabels({ QObject::tr("Local"), QObject::tr("Action"), QObject::tr("Deployed") });
            tree->setRootIsDecorated(false);
            for (const QString& line : lines)
            {
                const bool deleting = line.startsWith(QLatin1String("*deleting"));
                const QString file = line.section(QLatin1Char(' '), 1).trimmed();
                const bool created = line.contains(QLatin1String("+++++"));
                auto* row = new QTreeWidgetItem(tree, { deleting ? QString() : file,
                                                        deleting ? QStringLiteral("✕") : QStringLiteral("→"),
                                                        deleting || !created ? file : QString() });
                row->setToolTip(1, deleting  ? QObject::tr("Only on the server")
                                   : created ? QObject::tr("Only local")
                                             : QObject::tr("Different"));
                set_themed_foreground(row, 0,
                                      deleting  ? &palette_t::vcs_deleted
                                      : created ? &palette_t::vcs_added
                                                : &palette_t::vcs_modified);
            }
            tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
            tree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
            layout->addWidget(tree);
            auto* buttons = new QDialogButtonBox(&dialog);
            QPushButton* sync = buttons->addButton(QObject::tr("Synchronize All"), QDialogButtonBox::AcceptRole);
            sync->setDefault(true);
            buttons->addButton(QDialogButtonBox::Cancel);
            QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            layout->addWidget(buttons);
            if (dialog.exec() == QDialog::Accepted)
            {
                service->upload(s, { path });
            }
        });
}

/**
 * @brief "Compare Local File with Deployed Version": shows the deployed → local diff.
 * @param parent Parent widget.
 * @param s      Server.
 * @param local  Local file.
 */
void compare_with_deployed(QWidget* parent, const deploy_server_t& s, const QString& local)
{
    QPointer<QWidget> guard(parent);
    c_deployment_service::instance()->compare_file(
        s, local,
        [guard, local, s](const QString& diff, const QString& error)
        {
            if (!error.isEmpty())
            {
                c_deployment_service::instance()->add_log(error, 2);
                return;
            }
            if (diff.trimmed().isEmpty())
            {
                c_deployment_service::instance()->add_log(
                    QObject::tr("Contents of '%1' and its deployed version on %2 are identical")
                        .arg(QFileInfo(local).fileName(), s.name),
                    1);
                return;
            }
            if (guard)
            {
                show_diff_dialog(guard, QFileInfo(local).fileName() + QStringLiteral(" (") + s.name + QLatin1Char(')'),
                                 diff);
            }
        });
}

} // namespace

// -------------------------------------------------------------------------------------------------------------
// Remote Host
// -------------------------------------------------------------------------------------------------------------

c_remote_host_view::c_remote_host_view(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* top = new QHBoxLayout;
    top->setContentsMargins(8, 4, 8, 4);
    m_servers = new QComboBox(this);
    m_servers->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_servers->setMinimumContentsLength(10);
    top->addWidget(m_servers, 1);
    layout->addLayout(top);
    auto* tree = new c_empty_tree(this);
    m_tree = tree;
    m_tree->setHeaderHidden(true);
    m_tree->setColumnCount(4);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c < 4; ++c)
    {
        m_tree->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    }
    layout->addWidget(m_tree, 1);

    QSettings settings;
    m_show_date = settings.value(QStringLiteral("deployment/remote_host/show_date"), false).toBool();
    m_show_size = settings.value(QStringLiteral("deployment/remote_host/show_size"), false).toBool();
    m_show_permissions = settings.value(QStringLiteral("deployment/remote_host/show_permissions"), false).toBool();
    apply_columns();

    connect(m_servers, &QComboBox::currentIndexChanged, this,
            [this]()
            {
                QSettings().setValue(QStringLiteral("deployment/remote_host/server"), m_servers->currentData());
                refresh();
            });
    connect(m_tree, &QTreeWidget::itemExpanded, this,
            [this](QTreeWidgetItem* item)
            {
                if (!item->data(0, k_loaded_role).toBool())
                {
                    load(item);
                }
            });
    connect(m_tree, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                const deploy_server_t* s = current();
                if (!s || item->data(0, k_dir_role).toBool())
                {
                    return;
                }
                const QString local = local_path_of(*s, path_of(item));
                if (!local.isEmpty() && QFileInfo::exists(local))
                {
                    emit open_local(local);
                }
            });
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &c_remote_host_view::show_context_menu);

    c_deployment_service* service = c_deployment_service::instance();
    connect(service, &c_deployment_service::servers_changed, this, &c_remote_host_view::reload_servers);
    connect(service, &c_deployment_service::transfer_finished, this,
            [this](const QString& name)
            {
                if (m_servers->currentData().toString() == name)
                {
                    refresh();
                }
            });
    reload_servers();
}

namespace
{

/**
 * @brief Remote Host clipboard (Cut / Copy / Paste of server items).
 */
struct remote_clipboard_t
{
    QString server;    ///< Server name.
    QStringList paths; ///< Absolute remote paths.
    bool cut = false;  ///< True after Cut.
};

remote_clipboard_t& remote_clipboard()
{
    static remote_clipboard_t clipboard;
    return clipboard;
}

} // namespace

void c_remote_host_view::show_context_menu(const QPoint& pos)
{
    const deploy_server_t* s = current();
    if (!s || m_tree->selectedItems().isEmpty())
    {
        return;
    }
    c_deployment_service* service = c_deployment_service::instance();
    const deploy_server_t server = *s;
    QStringList remote;
    for (QTreeWidgetItem* item : m_tree->selectedItems())
    {
        remote << path_of(item);
    }
    QTreeWidgetItem* first = m_tree->selectedItems().first();
    const bool dir = first->data(0, k_dir_role).toBool();
    const QString target_dir = dir ? remote.first() : remote.first().section(QLatin1Char('/'), 0, -2);
    const QString local = local_path_of(server, remote.first());
    QPointer<c_remote_host_view> self(this);
    const auto after = [self](const QString& error)
    {
        if (!error.isEmpty())
        {
            c_deployment_service::instance()->add_log(error, 2);
        }
        if (self)
        {
            self->refresh();
        }
    };

    // The reference RemoteHostViewPopupMenu, in order.
    QMenu menu(this);
    QAction* upload = menu.addAction(c_icon_painter::svg_icon(QStringLiteral("upload")), tr("Upload Here"), this,
                                     [server, remote, target_dir, this]()
                                     {
                                         const QStringList files =
                                             QFileDialog::getOpenFileNames(this, tr("Upload to %1").arg(server.name),
                                                                           c_deployment_service::instance()->project());
                                         for (const QString& f : files)
                                         {
                                             c_deployment_service::instance()->upload_to(
                                                 server, f, target_dir + QLatin1Char('/') + QFileInfo(f).fileName());
                                         }
                                     });
    upload->setEnabled(true);
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("download")), tr("Download from Here"), this,
                   [this, server, remote]()
                   {
                       QStringList mapped;
                       for (const QString& r : remote)
                       {
                           const QString l = local_path_of(server, r);
                           if (l.isEmpty())
                           {
                               const QString target =
                                   QFileDialog::getExistingDirectory(this, tr("Choose Server to Download From"),
                                                                     c_deployment_service::instance()->project());
                               if (!target.isEmpty())
                               {
                                   c_deployment_service::instance()->download_remote(server, { r }, target);
                               }
                               continue;
                           }
                           mapped << l;
                       }
                       if (!mapped.isEmpty())
                       {
                           c_deployment_service::instance()->download(server, mapped);
                       }
                   });
    QMenu* create = menu.addMenu(tr("New"));
    create->addAction(c_icon_painter::make_icon(e_icon::file_text), tr("File"), this,
                      [this, server, target_dir, after]()
                      {
                          bool ok = false;
                          const QString name =
                              QInputDialog::getText(this, tr("New File"), tr("Name:"), QLineEdit::Normal, {}, &ok);
                          if (ok && !name.isEmpty())
                          {
                              c_deployment_service::instance()->remote_op(
                                  server, e_remote_op::create_file, target_dir + QLatin1Char('/') + name, {}, after);
                          }
                      });
    create->addAction(c_icon_painter::make_icon(e_icon::folder), tr("Directory"), this,
                      [this, server, target_dir, after]()
                      {
                          bool ok = false;
                          const QString name =
                              QInputDialog::getText(this, tr("New Directory"), tr("Name:"), QLineEdit::Normal, {}, &ok);
                          if (ok && !name.isEmpty())
                          {
                              c_deployment_service::instance()->remote_op(
                                  server, e_remote_op::mkdir, target_dir + QLatin1Char('/') + name, {}, after);
                          }
                      });
    menu.addAction(tr("Change Permissions\u2026"), this,
                   [this, server, remote, first, dir, after]()
                   {
                       // WDBundle "set.permissions.dialog.title.single" / ".multiple".
                       const QString title =
                           remote.size() == 1
                               ? (dir ? tr("Folder '%1' Permissions") : tr("File '%1' Permissions")).arg(first->text(0))
                               : tr("Items Permissions");
                       QString current = first->text(3);
                       int mode = 0;
                       for (int i = 0; i < current.size() && i < 9; ++i)
                       {
                           mode = (mode << 1) | (current.at(i) != QLatin1Char('-') ? 1 : 0);
                       }
                       bool ok = false;
                       const QString value = QInputDialog::getText(this, title, tr("Octal mode:"), QLineEdit::Normal,
                                                                   QString::number(mode ? mode : 0644, 8), &ok);
                       if (!ok || value.isEmpty())
                       {
                           return;
                       }
                       for (const QString& r : remote)
                       {
                           c_deployment_service::instance()->remote_op(server, e_remote_op::chmod, r, value, after);
                       }
                   });
    QAction* rename = menu.addAction(
        tr("Rename\u2026"), this,
        [this, server, remote, after]()
        {
            const QString old_name = remote.first().section(QLatin1Char('/'), -1);
            bool ok = false;
            const QString name =
                QInputDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal, old_name, &ok);
            if (ok && !name.isEmpty() && name != old_name)
            {
                const QString target = remote.first().section(QLatin1Char('/'), 0, -2) + QLatin1Char('/') + name;
                c_deployment_service::instance()->add_log(
                    tr("Rename %1 '%2' to '%3'").arg(QString(), remote.first(), target).simplified());
                c_deployment_service::instance()->remote_op(server, e_remote_op::rename, remote.first(), target, after);
            }
        });
    rename->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F6));
    rename->setEnabled(remote.size() == 1);
    QAction* del = menu.addAction(
        c_icon_painter::make_icon(e_icon::remove), tr("Delete\u2026"), this,
        [this, server, remote, after]()
        {
            if (QMessageBox::question(this, tr("Delete server items"),
                                      tr("Delete %1 from %2?")
                                          .arg(remote.size() == 1 ? remote.first() : tr("%1 items").arg(remote.size()),
                                               server.name)) != QMessageBox::Yes)
            {
                return;
            }
            for (const QString& r : remote)
            {
                c_deployment_service::instance()->remote_op(server, e_remote_op::remove, r, {}, after);
            }
        });
    del->setShortcut(QKeySequence::Delete);
    menu.addSeparator();
    QAction* cut = menu.addAction(c_icon_painter::make_icon(e_icon::cut), tr("Cut"), this,
                                  [server, remote]() { remote_clipboard() = { server.name, remote, true }; });
    cut->setShortcut(QKeySequence::Cut);
    QAction* copy = menu.addAction(c_icon_painter::make_icon(e_icon::copy), tr("Copy"), this,
                                   [server, remote]() { remote_clipboard() = { server.name, remote, false }; });
    copy->setShortcut(QKeySequence::Copy);
    QAction* paste =
        menu.addAction(c_icon_painter::make_icon(e_icon::paste), tr("Paste"), this,
                       [server, target_dir, after]()
                       {
                           remote_clipboard_t& clip = remote_clipboard();
                           for (const QString& p : clip.paths)
                           {
                               const QString target = target_dir + QLatin1Char('/') + p.section(QLatin1Char('/'), -1);
                               c_deployment_service::instance()->remote_op(
                                   server, clip.cut ? e_remote_op::rename : e_remote_op::copy, p, target, after);
                           }
                           if (clip.cut)
                           {
                               clip = {};
                           }
                       });
    paste->setShortcut(QKeySequence::Paste);
    paste->setEnabled(remote_clipboard().server == server.name && !remote_clipboard().paths.isEmpty());
    menu.addSeparator();
    QAction* edit_local = menu.addAction(c_icon_painter::make_icon(e_icon::edit), tr("Edit Local File"), this,
                                         [this, local]() { emit open_local(local); });
    edit_local->setShortcut(QKeySequence(Qt::Key_F4));
    edit_local->setEnabled(!local.isEmpty() && QFileInfo(local).isFile());
    QAction* sync = menu.addAction(c_icon_painter::make_icon(e_icon::refresh), tr("Sync Local Subtree with Deployed"),
                                   this, [this, server, local]() { sync_with(this, server, local); });
    sync->setEnabled(!local.isEmpty() && QFileInfo::exists(local));
    QAction* compare =
        menu.addAction(c_icon_painter::make_icon(e_icon::diff), tr("Compare Local File with Deployed Version"), this,
                       [this, server, local]() { compare_with_deployed(this, server, local); });
    compare->setEnabled(!dir && !local.isEmpty() && QFileInfo(local).isFile());
    QAction* edit_remote =
        menu.addAction(tr("Edit Remote File"), this,
                       [this, server, remote]()
                       {
                           const QString r = remote.first();
                           QPointer<c_remote_host_view> guard(this);
                           c_deployment_service::instance()->add_log(tr("Getting content of '%1'").arg(r));
                           c_deployment_service::instance()->fetch(
                               server, r,
                               [guard, server, r](const QString& copy, const QString& error)
                               {
                                   if (!error.isEmpty())
                                   {
                                       c_deployment_service::instance()->add_log(error, 2);
                                       return;
                                   }
                                   c_deployment_service::instance()->register_remote_edit(copy, server.name, r);
                                   if (guard)
                                   {
                                       emit guard->open_local(copy);
                                   }
                               });
                       });
    edit_remote->setEnabled(!dir && remote.size() == 1);
    menu.addAction(tr("Copy Paths"), this,
                   [remote]() { QApplication::clipboard()->setText(remote.join(QLatin1Char('\n'))); })
        ->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    // WDBundle "exclude.path.action.title" / "remove.path.from.excluded.action.title".
    const bool excluded = service->is_excluded(server.name, remote.first());
    menu.addAction(excluded ? tr("Remove Path From Excluded") : tr("Exclude Path"), this,
                   [server, remote, excluded, self]()
                   {
                       for (const QString& r : remote)
                       {
                           c_deployment_service::instance()->set_excluded(server.name, r, !excluded);
                       }
                       if (self)
                       {
                           self->refresh();
                       }
                   });
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void c_remote_host_view::reload_servers()
{
    const QString wanted = m_servers->count() > 0
                               ? m_servers->currentData().toString()
                               : QSettings().value(QStringLiteral("deployment/remote_host/server")).toString();
    const QSignalBlocker block(m_servers);
    m_servers->clear();
    const auto& servers = c_deployment_service::instance()->servers();
    for (const deploy_server_t& s : servers)
    {
        m_servers->addItem(c_icon_painter::svg_icon(QStringLiteral("remote_host")),
                           QStringLiteral("%1 (%2)").arg(s.name, c_deployment_service::connection_text(s)), s.name);
    }
    if (servers.empty())
    {
        // WDBundle "empty.server".
        m_servers->addItem(tr("<None>"));
    }
    int index = m_servers->findData(wanted);
    if (index < 0)
    {
        const deploy_server_t* def = c_deployment_service::instance()->default_server();
        index = def ? m_servers->findData(def->name) : 0;
    }
    m_servers->setCurrentIndex(std::max(0, index));
    m_servers->setEnabled(!servers.empty());
    refresh();
}

const deploy_server_t* c_remote_host_view::current() const
{
    return c_deployment_service::instance()->server(m_servers->currentData().toString());
}

void c_remote_host_view::select_server(const QString& name)
{
    const int index = m_servers->findData(name);
    if (index >= 0)
    {
        m_servers->setCurrentIndex(index);
    }
}

QString c_remote_host_view::path_of(QTreeWidgetItem* item)
{
    return item->data(0, k_path_role).toString();
}

void c_remote_host_view::apply_columns()
{
    m_tree->setColumnHidden(1, !m_show_size);
    m_tree->setColumnHidden(2, !m_show_date);
    m_tree->setColumnHidden(3, !m_show_permissions);
}

void c_remote_host_view::refresh()
{
    m_tree->clear();
    const deploy_server_t* s = current();
    auto* tree = static_cast<c_empty_tree*>(m_tree);
    tree->empty_text = tr("Nothing to show");
    if (!s)
    {
        tree->viewport()->update();
        return;
    }
    const QString root = s->root.isEmpty() ? QStringLiteral("/") : s->root;
    auto* node = new QTreeWidgetItem(m_tree, { s->name });
    node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("remote_host")));
    node->setData(0, k_path_role, root);
    node->setData(0, k_dir_role, true);
    node->setToolTip(0, c_deployment_service::connection_text(*s) + root);
    node->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    node->setExpanded(true);
}

void c_remote_host_view::collapse_all()
{
    m_tree->collapseAll();
}

void c_remote_host_view::load(QTreeWidgetItem* item, std::function<void()> then)
{
    const deploy_server_t* s = current();
    if (!s || !item)
    {
        return;
    }
    item->setData(0, k_loaded_role, true);
    auto* loading = new QTreeWidgetItem(item, { tr("Loading…") });
    set_themed_foreground(loading, 0, &palette_t::text_muted);
    const QString path = path_of(item);
    const QString server_name = s->name;
    const deploy_server_t server = *s;
    QPointer<c_remote_host_view> self(this);
    // Items may be deleted by a refresh while the listing runs; look the node up by path afterwards.
    c_deployment_service::instance()->list(
        server, path,
        [self, path, server_name, server, then](const std::vector<remote_entry_t>& entries, const QString& error)
        {
            if (!self || self->m_servers->currentData().toString() != server_name)
            {
                return;
            }
            QTreeWidgetItem* node = nullptr;
            for (QTreeWidgetItemIterator it(self->m_tree); *it; ++it)
            {
                if ((*it)->data(0, k_dir_role).toBool() && path_of(*it) == path)
                {
                    node = *it;
                    break;
                }
            }
            if (!node)
            {
                return;
            }
            qDeleteAll(node->takeChildren());
            if (!error.isEmpty())
            {
                auto* row = new QTreeWidgetItem(node, { error });
                set_themed_foreground(row, 0, &palette_t::error);
                return;
            }
            const QString mapped_base = QDir::cleanPath((server.root.isEmpty() ? QStringLiteral("/") : server.root) +
                                                        QLatin1Char('/') + server.deployment_path);
            for (const remote_entry_t& e : entries)
            {
                const QString child =
                    path.endsWith(QLatin1Char('/')) ? path + e.name : path + QLatin1Char('/') + e.name;
                auto* row = new QTreeWidgetItem(
                    node, { e.name, e.directory ? QString() : format_size(e.size), e.date, e.permissions });
                row->setData(0, k_path_role, child);
                row->setData(0, k_dir_role, e.directory);
                row->setIcon(0, e.directory ? c_icon_painter::make_icon(e_icon::folder)
                                            : c_icon_painter::file_icon(e.name));
                if (e.directory)
                {
                    row->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
                }
                for (int c = 1; c < 4; ++c)
                {
                    set_themed_foreground(row, c, &palette_t::text_muted);
                }
                // "Highlight Symlinks" (italic) and "Highlight Mappings" (mapped paths in the success colour).
                if (self->m_highlight_symlinks && e.symlink)
                {
                    QFont f = row->font(0);
                    f.setItalic(true);
                    row->setFont(0, f);
                }
                if (c_deployment_service::instance()->is_excluded(server_name, child))
                {
                    set_themed_foreground(row, 0, &palette_t::vcs_ignored);
                }
                else if (self->m_highlight_mappings && e.directory && QDir::cleanPath(child) == mapped_base)
                {
                    set_themed_foreground(row, 0, &palette_t::success);
                }
            }
            if (then)
            {
                then();
            }
        });
}

void c_remote_host_view::select_local(const QString& local)
{
    const deploy_server_t* s = current();
    if (!s)
    {
        return;
    }
    const QString remote = c_deployment_service::instance()->remote_path(*s, local);
    if (remote.isEmpty() || m_tree->topLevelItemCount() == 0)
    {
        return;
    }
    // Expand folder by folder, loading each level on demand.
    auto step = std::make_shared<std::function<void(QTreeWidgetItem*)>>();
    QPointer<c_remote_host_view> self(this);
    *step = [self, remote, step](QTreeWidgetItem* node)
    {
        if (!self || !node)
        {
            return;
        }
        for (int i = 0; i < node->childCount(); ++i)
        {
            QTreeWidgetItem* child = node->child(i);
            const QString p = path_of(child);
            if (p == remote)
            {
                self->m_tree->setCurrentItem(child);
                self->m_tree->scrollToItem(child);
                *step = nullptr;
                return;
            }
            if (child->data(0, k_dir_role).toBool() && remote.startsWith(p + QLatin1Char('/')))
            {
                if (child->data(0, k_loaded_role).toBool())
                {
                    child->setExpanded(true);
                    (*step)(child);
                }
                else
                {
                    const QSignalBlocker block(self->m_tree);
                    child->setExpanded(true);
                    self->load(child, [step, child]() { (*step)(child); });
                }
                return;
            }
        }
    };
    QTreeWidgetItem* root = m_tree->topLevelItem(0);
    if (root->data(0, k_loaded_role).toBool())
    {
        (*step)(root);
    }
    else
    {
        load(root, [step, root]() { (*step)(root); });
    }
}

void c_remote_host_view::show_view_options(const QPoint& global_pos)
{
    // WDBundle "server.browser.view.options.label" and "toolwindow.*".
    QMenu menu(this);
    menu.addSection(tr("View Options"));
    auto add = [&](const QString& text, bool* flag, const QString& key)
    {
        QAction* a = menu.addAction(text);
        a->setCheckable(true);
        a->setChecked(*flag);
        connect(a, &QAction::toggled, this,
                [this, flag, key](bool on)
                {
                    *flag = on;
                    if (!key.isEmpty())
                    {
                        QSettings().setValue(key, on);
                    }
                    apply_columns();
                });
    };
    add(tr("Show Date"), &m_show_date, QStringLiteral("deployment/remote_host/show_date"));
    add(tr("Show Size"), &m_show_size, QStringLiteral("deployment/remote_host/show_size"));
    add(tr("Show Permissions"), &m_show_permissions, QStringLiteral("deployment/remote_host/show_permissions"));
    menu.addSeparator();
    add(tr("Highlight Symlinks"), &m_highlight_symlinks, {});
    add(tr("Highlight Mappings"), &m_highlight_mappings, {});
    menu.exec(global_pos);
}

// -------------------------------------------------------------------------------------------------------------
// File Transfer
// -------------------------------------------------------------------------------------------------------------

c_file_transfer_view::c_file_transfer_view(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_text = new QPlainTextEdit(this);
    m_text->setReadOnly(true);
    m_text->setFrameShape(QFrame::NoFrame);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(m_text);
    connect(m_text, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                // FileTransferToolWindow CopyAction and ClearAllAction.
                QMenu menu(this);
                QAction* copy =
                    menu.addAction(c_icon_painter::make_icon(e_icon::copy), tr("Copy"), m_text, &QPlainTextEdit::copy);
                copy->setEnabled(m_text->textCursor().hasSelection());
                menu.addAction(tr("Clear All"), this, &c_file_transfer_view::clear);
                menu.exec(m_text->viewport()->mapToGlobal(pos));
            });
    c_deployment_service* service = c_deployment_service::instance();
    connect(service, &c_deployment_service::log_added, this, &c_file_transfer_view::append);
    connect(service, &c_deployment_service::log_cleared, this, &c_file_transfer_view::rebuild);
    on_theme_changed(this,
                     [this]()
                     {
                         QPalette pal = m_text->palette();
                         pal.setColor(QPalette::Base, get_palette().editor_bg);
                         pal.setColor(QPalette::Text, get_palette().editor_text);
                         m_text->setPalette(pal);
                         m_text->setFont(editor_font());
                         rebuild();
                     });
}

void c_file_transfer_view::clear()
{
    c_deployment_service::instance()->clear_log();
}

void c_file_transfer_view::rebuild()
{
    m_text->clear();
    for (const transfer_log_t& entry : c_deployment_service::instance()->log())
    {
        append(entry);
    }
}

void c_file_transfer_view::append(const transfer_log_t& entry)
{
    const palette_t& pal = get_palette();
    const QColor color = entry.kind == 2 ? pal.error : entry.kind == 1 ? pal.success : pal.editor_text;
    // "[12/4/26, 10:15 AM] Upload to server completed in 120 ms: 1 file transferred".
    const QString stamp = QLocale(QLocale::English).toString(entry.time, QStringLiteral("[M/d/yy, h:mm AP]"));
    m_text->appendHtml(QStringLiteral("<span style=\"color:%1\">%2</span> <span style=\"color:%3\">%4</span>")
                           .arg(pal.text_muted.name(), stamp.toHtmlEscaped(), color.name(),
                                entry.text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>"))));
}

// -------------------------------------------------------------------------------------------------------------
// Settings page
// -------------------------------------------------------------------------------------------------------------

c_deployment_page::c_deployment_page(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* left = new QWidget(this);
    auto* left_layout = new QVBoxLayout(left);
    left_layout->setContentsMargins(0, 0, 0, 0);
    left_layout->setSpacing(0);
    list_toolbar_t toolbar = list_toolbar_t::create(left);
    toolbar.up->hide();
    toolbar.down->hide();
    auto* use_default = new QToolButton(toolbar.bar);
    use_default->setIcon(c_icon_painter::make_icon(e_icon::check));
    use_default->setToolTip(tr("Use as Default"));
    use_default->setAutoRaise(true);
    toolbar.bar->layout()->addWidget(use_default);
    left_layout->addWidget(toolbar.bar);
    m_list = new QListWidget(left);
    left_layout->addWidget(m_list, 1);
    left->setFixedWidth(220);
    layout->addWidget(left);

    m_right = new QStackedWidget(this);
    auto* empty =
        new QLabel(tr("Not configured") + QStringLiteral("\n") + tr("Add a web server to configure"), m_right);
    empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(empty, [empty]()
                     { empty->setStyleSheet(QStringLiteral("color:%1").arg(get_palette().text_muted.name())); });
    m_right->addWidget(empty);

    auto* form_page = new QWidget(m_right);
    auto* form_layout = new QVBoxLayout(form_page);
    form_layout->setContentsMargins(12, 0, 0, 0);
    auto* head = new QFormLayout;
    m_name = new QLineEdit(form_page);
    head->addRow(tr("Name:"), m_name);
    m_type = new QComboBox(form_page);
    for (e_deploy_type t : { e_deploy_type::sftp, e_deploy_type::ftp, e_deploy_type::local })
    {
        m_type->addItem(c_deployment_service::type_name(t), int(t));
    }
    head->addRow(tr("Type:"), m_type);
    form_layout->addLayout(head);

    auto* tabs = new QTabWidget(form_page);
    auto* connection = new QWidget(tabs);
    auto* conn = new QFormLayout(connection);
    m_host = new QLineEdit(connection);
    m_port = new QSpinBox(connection);
    m_port->setRange(1, 65535);
    m_user = new QLineEdit(connection);
    m_key = new QLineEdit(connection);
    m_key->setPlaceholderText(tr("Default SSH key / agent"));
    m_root = new QLineEdit(connection);
    m_web = new QLineEdit(connection);
    auto add_row = [&](const QString& label, QWidget* field, bool remote_only)
    {
        auto* l = new QLabel(label, connection);
        conn->addRow(l, field);
        if (remote_only)
        {
            m_remote_only << l << field;
        }
        return l;
    };
    add_row(tr("Host:"), m_host, true);
    add_row(tr("Port:"), m_port, true);
    add_row(tr("Username:"), m_user, true);
    add_row(tr("Private key file:"), m_key, true);
    m_root_label = add_row(tr("Root path:"), m_root, false);
    add_row(tr("Web server URL:"), m_web, false);
    auto* test_row = new QHBoxLayout;
    auto* test = new QPushButton(tr("Test Connection"), connection);
    test_row->addWidget(test);
    m_test_result = new QLabel(connection);
    m_test_result->setWordWrap(true);
    test_row->addWidget(m_test_result, 1);
    conn->addRow(test_row);
    tabs->addTab(connection, tr("Connection"));
    auto* mappings = new QWidget(tabs);
    auto* map = new QFormLayout(mappings);
    m_local = new QLineEdit(mappings);
    m_local->setPlaceholderText(tr("Project root"));
    m_deploy = new QLineEdit(mappings);
    map->addRow(tr("Local path:"), m_local);
    map->addRow(tr("Deployment path:"), m_deploy);
    auto* hint = new QLabel(tr("Deployment path is relative to the server root path."), mappings);
    hint->setWordWrap(true);
    on_theme_changed(hint, [hint]()
                     { hint->setStyleSheet(QStringLiteral("color:%1").arg(get_palette().text_muted.name())); });
    map->addRow(hint);
    tabs->addTab(mappings, tr("Mappings"));
    form_layout->addWidget(tabs, 1);
    m_right->addWidget(form_page);
    layout->addWidget(m_right, 1);

    connect(m_list, &QListWidget::currentRowChanged, this,
            [this](int row)
            {
                store_form();
                show_server(row);
            });
    for (QLineEdit* e : { m_name, m_host, m_user, m_key, m_root, m_web, m_local, m_deploy })
    {
        connect(e, &QLineEdit::textEdited, this, [this]() { store_form(); });
    }
    connect(m_port, &QSpinBox::valueChanged, this, [this]() { store_form(); });
    connect(m_type, &QComboBox::currentIndexChanged, this,
            [this]()
            {
                if (!m_loading && m_current >= 0)
                {
                    const auto type = e_deploy_type(m_type->currentData().toInt());
                    if (type != e_deploy_type::local)
                    {
                        m_port->setValue(type == e_deploy_type::ftp ? 21 : 22);
                    }
                }
                store_form();
                update_type();
            });
    connect(m_name, &QLineEdit::textEdited, this,
            [this]()
            {
                if (QListWidgetItem* item = m_list->currentItem())
                {
                    item->setText(m_name->text());
                }
            });
    connect(toolbar.add, &QToolButton::clicked, this,
            [this]()
            {
                QMenu menu(this);
                for (e_deploy_type t : { e_deploy_type::sftp, e_deploy_type::ftp, e_deploy_type::local })
                {
                    menu.addAction(
                        c_deployment_service::type_name(t), this,
                        [this, t]()
                        {
                            store_form();
                            deploy_server_t s;
                            s.type = t;
                            s.port = t == e_deploy_type::ftp ? 21 : 22;
                            s.host = t == e_deploy_type::local ? QString() : QStringLiteral("localhost");
                            QString name = t == e_deploy_type::local ? tr("Local folder") : QStringLiteral("localhost");
                            for (int n = 2; std::any_of(m_items.begin(), m_items.end(),
                                                        [&](const deploy_server_t& o) { return o.name == name; });
                                 ++n)
                            {
                                name = (t == e_deploy_type::local ? tr("Local folder") : QStringLiteral("localhost")) +
                                       QStringLiteral(" (%1)").arg(n);
                            }
                            s.name = name;
                            s.is_default = m_items.empty();
                            m_items.push_back(s);
                            rebuild_list();
                            m_list->setCurrentRow(int(m_items.size()) - 1);
                        });
                }
                menu.exec(QCursor::pos());
            });
    connect(toolbar.remove, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                m_items.erase(m_items.begin() + m_current);
                m_current = -1;
                rebuild_list();
            });
    connect(toolbar.copy, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                store_form();
                deploy_server_t s = m_items[m_current];
                s.name += tr(" (copy)");
                s.is_default = false;
                m_items.push_back(s);
                rebuild_list();
                m_list->setCurrentRow(int(m_items.size()) - 1);
            });
    connect(use_default, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                const bool was = m_items[m_current].is_default;
                for (deploy_server_t& s : m_items)
                {
                    s.is_default = false;
                }
                m_items[m_current].is_default = !was;
                const int row = m_current;
                rebuild_list();
                m_list->setCurrentRow(row);
            });
    connect(test, &QPushButton::clicked, this,
            [this]()
            {
                store_form();
                if (m_current < 0)
                {
                    return;
                }
                m_test_result->setText(tr("Loading…"));
                QPointer<QLabel> label(m_test_result);
                const deploy_server_t s = m_items[m_current];
                c_deployment_service::instance()->test(
                    s,
                    [label, s](const QString& error)
                    {
                        if (label)
                        {
                            label->setText(error.isEmpty() ? tr("Successfully connected to %1.").arg(s.name) : error);
                        }
                    });
            });
    revert();
}

void c_deployment_page::rebuild_list()
{
    m_loading = true;
    m_list->clear();
    for (const deploy_server_t& s : m_items)
    {
        auto* item = new QListWidgetItem(c_icon_painter::svg_icon(QStringLiteral("remote_host")), s.name, m_list);
        if (s.is_default)
        {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setToolTip(tr("Default server"));
        }
    }
    m_loading = false;
    show_server(m_current < int(m_items.size()) ? m_current : -1);
}

void c_deployment_page::show_server(int index)
{
    m_current = index;
    if (index < 0 || index >= int(m_items.size()))
    {
        m_current = -1;
        m_right->setCurrentIndex(0);
        return;
    }
    m_loading = true;
    const deploy_server_t& s = m_items[index];
    m_name->setText(s.name);
    m_type->setCurrentIndex(m_type->findData(int(s.type)));
    m_host->setText(s.host);
    m_port->setValue(s.port);
    m_user->setText(s.user);
    m_key->setText(s.key_file);
    m_root->setText(s.root);
    m_web->setText(s.web_url);
    m_local->setText(s.local_path);
    m_deploy->setText(s.deployment_path);
    m_test_result->clear();
    m_loading = false;
    update_type();
    m_right->setCurrentIndex(1);
}

void c_deployment_page::store_form()
{
    if (m_loading || m_current < 0 || m_current >= int(m_items.size()))
    {
        return;
    }
    deploy_server_t& s = m_items[m_current];
    s.name = m_name->text().trimmed();
    s.type = e_deploy_type(m_type->currentData().toInt());
    s.host = m_host->text().trimmed();
    s.port = m_port->value();
    s.user = m_user->text().trimmed();
    s.key_file = m_key->text().trimmed();
    s.root = m_root->text().trimmed();
    s.web_url = m_web->text().trimmed();
    s.local_path = m_local->text().trimmed();
    s.deployment_path = m_deploy->text().trimmed().isEmpty() ? QStringLiteral("/") : m_deploy->text().trimmed();
}

void c_deployment_page::update_type()
{
    const bool local = e_deploy_type(m_type->currentData().toInt()) == e_deploy_type::local;
    for (QWidget* w : m_remote_only)
    {
        w->setVisible(!local);
    }
    m_root_label->setText(local ? tr("Folder:") : tr("Root path:"));
}

QString c_deployment_page::fingerprint()
{
    store_form();
    QJsonArray array;
    for (const deploy_server_t& s : m_items)
    {
        array.append(QJsonArray { s.name, int(s.type), s.host, s.port, s.user, s.key_file, s.root, s.web_url,
                                  s.local_path, s.deployment_path, s.is_default });
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

void c_deployment_page::apply()
{
    store_form();
    std::vector<deploy_server_t> servers;
    for (const deploy_server_t& s : m_items)
    {
        if (!s.name.isEmpty())
        {
            servers.push_back(s);
        }
    }
    c_deployment_service::instance()->set_servers(servers);
}

void c_deployment_page::revert()
{
    m_items = c_deployment_service::instance()->servers();
    m_current = m_items.empty() ? -1 : 0;
    rebuild_list();
    if (m_current >= 0)
    {
        m_loading = true;
        m_list->setCurrentRow(m_current);
        m_loading = false;
    }
}

void register_deployment_page(c_settings_dialog* dialog, const QString& path)
{
    auto* page = new c_deployment_page();
    settings_page_options_t o;
    o.project_level = true;
    o.keywords = { QStringLiteral("SFTP"), QStringLiteral("FTP"), QStringLiteral("rsync"), QStringLiteral("server") };
    o.fingerprint = [page]() { return page->fingerprint(); };
    o.apply = [page]() { page->apply(); };
    o.revert = [page]() { page->revert(); };
    o.apply_group = QStringLiteral("deployment");
    dialog->register_page(path, page, o);
}

// -------------------------------------------------------------------------------------------------------------
// Tools › Deployment
// -------------------------------------------------------------------------------------------------------------

bool run_deployment_action(QWidget* parent, const QString& id, const QString& path)
{
    c_deployment_service* service = c_deployment_service::instance();
    if (id == QLatin1String("deploy.auto_upload"))
    {
        service->set_auto_upload(!service->auto_upload());
        service->add_log(service->auto_upload() ? QObject::tr("Automatic upload to the default server is on")
                                                : QObject::tr("Automatic upload is off"));
        return true;
    }
    const bool chooses =
        id.endsWith(QLatin1String("_to")) || id.endsWith(QLatin1String("_from")) || id.endsWith(QLatin1String("_with"));
    QString name;
    if (chooses)
    {
        const QString title = id == QLatin1String("deploy.upload_to") ? QObject::tr("Choose Server to Upload To")
                              : id == QLatin1String("deploy.download_from")
                                  ? QObject::tr("Choose Server to Download From")
                                  : QObject::tr("Choose Server to Sync With");
        name = choose_server(parent, title);
    }
    else if (const deploy_server_t* def = service->default_server())
    {
        name = def->name;
    }
    else if (id.startsWith(QLatin1String("deploy.")))
    {
        service->add_log(QObject::tr("<no default server>"), 2);
        return true;
    }
    const deploy_server_t* s = service->server(name);
    if (!s || path.isEmpty())
    {
        return id.startsWith(QLatin1String("deploy."));
    }
    const deploy_server_t server = *s;
    if (id.startsWith(QLatin1String("deploy.upload")))
    {
        service->upload(server, { path });
    }
    else if (id.startsWith(QLatin1String("deploy.download")))
    {
        service->download(server, { path });
    }
    else if (id.startsWith(QLatin1String("deploy.compare")))
    {
        compare_with_deployed(parent, server, path);
    }
    else if (id.startsWith(QLatin1String("deploy.sync")))
    {
        sync_with(parent, server, path);
    }
    else
    {
        return false;
    }
    return true;
}

} // namespace ts_ide
