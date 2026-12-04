/**
 * @file views/project_view.h
 * @brief "Project" tool window content: lazily loaded file tree of the project directory.
 */
#pragma once

#include "vcs/git_service.h"

#include "views/project_menu.h"
#include <QHash>
#include <QList>
#include <QPair>
#include <QPersistentModelIndex>
#include <QTreeWidget>

#include <functional>

class QFileSystemWatcher;

namespace ts_ide
{

/**
 * @brief File tree that mimics IntelliJ's project view (chevrons, file icons, VCS colours).
 */
class c_project_view : public QTreeWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the tree.
     * @param parent Owning widget.
     */
    explicit c_project_view(QWidget* parent = nullptr);

    /**
     * @brief Shows a project directory as the single root node.
     * @param root Absolute project directory.
     */
    void set_root(const QString& root);

    /**
     * @brief Reloads all expanded directories from disk, preserving expansion.
     */
    void refresh();

    /**
     * @brief Expands the tree down to a file and selects it ("Select Opened File").
     * @param path Absolute file path.
     */
    void reveal(const QString& path);

    /**
     * @brief Returns the absolute path of the selected node.
     * @return Path (empty if nothing / a virtual node is selected).
     */
    QString selected_path() const;

    /**
     * @brief Updates VCS colours from a git status snapshot.
     * @param changes Changes relative to the project root.
     * @param ignored Ignored paths relative to the root (directories end with '/').
     */
    void set_vcs_changes(const std::vector<git_change_t>& changes, const QStringList& ignored = {});

    /**
     * @brief Returns how a path is marked (own mark, else inherited from the nearest marked parent;
     *        cmake-build-* directories are excluded automatically like in reference).
     * @param path Absolute path.
     * @return Mark.
     */
    e_dir_mark mark_of(const QString& path) const;

    /**
     * @brief Returns the mark set on exactly this path (no inheritance).
     * @param path Absolute path.
     * @return Mark.
     */
    e_dir_mark own_mark(const QString& path) const;

    /**
     * @brief Marks a path ("Mark Directory As") and stores it in .tside/directories.json.
     * @param path Absolute path.
     * @param mark New mark (none removes it).
     */
    void set_mark(const QString& path, e_dir_mark mark);

    /** @brief Collapses every node except the root. */
    void collapse_all_nodes();

    /** @brief Expands every already loaded directory node. */
    void expand_all_nodes();

    /**
     * @brief Expands the selected directories and all their descendants, loading them as needed
     *        (the reference "Expand Selected").
     */
    void expand_selected();

    /**
     * @brief Sets the reference option "Open Files with Single Click".
     * @param enabled True to open a file as soon as it is clicked.
     */
    void set_open_files_with_single_click(bool enabled);

    /**
     * @brief Returns the "Open Files with Single Click" option.
     * @return True if enabled.
     */
    bool open_files_with_single_click() const;

    /**
     * @brief Sets the reference option "Open Directories with Single Click".
     * @param enabled True to expand or collapse a directory when it is clicked.
     */
    void set_open_directories_with_single_click(bool enabled);

    /**
     * @brief Returns the "Open Directories with Single Click" option.
     * @return True if enabled.
     */
    bool open_directories_with_single_click() const;

    /**
     * @brief Shows or hides the "Scratches and Consoles" node (Appearance option).
     * @param visible True to show the node.
     */
    void set_scratches_visible(bool visible);

    /**
     * @brief Returns whether the "Scratches and Consoles" node is shown.
     * @return True if shown.
     */
    bool scratches_visible() const;

    /**
     * @brief Replaces the file system tree by another view pane (the reference "Solution" pane), or restores it.
     *
     * The builder is called with the cleared tree on set_root() and refresh() and adds its nodes with add_node().
     * @param builder Pane builder; empty restores the file system tree.
     */
    void set_view_builder(std::function<void(c_project_view*)> builder);

    /**
     * @brief Adds a node of an alternative view pane.
     * @param parent    Parent node (nullptr = top level).
     * @param text      Node text.
     * @param icon      Node icon.
     * @param path      File opened on activation (empty = none).
     * @param hint      Grey text after the node text.
     * @return New node.
     */
    QTreeWidgetItem* add_node(QTreeWidgetItem* parent, const QString& text, const QIcon& icon,
                              const QString& path = QString(), const QString& hint = QString());

signals:
    /**
     * @brief A file was double-clicked or activated with Enter.
     * @param path Absolute file path.
     */
    void file_activated(const QString& path);

    /**
     * @brief Right click on a node.
     * @param global_pos Global mouse position.
     */
    void context_menu_requested(const QPoint& global_pos);

    /**
     * @brief Files or folders were moved by drag & drop.
     * @param moves Old absolute path mapped to the new absolute path (directories included).
     */
    void paths_moved(const QHash<QString, QString>& moves);

    /**
     * @brief A drag & drop move or copy changed the file system (VCS status should be refreshed).
     */
    void files_transferred();

protected:
    /**
     * @brief Paints chevron expanders instead of the platform arrows.
     * @param painter Painter.
     * @param rect    Branch area.
     * @param index   Model index of the row.
     */
    void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override;

    /**
     * @brief Paints the selection as one rounded bar across the row (IntelliJ), then the row itself.
     * @param painter Painter.
     * @param option  Style options.
     * @param index   Row index.
     */
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    /**
     * @brief Handles Enter (open file) and Delete forwarding.
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override;

    /**
     * @brief Tracks the hovered row for the reference hover bar (Tree.hoverBackground).
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

    /**
     * @brief Closes the speed search before a click is handled, as the reference does.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Clears the hovered row when the cursor leaves the viewport and shows tooltips of truncated names.
     * @param event Viewport event.
     * @return True if the event was handled.
     */
    bool viewportEvent(QEvent* event) override;

    /**
     * @brief Closes the speed search when the tree loses focus.
     * @param event Focus event.
     */
    void focusOutEvent(QFocusEvent* event) override;

    /**
     * @brief Lists the MIME types the tree produces and accepts.
     * @return text/uri-list.
     */
    QStringList mimeTypes() const override;

    /**
     * @brief Describes dragged nodes as file URLs so other views and applications can use them.
     * @param items Dragged items.
     * @return MIME data with text/uri-list (nullptr if no item has a path).
     */
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;

    /**
     * @brief Offers move and copy for drags started in the tree.
     * @return Copy | Move.
     */
    Qt::DropActions supportedDropActions() const override;

    /**
     * @brief Starts a drag of the selected nodes without letting the model remove rows afterwards.
     * @param supported_actions Actions offered to the drop target.
     */
    void startDrag(Qt::DropActions supported_actions) override;

    /**
     * @brief Accepts drags carrying local file URLs.
     * @param event Drag event.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;

    /**
     * @brief Tracks the target folder, auto-expands and auto-scrolls like the reference.
     * @param event Drag event.
     */
    void dragMoveEvent(QDragMoveEvent* event) override;

    /**
     * @brief Clears the drop highlight.
     * @param event Leave event.
     */
    void dragLeaveEvent(QDragLeaveEvent* event) override;

    /**
     * @brief Moves or copies the dropped files into the target folder after confirmation.
     * @param event Drop event.
     */
    void dropEvent(QDropEvent* event) override;

private:
    /**
     * @brief Resolves the folder a drop at a viewport position goes into (files resolve to their parent).
     * @param pos Viewport position.
     * @return Directory item or nullptr.
     */
    QTreeWidgetItem* drop_folder_at(const QPoint& pos) const;

    /**
     * @brief Checks whether dropped entries may go into a folder.
     * @param sources Absolute source paths.
     * @param folder  Absolute target folder.
     * @param move    True for a move, false for a copy.
     * @return True if the drop is valid for every source.
     */
    bool can_drop(const QStringList& sources, const QString& folder, bool move) const;

    /**
     * @brief Extracts local file paths from drag data.
     * @param data MIME data.
     * @return Absolute, existing paths (nested duplicates removed).
     */
    static QStringList dropped_paths(const QMimeData* data);

    /**
     * @brief Shows the Move / Copy dialog and performs the transfer, asking about name clashes.
     * @param sources Absolute source paths.
     * @param folder  Proposed target folder.
     * @param move    True to move, false to copy.
     */
    void transfer(const QStringList& sources, const QString& folder, bool move);

    /**
     * @brief Sets the highlighted drop target row and repaints.
     * @param item Target item or nullptr.
     */
    void set_drop_target(QTreeWidgetItem* item);

    /**
     * @brief Computes the node bounds of a row (icon, name and hint, without the indentation), like a tree path bounds.
     * @param index Item index.
     * @return Node rectangle in viewport coordinates.
     */
    QRect node_rect(const QModelIndex& index) const;

    /**
     * @brief Paints the drag image: one unselected row per dragged node, as the reference drag image.
     * @param items Dragged items.
     * @return Drag pixmap with a transparent background.
     */
    QPixmap drag_pixmap(const QList<QTreeWidgetItem*>& items) const;

    /**
     * @brief Fills a directory node with its children.
     * @param item Directory item.
     */
    void populate(QTreeWidgetItem* item);

    /**
     * @brief Creates an item for a file system entry.
     * @param parent Parent item.
     * @param path   Absolute path.
     * @return New item.
     */
    QTreeWidgetItem* create_item(QTreeWidgetItem* parent, const QString& path);

    /**
     * @brief Applies VCS colours to an item.
     * @param item Item to colour.
     */
    void apply_vcs_color(QTreeWidgetItem* item) const;

    /**
     * @brief Selects the next visible row matching the speed search text and updates the popup.
     * @param from      Row to start at.
     * @param direction 1 to search downwards, -1 upwards.
     * @param inclusive True if the start row itself may match.
     */
    void speed_search_find(const QModelIndex& from, int direction, bool inclusive);

    /**
     * @brief Hides the speed search popup and forgets the typed text.
     */
    void close_speed_search();

public:
    /**
     * @brief Returns the matched character ranges of a name for the current speed search text.
     * @param name Node name.
     * @return Pairs of start and length; empty when the speed search is inactive or the name does not match.
     */
    QList<QPair<int, int>> speed_search_fragments(const QString& name) const;

    /**
     * @brief Returns the row under the mouse cursor.
     * @return Hovered index (invalid if none).
     */
    QModelIndex hovered_index() const;

private:
    QString m_root;                          ///< Project root.
    QFileSystemWatcher* m_watcher = nullptr; ///< Watches loaded directories.
    QHash<QString, e_change_kind> m_vcs;     ///< Absolute path → change kind.
    QHash<QString, e_dir_mark> m_marks;      ///< Absolute path → explicit mark.
    QStringList m_ignored;                   ///< Absolute ignored paths (directories without trailing '/').
    QPersistentModelIndex m_drop_target;     ///< Row under the cursor highlighted as drop target during a drag.
    bool m_single_click_files = false;       ///< "Open Files with Single Click" (reference default: off).
    bool m_single_click_directories = false; ///< "Open Directories with Single Click" (reference default: off).
    bool m_show_scratches = true;            ///< "Scratches and Consoles" (reference default: on).
    std::function<void(c_project_view*)> m_view_builder; ///< Alternative view pane (empty = file system).
    QPersistentModelIndex m_hover;           ///< Row under the mouse cursor.
    QString m_search;                        ///< Speed search text (empty when inactive).
    QWidget* m_search_popup = nullptr;       ///< Speed search popup shown above the tree.
};

} // namespace ts_ide
