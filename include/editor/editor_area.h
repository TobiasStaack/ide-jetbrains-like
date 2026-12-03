/**
 * @file editor/editor_area.h
 * @brief Editor island: tab strip, stacked code editors and the empty-state hints.
 */
#pragma once

#include "widgets/island.h"

#include <QStringList>

class QTabBar;
class QStackedWidget;

namespace ts_ide
{

class c_code_editor;
class c_flat_button;

/**
 * @brief Manages open files as tabs, like IntelliJ's editor splitter (single split).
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
     * @param index Tab index.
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
     * @brief Activates the next or previous tab (wrapping around).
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
     * @brief Inserts a widget between the tab strip and the editors (used for the find bar).
     * @param widget Widget to insert; ownership is transferred.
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
     * @brief Accepts dragged files.
     * @param event Drag enter event.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;

    /**
     * @brief Opens dropped files.
     * @param event Drop event.
     */
    void dropEvent(QDropEvent* event) override;

private:
    /**
     * @brief Updates tab title (unsaved marker) of an editor.
     * @param editor Editor whose tab changed.
     */
    void update_tab_title(c_code_editor* editor);

    /**
     * @brief Shows the tab context menu (Close, Close Others, Close All).
     * @param pos Position in tab bar coordinates.
     */
    void show_tab_menu(const QPoint& pos);

    QTabBar* m_tabs = nullptr;         ///< Tab strip.
    QStackedWidget* m_stack = nullptr; ///< Page 0 = empty state, then editors.
    QWidget* m_tab_row = nullptr;      ///< Row containing the tab strip.
    c_flat_button* m_kebab = nullptr;  ///< "More" button on the right of the tabs.
    QStringList m_recent;              ///< Recently opened files.
    bool m_line_numbers = true;        ///< Line numbers visible in new editors.
    int m_zoom = 0;                    ///< Accumulated zoom delta for new editors.
};

} // namespace ts_ide
