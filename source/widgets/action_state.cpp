/**
 * @file widgets/action_state.cpp
 * @brief Implementation of the live toolbar button states.
 */
#include "widgets/action_state.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <QPointer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

namespace ts_ide
{

namespace
{

constexpr const char* k_context_name = "ts_action_state"; ///< Object name of the connection contexts.

} // namespace

void release_view_states(QObject* root)
{
    if (!root)
    {
        return;
    }
    const QList<QObject*> contexts =
        root->findChildren<QObject*>(QString::fromLatin1(k_context_name), Qt::FindChildrenRecursively);
    for (QObject* context : contexts)
    {
        delete context;
    }
}

void bind_view_state(QAbstractItemView* view, const std::function<void()>& update)
{
    if (!view || !view->model())
    {
        return;
    }
    auto* context = new QObject(view);
    context->setObjectName(QString::fromLatin1(k_context_name));
    QAbstractItemModel* model = view->model();
    QObject::connect(model, &QAbstractItemModel::rowsInserted, context, update);
    QObject::connect(model, &QAbstractItemModel::rowsRemoved, context, update);
    QObject::connect(model, &QAbstractItemModel::rowsMoved, context, update);
    QObject::connect(model, &QAbstractItemModel::modelReset, context, update);
    QObject::connect(model, &QAbstractItemModel::layoutChanged, context, update);
    QObject::connect(model, &QAbstractItemModel::dataChanged, context, update);
    if (QItemSelectionModel* selection = view->selectionModel())
    {
        QObject::connect(selection, &QItemSelectionModel::selectionChanged, context, update);
        QObject::connect(selection, &QItemSelectionModel::currentChanged, context, update);
    }
    update();
}

void bind_tree_expander(QAbstractItemView* view, QAbstractButton* expand, QAbstractButton* collapse)
{
    QPointer<QAbstractButton> expand_ptr(expand);
    QPointer<QAbstractButton> collapse_ptr(collapse);
    QPointer<QAbstractItemView> view_ptr(view);
    bind_view_state(view,
                    [view_ptr, expand_ptr, collapse_ptr]()
                    {
                        const bool rows = view_ptr && view_ptr->model() && view_ptr->model()->rowCount() > 0;
                        if (expand_ptr)
                        {
                            expand_ptr->setEnabled(rows);
                        }
                        if (collapse_ptr)
                        {
                            collapse_ptr->setEnabled(rows);
                        }
                    });
}

bool has_occurrence(const QTreeWidget* tree, bool forward,
                    const std::function<bool(const QTreeWidgetItem*)>& is_occurrence)
{
    if (!tree)
    {
        return false;
    }
    std::vector<const QTreeWidgetItem*> nodes;
    for (QTreeWidgetItemIterator it(const_cast<QTreeWidget*>(tree)); *it; ++it)
    {
        nodes.push_back(*it);
    }
    const QTreeWidgetItem* current = tree->currentItem();
    if (current && !current->isSelected())
    {
        current = nullptr;
    }
    int start = -1;
    if (current)
    {
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            if (nodes[i] == current)
            {
                start = int(i);
                break;
            }
        }
    }
    if (start < 0)
    {
        if (!forward)
        {
            return false;
        }
        start = -1;
    }
    const int step = forward ? 1 : -1;
    for (int i = start + step; i >= 0 && i < int(nodes.size()); i += step)
    {
        if (is_occurrence(nodes[size_t(i)]))
        {
            return true;
        }
    }
    return false;
}

void bind_occurrences(QTreeWidget* tree, QAbstractButton* previous, QAbstractButton* next,
                      const std::function<bool(const QTreeWidgetItem*)>& is_occurrence)
{
    QPointer<QAbstractButton> previous_ptr(previous);
    QPointer<QAbstractButton> next_ptr(next);
    QPointer<QTreeWidget> tree_ptr(tree);
    bind_view_state(tree,
                    [tree_ptr, previous_ptr, next_ptr, is_occurrence]()
                    {
                        if (previous_ptr)
                        {
                            previous_ptr->setEnabled(has_occurrence(tree_ptr, false, is_occurrence));
                        }
                        if (next_ptr)
                        {
                            next_ptr->setEnabled(has_occurrence(tree_ptr, true, is_occurrence));
                        }
                    });
}

} // namespace ts_ide
