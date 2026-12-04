/**
 * @file views/structure_view.cpp
 * @brief Implementation of c_structure_view.
 */
#include "views/structure_view.h"
#include "app/java_actions.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/syntax_highlighter.h"
#include "lsp/lsp_client.h"
#include "lsp/lsp_manager.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QJsonArray>
#include <QJsonObject>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidgetItemIterator>

#include <algorithm>

namespace ts_ide
{

namespace
{

/// Item data roles of the tree.
constexpr int k_line_role = Qt::UserRole;           ///< 0-based line of the element name.
constexpr int k_column_role = Qt::UserRole + 1;     ///< 0-based column of the element name.
constexpr int k_detail_role = Qt::UserRole + 2;     ///< Grey signature / type text.
constexpr int k_kind_role = Qt::UserRole + 3;       ///< LSP SymbolKind.
constexpr int k_visibility_role = Qt::UserRole + 4; ///< e_member_visibility.
constexpr int k_path_role = Qt::UserRole + 5;       ///< Expansion key ("Outer/inner").
constexpr int k_badge_slot_role = Qt::UserRole + 6; ///< True when the visibility column is reserved.
constexpr int k_start_role = Qt::UserRole + 7;      ///< 0-based first line of the element.
constexpr int k_end_role = Qt::UserRole + 8;        ///< 0-based last line of the element.

/// LSP SymbolKind values used by the view.
enum e_symbol_kind
{
    k_kind_file = 1,
    k_kind_module = 2,
    k_kind_namespace = 3,
    k_kind_package = 4,
    k_kind_class = 5,
    k_kind_method = 6,
    k_kind_property = 7,
    k_kind_field = 8,
    k_kind_constructor = 9,
    k_kind_enum = 10,
    k_kind_interface = 11,
    k_kind_function = 12,
    k_kind_variable = 13,
    k_kind_constant = 14,
    k_kind_string = 15,
    k_kind_object = 19,
    k_kind_key = 20,
    k_kind_enum_member = 22,
    k_kind_struct = 23,
    k_kind_event = 24,
    k_kind_operator = 25,
    k_kind_type_parameter = 26
};

/// SpeedSearch.borderColor of the reference theme (control-border).
const QColor k_speed_search_border(0x40, 0x43, 0x4a);
/// SpeedSearch.errorForeground of the reference theme (text-error).
const QColor k_speed_search_error(0xf5, 0x7e, 0x84);

/**
 * @brief Returns whether a kind is a type that contains members.
 * @param kind LSP SymbolKind.
 * @return True for classes, interfaces, structs, enums and objects.
 */
bool is_class_like(int kind)
{
    return kind == k_kind_class || kind == k_kind_interface || kind == k_kind_struct || kind == k_kind_enum ||
           kind == k_kind_object;
}

/**
 * @brief Returns the node icon of a kind (expui "nodes" set of the reference).
 * @param kind LSP SymbolKind.
 * @return Icon resource name below ":/icons/".
 */
QString icon_for_kind(int kind)
{
    switch (kind)
    {
    case k_kind_module:
        return QStringLiteral("node_module");
    case k_kind_namespace:
    case k_kind_package:
        return QStringLiteral("package");
    case k_kind_class:
    case k_kind_struct:
    case k_kind_object:
        return QStringLiteral("class");
    case k_kind_method:
    case k_kind_event:
    case k_kind_operator:
        return QStringLiteral("method");
    case k_kind_property:
    case k_kind_key:
        return QStringLiteral("node_property");
    case k_kind_field:
    case k_kind_enum_member:
        return QStringLiteral("field");
    case k_kind_constructor:
        return QStringLiteral("node_constructor");
    case k_kind_enum:
        return QStringLiteral("enum");
    case k_kind_interface:
        return QStringLiteral("interface");
    case k_kind_function:
        return QStringLiteral("function");
    case k_kind_variable:
        return QStringLiteral("variable");
    case k_kind_constant:
        return QStringLiteral("constant");
    case k_kind_type_parameter:
        return QStringLiteral("node_type");
    default:
        return QStringLiteral("node_word");
    }
}

/**
 * @brief Returns the visibility icon (expui nodes/access*).
 * @param visibility Visibility.
 * @return Icon resource name, empty for unknown.
 */
QString icon_for_visibility(e_member_visibility visibility)
{
    switch (visibility)
    {
    case e_member_visibility::public_access:
        return QStringLiteral("access_public");
    case e_member_visibility::protected_access:
        return QStringLiteral("access_protected");
    case e_member_visibility::package_access:
        return QStringLiteral("access_local");
    case e_member_visibility::private_access:
        return QStringLiteral("access_private");
    default:
        return {};
    }
}

/**
 * @brief Weight of the reference KindSorter (classes, constructors, methods, properties, fields, rest).
 * @param kind LSP SymbolKind.
 * @return Sort weight.
 */
int kind_weight(int kind)
{
    if (is_class_like(kind))
    {
        return 10;
    }
    switch (kind)
    {
    case k_kind_constructor:
        return 30;
    case k_kind_method:
    case k_kind_function:
    case k_kind_operator:
        return 35;
    case k_kind_property:
        return 40;
    case k_kind_field:
    case k_kind_enum_member:
    case k_kind_constant:
    case k_kind_variable:
        return 50;
    default:
        return 60;
    }
}

/**
 * @brief Weight of the reference VisibilitySorter (public first, private last).
 * @param visibility Visibility.
 * @return Sort weight.
 */
int visibility_weight(e_member_visibility visibility)
{
    switch (visibility)
    {
    case e_member_visibility::public_access:
        return 0;
    case e_member_visibility::protected_access:
        return 1;
    case e_member_visibility::package_access:
        return 2;
    case e_member_visibility::private_access:
        return 3;
    default:
        return 4;
    }
}

/**
 * @brief One fallback outline pattern: capture group 1 is the name, optional group 2 the parameters.
 */
struct symbol_rule_t
{
    QRegularExpression pattern; ///< Line pattern.
    int kind = 0;               ///< LSP SymbolKind of matches.
};

/**
 * @brief Returns the fallback outline rules for a language.
 * @param language Language of the file.
 * @return Rules (empty for languages without outline).
 */
std::vector<symbol_rule_t> rules_for(e_language language)
{
    auto rule = [](const char* re, int kind)
    { return symbol_rule_t { QRegularExpression(QString::fromLatin1(re)), kind }; };
    switch (language)
    {
    case e_language::cpp:
        return {
            rule(R"(^\s*(?:template\s*<[^>]*>\s*)?struct\s+(?:\w+\s+)?(\w+)\s*(?:final\s*)?(?::[^;{]*)?\{?\s*$)",
                 k_kind_struct),
            rule(R"(^\s*(?:template\s*<[^>]*>\s*)?class\s+(?:\w+\s+)?(\w+)\s*(?:final\s*)?(?::[^;{]*)?\{?\s*$)",
                 k_kind_class),
            rule(R"(^\s*enum(?:\s+class|\s+struct)?\s+(\w+))", k_kind_enum),
            rule(R"(^\s*namespace\s+(\w+(?:::\w+)*))", k_kind_namespace),
            rule(
                R"(^(?!\s*(?:if|for|while|switch|return|else|catch|case|delete|new)\b)[\w:<>,*&~\s]*?\b(~?\w+(?:::~?\w+)*)\s*(\([^;]*\))\s*(?:const)?\s*(?:noexcept)?\s*(?:override)?\s*(?:->\s*[\w:<>]+)?\s*(?:\{.*|;)?$)",
                k_kind_function)
        };
    case e_language::java:
    case e_language::csharp:
        return {
            rule(R"(\binterface\s+(\w+))", k_kind_interface), rule(R"(\benum\s+(\w+))", k_kind_enum),
            rule(R"(\b(?:class|record|object)\s+(\w+))", k_kind_class),
            rule(
                R"(^\s*(?:(?:public|private|protected|internal|static|final|abstract|synchronized|override|suspend|async|virtual|default)\s+)*(?:fun\s+)?(?:<[^>]*>\s*)?[\w<>\[\],.? ]*?\b(\w+)\s*(\([^;]*\))\s*(?:throws [\w, .]+)?\s*\{?\s*$)",
                k_kind_method),
            rule(
                R"(^\s*(?:(?:public|private|protected|internal|static|final|readonly|volatile|transient)\s+)+[\w<>\[\],.? ]+?\s+(\w+)\s*(?:=[^;]*)?;\s*$)",
                k_kind_field)
        };
    case e_language::javascript:
        return { rule(R"(\bclass\s+(\w+))", k_kind_class),
                 rule(R"(\bfunction\s*\*?\s*(\w+)\s*(\([^)]*\)))", k_kind_function),
                 rule(R"(^\s*(?:export\s+)?(?:const|let|var)\s+(\w+)\s*=\s*(?:async\s*)?(\([^)]*\)|\w+)\s*=>)",
                      k_kind_function),
                 rule(R"(^\s*(?:async\s+|static\s+|get\s+|set\s+)*(\w+)\s*(\([^)]*\))\s*\{\s*$)", k_kind_method),
                 rule(R"(^\s*(?:export\s+)?interface\s+(\w+))", k_kind_interface),
                 rule(R"(^\s*(?:export\s+)?type\s+(\w+))", k_kind_type_parameter) };
    case e_language::python:
        return { rule(R"(^\s*class\s+(\w+))", k_kind_class),
                 rule(R"(^\s*(?:async\s+)?def\s+(\w+)\s*(\([^)]*\))?)", k_kind_function) };
    case e_language::go:
        return { rule(R"(^type\s+(\w+)\s+struct)", k_kind_struct),
                 rule(R"(^type\s+(\w+)\s+interface)", k_kind_interface), rule(R"(^type\s+(\w+))", k_kind_class),
                 rule(R"(^func\s+(?:\([^)]*\)\s*)?(\w+)\s*(\([^)]*\)))", k_kind_function) };
    case e_language::rust:
        return {
            rule(R"(^\s*(?:pub(?:\([^)]*\))?\s+)?struct\s+(\w+))", k_kind_struct),
            rule(R"(^\s*(?:pub(?:\([^)]*\))?\s+)?enum\s+(\w+))", k_kind_enum),
            rule(R"(^\s*(?:pub(?:\([^)]*\))?\s+)?trait\s+(\w+))", k_kind_interface),
            rule(R"(^\s*impl(?:<[^>]*>)?\s+(?:[\w:<>]+\s+for\s+)?([\w:]+))", k_kind_object),
            rule(R"(^\s*(?:pub(?:\([^)]*\))?\s+)?(?:async\s+)?(?:unsafe\s+)?fn\s+(\w+)\s*(?:<[^>]*>)?\s*(\([^)]*\))?)",
                 k_kind_function)
        };
    case e_language::shell:
        return { rule(R"(^\s*(?:function\s+)?(\w+)\s*\(\)\s*\{?)", k_kind_function) };
    case e_language::markdown:
        return { rule(R"(^#{1,6}\s+(.*)$)", k_kind_string) };
    case e_language::cmake:
        return { rule(R"(^\s*(?:add_executable|add_library|project)\s*\(\s*([\w.-]+))", k_kind_module),
                 rule(R"(^\s*(?:function|macro)\s*\(\s*([\w.-]+))", k_kind_function) };
    default:
        return {};
    }
}

/**
 * @brief Compacts a parameter list for display ("(int a, const QString& b)" stays, newlines collapse).
 * @param text Raw parameter text.
 * @return Display text.
 */
QString compact_parameters(const QString& text)
{
    QString result = text.simplified();
    // Unbalanced captures (multi-line declarations) are closed like the reference "(...)" presentation.
    if (result.count(QLatin1Char('(')) > result.count(QLatin1Char(')')))
    {
        result += QLatin1Char(')');
    }
    return result;
}

/**
 * @brief Returns the 0-based line of an LSP position object.
 * @param range    LSP range.
 * @param boundary "start" or "end".
 * @param column   Receives the 0-based column (may be nullptr).
 * @return Line.
 */
int range_line(const QJsonObject& range, const char* boundary, int* column = nullptr)
{
    const QJsonObject position = range.value(QLatin1String(boundary)).toObject();
    if (column)
    {
        *column = position.value(QLatin1String("character")).toInt();
    }
    return position.value(QLatin1String("line")).toInt();
}

/**
 * @brief Paints a structure row like the reference StructureViewComponent renderer.
 *
 * Layout: element icon (16 px) and, for languages with visibility, the visibility icon right after it (a RowIcon),
 * 2 px gap, the name in the tree foreground, then the signature / type in the grey "info" colour. Speed search
 * matches get the SearchMatch background.
 */
class c_structure_delegate : public QStyledItemDelegate
{
public:
    /**
     * @brief Creates the delegate.
     * @param view Owning view (for the speed search text).
     * @param search Speed search text getter.
     */
    c_structure_delegate(QObject* view, std::function<QString()> search)
        : QStyledItemDelegate(view), m_search(std::move(search))
    {
    }

    /**
     * @brief Paints icon, name, detail and speed search highlights.
     * @param painter Painter.
     * @param option  Style options.
     * @param index   Item index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const QRect r = option.rect;
        int x = r.left() + 2;
        const QRectF icon_rect(x, r.top() + (r.height() - 16) / 2, 16, 16);
        c_icon_painter::draw_svg(*painter, icon_rect, icon_for_kind(index.data(k_kind_role).toInt()));
        x += 16;
        if (index.data(k_badge_slot_role).toBool())
        {
            const auto visibility = static_cast<e_member_visibility>(index.data(k_visibility_role).toInt());
            const QString badge = icon_for_visibility(visibility);
            if (!badge.isEmpty())
            {
                c_icon_painter::draw_svg(*painter, icon_rect.translated(16, 0), badge);
            }
            x += 16;
        }
        x += 2;

        painter->save();
        painter->setFont(option.font);
        const QFontMetrics fm(option.font);
        const QString name = index.data(Qt::DisplayRole).toString();
        const QString search = m_search();
        if (!search.isEmpty())
        {
            const int at = name.indexOf(search, 0, Qt::CaseInsensitive);
            if (at >= 0)
            {
                const int left = x + fm.horizontalAdvance(name.left(at));
                const int width = fm.horizontalAdvance(name.mid(at, search.size()));
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(Qt::NoPen);
                painter->setBrush(get_palette().search_match_bg); // SearchMatch.startBackground.
                painter->drawRoundedRect(QRectF(left, r.top() + 3, width, r.height() - 6), 3, 3);
            }
        }
        // drawRow() paints the selection bar itself and clears State_Selected, so ask the view.
        const auto* tree = qobject_cast<const QTreeView*>(option.widget);
        const bool selected =
            tree ? tree->selectionModel()->isSelected(index) : (option.state & QStyle::State_Selected) != 0;
        const bool focused = tree ? tree->hasFocus() : view_has_focus(option.widget);
        painter->setPen(row_text_color(get_palette().text, selected, focused));
        const QRect text_rect(x, r.top(), r.right() - x, r.height());
        // A name wider than the row is elided like the detail instead of being cut mid-glyph.
        const QString shown_name = fm.elidedText(name, Qt::ElideRight, qMax(0, text_rect.width()));
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft, shown_name);
        if (!search.isEmpty())
        {
            const int at = name.indexOf(search, 0, Qt::CaseInsensitive);
            if (at >= 0)
            {
                // Matched fragments are drawn in black on the match background, as in the reference.
                painter->setPen(Qt::black);
                painter->drawText(QRect(x + fm.horizontalAdvance(name.left(at)), r.top(), r.width(), r.height()),
                                  Qt::AlignVCenter | Qt::AlignLeft, name.mid(at, search.size()));
            }
        }
        const QString detail = index.data(k_detail_role).toString();
        if (!detail.isEmpty() && shown_name == name)
        {
            // The detail follows the name directly when it is a parameter list or a ": type" suffix.
            const bool attached = detail.startsWith(QLatin1Char('(')) || detail.startsWith(QLatin1Char(':'));
            const int detail_x =
                x + fm.horizontalAdvance(name) + (attached ? 0 : fm.horizontalAdvance(QLatin1Char(' ')));
            painter->setPen(row_text_color(get_palette().text_muted, selected, focused));
            painter->drawText(QRect(detail_x, r.top(), qMax(0, r.right() - detail_x), r.height()),
                              Qt::AlignVCenter | Qt::AlignLeft,
                              fm.elidedText(detail, Qt::ElideRight, qMax(0, r.right() - detail_x)));
        }
        painter->restore();
    }

    /**
     * @brief Uses the reference Tree.rowHeight (24 px).
     * @param option Style options.
     * @param index  Item index.
     * @return Size hint.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const QFontMetrics fm(option.font);
        const int icons = index.data(k_badge_slot_role).toBool() ? 32 : 16;
        const int width = 2 + icons + 2 + fm.horizontalAdvance(index.data(Qt::DisplayRole).toString()) +
                          fm.horizontalAdvance(QLatin1Char(' ')) +
                          fm.horizontalAdvance(index.data(k_detail_role).toString()) + 8;
        return QSize(width, 24);
    }

private:
    std::function<QString()> m_search; ///< Speed search text getter.
};

} // namespace

c_structure_view::c_structure_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setRootIsDecorated(true); // The reference tree shows root handles.
    setFrameShape(QFrame::NoFrame);
    setIndentation(19);
    setUniformRowHeights(true);
    setMouseTracking(true);
    setExpandsOnDoubleClick(false);
    // Tree.border insets of the Islands theme; the selection is painted by drawRow() as one rounded bar.
    setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 12px; }"
                                 "QTreeView::item:selected, QTreeView::item:hover, QTreeView::branch:selected,"
                                 " QTreeView::branch:hover { background: transparent; }"));
    setItemDelegate(new c_structure_delegate(this, [this]() { return m_speed_search; }));

    const QSettings settings;
    m_sort_alphabetically = settings.value(QStringLiteral("structure/sort_alphabetically"), false).toBool();
    m_sort_by_kind = settings.value(QStringLiteral("structure/sort_by_kind"), true).toBool();
    m_sort_by_visibility = settings.value(QStringLiteral("structure/sort_by_visibility"), false).toBool();
    m_show_fields = settings.value(QStringLiteral("structure/show_fields"), true).toBool();
    m_show_non_public = settings.value(QStringLiteral("structure/show_non_public"), true).toBool();
    m_navigate_single_click = settings.value(QStringLiteral("structure/autoscroll_to_source"), true).toBool();
    m_autoscroll_from_source = settings.value(QStringLiteral("structure/autoscroll_from_source"), false).toBool();

    m_rebuild_timer = new QTimer(this);
    m_rebuild_timer->setSingleShot(true);
    m_rebuild_timer->setInterval(400);
    connect(m_rebuild_timer, &QTimer::timeout, this, &c_structure_view::rebuild);
    m_caret_timer = new QTimer(this);
    m_caret_timer->setSingleShot(true);
    m_caret_timer->setInterval(150);
    connect(m_caret_timer, &QTimer::timeout, this, &c_structure_view::select_caret_element);

    // Double click and Enter open the element and focus the editor (EditSource).
    connect(this, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { navigate(item, true); });
    // "Navigate with Single Click" scrolls the editor to a selected element without taking the focus.
    connect(this, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* current)
            {
                if (current && m_navigate_single_click && !m_navigating && hasFocus())
                {
                    navigate(current, false);
                }
            });
    connect(this, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem* item)
            {
                if (m_navigate_single_click)
                {
                    navigate(item, false);
                }
            });
    connect(this, &QTreeWidget::itemCollapsed, this,
            [this](QTreeWidgetItem* item) { m_collapsed.insert(item->data(0, k_path_role).toString()); });
    connect(this, &QTreeWidget::itemExpanded, this,
            [this](QTreeWidgetItem* item) { m_collapsed.remove(item->data(0, k_path_role).toString()); });
}

void c_structure_view::set_lsp_provider(std::function<c_lsp_manager*()> provider)
{
    m_lsp = std::move(provider);
}

void c_structure_view::set_editor(c_code_editor* editor)
{
    if (editor == m_editor)
    {
        return;
    }
    if (m_editor)
    {
        disconnect(m_editor, nullptr, this, nullptr);
        disconnect(m_editor->document(), nullptr, this, nullptr);
    }
    m_editor = editor;
    m_collapsed.clear();
    m_symbols.clear();
    ++m_generation;
    if (m_editor)
    {
        connect(m_editor->document(), &QTextDocument::contentsChanged, m_rebuild_timer, qOverload<>(&QTimer::start));
        connect(m_editor, &c_code_editor::caret_moved, this,
                [this]()
                {
                    if (m_autoscroll_from_source && !m_navigating)
                    {
                        m_caret_timer->start();
                    }
                });
        connect(m_editor, &QObject::destroyed, this,
                [this]()
                {
                    m_editor = nullptr;
                    set_symbols({});
                });
        // Show the parsed outline at once; the language server answer replaces it.
        set_symbols(parse_fallback());
    }
    else
    {
        set_symbols({});
    }
    rebuild();
}

void c_structure_view::rebuild()
{
    const int generation = ++m_generation;
    if (!m_editor)
    {
        set_symbols({});
        return;
    }
    c_lsp_manager* manager = m_lsp ? m_lsp() : nullptr;
    c_lsp_client* client = manager ? manager->client_for(m_editor->file_path()) : nullptr;
    if (!client || (client->is_ready() && !client->supports(QStringLiteral("documentSymbolProvider"))))
    {
        set_symbols(parse_fallback());
        return;
    }
    manager->flush(m_editor);
    const QJsonObject params { { "textDocument",
                                 QJsonObject { { "uri", c_lsp_client::uri(m_editor->file_path()) } } } };
    client->request(
        QStringLiteral("textDocument/documentSymbol"), params,
        [this, generation, guard = QPointer<c_structure_view>(this)](const QJsonValue& result, const QString& error)
        {
            if (!guard || generation != m_generation || !m_editor)
            {
                return;
            }
            if (!error.isEmpty() || !result.isArray())
            {
                set_symbols(parse_fallback());
                return;
            }
            std::vector<structure_symbol_t> symbols = parse_lsp(result.toArray());
            resolve_visibility(symbols);
            set_symbols(std::move(symbols));
        });
}

std::vector<structure_symbol_t> c_structure_view::parse_lsp(const QJsonArray& result)
{
    std::vector<structure_symbol_t> symbols;
    std::function<structure_symbol_t(const QJsonObject&)> convert = [&convert](const QJsonObject& object)
    {
        structure_symbol_t symbol;
        symbol.name = object.value(QLatin1String("name")).toString();
        symbol.detail = object.value(QLatin1String("detail")).toString().simplified();
        symbol.kind = object.value(QLatin1String("kind")).toInt();
        // DocumentSymbol carries range + selectionRange, SymbolInformation a location.
        const QJsonObject range =
            object.contains(QLatin1String("range"))
                ? object.value(QLatin1String("range")).toObject()
                : object.value(QLatin1String("location")).toObject().value(QLatin1String("range")).toObject();
        const QJsonObject selection = object.contains(QLatin1String("selectionRange"))
                                          ? object.value(QLatin1String("selectionRange")).toObject()
                                          : range;
        symbol.start_line = range_line(range, "start");
        symbol.end_line = range_line(range, "end");
        symbol.line = range_line(selection, "start", &symbol.column);
        for (const QJsonValue& child : object.value(QLatin1String("children")).toArray())
        {
            symbol.children.push_back(convert(child.toObject()));
        }
        return symbol;
    };
    const bool flat = !result.isEmpty() && result.first().toObject().contains(QLatin1String("location"));
    for (const QJsonValue& value : result)
    {
        symbols.push_back(convert(value.toObject()));
    }
    if (!flat)
    {
        return symbols;
    }
    // SymbolInformation[] is flat: nest every symbol into the innermost earlier symbol whose range contains it.
    std::sort(symbols.begin(), symbols.end(), [](const structure_symbol_t& a, const structure_symbol_t& b)
              { return a.start_line != b.start_line ? a.start_line < b.start_line : a.end_line > b.end_line; });
    std::vector<structure_symbol_t> roots;
    std::function<bool(std::vector<structure_symbol_t>&, structure_symbol_t&)> insert =
        [&insert](std::vector<structure_symbol_t>& level, structure_symbol_t& symbol)
    {
        if (!level.empty() && level.back().start_line <= symbol.start_line &&
            level.back().end_line >= symbol.end_line && level.back().end_line > level.back().start_line)
        {
            if (!insert(level.back().children, symbol))
            {
                level.back().children.push_back(std::move(symbol));
            }
            return true;
        }
        return false;
    };
    for (structure_symbol_t& symbol : symbols)
    {
        if (!insert(roots, symbol))
        {
            roots.push_back(std::move(symbol));
        }
    }
    return roots;
}

std::vector<structure_symbol_t> c_structure_view::parse_fallback() const
{
    std::vector<structure_symbol_t> roots;
    if (!m_editor)
    {
        return roots;
    }
    const e_language language = c_syntax_highlighter::detect_language(m_editor->file_path());
    if (m_editor->file_path().endsWith(QLatin1String(".java")))
    {
        // Java has a syntax-only outline with fields, constructors, signatures and visibility.
        return java_outline(m_editor->toPlainText());
    }
    const std::vector<symbol_rule_t> rules = rules_for(language);
    const QStringList lines = m_editor->toPlainText().split(QLatin1Char('\n'));
    static const QStringList skip = { QStringLiteral("if"),     QStringLiteral("for"),    QStringLiteral("while"),
                                      QStringLiteral("switch"), QStringLiteral("return"), QStringLiteral("catch"),
                                      QStringLiteral("sizeof"), QStringLiteral("new"),    QStringLiteral("else") };

    // Nesting follows the indentation; a stack holds the open parents with their indentation.
    struct open_t
    {
        std::vector<structure_symbol_t>* level; ///< Children list of the parent.
        size_t index;                           ///< Index of the parent in its level.
        int indent;                             ///< Indentation of the parent line.
    };
    std::vector<open_t> stack;
    auto close_until = [&stack](int indent, int line)
    {
        while (!stack.empty() && stack.back().indent >= indent)
        {
            (*stack.back().level)[stack.back().index].end_line = qMax(0, line - 1);
            stack.pop_back();
        }
    };

    // Brace depth outside string literals; statements inside a function body are never elements, so the parser
    // skips lines while the depth is above the depth at which the last function was declared.
    static const QRegularExpression literal(QStringLiteral(R"("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')"));
    const bool braces = language == e_language::cpp || language == e_language::java || language == e_language::csharp ||
                        language == e_language::javascript || language == e_language::go ||
                        language == e_language::rust;
    int depth = 0;
    int function_depth = -1;
    auto count_braces = [&depth](const QString& code)
    {
        QString stripped = code;
        stripped.remove(literal);
        const int comment = stripped.indexOf(QLatin1String("//"));
        if (comment >= 0)
        {
            stripped.truncate(comment);
        }
        depth += stripped.count(QLatin1Char('{')) - stripped.count(QLatin1Char('}'));
    };

    bool in_block_comment = false;
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString& line = lines.at(i);
        const QString trimmed = line.trimmed();
        if (in_block_comment)
        {
            in_block_comment = !trimmed.contains(QLatin1String("*/"));
            continue;
        }
        if (trimmed.startsWith(QLatin1String("/*")))
        {
            in_block_comment = !trimmed.contains(QLatin1String("*/"));
            continue;
        }
        if (trimmed.startsWith(QLatin1String("//")) || trimmed.startsWith(QLatin1Char('*')) ||
            (language != e_language::markdown && trimmed.startsWith(QLatin1Char('#'))))
        {
            continue;
        }
        const int depth_before = depth;
        if (braces)
        {
            count_braces(line);
        }
        if (function_depth >= 0)
        {
            if (depth_before > function_depth)
            {
                // Inside the body of the last function; it ends when the depth drops back.
                if (depth <= function_depth)
                {
                    function_depth = -1;
                }
                continue;
            }
            // Still in the signature (initializer list, trailing return) or at the "{" that opens the body.
            if (depth == function_depth && trimmed.endsWith(QLatin1Char(';')))
            {
                function_depth = -1; // A declaration without a body.
            }
            else if (depth == function_depth && trimmed.contains(QLatin1Char('{')))
            {
                function_depth = -1; // A body opened and closed on this line.
            }
            continue;
        }
        for (const symbol_rule_t& rule : rules)
        {
            const QRegularExpressionMatch match = rule.pattern.match(line);
            if (!match.hasMatch())
            {
                continue;
            }
            const QString name = match.captured(1).trimmed();
            if (name.isEmpty() || skip.contains(name))
            {
                break;
            }
            int indent = 0;
            while (indent < line.size() && line.at(indent).isSpace())
            {
                ++indent;
            }
            if (language == e_language::markdown)
            {
                indent = match.captured(0).indexOf(QLatin1Char(' ')); // Heading level.
            }
            close_until(indent, i);
            structure_symbol_t symbol;
            symbol.name = name;
            symbol.kind = rule.kind;
            symbol.line = i;
            symbol.column = qMax(0, match.capturedStart(1));
            symbol.start_line = i;
            symbol.end_line = lines.size() - 1;
            if (rule.pattern.captureCount() >= 2 && match.hasCaptured(2))
            {
                symbol.detail = compact_parameters(match.captured(2));
            }
            // Members of a class are methods; free functions stay functions.
            if (!stack.empty() && symbol.kind == k_kind_function)
            {
                const structure_symbol_t& parent = (*stack.back().level)[stack.back().index];
                if (is_class_like(parent.kind))
                {
                    symbol.kind = symbol.name == parent.name ? k_kind_constructor : k_kind_method;
                }
            }
            else if (!stack.empty() && symbol.kind == k_kind_method)
            {
                const structure_symbol_t& parent = (*stack.back().level)[stack.back().index];
                if (symbol.name == parent.name)
                {
                    symbol.kind = k_kind_constructor;
                }
            }
            std::vector<structure_symbol_t>* level =
                stack.empty() ? &roots : &(*stack.back().level)[stack.back().index].children;
            level->push_back(std::move(symbol));
            const int kind = level->back().kind;
            if ((kind == k_kind_function || kind == k_kind_method || kind == k_kind_constructor) && braces)
            {
                // A body opened (and maybe closed) on the signature line is tracked like one on the next line.
                const bool closed = trimmed.endsWith(QLatin1Char(';')) || trimmed.contains(QLatin1Char('{'));
                function_depth = depth > depth_before ? depth_before : (closed ? -1 : depth_before);
            }
            if (is_class_like(kind) || kind == k_kind_namespace || kind == k_kind_module ||
                language == e_language::markdown)
            {
                stack.push_back({ level, level->size() - 1, indent });
            }
            break;
        }
    }
    // A parsed element ends before the next element of its level (the caret lookup needs closed ranges).
    std::function<void(std::vector<structure_symbol_t>&, int)> close_ranges =
        [&close_ranges](std::vector<structure_symbol_t>& level, int parent_end)
    {
        for (size_t i = 0; i < level.size(); ++i)
        {
            const int next = i + 1 < level.size() ? level[i + 1].start_line - 1 : parent_end;
            level[i].end_line = qMin(level[i].end_line, qMax(level[i].start_line, next));
            close_ranges(level[i].children, level[i].end_line);
        }
    };
    close_ranges(roots, lines.size() - 1);
    std::vector<structure_symbol_t> result = std::move(roots);
    resolve_visibility(result);
    return result;
}

void c_structure_view::resolve_visibility(std::vector<structure_symbol_t>& symbols) const
{
    if (!m_editor)
    {
        return;
    }
    const e_language language = c_syntax_highlighter::detect_language(m_editor->file_path());
    if (language != e_language::java && language != e_language::csharp && language != e_language::cpp)
    {
        return;
    }
    const QStringList lines = m_editor->toPlainText().split(QLatin1Char('\n'));
    static const QRegularExpression modifier(QStringLiteral(R"(\b(public|protected|private)\b)"));
    static const QRegularExpression label(QStringLiteral(R"(^\s*(public|protected|private)\s*:)"));
    auto from_word = [](const QString& word)
    {
        if (word == QLatin1String("public"))
        {
            return e_member_visibility::public_access;
        }
        if (word == QLatin1String("protected"))
        {
            return e_member_visibility::protected_access;
        }
        return e_member_visibility::private_access;
    };

    std::function<void(std::vector<structure_symbol_t>&, const structure_symbol_t*)> visit =
        [&](std::vector<structure_symbol_t>& level, const structure_symbol_t* parent)
    {
        for (structure_symbol_t& symbol : level)
        {
            if (symbol.line >= 0 && symbol.line < lines.size())
            {
                const QString declaration = lines.at(symbol.line).left(symbol.column);
                if (language == e_language::cpp)
                {
                    // Members of a class get the visibility of the nearest access label above them.
                    if (parent && is_class_like(parent->kind) && parent->kind != k_kind_enum)
                    {
                        const QString head = parent->line < lines.size() ? lines.at(parent->line) : QString();
                        symbol.visibility = head.contains(QLatin1String("struct"))
                                                ? e_member_visibility::public_access
                                                : e_member_visibility::private_access;
                        for (int i = symbol.line - 1; i > parent->line && i >= 0; --i)
                        {
                            const QRegularExpressionMatch match = label.match(lines.at(i));
                            if (match.hasMatch())
                            {
                                symbol.visibility = from_word(match.captured(1));
                                break;
                            }
                        }
                    }
                }
                else
                {
                    const QRegularExpressionMatch match = modifier.match(declaration);
                    if (match.hasMatch())
                    {
                        symbol.visibility = from_word(match.captured(1));
                    }
                    else if (parent && parent->kind == k_kind_interface)
                    {
                        symbol.visibility = e_member_visibility::public_access;
                    }
                    else if (symbol.kind != k_kind_enum_member)
                    {
                        // Java defaults to package-private; C# members to private, C# types to internal.
                        symbol.visibility = language == e_language::java ? e_member_visibility::package_access
                                            : is_class_like(symbol.kind) ? e_member_visibility::package_access
                                                                         : e_member_visibility::private_access;
                    }
                }
            }
            visit(symbol.children, &symbol);
        }
    };
    visit(symbols, nullptr);
}

void c_structure_view::set_symbols(std::vector<structure_symbol_t> symbols)
{
    m_symbols = std::move(symbols);
    m_has_visibility = false;
    std::function<void(const std::vector<structure_symbol_t>&)> scan = [&](const std::vector<structure_symbol_t>& level)
    {
        for (const structure_symbol_t& symbol : level)
        {
            m_has_visibility = m_has_visibility || symbol.visibility != e_member_visibility::unknown;
            scan(symbol.children);
        }
    };
    scan(m_symbols);
    populate();
}

void c_structure_view::populate()
{
    const QString selected = currentItem() ? currentItem()->data(0, k_path_role).toString() : QString();
    const int scroll = verticalScrollBar() ? verticalScrollBar()->value() : 0;
    m_navigating = true;
    clear();
    QTreeWidgetItem* reselect = nullptr;

    std::function<void(const std::vector<structure_symbol_t>&, QTreeWidgetItem*, const structure_symbol_t*,
                       const QString&)>
        add = [&](const std::vector<structure_symbol_t>& level, QTreeWidgetItem* parent_item,
                  const structure_symbol_t* parent, const QString& prefix)
    {
        std::vector<const structure_symbol_t*> shown;
        for (const structure_symbol_t& symbol : level)
        {
            // Show › Fields (the reference FieldsFilter hides fields and enum constants; variables only in types).
            const bool field = symbol.kind == k_kind_field || symbol.kind == k_kind_enum_member ||
                               ((symbol.kind == k_kind_variable || symbol.kind == k_kind_constant) && parent &&
                                is_class_like(parent->kind));
            if (!m_show_fields && field)
            {
                continue;
            }
            // Show › Non-public (PublicElementsFilter).
            if (!m_show_non_public && symbol.visibility != e_member_visibility::unknown &&
                symbol.visibility != e_member_visibility::public_access)
            {
                continue;
            }
            shown.push_back(&symbol);
        }
        // The reference chains the active sorters in their declaration order: kind, visibility, alphabetical.
        std::stable_sort(shown.begin(), shown.end(),
                         [this](const structure_symbol_t* a, const structure_symbol_t* b)
                         {
                             if (m_sort_by_kind && kind_weight(a->kind) != kind_weight(b->kind))
                             {
                                 return kind_weight(a->kind) < kind_weight(b->kind);
                             }
                             if (m_sort_by_visibility && m_has_visibility &&
                                 visibility_weight(a->visibility) != visibility_weight(b->visibility))
                             {
                                 return visibility_weight(a->visibility) < visibility_weight(b->visibility);
                             }
                             if (m_sort_alphabetically)
                             {
                                 return QString::compare(a->name, b->name, Qt::CaseInsensitive) < 0;
                             }
                             return false;
                         });
        for (const structure_symbol_t* symbol : shown)
        {
            auto* item = parent_item ? new QTreeWidgetItem(parent_item) : new QTreeWidgetItem(this);
            const QString path = prefix + QLatin1Char('/') + symbol->name;
            item->setText(0, symbol->name);
            item->setData(0, k_detail_role, symbol->detail);
            item->setData(0, k_kind_role, symbol->kind);
            item->setData(0, k_visibility_role, static_cast<int>(symbol->visibility));
            item->setData(0, k_badge_slot_role, m_has_visibility);
            item->setData(0, k_line_role, symbol->line);
            item->setData(0, k_column_role, symbol->column);
            item->setData(0, k_path_role, path);
            item->setData(0, k_start_role, symbol->start_line);
            item->setData(0, k_end_role, symbol->end_line);
            if (path == selected)
            {
                reselect = item;
            }
            add(symbol->children, item, symbol, path);
            item->setExpanded(!m_collapsed.contains(path));
        }
    };
    add(m_symbols, nullptr, nullptr, QString());
    if (reselect)
    {
        setCurrentItem(reselect);
    }
    if (verticalScrollBar())
    {
        verticalScrollBar()->setValue(scroll);
    }
    m_navigating = false;
    viewport()->update();
}

void c_structure_view::navigate(QTreeWidgetItem* item, bool focus)
{
    if (!m_editor || !item)
    {
        return;
    }
    m_navigating = true;
    m_editor->go_to(item->data(0, k_line_role).toInt() + 1, item->data(0, k_column_role).toInt() + 1);
    m_navigating = false;
    if (!focus)
    {
        setFocus(Qt::OtherFocusReason);
    }
}

void c_structure_view::select_caret_element()
{
    if (!m_editor || m_navigating)
    {
        return;
    }
    int line = 0;
    int column = 0;
    m_editor->caret_position(line, column);
    // The innermost element whose range contains the caret line.
    QTreeWidgetItem* best = nullptr;
    std::function<void(QTreeWidgetItem*)> visit = [&](QTreeWidgetItem* item)
    {
        for (int i = 0; i < item->childCount(); ++i)
        {
            QTreeWidgetItem* child = item->child(i);
            const int start = child->data(0, k_start_role).toInt();
            const int end = child->data(0, k_end_role).toInt();
            if (start <= line && line <= end)
            {
                best = child;
                visit(child);
                return;
            }
        }
    };
    visit(invisibleRootItem());
    if (best && best != currentItem())
    {
        m_navigating = true;
        setCurrentItem(best);
        scrollToItem(best);
        m_navigating = false;
    }
}

void c_structure_view::expand_all_nodes()
{
    m_collapsed.clear();
    expandAll();
}

void c_structure_view::collapse_all_nodes()
{
    collapseAll();
}

void c_structure_view::store(const QString& key, bool value)
{
    QSettings().setValue(QStringLiteral("structure/") + key, value);
    populate();
}

void c_structure_view::fill_view_options(QMenu* menu)
{
    // The reference getViewActions(): "Sort", "Show" and "Group" sections, each sorted by name. Java-only actions
    // (By Visibility, Non-public) are offered for languages with visibility.
    auto add_toggle = [menu](const QString& text, bool checked)
    {
        QAction* action = menu->addAction(text);
        action->setCheckable(true);
        action->setChecked(checked);
        return action;
    };
    menu->addSection(tr("Sort"));
    connect(add_toggle(tr("Alphabetically"), m_sort_alphabetically), &QAction::toggled, this,
            [this](bool on)
            {
                m_sort_alphabetically = on;
                store(QStringLiteral("sort_alphabetically"), on);
            });
    connect(add_toggle(tr("By Kind"), m_sort_by_kind), &QAction::toggled, this,
            [this](bool on)
            {
                m_sort_by_kind = on;
                store(QStringLiteral("sort_by_kind"), on);
            });
    if (m_has_visibility)
    {
        connect(add_toggle(tr("By Visibility"), m_sort_by_visibility), &QAction::toggled, this,
                [this](bool on)
                {
                    m_sort_by_visibility = on;
                    store(QStringLiteral("sort_by_visibility"), on);
                });
    }
    menu->addSection(tr("Show"));
    connect(add_toggle(tr("Fields"), m_show_fields), &QAction::toggled, this,
            [this](bool on)
            {
                m_show_fields = on;
                store(QStringLiteral("show_fields"), on);
            });
    if (m_has_visibility)
    {
        connect(add_toggle(tr("Non-public"), m_show_non_public), &QAction::toggled, this,
                [this](bool on)
                {
                    m_show_non_public = on;
                    store(QStringLiteral("show_non_public"), on);
                });
    }
}

void c_structure_view::fill_options(QMenu* menu)
{
    // The reference getDotsActions(): Expand All, Collapse All, then the two autoscroll toggles.
    connect(menu->addAction(tr("Expand All") + QStringLiteral("\tCtrl+NumPad +")), &QAction::triggered, this,
            &c_structure_view::expand_all_nodes);
    connect(menu->addAction(tr("Collapse All") + QStringLiteral("\tCtrl+NumPad -")), &QAction::triggered, this,
            &c_structure_view::collapse_all_nodes);
    menu->addSeparator();
    QAction* to_source = menu->addAction(tr("Navigate with Single Click"));
    to_source->setCheckable(true);
    to_source->setChecked(m_navigate_single_click);
    to_source->setToolTip(tr("When an element is selected, open it for editing"));
    connect(to_source, &QAction::toggled, this,
            [this](bool on)
            {
                m_navigate_single_click = on;
                QSettings().setValue(QStringLiteral("structure/autoscroll_to_source"), on);
            });
    QAction* from_source = menu->addAction(tr("Always Select Opened Element"));
    from_source->setCheckable(true);
    from_source->setChecked(m_autoscroll_from_source);
    from_source->setToolTip(tr("When an editor tab is selected, select the corresponding element in this view"));
    connect(from_source, &QAction::toggled, this,
            [this](bool on)
            {
                m_autoscroll_from_source = on;
                QSettings().setValue(QStringLiteral("structure/autoscroll_from_source"), on);
                if (on)
                {
                    select_caret_element();
                }
            });
}

void c_structure_view::paintEvent(QPaintEvent* event)
{
    QTreeWidget::paintEvent(event);
    QPainter painter(viewport());
    if (topLevelItemCount() == 0)
    {
        // "No structure" without a structure-capable editor (StructureViewWrapperImpl), otherwise the tree's own
        // status text "Structure is empty".
        const bool supported =
            m_editor && !rules_for(c_syntax_highlighter::detect_language(m_editor->file_path())).empty();
        painter.setPen(get_palette().text_muted);
        painter.drawText(viewport()->rect(), Qt::AlignCenter,
                         m_editor && (supported || !m_symbols.empty()) ? tr("Structure is empty") : tr("No structure"));
    }
    if (m_speed_search.isEmpty())
    {
        return;
    }
    // Speed search field at the top of the tree: search icon, the typed text, red when nothing matches.
    bool found = false;
    for (QTreeWidgetItemIterator it(this); *it && !found; ++it)
    {
        found = (*it)->text(0).contains(m_speed_search, Qt::CaseInsensitive);
    }
    const QFontMetrics fm(font());
    const QRect box(4, 2, qMin(viewport()->width() - 8, fm.horizontalAdvance(m_speed_search) + 16 + 6 + 16), 26);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(k_speed_search_border);
    painter.setBrush(get_palette().island_bg);
    painter.drawRoundedRect(QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    c_icon_painter::draw_svg(painter, QRectF(box.left() + 6, box.top() + 5, 16, 16), QStringLiteral("search"));
    painter.setPen(found ? get_palette().text : k_speed_search_error);
    painter.drawText(box.adjusted(6 + 16 + 4, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, m_speed_search);
}

void c_structure_view::drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem opt = option;
    const bool selected = selectionModel()->isSelected(index);
    if (selected || index == m_hover)
    {
        // selection-bg-active (#2A4371) with focus, selection-bg-inactive (#33353B) without, Tree.hoverBackground on
        // hover; one rounded bar ending before the overlay scrollbar column like the Project tree.
        const QColor color = selected ? (hasFocus() ? get_palette().selection : get_palette().selection_idle)
                                      : (hasFocus() ? get_palette().row_hover : get_palette().row_hover_idle);
        const QRect bar(viewport()->rect().left() + 2, option.rect.top(), viewport()->width() - 13,
                        option.rect.height());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawRoundedRect(QRectF(bar), 4, 4);
        painter->restore();
        opt.state &= ~QStyle::State_Selected;
    }
    opt.state &= ~QStyle::State_MouseOver;
    QTreeWidget::drawRow(painter, opt, index);
}

void c_structure_view::drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const
{
    const QTreeWidgetItem* item = itemFromIndex(index);
    if (!item || item->childCount() == 0)
    {
        return;
    }
    const QRectF arrow(rect.right() - 18, rect.top() + (rect.height() - 16) / 2, 16, 16);
    c_icon_painter::draw_svg(*painter, arrow,
                             item->isExpanded() ? QStringLiteral("tree_chevron_down")
                                                : QStringLiteral("tree_chevron_right"));
}

void c_structure_view::speed_search_select(QTreeWidgetItem* from, int direction, bool inclusive)
{
    std::vector<QTreeWidgetItem*> items;
    for (QTreeWidgetItemIterator it(this); *it; ++it)
    {
        items.push_back(*it);
    }
    if (items.empty())
    {
        return;
    }
    const auto start_it = std::find(items.begin(), items.end(), from);
    const int start = start_it == items.end() ? 0 : static_cast<int>(start_it - items.begin());
    const int count = static_cast<int>(items.size());
    for (int step = inclusive ? 0 : 1; step <= count; ++step)
    {
        QTreeWidgetItem* item = items[static_cast<size_t>(((start + direction * step) % count + count) % count)];
        if (item->text(0).contains(m_speed_search, Qt::CaseInsensitive))
        {
            setCurrentItem(item);
            scrollToItem(item);
            return;
        }
    }
}

void c_structure_view::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_F4 && event->modifiers() == Qt::NoModifier)
    {
        navigate(currentItem(), true); // EditSource.
        return;
    }
    if (!m_speed_search.isEmpty())
    {
        switch (event->key())
        {
        case Qt::Key_Escape:
            m_speed_search.clear();
            viewport()->update();
            return;
        case Qt::Key_Backspace:
            m_speed_search.chop(1);
            speed_search_select(currentItem(), 1, true);
            viewport()->update();
            return;
        case Qt::Key_Down:
            speed_search_select(currentItem(), 1, false);
            viewport()->update();
            return;
        case Qt::Key_Up:
            speed_search_select(currentItem(), -1, false);
            viewport()->update();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            m_speed_search.clear();
            viewport()->update();
            break;
        default:
            break;
        }
    }
    const QString text = event->text();
    const bool printable = !text.isEmpty() && text.at(0).isPrint() &&
                           !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
                           !(m_speed_search.isEmpty() && text == QLatin1String(" "));
    if (printable)
    {
        m_speed_search += text;
        speed_search_select(currentItem(), 1, true);
        viewport()->update();
        return;
    }
    QTreeWidget::keyPressEvent(event);
}

void c_structure_view::mouseMoveEvent(QMouseEvent* event)
{
    const QModelIndex index = indexAt(event->position().toPoint());
    if (QPersistentModelIndex(index) != m_hover)
    {
        m_hover = index;
        viewport()->update();
    }
    QTreeWidget::mouseMoveEvent(event);
}

void c_structure_view::leaveEvent(QEvent* event)
{
    m_hover = QPersistentModelIndex();
    viewport()->update();
    QTreeWidget::leaveEvent(event);
}

void c_structure_view::focusOutEvent(QFocusEvent* event)
{
    if (!m_speed_search.isEmpty())
    {
        m_speed_search.clear();
        viewport()->update();
    }
    QTreeWidget::focusOutEvent(event);
}

void c_structure_view::contextMenuEvent(QContextMenuEvent* event)
{
    QTreeWidgetItem* item = itemAt(viewport()->mapFromGlobal(event->globalPos()));
    if (!item)
    {
        return;
    }
    setCurrentItem(item);
    // The reference "StructureViewPopupMenu": EditSource, FindUsages, RenameElement, Refactor, CutCopyPaste, ...
    // Entries without an implementation here (Refactor submenu, Cut, Paste, VCS, Compare) are left out.
    QMenu menu(this);
    connect(menu.addAction(tr("Jump to Source") + QStringLiteral("\tF4")), &QAction::triggered, this,
            [this, item]() { navigate(item, true); });
    menu.addSeparator();
    connect(menu.addAction(tr("Find Usages") + QStringLiteral("\tAlt+F7")), &QAction::triggered, this,
            [this, item]()
            {
                navigate(item, true);
                emit action_requested(QStringLiteral("edit.find_usages"));
            });
    connect(menu.addAction(tr("Rename…") + QStringLiteral("\tShift+F6")), &QAction::triggered, this,
            [this, item]()
            {
                navigate(item, true);
                emit action_requested(QStringLiteral("refactor.rename"));
            });
    menu.addSeparator();
    connect(menu.addAction(tr("Copy") + QStringLiteral("\tCtrl+C")), &QAction::triggered, this,
            [item]() { QApplication::clipboard()->setText(item->text(0)); });
    menu.exec(event->globalPos());
}

} // namespace ts_ide
