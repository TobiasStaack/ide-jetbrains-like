/**
 * @file editor/editor_split.h
 * @brief One editor split (tab strip plus stacked editors), its drag-aware tab bar and the floating editor window.
 */
#pragma once

#include <QPixmap>
#include <QTabBar>
#include <QWidget>

class QStackedWidget;
class QVBoxLayout;

namespace ts_ide
{

class c_code_editor;
class c_editor_area;
class c_editor_split;
class c_flat_button;

/**
 * @brief Region of a split that a dragged tab or dragged files would be dropped into.
 */
enum class e_drop_zone
{
    none,   ///< Not a valid drop position.
    tabs,   ///< Insert into the tab strip at the indicated position.
    center, ///< Add to this split.
    left,   ///< Create a new split on the left.
    right,  ///< Create a new split on the right.
    top,    ///< Create a new split above.
    bottom  ///< Create a new split below.
};

/**
 * @brief Editor tab strip with live reordering (QTabBar movable tabs) and drag out to other splits or windows.
 */
class c_editor_tab_bar : public QTabBar
{
    Q_OBJECT

public:
    /**
     * @brief Creates the tab bar.
     * @param split  Split that owns the tabs.
     * @param parent Parent widget.
     */
    c_editor_tab_bar(c_editor_split* split, QWidget* parent);

    /**
     * @brief Returns the tab index a drop at a position would insert before.
     * @param pos Position in tab bar coordinates.
     * @return Insertion index in [0, count()].
     */
    int insertion_index(const QPoint& pos) const;

    /**
     * @brief Shows the insertion marker of a drop in progress.
     *
     * A positive width opens an empty slot of that width at the index and shifts the following tabs, like the
     * drop placeholder tab of the reference. A width of 0 draws a thin line marker instead.
     *
     * @param index  Insertion index, or -1 to hide the marker.
     * @param width  Width of the slot in pixels, 0 for a line marker.
     * @param filled Whether the slot is filled with the drop area colour (only while the drop goes into the strip).
     */
    void set_drop_indicator(int index, int width = 0, bool filled = true);

    /**
     * @brief Paints a tab the way the reference's drag image shows it: icon and title without selection or close
     * button.
     * @param index Tab index.
     * @return Opaque image of the tab.
     */
    QPixmap label_image(int index) const;

private:
    /**
     * @brief Paints one tab: paint_tab_background() draws the state, the icon and title are placed at the
     * reference's insets.
     * @param painter Painter on the tab bar or a drag image.
     * @param option  Tab options with the final rectangle.
     * @param index   Tab index.
     */
    void draw_tab(QPainter& painter, QStyleOptionTab option, int index) const;

    /**
     * @param index Tab index.
     * @return Font of the tab title: italic for the preview tab.
     */
    QFont tab_font(int index) const;

    /**
     * @brief Paints the state background of a tab: the Islands pill or the underline of the other themes.
     * @param painter Painter.
     * @param option  Style option of the tab (rectangle and state).
     * @param box     Content box of the tab without the style sheet margins.
     */
    void paint_tab_background(QPainter& painter, const QStyleOptionTab& option, const QRect& box) const;

protected:
    /**
     * @brief Sizes a tab from the reference's insets: 8 px, icon, 4 px, title, 4 px, close button, 2 px, 8 px.
     * @param index Tab index.
     * @return Size of the tab including its style sheet margins.
     */
    QSize tabSizeHint(int index) const override;

    /**
     * @brief Remembers the pressed tab and its snapshot for a possible drag.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Reorders live inside the strip and starts a drag once the cursor leaves it.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

    /**
     * @brief Ends a pending press.
     * @param event Mouse event.
     */
    void mouseReleaseEvent(QMouseEvent* event) override;

    /**
     * @brief Paints the tabs and the drop insertion marker.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    c_editor_split* m_split = nullptr; ///< Owning split.
    QPoint m_press_pos;                ///< Mouse press position.
    int m_press_index = -1;            ///< Pressed tab, -1 when no drag is possible.
    int m_drop_index = -1;             ///< Insertion marker index, -1 when hidden.
    int m_drop_width = 0;              ///< Width of the drop slot, 0 for a line marker.
    bool m_drop_filled = true;         ///< Whether the drop slot is filled.

    /**
     * @brief Moves the tab button widgets of all tabs from an index on, to follow the drop slot.
     * @param index First shifted tab.
     * @param dx    Horizontal offset in pixels.
     */
    void shift_buttons(int index, int dx);
};

/**
 * @brief One split of the editor area: tab strip, stacked editors and the drop-zone overlay.
 */
class c_editor_split : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates an empty split.
     * @param area   Editor area that manages the split.
     * @param parent Parent widget.
     */
    c_editor_split(c_editor_area* area, QWidget* parent);

    /**
     * @brief Returns the managing editor area.
     * @return Editor area.
     */
    c_editor_area* area() const;

    /**
     * @brief Returns the tab strip.
     * @return Tab bar.
     */
    c_editor_tab_bar* tab_bar() const;

    /**
     * @brief Returns the number of open tabs.
     * @return Tab count.
     */
    int count() const;

    /**
     * @brief Returns the editor of a tab.
     * @param index Tab index.
     * @return Editor or nullptr.
     */
    c_code_editor* editor_at(int index) const;

    /**
     * @brief Returns the tab index of an editor.
     * @param editor Editor.
     * @return Index or -1.
     */
    int index_of(const c_code_editor* editor) const;

    /**
     * @brief Returns the tab index of a file.
     * @param path Absolute file path.
     * @return Index or -1.
     */
    int index_of_path(const QString& path) const;

    /**
     * @brief Returns the editor of the selected tab.
     * @return Editor or nullptr.
     */
    c_code_editor* current_editor() const;

    /**
     * @brief Selects a tab.
     * @param index Tab index.
     */
    void set_current(int index);

    /**
     * @brief Adds an editor as a tab and selects it.
     * @param editor Editor; it is reparented into the split.
     * @param index  Insertion index, -1 appends.
     */
    void insert_editor(c_code_editor* editor, int index = -1);

    /**
     * @brief Removes an editor's tab without deleting the editor.
     * @param editor Editor to remove.
     */
    void take_editor(c_code_editor* editor);

    /**
     * @brief Refreshes the tab title (modified marker, extension option) of an editor.
     * @param editor Editor.
     */
    void update_tab_title(c_code_editor* editor);

    /**
     * @brief Pins or unpins the tab of an editor; pinned tabs stay at the front and show the pin action.
     * @param editor Editor.
     * @param pinned True to pin.
     */
    void set_pinned(c_code_editor* editor, bool pinned);

    /**
     * @brief Marks the tab of an editor as the preview tab (italic title) or makes it permanent.
     * @param editor  Editor.
     * @param preview True for the preview state.
     */
    void set_preview(c_code_editor* editor, bool preview);

    /**
     * @param editor Editor.
     * @return True if the tab of the editor is pinned.
     */
    static bool is_pinned(const c_code_editor* editor);

    /**
     * @param editor Editor.
     * @return True if the tab of the editor is the preview tab.
     */
    static bool is_preview(const c_code_editor* editor);

    /**
     * @brief Switches the tab strip between the focused and unfocused style.
     * @param active True while focus is inside this split.
     */
    void set_active(bool active);

    /**
     * @brief Hosts a widget between the tab strip and the editors (the find bar).
     * @param widget Widget, reparented into the split.
     */
    void set_top_widget(QWidget* widget);

    /**
     * @brief Shows the drop-zone highlight or the tab insertion marker.
     * @param zone Zone to show, e_drop_zone::none hides the feedback.
     * @param pos  Cursor position in split coordinates (used for the tab marker).
     */
    void show_drop_feedback(e_drop_zone zone, const QPoint& pos);

    /**
     * @brief Returns the raw drop zone under a position.
     * @param pos Position in split coordinates.
     * @return Zone (never e_drop_zone::none).
     */
    e_drop_zone zone_at(const QPoint& pos) const;

    /**
     * @brief Routes drag and drop events of the split and its editors to the editor area.
     * @param editor Editor whose drag events are watched.
     */
    void watch_editor(c_code_editor* editor);
    /** @brief Applies the palette to the tab row and the tab bar style sheet; runs again after a theme switch. */
    void apply_palette();

    /**
     * @brief Puts the right tab action of an editor: the pin of a pinned tab, otherwise the close button.
     * @param editor Editor.
     */
    void update_tab_button(c_code_editor* editor);

    /**
     * @brief Shows the hidden tabs button only while some tabs do not fit, after the pending layout.
     */
    void update_overflow();

    /**
     * @brief Opens the list of the tabs that do not fit (the reference showMorePopup()).
     */
    void show_hidden_tabs();

protected:
    /**
     * @brief Accepts editor tabs and files.
     * @param event Drag enter event.
     */
    void dragEnterEvent(QDragEnterEvent* event) override;

    /**
     * @brief Updates the drop-zone feedback.
     * @param event Drag move event.
     */
    void dragMoveEvent(QDragMoveEvent* event) override;

    /**
     * @brief Hides the drop-zone feedback.
     * @param event Drag leave event.
     */
    void dragLeaveEvent(QDragLeaveEvent* event) override;

    /**
     * @brief Drops a tab or files into the zone under the cursor.
     * @param event Drop event.
     */
    void dropEvent(QDropEvent* event) override;

    /**
     * @brief Intercepts tab and file drags over the editors so the split handles them.
     * @param watched Editor or editor viewport.
     * @param event   Event.
     * @return True if the event was consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

    /**
     * @brief Keeps the overlay covering the split.
     * @param event Resize event.
     */
    void resizeEvent(QResizeEvent* event) override;

private:
    /**
     * @brief Shared handler for drag enter, move and drop.
     * @param event Drag or drop event.
     * @param pos   Cursor position in split coordinates.
     * @return True if the event was handled.
     */
    bool handle_drag(QDropEvent* event, const QPoint& pos);

    /**
     * @brief Shows the tab context menu.
     * @param pos Position in tab bar coordinates.
     */
    void show_tab_menu(const QPoint& pos);

    c_editor_area* m_area = nullptr;    ///< Managing editor area.
    QVBoxLayout* m_layout = nullptr;    ///< Tab row, optional top widget, editors.
    QWidget* m_tab_row = nullptr;       ///< Row containing the tab strip.
    c_editor_tab_bar* m_tabs = nullptr; ///< Tab strip.
    c_flat_button* m_kebab = nullptr;   ///< "More" button on the right of the tabs.
    c_flat_button* m_overflow = nullptr; ///< Hidden tabs button (the reference TabListAction).
    QStackedWidget* m_stack = nullptr;  ///< Page 0 = empty state, then editors.
    QWidget* m_overlay = nullptr;       ///< Drop-zone highlight.
};

/**
 * @brief Top-level window hosting editor splits that were dragged out of the main window.
 */
class c_editor_window : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the window.
     * @param area Editor area that manages its splits.
     */
    explicit c_editor_window(c_editor_area* area);

    /**
     * @brief Sets the root node (split or splitter) of the window.
     * @param root Root widget.
     */
    void set_root(QWidget* root);

protected:
    /**
     * @brief Closes the editors of the window, asking to save changes.
     * @param event Close event, ignored when the user cancels.
     */
    void closeEvent(QCloseEvent* event) override;

private:
    c_editor_area* m_area = nullptr; ///< Managing editor area.
};

} // namespace ts_ide
