/**
 * @file views/hierarchy_view.cpp
 * @brief Implementation of c_hierarchy_view.
 */
#include "views/hierarchy_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include "lsp/lsp_client.h"
#include "lsp/lsp_manager.h"
#include "widgets/flat_button.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTextStream>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace ts_ide
{

namespace
{

constexpr int k_item_role = Qt::UserRole;            ///< LSP item of a node (QJsonObject as QVariantMap).
constexpr int k_loaded_role = Qt::UserRole + 1;      ///< True once the children were requested.
constexpr int k_hint_role = Qt::UserRole + 2;        ///< Grey text after the name.
constexpr int k_muted_role = Qt::UserRole + 3;       ///< True to paint the name grey (method not defined).
constexpr int k_placeholder_role = Qt::UserRole + 4; ///< True for the "loading" placeholder child.

/**
 * @brief Paints "<name>  <grey hint>" like the reference hierarchy node renderer.
 */
class c_hierarchy_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the item.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Model index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        opt.text.clear();
        const QIcon icon = opt.icon;
        opt.icon = QIcon();
        const QWidget* widget = opt.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
        painter->save();
        const palette_t& pal = get_palette();
        QRect rect = opt.rect.adjusted(2, 0, -4, 0);
        if (!icon.isNull())
        {
            icon.paint(painter, QRect(rect.left(), rect.top() + (rect.height() - 16) / 2, 16, 16));
            rect.setLeft(rect.left() + 22);
        }
        const QString name = index.data(Qt::DisplayRole).toString();
        painter->setPen(row_text_color(index.data(k_muted_role).toBool() ? pal.text_muted : pal.text,
                                       (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
        const QString shown = opt.fontMetrics.elidedText(name, Qt::ElideRight, rect.width());
        painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft, shown);
        rect.setLeft(rect.left() + opt.fontMetrics.horizontalAdvance(shown) + 6);
        const QString hint = index.data(k_hint_role).toString();
        if (!hint.isEmpty() && rect.width() > 0)
        {
            painter->setPen(
                row_text_color(pal.text_muted, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
            painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                              opt.fontMetrics.elidedText(hint, Qt::ElideRight, rect.width()));
        }
        painter->restore();
    }
};

/**
 * @brief Returns the icon of an LSP SymbolKind.
 * @param kind SymbolKind number.
 * @return Icon.
 */
QIcon kind_icon(int kind)
{
    switch (kind)
    {
    case 6: // Method.
    case 9: // Constructor.
        return c_icon_painter::svg_icon(QStringLiteral("method"));
    case 12: // Function.
        return c_icon_painter::svg_icon(QStringLiteral("function"));
    default:
        return c_icon_painter::svg_icon(QStringLiteral("class"));
    }
}

/**
 * @brief Reads a 0-based LSP position.
 * @param item  LSP item.
 * @param key   "range" or "selectionRange".
 * @param line  Receives the 0-based line.
 * @param col   Receives the 0-based column.
 */
void read_start(const QJsonObject& item, const char* key, int& line, int& col)
{
    const QJsonObject start = item.value(QLatin1String(key)).toObject().value("start").toObject();
    line = start.value("line").toInt();
    col = start.value("character").toInt();
}

/**
 * @brief Returns whether a path looks like test code.
 * @param path Absolute path.
 * @return True for test sources.
 */
bool is_test_path(const QString& path)
{
    static const QRegularExpression test(
        QStringLiteral(R"((^|/)(tests?|testing|unittests?)(/|$)|(_test|_tests|Test|Tests|test_)[^/]*$)"));
    return test.match(path).hasMatch();
}

} // namespace

c_hierarchy_view::c_hierarchy_view(QWidget* parent) : QWidget(parent)
{
    QSettings settings;
    m_sort = settings.value(QStringLiteral("hierarchy/sort"), false).toBool();
    m_autoscroll = settings.value(QStringLiteral("hierarchy/autoscroll"), false).toBool();
    m_scope = settings.value(QStringLiteral("hierarchy/scope"), QStringLiteral("All")).toString();
    m_callers = settings.value(QStringLiteral("hierarchy/callers"), true).toBool();
    m_type_view = static_cast<e_type_view>(
        settings.value(QStringLiteral("hierarchy/type_view"), static_cast<int>(e_type_view::subtypes)).toInt());

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The reference SimpleToolWindowPanel(vertical = true): a horizontal toolbar above the tree.
    auto* toolbar = new QWidget(this);
    auto* tools = new QHBoxLayout(toolbar);
    tools->setContentsMargins(6, 2, 6, 2);
    tools->setSpacing(2);
    auto add_tool = [toolbar, tools](const QString& svg, const QString& tip, bool checkable)
    {
        auto* button =
            new c_flat_button(e_icon::refresh, {}, checkable ? e_button_style::pill : e_button_style::ghost, toolbar);
        if (!svg.isEmpty())
        {
            button->set_svg(svg);
        }
        button->setFixedSize(26, 26);
        button->setToolTip(tip);
        button->setCheckable(checkable);
        tools->addWidget(button);
        return button;
    };
    m_class_button = add_tool(QStringLiteral("class_hierarchy"), tr("Class Hierarchy"), true);
    m_super_button = add_tool(QStringLiteral("supertypes"), tr("Supertypes Hierarchy"), true);
    m_sub_button = add_tool(QStringLiteral("subtypes"), tr("Subtypes Hierarchy"), true);
    m_sort_button = add_tool(QStringLiteral("sort_alphabetically"), tr("Sort Alphabetically"), true);
    m_scope_label = new QLabel(tr("Scope:"), toolbar);
    tools->addSpacing(4);
    tools->addWidget(m_scope_label);
    m_scope_button = new c_flat_button(e_icon::refresh, m_scope, e_button_style::ghost, toolbar);
    m_scope_button->set_icon(e_icon::none);
    m_scope_button->set_chevron(true);
    m_scope_button->setFixedHeight(26);
    tools->addWidget(m_scope_button);
    c_flat_button* refresh_button = add_tool(QString(), tr("Refresh"), false);
    m_autoscroll_button = add_tool(QStringLiteral("autoscroll_to_source"), tr("Navigate with Single Click"), true);
    c_flat_button* expand = add_tool(QString(), tr("Expand All"), false);
    expand->set_icon(e_icon::expand_all);
    c_flat_button* collapse = add_tool(QString(), tr("Collapse All"), false);
    collapse->set_icon(e_icon::collapse_all);
    // The reference HierarchyBrowserBase.appendActions tail: Pin tab, Export to Text File, Close.
    m_pin_button = add_tool(QStringLiteral("pin"), tr("Pin Active Tool Window Tab"), true);
    c_flat_button* export_button = add_tool(QStringLiteral("export"), tr("Export to Text File"), false);
    c_flat_button* close_button = add_tool(QString(), tr("Close"), false);
    close_button->set_icon(e_icon::close);
    tools->addStretch(1);
    layout->addWidget(toolbar);

    m_stack = new QStackedWidget(this);
    m_empty = new QLabel(m_stack);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_stack->addWidget(m_empty);
    m_tree = new QTreeWidget(m_stack);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setUniformRowHeights(true);
    m_tree->setItemDelegate(new c_hierarchy_delegate(m_tree));
    m_stack->addWidget(m_tree);
    layout->addWidget(m_stack, 1);
    show_empty(tr("No hierarchy to show.\nPlace the caret on a class or function and press Ctrl+H, Ctrl+Shift+H or "
                  "Ctrl+Alt+H."));

    m_sort_button->setChecked(m_sort);
    m_autoscroll_button->setChecked(m_autoscroll);

    connect(m_class_button, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_kind == e_hierarchy_kind::call)
                {
                    m_callers = true;
                }
                else
                {
                    m_type_view = e_type_view::class_hierarchy;
                }
                save_state();
                rebuild();
            });
    connect(m_super_button, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_kind == e_hierarchy_kind::call)
                {
                    m_callers = false;
                }
                else
                {
                    m_type_view = e_type_view::supertypes;
                }
                save_state();
                rebuild();
            });
    connect(m_sub_button, &QAbstractButton::clicked, this,
            [this]()
            {
                m_type_view = e_type_view::subtypes;
                save_state();
                rebuild();
            });
    connect(m_sort_button, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_sort = on;
                save_state();
                rebuild();
            });
    connect(m_autoscroll_button, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_autoscroll = on;
                save_state();
            });
    connect(m_scope_button, &QAbstractButton::clicked, this, &c_hierarchy_view::choose_scope);
    connect(refresh_button, &QAbstractButton::clicked, this, &c_hierarchy_view::refresh);
    connect(expand, &QAbstractButton::clicked, this, &c_hierarchy_view::expand_all);
    connect(collapse, &QAbstractButton::clicked, this, &c_hierarchy_view::collapse_all);
    connect(m_pin_button, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_pin_button->set_svg(on ? QStringLiteral("pin_selected") : QStringLiteral("pin"));
                emit pin_changed(on);
            });
    connect(export_button, &QAbstractButton::clicked, this, &c_hierarchy_view::export_to_file);
    connect(close_button, &QAbstractButton::clicked, this, &c_hierarchy_view::close_requested);
    connect(m_tree, &QTreeWidget::itemExpanded, this, &c_hierarchy_view::load_children);
    auto open = [this](QTreeWidgetItem* node, bool focus)
    {
        if (!node || node->data(0, k_placeholder_role).toBool())
        {
            return;
        }
        const QJsonObject item = QJsonObject::fromVariantMap(node->data(0, k_item_role).toMap());
        int line = 0;
        int col = 0;
        read_start(item, "selectionRange", line, col);
        emit location_activated(c_lsp_client::path(item.value("uri").toString()), line + 1, col + 1, focus);
    };
    connect(m_tree, &QTreeWidget::itemActivated, this, [open](QTreeWidgetItem* node) { open(node, true); });
    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this, open](QTreeWidgetItem* node)
            {
                if (m_autoscroll)
                {
                    open(node, false);
                }
            });
    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                         m_scope_label->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
                     });
    update_toolbar();
}

void c_hierarchy_view::set_lsp(c_lsp_manager* lsp)
{
    m_lsp = lsp;
}

void c_hierarchy_view::set_project(const QString& root)
{
    m_root = root;
}

bool c_hierarchy_view::show_hierarchy(e_hierarchy_kind kind, c_code_editor* editor)
{
    m_kind = kind;
    if (kind == e_hierarchy_kind::method && m_type_view == e_type_view::class_hierarchy)
    {
        m_type_view = e_type_view::subtypes;
    }
    update_toolbar();
    c_lsp_client* client = editor && m_lsp ? m_lsp->client_for(editor->file_path()) : nullptr;
    if (!client)
    {
        show_empty(tr("No language server for this file. Hierarchies need one (see Settings › Languages & "
                      "Frameworks › Language Servers)."));
        return false;
    }
    m_lsp->flush(editor);
    m_client = client;
    const bool calls = kind == e_hierarchy_kind::call;
    const QString provider = calls ? QStringLiteral("callHierarchyProvider") : QStringLiteral("typeHierarchyProvider");
    if (!client->supports(provider))
    {
        show_empty(
            tr("%1 does not support the %2.").arg(client->name(), calls ? tr("call hierarchy") : tr("type hierarchy")));
        return false;
    }
    int line = 0;
    int column = 0;
    editor->caret_position(line, column);
    const QString uri = c_lsp_client::uri(editor->file_path());
    const int generation = ++m_generation;
    const QString word = editor->word_at(editor->textCursor().position());
    m_method.clear();
    show_empty(tr("Building hierarchy…"));

    auto prepare = [this, generation, calls, word](const QJsonObject& position)
    {
        if (!m_client)
        {
            return;
        }
        m_client->request(calls ? QStringLiteral("textDocument/prepareCallHierarchy")
                                : QStringLiteral("textDocument/prepareTypeHierarchy"),
                          position,
                          [this, generation, word](const QJsonValue& result, const QString& error)
                          {
                              if (generation != m_generation)
                              {
                                  return;
                              }
                              const QJsonArray roots = result.toArray();
                              if (!error.isEmpty() || roots.isEmpty())
                              {
                                  // The reference label.hierarchy.is.not.supported.for.0 text.
                                  show_empty(error.isEmpty() ? tr("Hierarchy is not supported for '%1'").arg(word)
                                                             : error);
                                  return;
                              }
                              m_item = roots.first().toObject();
                              rebuild();
                          });
    };
    const QJsonObject position { { "textDocument", QJsonObject { { "uri", uri } } },
                                 { "position", QJsonObject { { "line", line }, { "character", column } } } };
    if (kind != e_hierarchy_kind::method)
    {
        prepare(position);
        return true;
    }
    // Method hierarchy: the type hierarchy of the class that encloses the method at the caret, with every class
    // marked by whether it defines a method of that name.
    m_method = word;
    client->request(QStringLiteral("textDocument/documentSymbol"),
                    QJsonObject { { "textDocument", QJsonObject { { "uri", uri } } } },
                    [this, generation, prepare, uri, line, word](const QJsonValue& result, const QString&)
                    {
                        if (generation != m_generation)
                        {
                            return;
                        }
                        // The innermost class / struct / interface whose range contains the caret line.
                        QJsonObject best;
                        std::function<void(const QJsonArray&)> walk = [&](const QJsonArray& symbols)
                        {
                            for (const QJsonValue& v : symbols)
                            {
                                const QJsonObject s = v.toObject();
                                const QJsonObject range = s.value("range").toObject();
                                const int first = range.value("start").toObject().value("line").toInt();
                                const int last = range.value("end").toObject().value("line").toInt();
                                if (line < first || line > last)
                                {
                                    continue;
                                }
                                const int kind = s.value("kind").toInt();
                                if (kind == 5 || kind == 23 || kind == 11)
                                {
                                    best = s;
                                }
                                walk(s.value("children").toArray());
                            }
                        };
                        walk(result.toArray());
                        if (best.isEmpty())
                        {
                            show_empty(tr("Hierarchy is not supported for '%1'").arg(word));
                            return;
                        }
                        const QJsonObject start = best.value("selectionRange").toObject().value("start").toObject();
                        prepare(
                            QJsonObject { { "textDocument", QJsonObject { { "uri", uri } } }, { "position", start } });
                    });
    return true;
}

void c_hierarchy_view::refresh()
{
    if (!m_item.isEmpty())
    {
        rebuild();
    }
}

void c_hierarchy_view::expand_all()
{
    m_tree->expandAll();
}

void c_hierarchy_view::collapse_all()
{
    m_tree->collapseAll();
    if (m_tree->topLevelItemCount() > 0)
    {
        m_tree->topLevelItem(0)->setExpanded(true);
    }
}

void c_hierarchy_view::rebuild()
{
    update_toolbar();
    if (m_item.isEmpty() || !m_client)
    {
        return;
    }
    ++m_generation;
    m_tree->clear();
    m_stack->setCurrentWidget(m_tree);
    const QString name = m_item.value("name").toString();
    QString title;
    if (m_kind == e_hierarchy_kind::call)
    {
        title = m_callers ? tr("Callers of %1").arg(name) : tr("Callees of %1").arg(name);
    }
    else if (m_kind == e_hierarchy_kind::method)
    {
        title = tr("Method %1").arg(name + QStringLiteral("::") + m_method);
    }
    else
    {
        title = m_type_view == e_type_view::supertypes ? tr("Supertypes of %1").arg(name)
                : m_type_view == e_type_view::subtypes ? tr("Subtypes of %1").arg(name)
                                                       : tr("Class %1").arg(name);
    }
    emit title_changed(title);

    if (m_kind != e_hierarchy_kind::call && m_type_view == e_type_view::class_hierarchy)
    {
        // Walk the first supertype chain to the top, then show it top-down with the element's subtypes below.
        const int generation = m_generation;
        auto chain = std::make_shared<QList<QJsonObject>>();
        chain->append(m_item);
        auto step = std::make_shared<std::function<void()>>();
        *step = [this, generation, chain, step]()
        {
            if (!m_client || generation != m_generation)
            {
                return;
            }
            m_client->request(QStringLiteral("typeHierarchy/supertypes"), QJsonObject { { "item", chain->first() } },
                              [this, generation, chain, step](const QJsonValue& result, const QString&)
                              {
                                  if (generation != m_generation)
                                  {
                                      return;
                                  }
                                  const QJsonArray supers = result.toArray();
                                  if (!supers.isEmpty() && chain->size() < 16)
                                  {
                                      chain->prepend(supers.first().toObject());
                                      (*step)();
                                      return;
                                  }
                                  QTreeWidgetItem* parent = nullptr;
                                  for (const QJsonObject& item : std::as_const(*chain))
                                  {
                                      const bool last = item == chain->last();
                                      QTreeWidgetItem* node = add_node(parent, item, last);
                                      node->setData(0, k_loaded_role, !last);
                                      node->setExpanded(true);
                                      parent = node;
                                  }
                                  m_tree->setCurrentItem(parent);
                              });
        };
        (*step)();
        return;
    }
    QTreeWidgetItem* root = add_node(nullptr, m_item, true);
    m_tree->setCurrentItem(root);
    root->setExpanded(true);
}

QTreeWidgetItem* c_hierarchy_view::add_node(QTreeWidgetItem* parent, const QJsonObject& item, bool lazy)
{
    auto* node = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
    node->setText(0, item.value("name").toString());
    node->setIcon(0, kind_icon(item.value("kind").toInt()));
    const QString path = c_lsp_client::path(item.value("uri").toString());
    QString hint = item.value("detail").toString();
    if (hint == node->text(0))
    {
        hint.clear();
    }
    int line = 0;
    int col = 0;
    read_start(item, "selectionRange", line, col);
    const QString location = QStringLiteral("(%1:%2)").arg(QFileInfo(path).fileName()).arg(line + 1);
    node->setData(0, k_hint_role, hint.isEmpty() ? location : hint + QStringLiteral("  ") + location);
    node->setData(0, k_item_role, item.toVariantMap());
    node->setToolTip(0, QDir(m_root).relativeFilePath(path));
    if (lazy)
    {
        auto* placeholder = new QTreeWidgetItem(node);
        placeholder->setText(0, tr("Loading…"));
        placeholder->setData(0, k_placeholder_role, true);
        placeholder->setData(0, k_muted_role, true);
    }
    if (m_kind == e_hierarchy_kind::method)
    {
        mark_method(node);
    }
    return node;
}

void c_hierarchy_view::load_children(QTreeWidgetItem* node)
{
    if (node->data(0, k_loaded_role).toBool() || node->data(0, k_placeholder_role).toBool() || !m_client)
    {
        return;
    }
    node->setData(0, k_loaded_role, true);
    const QJsonObject item = QJsonObject::fromVariantMap(node->data(0, k_item_role).toMap());
    if (item.isEmpty())
    {
        return;
    }
    const bool calls = m_kind == e_hierarchy_kind::call;
    QString method;
    if (calls)
    {
        method =
            m_callers ? QStringLiteral("callHierarchy/incomingCalls") : QStringLiteral("callHierarchy/outgoingCalls");
    }
    else
    {
        method = m_type_view == e_type_view::supertypes ? QStringLiteral("typeHierarchy/supertypes")
                                                        : QStringLiteral("typeHierarchy/subtypes");
    }
    const int generation = m_generation;
    QPointer<c_hierarchy_view> self(this);
    m_client->request(method, QJsonObject { { "item", item } },
                      [this, self, node, generation, calls](const QJsonValue& result, const QString& error)
                      {
                          if (!self || generation != m_generation)
                          {
                              return;
                          }
                          QList<QJsonObject> items;
                          for (const QJsonValue& v : result.toArray())
                          {
                              const QJsonObject entry = v.toObject();
                              if (calls)
                              {
                                  items << entry.value(m_callers ? "from" : "to").toObject();
                              }
                              else
                              {
                                  items << entry;
                              }
                          }
                          if (!error.isEmpty())
                          {
                              emit message(error, true);
                          }
                          add_children(node, items, true);
                      });
}

void c_hierarchy_view::add_children(QTreeWidgetItem* node, const QList<QJsonObject>& items, bool lazy)
{
    // Remove the placeholder.
    for (int i = node->childCount() - 1; i >= 0; --i)
    {
        if (node->child(i)->data(0, k_placeholder_role).toBool())
        {
            delete node->takeChild(i);
        }
    }
    QList<QJsonObject> shown;
    for (const QJsonObject& item : items)
    {
        if (in_scope(item))
        {
            shown << item;
        }
    }
    if (m_sort)
    {
        std::sort(shown.begin(), shown.end(), [](const QJsonObject& a, const QJsonObject& b)
                  { return a.value("name").toString().compare(b.value("name").toString(), Qt::CaseInsensitive) < 0; });
    }
    // Recursion guard: a call cycle shows the repeated node without children.
    QSet<QString> ancestors;
    for (QTreeWidgetItem* p = node; p; p = p->parent())
    {
        const QVariantMap item = p->data(0, k_item_role).toMap();
        ancestors.insert(item.value("uri").toString() + item.value("name").toString());
    }
    for (const QJsonObject& item : std::as_const(shown))
    {
        const bool cycle = ancestors.contains(item.value("uri").toString() + item.value("name").toString());
        add_node(node, item, lazy && !cycle);
    }
}

bool c_hierarchy_view::in_scope(const QJsonObject& item) const
{
    const QString path = c_lsp_client::path(item.value("uri").toString());
    if (m_scope == QLatin1String("Production"))
    {
        return !m_root.isEmpty() && path.startsWith(m_root + QLatin1Char('/')) && !is_test_path(path);
    }
    if (m_scope == QLatin1String("Test"))
    {
        return !m_root.isEmpty() && path.startsWith(m_root + QLatin1Char('/')) && is_test_path(path);
    }
    if (m_scope == QLatin1String("This Class"))
    {
        return path == c_lsp_client::path(m_item.value("uri").toString());
    }
    return true;
}

void c_hierarchy_view::show_empty(const QString& text)
{
    m_tree->clear();
    m_empty->setText(text);
    m_stack->setCurrentWidget(m_empty);
}

void c_hierarchy_view::mark_method(QTreeWidgetItem* node)
{
    // The reference legend: classes that define the method show it, the others are grey.
    const QJsonObject item = QJsonObject::fromVariantMap(node->data(0, k_item_role).toMap());
    QFile file(c_lsp_client::path(item.value("uri").toString()));
    if (m_method.isEmpty() || !file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return;
    }
    // The class body: from the class name to the brace that closes it (servers may report only the name range).
    int first = 0;
    int column = 0;
    read_start(item, "selectionRange", first, column);
    const QRegularExpression declared(QStringLiteral(R"(\b%1\s*\()").arg(QRegularExpression::escape(m_method)));
    QTextStream stream(&file);
    bool defines = false;
    int depth = 0;
    bool opened = false;
    for (int line = 0; !stream.atEnd(); ++line)
    {
        const QString text = stream.readLine();
        if (line < first)
        {
            continue;
        }
        if (opened && depth == 1 && declared.match(text).hasMatch())
        {
            defines = true;
            break;
        }
        for (const QChar c : text)
        {
            if (c == QLatin1Char('{'))
            {
                ++depth;
                opened = true;
            }
            else if (c == QLatin1Char('}'))
            {
                --depth;
            }
        }
        if ((opened && depth <= 0) || (!opened && text.contains(QLatin1Char(';'))))
        {
            break;
        }
    }
    node->setData(0, k_muted_role, !defines);
    if (defines)
    {
        node->setText(0, item.value("name").toString() + QStringLiteral("::") + m_method);
        node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("method")));
    }
}

void c_hierarchy_view::update_toolbar()
{
    const bool calls = m_kind == e_hierarchy_kind::call;
    // Call hierarchy: Caller / Callee Methods Hierarchy use the supertypes / subtypes icons like the reference.
    m_class_button->set_svg(calls ? QStringLiteral("supertypes") : QStringLiteral("class_hierarchy"));
    m_class_button->setToolTip(calls ? tr("Caller Methods Hierarchy") : tr("Class Hierarchy"));
    m_super_button->set_svg(calls ? QStringLiteral("subtypes") : QStringLiteral("supertypes"));
    m_super_button->setToolTip(calls ? tr("Callee Methods Hierarchy") : tr("Supertypes Hierarchy"));
    m_class_button->setVisible(m_kind != e_hierarchy_kind::method);
    m_sub_button->setVisible(!calls);
    if (calls)
    {
        m_class_button->setChecked(m_callers);
        m_super_button->setChecked(!m_callers);
    }
    else
    {
        m_class_button->setChecked(m_type_view == e_type_view::class_hierarchy);
        m_super_button->setChecked(m_type_view == e_type_view::supertypes);
        m_sub_button->setChecked(m_type_view == e_type_view::subtypes);
    }
    m_scope_button->setText(m_scope);
}

void c_hierarchy_view::choose_scope()
{
    QMenu menu(this);
    for (const QString& scope :
         { QStringLiteral("Production"), QStringLiteral("Test"), QStringLiteral("All"), QStringLiteral("This Class") })
    {
        QAction* action = menu.addAction(tr(scope.toUtf8().constData()));
        action->setCheckable(true);
        action->setChecked(scope == m_scope);
        connect(action, &QAction::triggered, this,
                [this, scope]()
                {
                    m_scope = scope;
                    save_state();
                    rebuild();
                });
    }
    menu.exec(m_scope_button->mapToGlobal(QPoint(0, m_scope_button->height())));
}

void c_hierarchy_view::save_state() const
{
    QSettings settings;
    settings.setValue(QStringLiteral("hierarchy/sort"), m_sort);
    settings.setValue(QStringLiteral("hierarchy/autoscroll"), m_autoscroll);
    settings.setValue(QStringLiteral("hierarchy/scope"), m_scope);
    settings.setValue(QStringLiteral("hierarchy/callers"), m_callers);
    settings.setValue(QStringLiteral("hierarchy/type_view"), static_cast<int>(m_type_view));
}

bool c_hierarchy_view::is_pinned() const
{
    return m_pin_button->isChecked();
}

QString c_hierarchy_view::export_text() const
{
    QString text;
    std::function<void(QTreeWidgetItem*, int)> walk = [&](QTreeWidgetItem* node, int depth)
    {
        if (node->data(0, k_placeholder_role).toBool() || node->isHidden())
        {
            return;
        }
        text += QString(depth * 4, QLatin1Char(' ')) + node->text(0);
        const QString hint = node->data(0, k_hint_role).toString();
        if (!hint.isEmpty())
        {
            text += QStringLiteral("  ") + hint;
        }
        text += QLatin1Char('\n');
        for (int i = 0; i < node->childCount(); ++i)
        {
            walk(node->child(i), depth + 1);
        }
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
    {
        walk(m_tree->topLevelItem(i), 0);
    }
    return text;
}

void c_hierarchy_view::export_to_file()
{
    const QString text = export_text();
    if (text.isEmpty())
    {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, tr("Export to Text File"),
                                                      QDir(m_root).filePath(QStringLiteral("hierarchy.txt")),
                                                      tr("Text files (*.txt);;All files (*)"));
    if (path.isEmpty())
    {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        emit message(tr("Cannot write '%1'").arg(path), true);
        return;
    }
    file.write(text.toUtf8());
}

} // namespace ts_ide
