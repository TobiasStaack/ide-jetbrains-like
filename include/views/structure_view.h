/**
 * @file views/structure_view.h
 * @brief "Structure" tool window: classes, functions and other symbols of the active file.
 */
#pragma once

#include <QPersistentModelIndex>
#include <QSet>
#include <QTreeWidget>

#include <functional>
#include <vector>

class QJsonArray;
class QMenu;
class QTimer;

namespace ts_ide
{

class c_code_editor;
class c_lsp_manager;

/**
 * @brief Visibility of a structure element, shown as the second icon of a row like the reference.
 */
enum class e_member_visibility
{
    unknown,          ///< The language has no visibility for this element; no badge is shown.
    public_access,    ///< Public element.
    protected_access, ///< Protected element.
    package_access,   ///< Package-private element (Java default).
    private_access    ///< Private element.
};

/**
 * @brief One element of the structure tree (LSP DocumentSymbol or a parsed fallback symbol).
 */
struct structure_symbol_t
{
    QString name;                                                  ///< Element name.
    QString detail;                                                ///< Signature or type, painted grey after the name.
    int kind = 0;                                                  ///< LSP SymbolKind (5 = class, 6 = method …).
    e_member_visibility visibility = e_member_visibility::unknown; ///< Visibility badge.
    int line = 0;                                                  ///< 0-based line of the name.
    int column = 0;                                                ///< 0-based column of the name.
    int start_line = 0;                                            ///< 0-based first line of the whole element.
    int end_line = 0;                                              ///< 0-based last line of the whole element.
    std::vector<structure_symbol_t> children;                      ///< Nested elements.
};

/**
 * @brief Outline of the current editor's file: LSP textDocument/documentSymbol with a regex fallback.
 *
 * Mirrors the reference StructureViewComponent of the new UI: sorters and filters live in the header's
 * "View Options" popup, Expand All / Collapse All and the two autoscroll toggles in the Options menu.
 */
class c_structure_view : public QTreeWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_structure_view(QWidget* parent = nullptr);

    /**
     * @brief Sets how the view reaches the language servers (evaluated lazily, may return nullptr).
     * @param provider Function returning the LSP manager.
     */
    void set_lsp_provider(std::function<c_lsp_manager*()> provider);

    /**
     * @brief Shows the outline of an editor (nullptr shows "No structure").
     * @param editor Active editor.
     */
    void set_editor(c_code_editor* editor);

    /**
     * @brief Re-reads the symbols of the current editor (language server first, parser as fallback).
     */
    void rebuild();

    /**
     * @brief Fills the "View Options" popup: Sort, Show sections like the reference getViewActions().
     * @param menu Menu to fill.
     */
    void fill_view_options(QMenu* menu);

    /**
     * @brief Adds the reference "dots" actions (Expand All, Collapse All, autoscroll toggles) to a menu.
     * @param menu Menu to fill.
     */
    void fill_options(QMenu* menu);

    /** @brief Expands every node. */
    void expand_all_nodes();

    /** @brief Collapses every node. */
    void collapse_all_nodes();

    /**
     * @brief Selects the element at the editor caret (the reference "Always Select Opened Element").
     */
    void select_caret_element();

signals:
    /**
     * @brief Requests a global action after the editor caret was moved to the selected element.
     * @param id Action identifier ("edit.find_usages", "refactor.rename").
     */
    void action_requested(const QString& id);

protected:
    /**
     * @brief Paints the empty-state text when there are no rows, and the speed search field.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Paints the rounded selection or hover bar behind a row.
     * @param painter Painter.
     * @param option  Row options.
     * @param index   Row index.
     */
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    /**
     * @brief Paints the expand / collapse chevron of the reference (Tree.expandedIcon, Tree.collapsedIcon).
     * @param painter Painter.
     * @param rect    Branch area.
     * @param index   Row index.
     */
    void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override;

    /**
     * @brief Handles F4, Enter and the speed search keys.
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override;

    /**
     * @brief Tracks the hovered row.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

    /**
     * @brief Clears the hovered row.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override;

    /**
     * @brief Shows the reference "StructureViewPopupMenu".
     * @param event Context menu event.
     */
    void contextMenuEvent(QContextMenuEvent* event) override;

    /**
     * @brief Ends the speed search when the tree loses the focus.
     * @param event Focus event.
     */
    void focusOutEvent(QFocusEvent* event) override;

private:
    /**
     * @brief Parses the editor text with the per-language patterns (used without a language server).
     * @return Symbols.
     */
    std::vector<structure_symbol_t> parse_fallback() const;

    /**
     * @brief Converts a documentSymbol response (DocumentSymbol[] or SymbolInformation[]).
     * @param result Response array.
     * @return Symbols.
     */
    static std::vector<structure_symbol_t> parse_lsp(const QJsonArray& result);

    /**
     * @brief Derives visibility badges from the source text for languages that have them.
     * @param symbols Symbols to update.
     */
    void resolve_visibility(std::vector<structure_symbol_t>& symbols) const;

    /**
     * @brief Stores new symbols and repopulates the tree.
     * @param symbols Symbols.
     */
    void set_symbols(std::vector<structure_symbol_t> symbols);

    /**
     * @brief Rebuilds the tree items from the symbols, the sorters and the filters (keeps the expansion).
     */
    void populate();

    /**
     * @brief Moves the editor caret to an item.
     * @param item  Tree item.
     * @param focus True to focus the editor (double click, Enter, F4).
     */
    void navigate(QTreeWidgetItem* item, bool focus);

    /**
     * @brief Selects the next item matching the speed search text.
     * @param from      Row to start at.
     * @param direction 1 forward, -1 backward.
     * @param inclusive True to test the start row itself.
     */
    void speed_search_select(QTreeWidgetItem* from, int direction, bool inclusive);

    /**
     * @brief Stores a toggle in the settings and repopulates.
     * @param key   Settings key below "structure/".
     * @param value New value.
     */
    void store(const QString& key, bool value);

    c_code_editor* m_editor = nullptr;         ///< Editor being outlined.
    std::function<c_lsp_manager*()> m_lsp;     ///< Language server access.
    std::vector<structure_symbol_t> m_symbols; ///< Current symbols.
    QSet<QString> m_collapsed;                 ///< Paths of nodes the user collapsed.
    QTimer* m_rebuild_timer = nullptr;         ///< Debounces document changes.
    QTimer* m_caret_timer = nullptr;           ///< Debounces caret moves.
    int m_generation = 0;                      ///< Increases with every request (drops stale replies).
    bool m_has_visibility = false;             ///< At least one element has a visibility badge.
    bool m_sort_alphabetically = false;        ///< Sort › Alphabetically.
    bool m_sort_by_kind = true;                ///< Sort › By Kind (enabled by default).
    bool m_sort_by_visibility = false;         ///< Sort › By Visibility.
    bool m_show_fields = true;                 ///< Show › Fields.
    bool m_show_non_public = true;             ///< Show › Non-public.
    bool m_navigate_single_click = true;       ///< Navigate with Single Click (AUTOSCROLL_MODE).
    bool m_autoscroll_from_source = false;     ///< Always Select Opened Element.
    bool m_navigating = false;                 ///< Set while the view itself moves the caret.
    QPersistentModelIndex m_hover;             ///< Hovered row.
    QString m_speed_search;                    ///< Speed search text (empty = inactive).
};

} // namespace ts_ide
