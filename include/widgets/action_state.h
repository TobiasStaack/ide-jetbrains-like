/**
 * @file widgets/action_state.h
 * @brief Live enabled states of tool window toolbar buttons, following the reference AnAction.update() rules.
 */
#pragma once

#include <functional>

class QAbstractButton;
class QObject;
class QAbstractItemView;
class QTreeWidget;
class QTreeWidgetItem;

namespace ts_ide
{

/**
 * @brief Re-runs an update function whenever the model or the selection of a view changes, and once right away.
 *
 * This is the equivalent of the reference action system calling update() on every toolbar refresh: rows inserted,
 * removed, reset or moved and selection or current item changes all trigger the update.
 * @param view   View whose model and selection are observed.
 * @param update Function that applies the button states.
 */
void bind_view_state(QAbstractItemView* view, const std::function<void()>& update);

/**
 * @brief Disconnects every state binding made below a widget, so no update runs while its widgets are destroyed.
 * @param root Object whose descendants' bindings are released (call it first in the owner's destructor).
 */
void release_view_states(QObject* root);

/**
 * @brief Binds Expand All / Collapse All to the reference DefaultTreeExpander rule.
 *
 * DefaultTreeExpander.canExpand() and canCollapse() are isEnabled(tree) = the tree is showing and has rows, so both
 * buttons are enabled exactly while the tree has at least one row.
 * @param view     Tree or list whose rows are counted.
 * @param expand   Expand All button, may be null.
 * @param collapse Collapse All button, may be null.
 */
void bind_tree_expander(QAbstractItemView* view, QAbstractButton* expand, QAbstractButton* collapse);

/**
 * @brief Returns whether the reference OccurenceNavigatorSupport finds an occurrence after or before the selection.
 *
 * Without a selection the walk starts at the invisible root, so "next" finds the first occurrence and "previous"
 * finds none. The walk does not wrap around.
 * @param tree          Tree to walk in depth-first preorder.
 * @param forward       Search after (true) or before (false) the current item.
 * @param is_occurrence Predicate that tells which nodes are occurrences (createDescriptorForNode() != null).
 * @return True if an occurrence exists in that direction.
 */
bool has_occurrence(const QTreeWidget* tree, bool forward,
                    const std::function<bool(const QTreeWidgetItem*)>& is_occurrence);

/**
 * @brief Binds Previous / Next Occurrence buttons to has_occurrence() and keeps them updated live.
 * @param tree          Tree whose occurrences are navigated.
 * @param previous      Previous Occurrence button, may be null.
 * @param next          Next Occurrence button, may be null.
 * @param is_occurrence Predicate that tells which nodes are occurrences.
 */
void bind_occurrences(QTreeWidget* tree, QAbstractButton* previous, QAbstractButton* next,
                      const std::function<bool(const QTreeWidgetItem*)>& is_occurrence);

} // namespace ts_ide
