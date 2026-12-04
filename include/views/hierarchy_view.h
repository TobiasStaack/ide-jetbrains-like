/**
 * @file views/hierarchy_view.h
 * @brief "Hierarchy" tool window content: type, method and call hierarchies from the language server.
 */
#pragma once

#include <QJsonObject>
#include <QPointer>
#include <QWidget>

class QLabel;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

class c_code_editor;
class c_flat_button;
class c_lsp_client;
class c_lsp_manager;

/**
 * @brief Which hierarchy the view shows.
 */
enum class e_hierarchy_kind
{
    type,   ///< Type hierarchy (Ctrl+H).
    method, ///< Method hierarchy (Ctrl+Shift+H).
    call    ///< Call hierarchy (Ctrl+Alt+H).
};

/**
 * @brief Hierarchy browser like the reference HierarchyBrowserBaseEx, backed by LSP typeHierarchy / callHierarchy.
 */
class c_hierarchy_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_hierarchy_view(QWidget* parent = nullptr);

    /**
     * @brief Sets the language servers used for the requests.
     * @param lsp Language server manager (not owned).
     */
    void set_lsp(c_lsp_manager* lsp);

    /**
     * @brief Sets the project root used by the "Production" and "Test" scopes.
     * @param root Project root.
     */
    void set_project(const QString& root);

    /**
     * @brief Builds a hierarchy for the element at the caret of an editor.
     * @param kind   Hierarchy kind.
     * @param editor Editor with the caret on the element.
     * @return False (with a message in the view) if no language server can answer.
     */
    bool show_hierarchy(e_hierarchy_kind kind, c_code_editor* editor);

    /** @brief Rebuilds the current hierarchy (the reference Refresh action). */
    void refresh();

    /** @brief Expands every loaded node. */
    void expand_all();

    /** @brief Collapses every node below the root. */
    void collapse_all();

    /** @return True if the view is pinned (the next hierarchy opens in a new tab). */
    bool is_pinned() const;

    /**
     * @brief Returns the tree as indented text (the reference Export to Text File content).
     * @return Text.
     */
    QString export_text() const;

    /** @brief Asks for a file and writes export_text() to it. */
    void export_to_file();

    /** @return The current hierarchy kind. */
    e_hierarchy_kind kind() const { return m_kind; }

signals:
    /**
     * @brief A node was activated (or selected while autoscroll is on).
     * @param file   Absolute file path.
     * @param line   1-based line.
     * @param column 1-based column.
     * @param focus  True to focus the editor (activation), false for autoscroll.
     */
    void location_activated(const QString& file, int line, int column, bool focus);

    /**
     * @brief The content title changed ("Callers of foo", "Subtypes of Bar").
     * @param title New title.
     */
    void title_changed(const QString& title);

    /**
     * @brief The Pin toggle changed.
     * @param pinned New state.
     */
    void pin_changed(bool pinned);

    /** @brief The Close action was clicked (the reference CloseAction of the hierarchy content). */
    void close_requested();

    /**
     * @brief Emitted for a status message (no language server, nothing at the caret).
     * @param text  Message text.
     * @param error True for errors.
     */
    void message(const QString& text, bool error);

private:
    /** @brief Which children a type node shows. */
    enum class e_type_view
    {
        class_hierarchy, ///< Supertype chain down to the element, then its subtypes.
        supertypes,      ///< Supertypes of the element.
        subtypes         ///< Subtypes of the element.
    };

    /** @brief Recreates the tree for the current root item and view type. */
    void rebuild();

    /**
     * @brief Creates a node for an LSP hierarchy item.
     * @param parent Parent node (nullptr for a top-level node).
     * @param item   LSP TypeHierarchyItem / CallHierarchyItem.
     * @param lazy   True to add a placeholder so the node can be expanded.
     * @return The node.
     */
    QTreeWidgetItem* add_node(QTreeWidgetItem* parent, const QJsonObject& item, bool lazy);

    /**
     * @brief Requests the children of a node when it is expanded the first time.
     * @param node Expanded node.
     */
    void load_children(QTreeWidgetItem* node);

    /**
     * @brief Adds child items to a node, applying scope and sort.
     * @param node  Parent node.
     * @param items LSP items.
     * @param lazy  True if the children can be expanded further.
     */
    void add_children(QTreeWidgetItem* node, const QList<QJsonObject>& items, bool lazy);

    /**
     * @brief Returns whether an item is inside the selected scope.
     * @param item LSP item.
     * @return True to show it.
     */
    bool in_scope(const QJsonObject& item) const;

    /**
     * @brief Shows the empty state with a message.
     * @param text Message.
     */
    void show_empty(const QString& text);

    /**
     * @brief Marks, for the method hierarchy, whether a class node defines the method.
     * @param node Class node.
     */
    void mark_method(QTreeWidgetItem* node);

    /** @brief Updates the toolbar for the current kind and view type. */
    void update_toolbar();

    /** @brief Shows the scope popup under the scope button. */
    void choose_scope();

    /** @brief Saves the toolbar state. */
    void save_state() const;

    c_lsp_manager* m_lsp = nullptr;                   ///< Language servers.
    QPointer<c_lsp_client> m_client;                  ///< Server of the current hierarchy.
    QString m_root;                                   ///< Project root.
    QStackedWidget* m_stack = nullptr;                ///< Empty state / tree.
    QLabel* m_empty = nullptr;                        ///< Empty state text.
    QTreeWidget* m_tree = nullptr;                    ///< Hierarchy tree.
    c_flat_button* m_class_button = nullptr;          ///< Class Hierarchy / Caller Methods Hierarchy.
    c_flat_button* m_super_button = nullptr;          ///< Supertypes Hierarchy / Callee Methods Hierarchy.
    c_flat_button* m_sub_button = nullptr;            ///< Subtypes Hierarchy.
    c_flat_button* m_sort_button = nullptr;           ///< Sort Alphabetically.
    c_flat_button* m_scope_button = nullptr;          ///< "Scope: All" combo.
    c_flat_button* m_autoscroll_button = nullptr;     ///< Autoscroll to Source.
    QLabel* m_scope_label = nullptr;                  ///< "Scope:" label.
    e_hierarchy_kind m_kind = e_hierarchy_kind::type; ///< Current hierarchy kind.
    e_type_view m_type_view = e_type_view::subtypes;  ///< Type / method view.
    bool m_callers = true;                            ///< Call view: callers (true) or callees.
    bool m_sort = false;                              ///< Sort children alphabetically.
    bool m_autoscroll = false;                        ///< Open the selected node in the editor.
    QString m_scope;                                  ///< "All", "Production", "Test" or "This Class".
    QJsonObject m_item;                               ///< Root LSP item of the hierarchy.
    QString m_method;                                 ///< Method name of a method hierarchy.
    c_flat_button* m_pin_button = nullptr;            ///< Pin Active Tool Window Tab.
    c_flat_button* m_refresh_button = nullptr;        ///< Refresh.
    c_flat_button* m_export_button = nullptr;         ///< Export to Text File.
    int m_generation = 0;                             ///< Invalidates replies of an older hierarchy.
};

} // namespace ts_ide
