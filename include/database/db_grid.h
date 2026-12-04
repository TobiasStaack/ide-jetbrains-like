/**
 * @file database/db_grid.h
 * @brief Paged result grid and table data editor of the Database tool windows.
 */
#pragma once

#include <QAbstractTableModel>
#include <QMap>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <QWidget>

class QLabel;
class QComboBox;
class QTableView;

namespace ts_ide
{

class c_flat_button;

/**
 * @brief One pending grid edit, ready to show in "Database Changes" and to submit.
 */
struct db_change_t
{
    QString sql;              ///< Statement with placeholders.
    QVector<QVariant> values; ///< Bound values in placeholder order.
    QString display;          ///< Statement with literals, for display.
    char kind = 'u';          ///< 'u' update, 'i' insert, 'd' delete.
};

/**
 * @brief Table model that shows one page of a query, or of a table with editable cells.
 *
 * Edits are kept as pending changes (the reference grid "mutations") until submit() or revert(). Rows of a table are
 * identified by the primary key, by `rowid` for SQLite tables without one, or else by all original values.
 */
class c_db_grid_model : public QAbstractTableModel
{
    Q_OBJECT

public:
    /**
     * @brief Creates an empty model.
     * @param parent Owner.
     */
    explicit c_db_grid_model(QObject* parent = nullptr);

    /**
     * @brief Shows the result of a SELECT statement.
     * @param connection Qt SQL connection name.
     * @param sql        Query text (without a trailing semicolon).
     */
    void set_query(const QString& connection, const QString& sql);

    /**
     * @brief Shows a table for editing.
     * @param connection Qt SQL connection name.
     * @param schema     Schema name, may be empty.
     * @param table      Table name.
     * @param read_only  Rejects edits.
     */
    void set_table(const QString& connection, const QString& schema, const QString& table, bool read_only);

    /**
     * @brief Loads one page.
     * @param page 0-based page.
     * @return Error text, empty on success.
     */
    QString load_page(int page);

    /**
     * @brief Sets the page size and reloads the first page.
     * @param size Rows per page; 0 shows all rows.
     */
    void set_page_size(int size);

    /**
     * @brief Returns the current page.
     * @return 0-based page.
     */
    int page() const { return m_page; }

    /**
     * @brief Returns the page size.
     * @return Rows per page, 0 for all.
     */
    int page_size() const { return m_page_size; }

    /**
     * @brief Returns the total number of rows (counted with SELECT COUNT(*)), or -1 when unknown.
     * @return Row count.
     */
    qint64 total() const { return m_total; }

    /**
     * @brief Returns the number of appended, not yet submitted rows.
     * @return Row count.
     */
    int inserted_count() const { return m_inserted; }

    /**
     * @brief Returns the time the last page took to load.
     * @return Milliseconds.
     */
    qint64 elapsed_ms() const { return m_elapsed; }

    /**
     * @brief Returns whether the model shows an editable table.
     * @return True for the data editor.
     */
    bool editable() const { return !m_table.isEmpty() && !m_read_only; }

    /**
     * @brief Returns a title for the result tab ("schema.table" or "Result").
     * @return Title.
     */
    QString title() const;

    /**
     * @brief Appends an empty row (the reference "Add Row").
     */
    void add_row();

    /**
     * @brief Marks rows for deletion, or drops them when they are pending inserts.
     * @param rows Row indexes.
     */
    void delete_rows(QList<int> rows);

    /**
     * @brief Returns the pending changes as statements.
     * @return Changes in submit order.
     */
    QList<db_change_t> changes() const;

    /**
     * @brief Executes the pending changes in one transaction and reloads the page.
     * @return Error text, empty on success.
     */
    QString submit_changes();

    /**
     * @brief Drops every pending change.
     */
    void revert_changes();

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;

signals:
    /**
     * @brief Emitted when the pending changes change.
     */
    void changes_changed();

private:
    /**
     * @brief Quotes an identifier for the current driver.
     * @param name Identifier.
     * @return Quoted identifier.
     */
    QString quote(const QString& name) const;

    /**
     * @brief Returns the quoted, schema-qualified table name.
     * @return Table reference.
     */
    QString table_ref() const;

    /**
     * @brief Builds the WHERE clause that identifies an original row.
     * @param row    Row index.
     * @param values Receives the bound values.
     * @param text   Receives the display text.
     * @return SQL condition with placeholders.
     */
    QString row_condition(int row, QVector<QVariant>& values, QString& text) const;

    /**
     * @brief Formats a value as SQL literal for display.
     * @param value Value.
     * @return Literal.
     */
    static QString literal(const QVariant& value);

    QString m_connection;                   ///< Qt SQL connection name.
    QString m_sql;                          ///< Query (result mode).
    QString m_schema;                       ///< Schema (table mode).
    QString m_table;                        ///< Table (table mode).
    bool m_read_only = false;               ///< Rejects edits.
    bool m_use_rowid = false;               ///< Rows are identified by SQLite rowid (hidden first column).
    QStringList m_columns;                  ///< Visible column names.
    QList<int> m_key;                       ///< Indexes of primary-key columns.
    QVector<QVector<QVariant>> m_rows;      ///< Loaded rows (original values; rowid first when m_use_rowid).
    QMap<int, QMap<int, QVariant>> m_edits; ///< Pending cell edits by row and column.
    QList<int> m_deleted;                   ///< Rows marked for deletion.
    int m_inserted = 0;                     ///< Number of appended rows (at the end of m_rows).
    int m_page = 0;                         ///< Current page.
    int m_page_size = 500;                  ///< Rows per page.
    qint64 m_total = -1;                    ///< Total rows.
    qint64 m_elapsed = 0;                   ///< Load time.
};

/**
 * @brief A result tab: paging toolbar, grid and status line.
 */
class c_db_result_page : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the page.
     * @param parent Owning widget.
     */
    explicit c_db_result_page(QWidget* parent = nullptr);

    /**
     * @brief Returns the grid model.
     * @return Model.
     */
    c_db_grid_model* model() const { return m_model; }

    /**
     * @brief Loads the first page and updates the toolbar.
     * @return Error text, empty on success.
     */
    QString reload();

    /**
     * @brief Returns the data source id this page belongs to.
     * @return Id.
     */
    QString source_id() const { return m_source_id; }

    /**
     * @brief Sets the data source id this page belongs to.
     * @param id Id.
     */
    void set_source_id(const QString& id) { m_source_id = id; }

signals:
    /**
     * @brief Emitted after a page load or submit with a log line for the Output tab.
     * @param text  Log text.
     * @param error Whether it reports an error.
     */
    void log(const QString& text, bool error);

private:
    /**
     * @brief Loads a page and updates the toolbar.
     * @param page 0-based page.
     */
    void go_to(int page);

    /**
     * @brief Updates the paging label and enabled states.
     */
    void update_toolbar();

    c_db_grid_model* m_model = nullptr; ///< Grid model.
    QTableView* m_view = nullptr;       ///< Grid.
    QLabel* m_range = nullptr;          ///< "1-500 of 1,234".
    QLabel* m_status = nullptr;         ///< Load summary.
    QComboBox* m_size = nullptr;        ///< Page size.
    QList<c_flat_button*> m_paging;     ///< First, previous, next, last.
    c_flat_button* m_add = nullptr;     ///< Add Row.
    c_flat_button* m_delete = nullptr;  ///< Delete Rows.
    c_flat_button* m_submit = nullptr;  ///< Submit.
    c_flat_button* m_revert = nullptr;  ///< Revert.
    QString m_source_id;                ///< Data source id.
};

} // namespace ts_ide
