/**
 * @file vcs/git_log_filters.h
 * @brief Value choosers of the Log filters: the reference MultilinePopupBuilder ("Select…"), the "Select Period"
 *        dialog of the Date filter and the VcsStructureChooser of the Paths filter.
 */
#pragma once

#include <QDate>
#include <QStringList>

class QWidget;

namespace ts_ide
{

/**
 * @brief Shows the multi-line value popup below a widget: one value per line or separated by "|".
 * @param anchor      Widget the popup opens below.
 * @param values      Current values; receives the new values.
 * @param completions Values offered while typing.
 * @return True if the values were confirmed (Ctrl+Enter or a click outside).
 */
bool edit_filter_values(QWidget* anchor, QStringList& values, const QStringList& completions);

/**
 * @brief Shows the "Select Period" dialog of the Date filter.
 * @param parent Owner.
 * @param after  Since date (invalid = open); receives the choice.
 * @param before Until date (invalid = open); receives the choice.
 * @return True if confirmed.
 */
bool select_period(QWidget* parent, QDate& after, QDate& before);

/**
 * @brief Shows the folder chooser of the Paths filter ("Select Folders to Filter").
 * @param parent Owner.
 * @param root   Repository root.
 * @param paths  Selected paths relative to the root; receives the choice.
 * @return True if confirmed.
 */
bool select_folders(QWidget* parent, const QString& root, QStringList& paths);

} // namespace ts_ide
