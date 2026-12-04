/**
 * @file deployment/deployment_views.h
 * @brief "Remote Host" and "File Transfer" tool windows, the Deployment settings page and the Tools › Deployment
 *        actions.
 */
#pragma once

#include "deployment/deployment_service.h"

#include <QWidget>

#include <functional>

class QAbstractButton;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QSpinBox;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_settings_dialog;

/**
 * @brief Remote Host browser: server combo plus the lazily loaded remote file tree.
 */
class c_remote_host_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_remote_host_view(QWidget* parent = nullptr);

    /** @brief Releases the toolbar state bindings before the child widgets are destroyed. */
    ~c_remote_host_view() override;

    /** @brief Reloads the selected server's root. */
    void refresh();

    /** @brief Collapses every folder. */
    void collapse_all();

    /**
     * @brief Selects the deployed counterpart of a local file ("Select Opened File in Remote Host").
     * @param local Absolute local path.
     */
    void select_local(const QString& local);

    /**
     * @brief Keeps the header actions enabled like the reference WebServerToolWindowPanel.
     *
     * Refresh needs a server tree, Select Opened File a selected server and an editor file with a deployment path
     * mapping, and Collapse All (a DefaultTreeExpander) rows in the tree.
     * @param refresh      Refresh button.
     * @param locate       Select Opened File in Remote Host button.
     * @param collapse     Collapse All button.
     * @param current_file Returns the file of the current editor (empty without one).
     */
    void bind_header_actions(QAbstractButton* refresh, QAbstractButton* locate, QAbstractButton* collapse,
                             std::function<QString()> current_file);

    /** @brief Re-applies the header action states, for example after the current editor changed. */
    void update_header_actions();

    /**
     * @brief Shows the View Options menu (Show Date / Size / Permissions, Highlight Symlinks / Mappings).
     * @param global_pos Menu position.
     */
    void show_view_options(const QPoint& global_pos);

    /**
     * @brief Selects a server by name.
     * @param name Server name.
     */
    void select_server(const QString& name);

signals:
    /**
     * @brief Asks the IDE to open a local file.
     * @param path Absolute path.
     */
    void open_local(const QString& path);

private:
    /**
     * @brief Shows the reference RemoteHostViewPopupMenu for the selected items.
     * @param pos Position in tree coordinates.
     */
    void show_context_menu(const QPoint& pos);

    /** @brief Refills the server combo. */
    void reload_servers();

    /**
     * @brief Loads the children of a folder node.
     * @param item Folder node (nullptr = root).
     * @param then Called after the children were added.
     */
    void load(QTreeWidgetItem* item, std::function<void()> then = {});

    /** @return Selected server or nullptr. */
    const deploy_server_t* current() const;

    /** @brief Applies the column visibility options. */
    void apply_columns();

    /**
     * @brief Returns the remote path of a node.
     * @param item Node.
     * @return Absolute remote path.
     */
    static QString path_of(QTreeWidgetItem* item);

    QComboBox* m_servers = nullptr;   ///< Server selector.
    QTreeWidget* m_tree = nullptr;    ///< Remote file tree.
    std::function<void()> m_update_header; ///< Applies the header action states.
    bool m_show_date = false;         ///< "Show Date".
    bool m_show_size = false;         ///< "Show Size".
    bool m_show_permissions = false;  ///< "Show Permissions".
    bool m_highlight_symlinks = true; ///< "Highlight Symlinks".
    bool m_highlight_mappings = true; ///< "Highlight Mappings".
};

/**
 * @brief File Transfer log (the reference FileTransferToolWindow console).
 */
class c_file_transfer_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_file_transfer_view(QWidget* parent = nullptr);

    /** @brief Clears the log ("Clear All"). */
    void clear();

private:
    /** @brief Re-renders the whole log (theme changes). */
    void rebuild();

    /**
     * @brief Appends a log entry.
     * @param entry Entry.
     */
    void append(const transfer_log_t& entry);

    QPlainTextEdit* m_text = nullptr; ///< Log text.
};

/**
 * @brief "Build, Execution, Deployment › Deployment" page: server list plus Connection / Mappings form.
 */
class c_deployment_page : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the page with the stored servers.
     * @param parent Parent.
     */
    explicit c_deployment_page(QWidget* parent = nullptr);

    /** @return Serialised edited state. */
    QString fingerprint();

    /** @brief Stores the edits. */
    void apply();

    /** @brief Discards the edits. */
    void revert();

private:
    /** @brief Refills the server list. */
    void rebuild_list();

    /**
     * @brief Shows a server in the form.
     * @param index Server index (-1 = none).
     */
    void show_server(int index);

    /** @brief Copies the form into the current server. */
    void store_form();

    /** @brief Updates field visibility for the selected type. */
    void update_type();

    std::vector<deploy_server_t> m_items; ///< Edited servers.
    int m_current = -1;                   ///< Shown server.
    bool m_loading = false;               ///< True while the form is filled programmatically.
    QListWidget* m_list = nullptr;        ///< Server list.
    QStackedWidget* m_right = nullptr;    ///< Empty text / form.
    QLineEdit* m_name = nullptr;          ///< Name.
    QComboBox* m_type = nullptr;          ///< Type.
    QLineEdit* m_host = nullptr;          ///< Host.
    QSpinBox* m_port = nullptr;           ///< Port.
    QLineEdit* m_user = nullptr;          ///< User name.
    QLineEdit* m_key = nullptr;           ///< Private key file.
    QLineEdit* m_root = nullptr;          ///< Root path / folder.
    QLineEdit* m_web = nullptr;           ///< Web server URL.
    QLineEdit* m_local = nullptr;         ///< Mapping local path.
    QLineEdit* m_deploy = nullptr;        ///< Mapping deployment path.
    QLabel* m_test_result = nullptr;      ///< Test connection result.
    QList<QWidget*> m_remote_only;        ///< Rows hidden for the local type.
    QLabel* m_root_label = nullptr;       ///< "Root path:" / "Folder:".
};

/**
 * @brief Registers the functional Deployment page in the settings dialog.
 * @param dialog Settings dialog.
 * @param path   Page path ("Build, Execution, Deployment|Deployment").
 */
void register_deployment_page(c_settings_dialog* dialog, const QString& path);

/**
 * @brief Runs a Tools › Deployment action.
 * @param parent Parent for popups.
 * @param id     Action id ("deploy.upload", "deploy.upload_to", "deploy.download", "deploy.download_from",
 *               "deploy.sync", "deploy.sync_with", "deploy.compare",
 *               "deploy.compare_with", "deploy.auto_upload").
 * @param path   Absolute local path of the current file (or the project root).
 * @return True if the action id was handled.
 */
bool run_deployment_action(QWidget* parent, const QString& id, const QString& path);

} // namespace ts_ide
