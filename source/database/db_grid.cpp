/**
 * @file database/db_grid.cpp
 * @brief Implementation of c_db_grid_model and c_db_result_page.
 */
#include "database/db_grid.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/flat_button.h"

#include <QComboBox>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QSqlDatabase>
#include <QSqlDriver>
#include <QSqlError>
#include <QSqlField>
#include <QSqlIndex>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>

namespace ts_ide
{

c_db_grid_model::c_db_grid_model(QObject* parent) : QAbstractTableModel(parent) {}

void c_db_grid_model::set_query(const QString& connection, const QString& sql)
{
    m_connection = connection;
    m_sql = sql;
    m_table.clear();
    m_schema.clear();
    m_read_only = true;
    m_use_rowid = false;
    m_key.clear();
}

void c_db_grid_model::set_table(const QString& connection, const QString& schema, const QString& table, bool read_only)
{
    m_connection = connection;
    m_schema = schema;
    m_table = table;
    m_read_only = read_only;
    m_key.clear();
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    const QString qualified =
        schema.isEmpty() || db.driverName() == QLatin1String("QSQLITE") ? table : schema + QLatin1Char('.') + table;
    const QSqlIndex primary = db.primaryIndex(qualified);
    const QSqlRecord record = db.record(qualified);
    for (int i = 0; i < primary.count(); ++i)
    {
        const int column = record.indexOf(primary.fieldName(i));
        if (column >= 0)
        {
            m_key << column;
        }
    }
    m_use_rowid = m_key.isEmpty() && db.driverName() == QLatin1String("QSQLITE");
    m_sql = QStringLiteral("select %1* from %2").arg(m_use_rowid ? QStringLiteral("rowid, ") : QString(), table_ref());
}

QString c_db_grid_model::title() const
{
    if (m_table.isEmpty())
    {
        return tr("Result");
    }
    return m_schema.isEmpty() ? m_table : m_schema + QLatin1Char('.') + m_table;
}

QString c_db_grid_model::quote(const QString& name) const
{
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    return db.driver() ? db.driver()->escapeIdentifier(name, QSqlDriver::TableName) : name;
}

QString c_db_grid_model::table_ref() const
{
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (m_schema.isEmpty() || db.driverName() == QLatin1String("QSQLITE"))
    {
        return quote(m_table);
    }
    return quote(m_schema) + QLatin1Char('.') + quote(m_table);
}

void c_db_grid_model::set_page_size(int size)
{
    m_page_size = size;
    load_page(0);
}

QString c_db_grid_model::load_page(int page)
{
    beginResetModel();
    m_rows.clear();
    m_edits.clear();
    m_deleted.clear();
    m_inserted = 0;
    m_columns.clear();
    QString error;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    QElapsedTimer timer;
    timer.start();
    const QString driver = db.driverName();
    const bool wrap =
        driver == QLatin1String("QSQLITE") || driver == QLatin1String("QPSQL") || driver == QLatin1String("QMYSQL");
    const QString base = m_table.isEmpty() ? QStringLiteral("select * from (%1) as ts_page").arg(m_sql) : m_sql;
    QSqlQuery count(db);
    m_total = wrap && count.exec(QStringLiteral("select count(*) from (%1) as ts_count").arg(m_sql)) && count.next()
                  ? count.value(0).toLongLong()
                  : -1;
    if (m_total >= 0 && m_page_size > 0)
    {
        page = std::clamp<int>(page, 0, static_cast<int>(qMax<qint64>(0, (m_total - 1) / m_page_size)));
    }
    m_page = qMax(0, page);
    QSqlQuery query(db);
    query.setForwardOnly(true);
    QString sql = wrap ? base : m_sql;
    if (wrap && m_page_size > 0)
    {
        sql += QStringLiteral(" limit %1 offset %2").arg(m_page_size).arg(qint64(m_page) * m_page_size);
    }
    if (!query.exec(sql))
    {
        error = query.lastError().text();
    }
    else
    {
        const QSqlRecord record = query.record();
        for (int i = m_use_rowid ? 1 : 0; i < record.count(); ++i)
        {
            m_columns << record.fieldName(i);
        }
        qint64 skip = wrap || m_page_size == 0 ? 0 : qint64(m_page) * m_page_size;
        qint64 index = 0;
        while (query.next())
        {
            if (index++ < skip)
            {
                continue;
            }
            QVector<QVariant> row(record.count());
            for (int i = 0; i < record.count(); ++i)
            {
                row[i] = query.value(i);
            }
            m_rows << row;
            if (m_page_size > 0 && m_rows.size() >= m_page_size)
            {
                break;
            }
        }
        if (!wrap && m_total < 0 && m_page_size > 0 && m_rows.size() < m_page_size)
        {
            m_total = skip + m_rows.size();
        }
    }
    m_elapsed = timer.elapsed();
    endResetModel();
    emit changes_changed();
    return error;
}

int c_db_grid_model::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

int c_db_grid_model::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_columns.size();
}

QVariant c_db_grid_model::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
    {
        return {};
    }
    const int stored = index.column() + (m_use_rowid ? 1 : 0);
    const auto edit = m_edits.value(index.row());
    const bool edited = edit.contains(index.column());
    const QVariant value = edited ? edit.value(index.column()) : m_rows[index.row()].value(stored);
    const bool inserted = index.row() >= m_rows.size() - m_inserted;
    switch (role)
    {
    case Qt::DisplayRole:
        return value.isNull() ? QStringLiteral("<null>") : value.toString();
    case Qt::EditRole:
        return value;
    case Qt::ForegroundRole:
        if (value.isNull())
        {
            return get_palette().text_muted;
        }
        return {};
    case Qt::BackgroundRole:
    {
        QColor color;
        if (m_deleted.contains(index.row()))
        {
            color = get_palette().vcs_deleted;
        }
        else if (inserted)
        {
            color = get_palette().vcs_added;
        }
        else if (edited)
        {
            color = get_palette().vcs_modified;
        }
        if (color.isValid())
        {
            color.setAlpha(60);
            return color;
        }
        return {};
    }
    case Qt::TextAlignmentRole:
        if (value.typeId() == QMetaType::Int || value.typeId() == QMetaType::LongLong ||
            value.typeId() == QMetaType::Double)
        {
            return QVariant(Qt::AlignRight | Qt::AlignVCenter);
        }
        return {};
    default:
        return {};
    }
}

QVariant c_db_grid_model::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
    {
        return {};
    }
    if (orientation == Qt::Vertical)
    {
        return QString::number(qint64(m_page) * qMax(0, m_page_size) + section + 1);
    }
    return m_columns.value(section);
}

Qt::ItemFlags c_db_grid_model::flags(const QModelIndex& index) const
{
    Qt::ItemFlags flags = QAbstractTableModel::flags(index);
    if (editable() && !m_deleted.contains(index.row()))
    {
        flags |= Qt::ItemIsEditable;
    }
    return flags;
}

bool c_db_grid_model::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != Qt::EditRole || !editable())
    {
        return false;
    }
    const int stored = index.column() + (m_use_rowid ? 1 : 0);
    QVariant v = value;
    if (v.typeId() == QMetaType::QString && v.toString() == QLatin1String("<null>"))
    {
        v = QVariant();
    }
    const bool inserted = index.row() >= m_rows.size() - m_inserted;
    if (!inserted && m_rows[index.row()].value(stored) == v && m_rows[index.row()].value(stored).isNull() == v.isNull())
    {
        m_edits[index.row()].remove(index.column());
        if (m_edits[index.row()].isEmpty())
        {
            m_edits.remove(index.row());
        }
    }
    else
    {
        m_edits[index.row()][index.column()] = v;
    }
    emit dataChanged(index, index);
    emit changes_changed();
    return true;
}

void c_db_grid_model::add_row()
{
    if (!editable())
    {
        return;
    }
    beginInsertRows({}, m_rows.size(), m_rows.size());
    m_rows << QVector<QVariant>(m_columns.size() + (m_use_rowid ? 1 : 0));
    ++m_inserted;
    endInsertRows();
    emit changes_changed();
}

void c_db_grid_model::delete_rows(QList<int> rows)
{
    if (!editable())
    {
        return;
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows)
    {
        if (row >= m_rows.size() - m_inserted)
        {
            beginRemoveRows({}, row, row);
            m_rows.removeAt(row);
            --m_inserted;
            // Edits of later inserted rows move up by one.
            QMap<int, QMap<int, QVariant>> moved;
            for (auto it = m_edits.begin(); it != m_edits.end(); ++it)
            {
                if (it.key() != row)
                {
                    moved.insert(it.key() > row ? it.key() - 1 : it.key(), it.value());
                }
            }
            m_edits = moved;
            endRemoveRows();
        }
        else if (!m_deleted.contains(row))
        {
            m_deleted << row;
            emit dataChanged(index(row, 0), index(row, columnCount() - 1));
        }
    }
    emit changes_changed();
}

QString c_db_grid_model::literal(const QVariant& value)
{
    if (value.isNull())
    {
        return QStringLiteral("NULL");
    }
    switch (value.typeId())
    {
    case QMetaType::Int:
    case QMetaType::LongLong:
    case QMetaType::UInt:
    case QMetaType::ULongLong:
    case QMetaType::Double:
        return value.toString();
    default:
        return QLatin1Char('\'') + value.toString().replace(QLatin1Char('\''), QStringLiteral("''")) +
               QLatin1Char('\'');
    }
}

QString c_db_grid_model::row_condition(int row, QVector<QVariant>& values, QString& text) const
{
    QStringList parts;
    QStringList shown;
    const auto add = [&](const QString& column, const QVariant& v)
    {
        if (v.isNull())
        {
            parts << quote(column) + QStringLiteral(" is null");
            shown << quote(column) + QStringLiteral(" IS NULL");
            return;
        }
        parts << quote(column) + QStringLiteral(" = ?");
        shown << quote(column) + QStringLiteral(" = ") + literal(v);
        values << v;
    };
    if (m_use_rowid)
    {
        add(QStringLiteral("rowid"), m_rows[row].value(0));
    }
    else if (!m_key.isEmpty())
    {
        for (int column : m_key)
        {
            add(m_columns.value(column), m_rows[row].value(column));
        }
    }
    else
    {
        for (int column = 0; column < m_columns.size(); ++column)
        {
            add(m_columns.value(column), m_rows[row].value(column));
        }
    }
    text = shown.join(QStringLiteral(" AND "));
    return parts.join(QStringLiteral(" and "));
}

QList<db_change_t> c_db_grid_model::changes() const
{
    QList<db_change_t> list;
    if (m_table.isEmpty())
    {
        return list;
    }
    const int first_inserted = m_rows.size() - m_inserted;
    const int offset = m_use_rowid ? 1 : 0;
    for (auto it = m_edits.begin(); it != m_edits.end(); ++it)
    {
        if (it.key() >= first_inserted || m_deleted.contains(it.key()))
        {
            continue;
        }
        db_change_t change;
        change.kind = 'u';
        QStringList sets;
        QStringList shown;
        for (auto cell = it.value().begin(); cell != it.value().end(); ++cell)
        {
            sets << quote(m_columns.value(cell.key())) + QStringLiteral(" = ?");
            shown << quote(m_columns.value(cell.key())) + QStringLiteral(" = ") + literal(cell.value());
            change.values << cell.value();
        }
        QString where_text;
        const QString where = row_condition(it.key(), change.values, where_text);
        change.sql =
            QStringLiteral("update %1 set %2 where %3").arg(table_ref(), sets.join(QStringLiteral(", ")), where);
        change.display =
            QStringLiteral("UPDATE %1 SET %2 WHERE %3").arg(table_ref(), shown.join(QStringLiteral(", ")), where_text);
        list << change;
    }
    for (int row : m_deleted)
    {
        db_change_t change;
        change.kind = 'd';
        QString where_text;
        const QString where = row_condition(row, change.values, where_text);
        change.sql = QStringLiteral("delete from %1 where %2").arg(table_ref(), where);
        change.display = QStringLiteral("DELETE FROM %1 WHERE %2").arg(table_ref(), where_text);
        list << change;
    }
    for (int row = first_inserted; row < m_rows.size(); ++row)
    {
        db_change_t change;
        change.kind = 'i';
        const auto edit = m_edits.value(row);
        QStringList columns;
        QStringList marks;
        QStringList shown;
        for (auto cell = edit.begin(); cell != edit.end(); ++cell)
        {
            columns << quote(m_columns.value(cell.key()));
            marks << QStringLiteral("?");
            shown << literal(cell.value());
            change.values << cell.value();
        }
        Q_UNUSED(offset);
        if (columns.isEmpty())
        {
            change.sql = QStringLiteral("insert into %1 default values").arg(table_ref());
            change.display = QStringLiteral("INSERT INTO %1 DEFAULT VALUES").arg(table_ref());
        }
        else
        {
            change.sql = QStringLiteral("insert into %1 (%2) values (%3)")
                             .arg(table_ref(), columns.join(QStringLiteral(", ")), marks.join(QStringLiteral(", ")));
            change.display =
                QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)")
                    .arg(table_ref(), columns.join(QStringLiteral(", ")), shown.join(QStringLiteral(", ")));
        }
        list << change;
    }
    return list;
}

QString c_db_grid_model::submit_changes()
{
    const QList<db_change_t> list = changes();
    if (list.isEmpty())
    {
        return {};
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    const bool transaction = db.transaction();
    for (const db_change_t& change : list)
    {
        QSqlQuery query(db);
        query.prepare(change.sql);
        for (const QVariant& value : change.values)
        {
            query.addBindValue(value);
        }
        if (!query.exec())
        {
            const QString error = query.lastError().text();
            if (transaction)
            {
                db.rollback();
            }
            return error;
        }
    }
    if (transaction && !db.commit())
    {
        return db.lastError().text();
    }
    return load_page(m_page);
}

void c_db_grid_model::revert_changes()
{
    load_page(m_page);
}

// --- c_db_result_page ---

c_db_result_page::c_db_result_page(QWidget* parent) : QWidget(parent), m_model(new c_db_grid_model(this))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The reference grid toolbar: paging, page size, reload, then the editing actions.
    auto* bar = new QHBoxLayout();
    bar->setContentsMargins(6, 2, 6, 2);
    bar->setSpacing(2);
    const auto button = [this, bar](const QString& svg, e_icon icon, const QString& tip)
    {
        auto* b = new c_flat_button(icon, {}, e_button_style::ghost, this);
        if (!svg.isEmpty())
        {
            b->set_svg(svg);
        }
        b->setFixedSize(26, 26);
        b->setToolTip(tip);
        bar->addWidget(b);
        return b;
    };
    m_paging << button(QStringLiteral("db_playFirst"), e_icon::none, tr("First Page"));
    m_paging << button(QStringLiteral("db_playBack"), e_icon::none, tr("Previous Page"));
    m_range = new QLabel(this);
    bar->addWidget(m_range);
    m_paging << button(QStringLiteral("db_playForward"), e_icon::none, tr("Next Page"));
    m_paging << button(QStringLiteral("db_playLast"), e_icon::none, tr("Last Page"));
    m_size = new QComboBox(this);
    for (int size : { 10, 100, 500, 1000, 0 })
    {
        m_size->addItem(size == 0 ? tr("All") : QString::number(size), size);
    }
    m_size->setCurrentIndex(2);
    m_size->setToolTip(tr("Page Size"));
    bar->addWidget(m_size);
    auto* reload_button = button(QString(), e_icon::refresh, tr("Reload Page"));
    bar->addSpacing(8);
    m_add = button(QString(), e_icon::plus, tr("Add Row"));
    m_delete = button(QString(), e_icon::minus, tr("Delete Rows"));
    m_revert = button(QStringLiteral("revert"), e_icon::none, tr("Revert Selected"));
    m_submit = button(QStringLiteral("db_submitDB"), e_icon::none, tr("Submit"));
    bar->addStretch();
    m_status = new QLabel(this);
    bar->addWidget(m_status);
    layout->addLayout(bar);

    m_view = new QTableView(this);
    m_view->setModel(m_model);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_view->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_view->verticalHeader()->setDefaultSectionSize(24);
    m_view->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                            QAbstractItemView::AnyKeyPressed);
    layout->addWidget(m_view, 1);
    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& p = get_palette();
                         m_status->setStyleSheet(QStringLiteral("color: %1;").arg(p.text_muted.name()));
                         m_view->setStyleSheet(QStringLiteral("QTableView { background: %1; gridline-color: %2; }")
                                                   .arg(p.editor_bg.name(), p.separator.name()));
                     });

    connect(m_paging[0], &QAbstractButton::clicked, this, [this]() { go_to(0); });
    connect(m_paging[1], &QAbstractButton::clicked, this, [this]() { go_to(m_model->page() - 1); });
    connect(m_paging[2], &QAbstractButton::clicked, this, [this]() { go_to(m_model->page() + 1); });
    connect(m_paging[3], &QAbstractButton::clicked, this, [this]() { go_to(1 << 30); });
    connect(reload_button, &QAbstractButton::clicked, this, [this]() { go_to(m_model->page()); });
    connect(m_size, &QComboBox::currentIndexChanged, this,
            [this]()
            {
                m_model->set_page_size(m_size->currentData().toInt());
                update_toolbar();
            });
    connect(m_add, &QAbstractButton::clicked, this,
            [this]()
            {
                m_model->add_row();
                m_view->scrollToBottom();
                m_view->setCurrentIndex(m_model->index(m_model->rowCount() - 1, 0));
            });
    connect(m_delete, &QAbstractButton::clicked, this,
            [this]()
            {
                QList<int> rows;
                for (const QModelIndex& index : m_view->selectionModel()->selectedIndexes())
                {
                    if (!rows.contains(index.row()))
                    {
                        rows << index.row();
                    }
                }
                m_model->delete_rows(rows);
            });
    connect(m_revert, &QAbstractButton::clicked, this, [this]() { m_model->revert_changes(); });
    connect(m_submit, &QAbstractButton::clicked, this,
            [this]()
            {
                const int count = m_model->changes().size();
                const QString error = m_model->submit_changes();
                emit log(error.isEmpty() ? tr("%n change(s) submitted to %1", nullptr, count).arg(m_model->title())
                                         : error,
                         !error.isEmpty());
                update_toolbar();
            });
    connect(m_model, &c_db_grid_model::changes_changed, this, &c_db_result_page::update_toolbar);
}

QString c_db_result_page::reload()
{
    const QString error = m_model->load_page(0);
    update_toolbar();
    if (error.isEmpty())
    {
        m_view->resizeColumnsToContents();
        for (int i = 0; i < m_model->columnCount(); ++i)
        {
            m_view->setColumnWidth(i, qMin(m_view->columnWidth(i), 320));
        }
    }
    return error;
}

void c_db_result_page::go_to(int page)
{
    const QString error = m_model->load_page(page);
    update_toolbar();
    if (!error.isEmpty())
    {
        emit log(error, true);
    }
}

void c_db_result_page::update_toolbar()
{
    const QLocale locale;
    const int rows = m_model->rowCount() - m_model->inserted_count();
    const qint64 first = qint64(m_model->page()) * m_model->page_size();
    const qint64 total = m_model->total();
    if (rows == 0)
    {
        m_range->setText(total >= 0 ? tr("0 rows") : QString());
    }
    else
    {
        m_range->setText(
            total >= 0 ? tr("%1-%2 of %3")
                             .arg(locale.toString(first + 1), locale.toString(first + rows), locale.toString(total))
                       : tr("%1-%2").arg(locale.toString(first + 1), locale.toString(first + rows)));
    }
    const bool has_prev = m_model->page() > 0;
    const bool has_next = m_model->page_size() > 0 && (total < 0 ? rows >= m_model->page_size() : first + rows < total);
    m_paging[0]->setEnabled(has_prev);
    m_paging[1]->setEnabled(has_prev);
    m_paging[2]->setEnabled(has_next);
    m_paging[3]->setEnabled(has_next && total >= 0);
    const bool editable = m_model->editable();
    const bool pending = !m_model->changes().isEmpty();
    m_add->setVisible(editable);
    m_delete->setVisible(editable);
    m_revert->setVisible(editable);
    m_submit->setVisible(editable);
    m_revert->setEnabled(pending);
    m_submit->setEnabled(pending);
    m_status->setText(
        tr("%n row(s) retrieved starting from %1 in %2 ms", nullptr, rows).arg(first + 1).arg(m_model->elapsed_ms()));
}

} // namespace ts_ide
