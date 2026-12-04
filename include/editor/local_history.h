/**
 * @file editor/local_history.h
 * @brief The reference Local History: file revisions recorded on open and save, project labels, and the
 *        "Local History for <file>" dialog with a revision list and the diff against the current text.
 */
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

#include <functional>

class QWidget;

namespace ts_ide
{

/**
 * @brief One stored revision or label.
 */
struct local_revision_t
{
    QDateTime time;        ///< Time of the revision.
    QString label;         ///< Label text (labels only) or the action that created the revision.
    QString file;          ///< Stored content file (empty for labels).
    bool is_label = false; ///< True for a "Put Label" entry.
};

/**
 * @brief File based local history store under the XDG data directory.
 */
class c_local_history
{
public:
    /**
     * @brief Records a revision if the text differs from the newest stored one.
     * @param path   File path.
     * @param text   Content.
     * @param action What caused the revision (shown in the list, e.g. "Saved").
     * @return True if a revision was written.
     */
    static bool record(const QString& path, const QString& text, const QString& action);

    /**
     * @brief Adds a label to every file of a project (the reference labels are project wide).
     * @param root  Project root.
     * @param label Label text.
     */
    static void put_label(const QString& root, const QString& label);

    /**
     * @brief Returns revisions and the labels of the file's project, newest first.
     * @param path File path.
     * @param root Project root (labels of this project are merged in).
     * @return Entries.
     */
    static QList<local_revision_t> revisions(const QString& path, const QString& root);

    /**
     * @brief Reads a stored revision.
     * @param revision Revision.
     * @return Content.
     */
    static QString content(const local_revision_t& revision);

    /**
     * @brief Shows the "Local History for <file>" dialog.
     * @param parent       Parent widget.
     * @param path         File path.
     * @param root         Project root.
     * @param current      Current text.
     * @param first_line   First line of a selection to restrict to (0 = whole file).
     * @param last_line    Last line of the selection.
     * @param on_revert    Called with the revision text when the user clicks "Revert".
     */
    static void show_dialog(QWidget* parent, const QString& path, const QString& root, const QString& current,
                            int first_line, int last_line, std::function<void(const QString&)> on_revert);

private:
    /**
     * @brief Directory of a file's revisions.
     * @param path File path.
     * @return Directory path.
     */
    static QString directory(const QString& path);
};

} // namespace ts_ide
