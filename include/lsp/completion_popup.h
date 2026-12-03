/**
 * @file lsp/completion_popup.h
 * @brief Code completion popup (Ctrl+Space) in IntelliJ style.
 */
#pragma once

#include <QFrame>
#include <QJsonObject>

#include <vector>

class QLabel;
class QListWidget;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief One completion proposal.
 */
struct completion_item_t
{
    QString label;       ///< Text shown.
    QString detail;      ///< Type / signature (right column).
    QString filter;      ///< Text used for filtering (filterText or label).
    QString insert;      ///< Text to insert (snippet syntax allowed).
    bool snippet = false; ///< insert uses snippet syntax ($1, ${1:x}).
    int kind = 0;        ///< LSP CompletionItemKind.
    QString sort;        ///< sortText.
    QJsonObject raw;     ///< Original item (textEdit, additionalTextEdits).
};

/**
 * @brief Popup list of completion proposals attached to an editor.
 */
class c_completion_popup : public QFrame
{
    Q_OBJECT

public:
    /**
     * @brief Creates the popup.
     * @param parent Parent (window).
     */
    explicit c_completion_popup(QWidget* parent = nullptr);

    /**
     * @brief Shows proposals below the caret.
     * @param editor Editor.
     * @param items  Proposals.
     * @param start  Document position where the typed prefix begins.
     */
    void show_items(c_code_editor* editor, std::vector<completion_item_t> items, int start);

    /** @return True while visible. */
    bool active() const;

    /** @brief Re-filters with the text between the prefix start and the caret. */
    void refilter();

    /**
     * @brief Handles a key of the editor while open.
     * @param key Key code.
     * @return True if consumed.
     */
    bool handle_key(int key);

    /**
     * @brief Returns the icon resource for a CompletionItemKind / SymbolKind.
     * @param kind   Kind.
     * @param symbol True for SymbolKind numbering.
     * @return SVG resource name.
     */
    static QString kind_icon(int kind, bool symbol = false);

signals:
    /**
     * @brief A proposal was accepted.
     * @param item  Proposal.
     * @param start Prefix start position.
     */
    void accepted(const completion_item_t& item, int start);

protected:
    /** @copydoc QWidget::eventFilter */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Inserts the selected item. */
    void accept_current();

    QListWidget* m_list = nullptr;          ///< Proposal list.
    QLabel* m_footer = nullptr;             ///< Advertiser line.
    c_code_editor* m_editor = nullptr;      ///< Target editor.
    std::vector<completion_item_t> m_items; ///< All proposals.
    int m_start = 0;                        ///< Prefix start.
};

} // namespace ts_ide
