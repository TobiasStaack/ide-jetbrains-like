/**
 * @file lsp/inline_rename.h
 * @brief In-place rename (the reference VariableInplaceRenamer): the occurrences in the editor are edited together,
 *        Enter commits through the language server, Escape restores, Shift+F6 opens the dialog.
 */
#pragma once

#include <QList>
#include <QObject>
#include <QPair>
#include <QTextCursor>
#include <functional>

class QLabel;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief One running in-place rename.
 */
class c_inline_rename : public QObject
{
    Q_OBJECT

public:
    /** @brief Called with the new name and the document position of the primary occurrence on commit. */
    using commit_fn = std::function<void(const QString& new_name, int position)>;
    /** @brief Called when Shift+F6 asks for the dialog (after the text was restored). */
    using dialog_fn = std::function<void()>;

    /**
     * @brief Starts the session.
     * @param editor   Editor.
     * @param ranges   Occurrences in the editor as (start, end) positions; the one containing the caret is primary.
     * @param old_name Current name.
     * @param commit   Commit callback.
     * @param dialog   Dialog callback.
     */
    c_inline_rename(c_code_editor* editor, const QList<QPair<int, int>>& ranges, const QString& old_name,
                    commit_fn commit, dialog_fn dialog);

    /**
     * @brief Returns the session running in an editor.
     * @param editor Editor.
     * @return Session or null.
     */
    static c_inline_rename* active(c_code_editor* editor);

    /** @brief Restores the old name and ends the session. */
    void cancel();

    /** @brief Commits the typed name and ends the session. */
    void finish();

    /**
     * @brief Returns the name currently typed in the primary occurrence.
     * @return Name.
     */
    QString current_name() const;

protected:
    /**
     * @brief Handles Enter, Escape and Shift+F6 in the editor.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /**
     * @brief Start/end cursors of one occurrence (start keeps its position on insert).
     */
    struct occurrence_t
    {
        QTextCursor start; ///< Start.
        QTextCursor end;   ///< End.
    };

    c_code_editor* m_editor;           ///< Editor.
    QList<occurrence_t> m_occurrences; ///< Occurrences; index 0 is primary.
    QString m_old_name;                ///< Name before the rename.
    commit_fn m_commit;                ///< Commit callback.
    dialog_fn m_dialog;                ///< Dialog callback.
    QLabel* m_hint = nullptr;          ///< "Press Shift+F6 to show dialog with more options" hint.
    bool m_syncing = false;            ///< True while mirroring (ignores own edits).
    bool m_done = false;               ///< Session ended.
    bool m_outside_edit = false;       ///< An edit outside the primary occurrence happened.

    /** @brief Copies the primary text into the other occurrences and refreshes the highlight. */
    void sync();
    /**
     * @brief Writes a text into every occurrence.
     * @param text Text.
     */
    void set_all(const QString& text);
    /** @brief Removes the highlight, the hint and the filter, and deletes the session later. */
    void end();
};

} // namespace ts_ide
