/**
 * @file editor/platform_actions.h
 * @brief Language independent editor actions of the reference platform: navigation history (Back, Forward, Last
 *        Edit Location, Recent Locations), Recent Files, clipboard history (Paste from History), Extend / Shrink
 *        Selection and the folding actions of the Code menu and the editor popup.
 */
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

#include <functional>

namespace ts_ide
{

class c_code_editor;
class c_editor_area;
class c_find_in_files;

/**
 * @brief One remembered caret place.
 */
struct nav_place_t
{
    QString path;      ///< Absolute file path.
    int line = 1;      ///< 1-based line.
    int column = 1;    ///< 1-based column.
    bool edit = false; ///< True if the place was recorded by a document change.
};

/**
 * @brief Handles the platform editor actions and owns the navigation and clipboard histories.
 */
class c_platform_actions : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the handler and starts tracking the editors of an editor area.
     * @param editors Editor area of the window.
     * @param root    Project root used for relative paths in popups.
     */
    c_platform_actions(c_editor_area* editors, const QString& root);

    /**
     * @brief Sets the project root used for relative paths in popups.
     * @param root Project root.
     */
    void set_root(const QString& root);

    /**
     * @brief Callback type of the syntactic selection ranges: receives the nested (start, end) document ranges
     *        around a position, innermost first (empty when no language server answers).
     */
    using selection_ranges_t = std::function<void(c_code_editor* editor, int position,
                                                  std::function<void(const QVector<QPair<int, int>>&)> done)>;

    /**
     * @brief Sets the language server source of Extend Selection (textDocument/selectionRange).
     * @param provider Provider.
     */
    void set_selection_range_provider(selection_ranges_t provider) { m_selection_ranges = std::move(provider); }

    /**
     * @brief Returns the Find in Files popup, creating it on first use.
     * @return Popup (owned by the window).
     */
    c_find_in_files* find_in_files();

    /**
     * @brief Runs an action if it belongs to this handler.
     * @param id Action identifier.
     * @return True if the action was handled.
     */
    bool handle(const QString& id);

    /**
     * @brief Tells whether Back has a place to go to, like the reference IdeDocumentHistory.isBackAvailable().
     * @return True if the back stack is not empty.
     */
    bool can_go_back() const { return !m_back.isEmpty(); }

    /**
     * @brief Tells whether Forward has a place to go to, like the reference IdeDocumentHistory.isForwardAvailable().
     * @return True if the forward stack is not empty.
     */
    bool can_go_forward() const { return !m_forward.isEmpty(); }

    /**
     * @brief Tells whether Last Edit Location has an earlier place, like isNavigatePreviousChangeAvailable().
     * @return True if an earlier edit location exists.
     */
    bool can_go_last_edit() const { return !m_edits.isEmpty() && m_edit_index != 0; }

    /**
     * @brief Tells whether Next Edit Location has a later place, like isNavigateNextChangeAvailable().
     * @return True if a later edit location exists.
     */
    bool can_go_next_edit() const { return m_edit_index >= 0 && m_edit_index < m_edits.size() - 1; }

    /**
     * @brief Returns the global clipboard history, newest first.
     * @return Copied texts.
     */
    static QStringList clipboard_history();

    /**
     * @brief Returns the smallest syntactic range strictly containing [start, end).
     * @param text  Document text.
     * @param start Selection start.
     * @param end   Selection end.
     * @param out_start Receives the new start.
     * @param out_end   Receives the new end.
     * @return False if the whole document is already selected.
     */
    static bool extend_range(const QString& text, int start, int end, int& out_start, int& out_end);

signals:
    /**
     * @brief Search Everywhere should open on a tab.
     * @param scope Scope index (see e_search_scope).
     */
    void search_requested(int scope);

private:
    /**
     * @brief Connects the caret and document signals of a new editor.
     * @param editor Editor.
     */
    void track(c_code_editor* editor);

    /**
     * @brief Records a caret move, pushing the previous place when the move is a jump.
     * @param editor Editor whose caret moved.
     */
    void caret_changed(c_code_editor* editor);

    /**
     * @brief Opens a place without recording it as a new jump.
     * @param place Place to show.
     */
    void go_to(const nav_place_t& place);

    /**
     * @brief Returns the caret place of an editor.
     * @param editor Editor.
     * @return Place.
     */
    static nav_place_t place_of(c_code_editor* editor);

    /**
     * @brief Shows the Find in Files popup.
     * @param replace True for Replace in Files.
     */
    void show_find_in_files(bool replace);

    /** @brief Shows the Recent Files popup. */
    void show_recent_files();

    /**
     * @brief Shows the Recent Locations popup.
     * @param changed_only True for the "Recently Changed Locations" variant.
     */
    void show_recent_locations(bool changed_only);

    /** @brief Shows the Paste from History popup. */
    void show_paste_history();

    /**
     * @brief Runs a folding action on the current editor.
     * @param id Action identifier ("code.fold.*").
     * @return True if handled.
     */
    bool fold_action(const QString& id);

    /**
     * @brief Shows a c_list_popup centred in the upper part of the window.
     * @param popup Popup.
     */
    void show_centered(class c_list_popup* popup);

    c_editor_area* m_editors;                   ///< Editor area.
    QPointer<c_find_in_files> m_find_in_files;  ///< Find in Files popup.
    QString m_root;                             ///< Project root.
    QVector<nav_place_t> m_back;                ///< Back stack (newest last).
    QVector<nav_place_t> m_forward;             ///< Forward stack (newest last).
    QVector<nav_place_t> m_edits;               ///< Edit locations (newest last).
    int m_edit_index = -1;                      ///< Current position in m_edits while stepping with Last Edit Location.
    nav_place_t m_last;                         ///< Last seen caret place.
    QPointer<c_code_editor> m_last_editor;      ///< Editor of m_last.
    bool m_navigating = false;                  ///< Suppresses recording while Back/Forward move the caret.
    QVector<QPair<int, int>> m_selection_stack; ///< Selections before each Extend Selection.
    QPointer<c_code_editor> m_selection_editor; ///< Editor of m_selection_stack.
    selection_ranges_t m_selection_ranges;      ///< LSP selection ranges for Extend Selection.
    QPair<int, int> m_selection_result;         ///< Selection produced by the last Extend/Shrink Selection.
};

} // namespace ts_ide
