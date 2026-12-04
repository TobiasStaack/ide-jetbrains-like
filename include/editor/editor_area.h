/**
 * @file editor/editor_area.h
 * @brief Editor island: tab strip, stacked code editors and the empty-state hints.
 */
#pragma once

#include <functional>

#include "editor/editor_split.h"
#include "widgets/island.h"

#include <QHash>
#include <QPointer>
#include <QStringList>

class QMimeData;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief Manages open files as tabs in one or more splits, like the reference's editor splitters.
 *
 * Tabs can be reordered inside a strip, dragged into another split's strip, dropped on an editor's edge to
 * create a new split, or dropped outside every window to float in a separate editor window.
 */
class c_editor_area : public c_island
{
    Q_OBJECT

public:
    /**
     * @brief Creates the editor area.
     * @param parent Owning widget.
     */
    explicit c_editor_area(QWidget* parent = nullptr);

    /**
     * @brief Opens a non-code page (e.g. a table data editor) in an editor tab, or activates its tab.
     *
     * The tab is a read-only c_code_editor whose path is the pseudo path @p key; @p page covers its whole area. The
     * tab title is the file name of @p key. The editor property "tab_svg" selects the tab icon.
     *
     * @param key    Unique pseudo path of the page (not a real file).
     * @param create Creates the page widget when no tab for @p key is open; it is reparented to the tab.
     * @param svg    Icon resource name for the tab.
     * @return The editor hosting the page, or nullptr when @p create returned nullptr.
     */
    c_code_editor* open_page(const QString& key, const std::function<QWidget*()>& create, const QString& svg);

    /**
     * @brief Opens a file (or activates its tab when already open).
     * @param path Absolute file path.
     * @return The editor showing the file, or nullptr if it could not be read.
     */
    c_code_editor* open_file(const QString& path);

    /**
     * @brief Returns the editor of the active tab.
     * @return Active editor or nullptr.
     */
    c_code_editor* current_editor() const;

    /**
     * @brief Returns the number of tabs in the active editor window (split).
     * @return Tab count, 0 without an active window.
     */
    int current_tab_count() const;

    /**
     * @brief Returns all open editors in tab order.
     * @return Editors.
     */
    QList<c_code_editor*> editors() const;

    /**
     * @brief Saves every modified editor.
     * @return Number of files that failed to save.
     */
    int save_all();

    /**
     * @brief Closes one tab (asks to save unsaved changes).
     * @param index Index into editors().
     * @return True if the tab was closed.
     */
    bool close_tab(int index);

    /**
     * @brief Re-applies Settings › Editor options to all editors and tabs.
     */
    void apply_options();

    /**
     * @brief Closes the oldest unmodified tabs beyond Settings › Editor Tabs › Tab limit.
     */
    void enforce_tab_limit();

    /**
     * @brief Closes every tab.
     * @return True if all tabs were closed.
     */
    bool close_all();

    /**
     * @brief Activates the next or previous tab of the current split (wrapping around).
     * @param forward True for next, false for previous.
     */
    void cycle_tab(bool forward);

    /**
     * @brief Returns recently opened files, newest first.
     * @return Absolute paths.
     */
    QStringList recent_files() const;

    /**
     * @brief Reloads every unmodified editor from disk.
     */
    void reload_from_disk();

    /**
     * @brief Applies a zoom delta to all editors.
     * @param delta Pixel delta (0 resets).
     */
    void zoom_all(int delta);

    /**
     * @brief Shows or hides line numbers in all editors.
     * @param visible True to show.
     */
    void set_line_numbers_visible(bool visible);

    /**
     * @brief Returns whether line numbers are visible.
     * @return Visibility flag.
     */
    bool line_numbers_visible() const;

    /**
     * @brief Inserts a widget between the tab strip and the editors of the current split (the find bar).
     * @param widget Widget to insert; ownership is transferred. It follows the current split.
     */
    void insert_top_widget(QWidget* widget);

signals:
    /**
     * @brief The active editor changed.
     * @param editor New active editor (nullptr when no tab is open).
     */
    void current_editor_changed(c_code_editor* editor);

    /**
     * @brief Caret of the active editor moved.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void caret_moved(int line, int column);

    /**
     * @brief Right click inside an editor.
     * @param global_pos Global position.
     */
    void editor_context_menu_requested(const QPoint& global_pos);

    /**
     * @brief An editor was saved.
     * @param path Saved file.
     */
    void file_saved(const QString& path);

    /**
     * @brief A new editor was created for a file (code insight attaches here).
     * @param editor Editor.
     */
    void editor_created(c_code_editor* editor);

    /**
     * @brief The ▶ marker in an editor gutter was clicked.
     * @param path       File of the editor.
     * @param global_pos Position for the popup.
     */
    void run_marker_clicked(const QString& path, const QPoint& global_pos);

protected:
    /**
     * @brief Accepts dragged files outside of the splits (for example over the find bar).
     * @param event Drag enter event.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;

    /**
     * @brief Opens dropped files in the current split.
     * @param event Drop event.
     */
    void dropEvent(QDropEvent* event) override;

    /**
     * @brief Keeps page widgets of open_page() tabs as large as their host editors.
     * @param watched Host editor.
     * @param event   Event.
     * @return False (the event continues).
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    friend class c_editor_split;
    friend class c_editor_tab_bar;
    friend class c_editor_window;

    /**
     * @brief State of a tab drag started by this area.
     */
    struct tab_drag_t
    {
        QPointer<c_editor_split> source; ///< Split the tab was dragged from.
        QPointer<c_code_editor> editor;  ///< Dragged editor.
        bool dropped = false;            ///< A split accepted the drop.
        bool active = false;             ///< The drag is running (split removal is deferred until it ends).
        int tab_width = 0;               ///< Width of the dragged tab, used for the drop slot in a strip.
    };

    /**
     * @brief Creates a split and registers it.
     * @param parent Parent widget.
     * @return New split.
     */
    c_editor_split* create_split(QWidget* parent);

    /**
     * @brief Creates an editor for a file and connects it to the area.
     * @param path       Absolute file path.
     * @param share_with Editor whose document is shared (another view of the same file), or nullptr to load.
     * @return Editor, or nullptr if the file could not be read.
     */
    c_code_editor* create_editor(const QString& path, c_code_editor* share_with);

    /**
     * @brief Opens a file in a split.
     * @param split          Target split.
     * @param path           File path.
     * @param index          Tab insertion index, -1 appends.
     * @param use_open_split True to activate the file in another split instead when it is open there.
     * @return Editor showing the file or nullptr.
     */
    c_code_editor* open_in(c_editor_split* split, const QString& path, int index, bool use_open_split);

    /**
     * @brief Returns the split that shows an editor.
     * @param editor Editor.
     * @return Split or nullptr.
     */
    c_editor_split* split_of(const c_code_editor* editor) const;

    /**
     * @brief Returns another editor showing the same document.
     * @param editor Editor.
     * @return Other view or nullptr.
     */
    c_code_editor* twin_of(const c_code_editor* editor) const;

    /**
     * @brief Closes an editor (asks to save unsaved changes unless another view keeps the document).
     * @param editor Editor.
     * @return True if the editor was closed.
     */
    bool close_editor(c_code_editor* editor);

    /**
     * @brief Makes a split the current one and moves the top widget into it.
     * @param split Split.
     */
    void set_current_split(c_editor_split* split);

    /**
     * @brief Creates a new split next to another one.
     * @param target Existing split.
     * @param zone   Side (left, right, top or bottom).
     * @return New empty split.
     */
    c_editor_split* split_at(c_editor_split* target, e_drop_zone zone);

    /**
     * @brief Puts a widget at the place of another one in the split tree.
     * @param old         Widget to replace.
     * @param replacement Replacement.
     */
    void replace_node(QWidget* old, QWidget* replacement);

    /**
     * @brief Removes empty splits like the reference (the last split of the main window stays).
     */
    void remove_empty_splits();

    /**
     * @brief Moves or copies an editor into a split.
     * @param editor Editor.
     * @param to     Target split.
     * @param index  Tab insertion index, -1 appends.
     * @param copy   True to keep the editor in its split and open another view in the target.
     */
    void move_editor(c_code_editor* editor, c_editor_split* to, int index, bool copy);

    /**
     * @brief Opens an editor in a new split beside its own one (tab menu "Split Right" and friends).
     * @param editor Editor.
     * @param zone   Side of the new split.
     * @param copy   True to keep the editor in its split.
     */
    void split_editor(c_code_editor* editor, e_drop_zone zone, bool copy);

    /**
     * @brief Runs the drag of a tab.
     * @param split    Source split.
     * @param index    Tab index.
     */
    void start_tab_drag(c_editor_split* split, int index);

    /**
     * @brief Moves the floating drag image to the cursor and picks the image for the widget under it.
     */
    void update_drag_image();

    /**
     * @brief Returns whether a drag carries an editor tab or files.
     * @param mime Drag data.
     * @return True if the editor area can take it.
     */
    bool accepts_drop(const QMimeData* mime) const;

    /**
     * @brief Returns the effective drop zone of a drag over a split.
     * @param split Split under the cursor.
     * @param pos   Position in split coordinates.
     * @param mime  Drag data.
     * @param copy  True when the copy modifier is held.
     * @return Zone, e_drop_zone::none when the drop would not change anything.
     */
    e_drop_zone drop_zone(c_editor_split* split, const QPoint& pos, const QMimeData* mime, bool copy) const;

    /**
     * @brief Performs a drop on a split.
     * @param split Split under the cursor.
     * @param zone  Zone from drop_zone().
     * @param index Tab insertion index for e_drop_zone::tabs.
     * @param mime  Drag data.
     * @param copy  True when the copy modifier is held.
     */
    void drop(c_editor_split* split, e_drop_zone zone, int index, const QMimeData* mime, bool copy);

    /**
     * @brief Moves or copies an editor into a new floating editor window at the cursor.
     * @param editor Editor.
     * @param copy   True to keep the editor in its split.
     */
    void float_editor(c_code_editor* editor, bool copy);

    /**
     * @brief Closes every editor of a floating window.
     * @param window Window.
     * @return True if all editors were closed.
     */
    bool close_window(c_editor_window* window);

    /**
     * @brief Updates tab title (unsaved marker) of an editor.
     * @param editor Editor whose tab changed.
     */
    void update_tab_title(c_code_editor* editor);

    QWidget* m_host = nullptr;           ///< Holds the root of the main window's split tree.
    QList<c_editor_split*> m_splits;     ///< All splits, including those of floating windows.
    c_editor_split* m_current = nullptr; ///< Split that receives open_file() and the top widget.
    QHash<QObject*, QWidget*> m_pages;   ///< open_page() host editors and their pages.
    QPointer<QWidget> m_top_widget;      ///< Widget shown above the editors of the current split.
    tab_drag_t m_drag;                   ///< Tab drag in progress.
    QWidget* m_drag_window = nullptr;    ///< Floating drag image window, created on the first drag.
    QPixmap m_drag_preview;              ///< Drag image while not over an editor split (editor snapshot).
    QPixmap m_drag_label;                ///< Drag image while over an editor split (tab label).
    QStringList m_recent;                ///< Recently opened files.
    bool m_line_numbers = true;          ///< Line numbers visible in new editors.
    int m_zoom = 0;                      ///< Accumulated zoom delta for new editors.
};

} // namespace ts_ide
