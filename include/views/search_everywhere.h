/**
 * @file views/search_everywhere.h
 * @brief "Search Everywhere" popup (Double Shift) with All / Files / Actions / Text tabs.
 */
#pragma once

#include <QFrame>
#include <QStringList>

#include <functional>

class QJsonArray;

class QButtonGroup;
class QLineEdit;
class QListWidget;
class QTimer;

namespace ts_ide
{

/**
 * @brief Search scopes of the popup.
 */
enum class e_search_scope
{
    all,     ///< Files and actions.
    files,   ///< Project files by name.
    actions, ///< Menu actions by label.
    text,    ///< Full-text search in project files.
    classes, ///< Classes, structs, enums and interfaces from the language server (workspace/symbol).
    symbols  ///< All symbols from the language server (workspace/symbol).
};

/**
 * @brief Asynchronous workspace symbol lookup: calls the callback with the LSP SymbolInformation array.
 */
using symbol_provider_t = std::function<void(const QString& query, std::function<void(const QJsonArray&)> done)>;

/**
 * @brief Popup that searches project files, IDE actions and file contents.
 */
class c_search_everywhere : public QFrame
{
    Q_OBJECT

public:
    /**
     * @brief Creates the popup.
     * @param parent Window the popup is centred on.
     */
    explicit c_search_everywhere(QWidget* parent);

    /**
     * @brief Sets the directory to search in.
     * @param root Project root (empty = only actions).
     */
    void set_root(const QString& root);

    /**
     * @brief Shows the popup with a scope pre-selected.
     * @param scope   Initial scope.
     * @param initial Initial query text.
     */
    void popup(e_search_scope scope, const QString& initial = QString());

    /**
     * @brief Sets the source of the Classes and Symbols tabs.
     * @param provider Workspace symbol lookup (empty = tabs show nothing).
     */
    void set_symbol_provider(symbol_provider_t provider);

signals:
    /**
     * @brief The user picked a file (optionally a line for text hits).
     * @param path Absolute path.
     * @param line 1-based line (0 = none).
     */
    void file_chosen(const QString& path, int line);

    /**
     * @brief The user picked an action.
     * @param id Action identifier.
     */
    void action_chosen(const QString& id);

protected:
    /**
     * @brief Handles Up/Down/Enter/Escape/Tab in the search field.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Re-runs the search for the current text and scope. */
    void update_results();

    /** @brief Activates the selected result. */
    void activate_current();

    /**
     * @brief Requests workspace symbols and appends the matching rows when they arrive.
     * @param query   Query text.
     * @param classes Only classes, structs, enums and interfaces.
     * @param limit   Maximum number of rows.
     */
    void request_symbols(const QString& query, bool classes, int limit);

    /**
     * @brief Lists project files (cached).
     * @return Absolute file paths.
     */
    const QStringList& project_files();

    QString m_root;                   ///< Search root.
    QStringList m_files;              ///< Cached file list.
    bool m_files_loaded = false;      ///< Cache valid.
    QButtonGroup* m_scopes = nullptr; ///< Scope tabs.
    QLineEdit* m_query = nullptr;     ///< Query input.
    QListWidget* m_results = nullptr; ///< Results.
    QTimer* m_debounce = nullptr;     ///< Debounces text searches.
    symbol_provider_t m_symbols;      ///< Workspace symbol lookup.
    int m_generation = 0;             ///< Incremented per search; stale symbol replies are dropped.
};

} // namespace ts_ide
