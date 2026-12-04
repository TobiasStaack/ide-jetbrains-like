/**
 * @file views/bookmarks_view.h
 * @brief "Bookmarks" tool window: bookmark lists of line and file bookmarks, persisted per project.
 */
#pragma once

#include <QTreeWidget>
#include <vector>

class QMenu;

namespace ts_ide
{

/**
 * @brief One line bookmark (line 0 = a file bookmark).
 */
struct bookmark_t
{
    QString file;        ///< Absolute file path.
    int line = 0;        ///< 1-based line, 0 for a file bookmark.
    QString description; ///< Optional user description.
};

/**
 * @brief A named bookmark list; the default list receives toggled bookmarks.
 */
struct bookmark_list_t
{
    QString name;                      ///< List name.
    bool is_default = false;           ///< Receives new bookmarks.
    std::vector<bookmark_t> bookmarks; ///< Bookmarks in insertion order.
};

/**
 * @brief Tree of bookmark lists, like the reference BookmarksView.
 */
class c_bookmarks_view : public QTreeWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_bookmarks_view(QWidget* parent = nullptr);

    /**
     * @brief Loads the bookmarks of a project from ".tside/bookmarks.json".
     * @param root Project root (empty = no project, nothing persisted).
     */
    void set_project(const QString& root);

    /**
     * @brief Adds a bookmark to the default list, or removes an existing bookmark on that line.
     * @param file Absolute file path.
     * @param line 1-based line (0 = bookmark the file).
     * @return True if a bookmark was added, false if one was removed.
     */
    bool toggle(const QString& file, int line);

    /**
     * @brief Returns the bookmarked lines of a file (for gutter icons).
     * @param file Absolute file path.
     * @return 1-based line numbers.
     */
    QList<int> lines_of(const QString& file) const;

    /** @brief Asks for a name and creates a new bookmark list ("Create Bookmark List..."). */
    void create_list();

    /** @brief Renames the selected list or edits the description of the selected bookmark ("Edit"). */
    void edit_selected();

    /** @brief Removes the selected bookmarks or lists. */
    void delete_selected();

    /**
     * @brief Selects the bookmark nearest to a file location ("Select Opened File").
     * @param file Absolute file path.
     * @param line 1-based caret line.
     */
    void select_location(const QString& file, int line);

    /**
     * @brief Returns whether "Edit" applies, like the reference NodeEditAction: exactly one selected list or bookmark.
     * @return True if the selection can be edited.
     */
    bool can_edit_selected() const;

    /**
     * @brief Returns whether a file is bookmarked, like the reference BookmarksSelectInTarget.canSelect().
     * @param file Absolute file path.
     * @return True if a bookmark of the file (or of a bookmarked ancestor directory) exists.
     */
    bool contains_file(const QString& file) const;

    /**
     * @brief Appends the view's gear options (the reference "Bookmarks.ToolWindow.GearActions").
     * @param menu Options menu.
     */
    void add_options(QMenu* menu);

signals:
    /**
     * @brief Emitted when a bookmark is opened.
     * @param file Absolute file path.
     * @param line 1-based line (0 = file).
     */
    void location_activated(const QString& file, int line);

    /** @brief Emitted whenever bookmarks are added, removed or edited. */
    void bookmarks_changed();

protected:
    /**
     * @brief Paints the reference empty text while there are no bookmarks.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Handles Delete (remove) and F2 (edit).
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override;

private:
    /** @brief Rebuilds the tree from m_lists, keeping expanded lists. */
    void rebuild();

    /** @brief Writes the lists to ".tside/bookmarks.json". */
    void save() const;

    /**
     * @brief Returns the text of a line of a file (trimmed) for the node presentation.
     * @param file Absolute file path.
     * @param line 1-based line.
     * @return Line text or empty.
     */
    static QString line_text(const QString& file, int line);

    /** @brief Returns the default list, creating it (named after the project) if needed. */
    bookmark_list_t& default_list();

    QString m_root;                       ///< Project root.
    std::vector<bookmark_list_t> m_lists; ///< Bookmark lists.
    bool m_group_by_file = false;         ///< Gear option "Group Line Bookmarks by File".
    bool m_single_click = false;          ///< Gear option "Navigate with Single Click".
};

} // namespace ts_ide
