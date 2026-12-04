/**
 * @file database/database_tools.cpp
 * @brief Implementation of c_database_tools.
 */
#include "database/database_tools.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "database/data_source_dialog.h"
#include "database/db_grid.h"
#include "editor/code_editor.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSettings>
#include <QShortcut>
#include <QSqlDriver>
#include <QSqlError>
#include <QSqlField>
#include <QSqlIndex>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTextBlock>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Item data roles of the explorer tree.
 */
enum e_role
{
    role_kind = Qt::UserRole + 1, ///< Node kind ("source", "schema", "group", "table", "view", "routine", …).
    role_source,                  ///< Data source id.
    role_schema,                  ///< Schema name.
    role_name,                    ///< Object name.
    role_loaded,                  ///< Children loaded.
    role_detail                   ///< Grey text after the name (column type, counts).
};

/**
 * @brief Paints the grey detail text after the item text, like the reference tree's secondary fragments.
 */
class c_detail_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        const QString detail = index.data(role_detail).toString();
        if (detail.isEmpty())
        {
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QWidget* widget = opt.widget;
        const QRect text_rect = widget->style()->subElementRect(QStyle::SE_ItemViewItemText, &opt, widget);
        const int x = text_rect.left() + opt.fontMetrics.horizontalAdvance(opt.text) + 6;
        painter->save();
        painter->setPen(get_palette().text_muted);
        painter->drawText(QRect(x, text_rect.top(), text_rect.right() - x, text_rect.height()),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(detail, Qt::ElideRight, qMax(0, text_rect.right() - x)));
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        const QString detail = index.data(role_detail).toString();
        if (!detail.isEmpty())
        {
            size.rwidth() += option.fontMetrics.horizontalAdvance(detail) + 6;
        }
        return size;
    }
};

/**
 * @brief Returns the Filter kinds of the explorer with their titles.
 * @return Pairs of kind and title.
 */
QList<QPair<QString, QString>> filter_kinds()
{
    return {
        { QStringLiteral("view"), QObject::tr("Views") },        { QStringLiteral("routine"), QObject::tr("Routines") },
        { QStringLiteral("column"), QObject::tr("Columns") },    { QStringLiteral("key"), QObject::tr("Keys") },
        { QStringLiteral("index"), QObject::tr("Indexes") },     { QStringLiteral("trigger"), QObject::tr("Triggers") },
        { QStringLiteral("sequence"), QObject::tr("Sequences") }
    };
}

/**
 * @brief Runs a metadata query and returns its rows.
 * @param db   Connection.
 * @param sql  Statement with positional placeholders.
 * @param args Bound values.
 * @return Rows.
 */
QList<QStringList> rows(const QSqlDatabase& db, const QString& sql, const QVariantList& args = {})
{
    QList<QStringList> result;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    query.prepare(sql);
    for (const QVariant& arg : args)
    {
        query.addBindValue(arg);
    }
    if (!query.exec())
    {
        return result;
    }
    while (query.next())
    {
        QStringList row;
        for (int i = 0; i < query.record().count(); ++i)
        {
            row << query.value(i).toString();
        }
        result << row;
    }
    return result;
}

/**
 * @brief Returns whether a statement returns rows and should open a result grid.
 * @param sql Statement.
 * @return True for queries.
 */
bool is_query(const QString& sql)
{
    static const QRegularExpression re(
        QStringLiteral(R"(^\s*(\(\s*)*(select|with|pragma|show|explain|values|describe|table)\b)"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(sql).hasMatch();
}

/**
 * @brief Strips leading comments and blank space and a trailing semicolon.
 * @param sql Statement.
 * @return Cleaned statement.
 */
QString clean_statement(QString sql)
{
    static const QRegularExpression comments(QStringLiteral(R"(^(\s*(--[^\n]*\n?|/\*.*?\*/))*)"),
                                             QRegularExpression::DotMatchesEverythingOption);
    sql.remove(comments);
    sql = sql.trimmed();
    while (sql.endsWith(QLatin1Char(';')))
    {
        sql.chop(1);
        sql = sql.trimmed();
    }
    return sql;
}

/**
 * @brief Finds the statement-ending semicolons of a script, skipping strings and comments.
 * @param text Script.
 * @return Positions of the semicolons.
 */
QList<int> statement_ends(const QString& text)
{
    QList<int> ends;
    QChar quote;
    bool line_comment = false;
    bool block_comment = false;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar c = text[i];
        const QChar next = i + 1 < text.size() ? text[i + 1] : QChar();
        if (line_comment)
        {
            line_comment = c != QLatin1Char('\n');
        }
        else if (block_comment)
        {
            if (c == QLatin1Char('*') && next == QLatin1Char('/'))
            {
                block_comment = false;
                ++i;
            }
        }
        else if (!quote.isNull())
        {
            if (c == quote)
            {
                quote = QChar();
            }
        }
        else if (c == QLatin1Char('\'') || c == QLatin1Char('"') || c == QLatin1Char('`'))
        {
            quote = c;
        }
        else if (c == QLatin1Char('-') && next == QLatin1Char('-'))
        {
            line_comment = true;
        }
        else if (c == QLatin1Char('/') && next == QLatin1Char('*'))
        {
            block_comment = true;
        }
        else if (c == QLatin1Char(';'))
        {
            ends << i;
        }
    }
    return ends;
}

/**
 * @brief Splits a script into its non-empty statements.
 * @param text Script.
 * @return Statements, cleaned.
 */
QStringList split_statements(const QString& text)
{
    QStringList list;
    int start = 0;
    QList<int> ends = statement_ends(text);
    ends << text.size();
    for (int e : ends)
    {
        const QString statement = clean_statement(text.mid(start, e - start));
        if (!statement.isEmpty())
        {
            list << statement;
        }
        start = e + 1;
    }
    return list;
}

/**
 * @brief Finds the statement around a position: text between semicolons outside strings and comments.
 * @param text   Document text.
 * @param pos    Caret position.
 * @param offset Receives the start of the statement in @p text.
 * @return Statement text.
 */
QString statement_at(const QString& text, int pos, int* offset = nullptr)
{
    int start = 0;
    int end = text.size();
    for (int e : statement_ends(text))
    {
        // A caret right after a semicolon still belongs to the statement it ends (the reference behaviour).
        if (e < pos - 1)
        {
            start = e + 1;
        }
        else
        {
            end = e;
            break;
        }
    }
    const QString statement = text.mid(start, end - start);
    if (clean_statement(statement).isEmpty() && start > 0)
    {
        // Caret on an empty line after the last statement: run the previous one.
        return statement_at(text, start - 1, offset);
    }
    if (offset)
    {
        *offset = start;
    }
    return statement;
}

/**
 * @brief Returns the parenthesised subqueries of a statement that contain a position, innermost first.
 * @param statement Statement text.
 * @param pos       Position inside @p statement.
 * @return Subquery texts without the parentheses.
 */
QStringList subqueries_at(const QString& statement, int pos)
{
    static const QRegularExpression starts_query(QStringLiteral(R"(^\s*(select|with|values)\b)"),
                                                 QRegularExpression::CaseInsensitiveOption);
    QStringList list;
    QList<int> open;
    QChar quote;
    for (int i = 0; i < statement.size(); ++i)
    {
        const QChar c = statement[i];
        if (!quote.isNull())
        {
            quote = c == quote ? QChar() : quote;
        }
        else if (c == QLatin1Char('\'') || c == QLatin1Char('"'))
        {
            quote = c;
        }
        else if (c == QLatin1Char('('))
        {
            open << i;
        }
        else if (c == QLatin1Char(')') && !open.isEmpty())
        {
            const int from = open.takeLast();
            const QString inner = statement.mid(from + 1, i - from - 1);
            if (from < pos && pos <= i && starts_query.match(inner).hasMatch())
            {
                list << inner.trimmed();
            }
        }
    }
    std::sort(list.begin(), list.end(), [](const QString& a, const QString& b) { return a.size() < b.size(); });
    return list;
}

} // namespace

c_database_tools::c_database_tools(QWidget* parent) : QObject(parent), m_parent(parent)
{
    QSettings settings;
    m_hidden_kinds = settings.value(QStringLiteral("database/hidden_kinds")).toStringList();
    build_explorer();
    build_output();
    build_changes();
}

c_database_tools::~c_database_tools()
{
    for (const data_source_t& s : m_sources)
    {
        c_data_source_store::close(s);
    }
}

void c_database_tools::set_editor_opener(std::function<c_code_editor*(const QString&)> opener)
{
    m_opener = std::move(opener);
}

void c_database_tools::set_project(const QString& root)
{
    for (const data_source_t& s : m_sources)
    {
        c_data_source_store::close(s);
    }
    while (m_output_tabs->count() > 1)
    {
        QWidget* page = m_output_pages->widget(1);
        m_output_tabs->removeTab(1);
        m_output_pages->removeWidget(page);
        page->deleteLater();
    }
    m_root = root;
    m_sources = c_data_source_store::load(root);
    m_session_passwords.clear();
    rebuild_tree();
    refresh_changes();
}

// --- Explorer ---

void c_database_tools::build_explorer()
{
    // The reference DatabaseViewToolbar: New, Data Source Properties | Refresh, Deactivate | Jump to Query Console,
    // Edit Data, Go to DDL, Compare Schema Structure | View Options.
    m_explorer_window = new c_tool_window(tr("Database"), false, m_parent);
    c_flat_button* add = m_explorer_window->add_action(e_icon::plus, tr("New"), QStringLiteral("Alt+Insert"));
    c_flat_button* properties =
        m_explorer_window->add_action(e_icon::none, tr("Data Source Properties"), QStringLiteral("Shift+Enter"));
    properties->set_svg(QStringLiteral("db_manageDataSources"));
    c_flat_button* refresh = m_explorer_window->add_action(e_icon::refresh, tr("Refresh"), QStringLiteral("Ctrl+F5"));
    c_flat_button* deactivate =
        m_explorer_window->add_action(e_icon::none, tr("Deactivate"), QStringLiteral("Ctrl+F2"));
    deactivate->set_svg(QStringLiteral("db_killDataSourceProcess"));
    c_flat_button* console =
        m_explorer_window->add_action(e_icon::none, tr("Jump to Query Console…"), QStringLiteral("Ctrl+Shift+F10"));
    console->set_svg(QStringLiteral("db_console"));
    c_flat_button* data = m_explorer_window->add_action(e_icon::none, tr("Edit Data"), QStringLiteral("F4"));
    data->set_svg(QStringLiteral("db_editData"));
    c_flat_button* ddl = m_explorer_window->add_action(e_icon::edit, tr("Go to DDL"), QStringLiteral("Ctrl+B"));
    c_flat_button* diff =
        m_explorer_window->add_action(e_icon::diff, tr("Compare Schema Structure"), QStringLiteral("Ctrl+D"));
    m_explorer_window->set_action_available(diff, false); // TODO: schema diff is not implemented.
    c_flat_button* view_options = m_explorer_window->add_action(e_icon::none, tr("View Options"));
    view_options->set_svg(QStringLiteral("show"));
    m_actions = { properties, refresh, deactivate, console, data, ddl };

    m_explorer_pages = new QStackedWidget(m_explorer_window);

    // Empty state: the reference DatabaseView promotion "No data sources" / "Create data source…".
    auto* empty = new QWidget(m_explorer_pages);
    auto* empty_layout = new QVBoxLayout(empty);
    empty_layout->addStretch();
    auto* none = new QLabel(tr("No data sources"), empty);
    none->setAlignment(Qt::AlignCenter);
    auto* create = new QLabel(empty);
    create->setAlignment(Qt::AlignCenter);
    auto* hint = new QLabel(tr("Alt+Insert"), empty);
    hint->setAlignment(Qt::AlignCenter);
    empty_layout->addWidget(none);
    empty_layout->addWidget(create);
    empty_layout->addWidget(hint);
    empty_layout->addStretch();
    on_theme_changed(empty,
                     [none, create, hint]()
                     {
                         const palette_t& p = get_palette();
                         none->setStyleSheet(QStringLiteral("color: %1;").arg(p.text_muted.name()));
                         hint->setStyleSheet(QStringLiteral("color: %1;").arg(p.text_disabled.name()));
                         create->setText(
                             QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                 .arg(p.link.name(), tr("Create data source…")));
                     });
    connect(create, &QLabel::linkActivated, this,
            [this, create]()
            {
                QMenu menu;
                fill_new_menu(&menu);
                menu.exec(create->mapToGlobal(QPoint(create->width() / 2 - 60, create->height())));
            });
    m_explorer_pages->addWidget(empty);

    m_tree = new QTreeWidget(m_explorer_pages);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setItemDelegate(new c_detail_delegate(m_tree));
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setUniformRowHeights(true);
    m_explorer_pages->addWidget(m_tree);
    m_explorer_window->set_content(m_explorer_pages);

    connect(m_tree, &QTreeWidget::itemExpanded, this, &c_database_tools::load_children);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &c_database_tools::update_actions);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &c_database_tools::show_context_menu);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                const QString kind = item->data(0, role_kind).toString();
                if (kind == QLatin1String("table") || kind == QLatin1String("view"))
                {
                    edit_data(item);
                }
                else if (kind == QLatin1String("routine") || kind == QLatin1String("trigger"))
                {
                    go_to_ddl(item);
                }
            });

    const auto current_source = [this]() { return source_of(m_tree->currentItem()); };
    connect(add, &QAbstractButton::clicked, this,
            [this, add]()
            {
                QMenu menu;
                fill_new_menu(&menu);
                menu.exec(add->mapToGlobal(QPoint(0, add->height())));
            });
    connect(properties, &QAbstractButton::clicked, this,
            [this, current_source]()
            {
                const data_source_t* s = current_source();
                edit_sources(s ? s->id : QString());
            });
    connect(refresh, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_tree->currentItem();
                while (item && item->parent())
                {
                    item = item->parent();
                }
                const QList<QTreeWidgetItem*> targets =
                    item ? QList<QTreeWidgetItem*> { item } : m_tree->findItems(QStringLiteral("*"), Qt::MatchWildcard);
                for (QTreeWidgetItem* node : targets)
                {
                    const bool expanded = node->isExpanded();
                    qDeleteAll(node->takeChildren());
                    node->setData(0, role_loaded, false);
                    node->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
                    if (expanded)
                    {
                        load_children(node);
                    }
                }
            });
    connect(deactivate, &QAbstractButton::clicked, this,
            [this, current_source]()
            {
                if (data_source_t* s = current_source())
                {
                    c_data_source_store::close(*s);
                    log(tr("%1: disconnected").arg(s->name));
                    rebuild_tree();
                }
            });
    connect(console, &QAbstractButton::clicked, this,
            [this, current_source, console]()
            {
                if (const data_source_t* s = current_source())
                {
                    jump_to_console(*s, console);
                }
            });
    connect(data, &QAbstractButton::clicked, this, [this]() { edit_data(m_tree->currentItem()); });
    connect(ddl, &QAbstractButton::clicked, this, [this]() { go_to_ddl(m_tree->currentItem()); });
    connect(view_options, &QAbstractButton::clicked, this,
            [this, view_options]()
            {
                QMenu menu;
                add_explorer_options(&menu);
                menu.exec(view_options->mapToGlobal(QPoint(0, view_options->height())));
            });

    // Keyboard shortcuts of the header actions while the tree has focus.
    const auto shortcut = [this](const QString& keys, QAbstractButton* button)
    {
        auto* s = new QShortcut(QKeySequence(keys), m_tree, nullptr, nullptr, Qt::WidgetShortcut);
        connect(s, &QShortcut::activated, button, &QAbstractButton::click);
    };
    shortcut(QStringLiteral("Alt+Insert"), add);
    shortcut(QStringLiteral("Shift+Return"), properties);
    shortcut(QStringLiteral("Ctrl+F5"), refresh);
    shortcut(QStringLiteral("Ctrl+F2"), deactivate);
    shortcut(QStringLiteral("Ctrl+Shift+F10"), console);
    shortcut(QStringLiteral("F4"), data);
    shortcut(QStringLiteral("Ctrl+B"), ddl);
    update_actions();
}

void c_database_tools::fill_new_menu(QMenu* menu)
{
    // The reference "New" popup: Data Source › products, Query Console.
    QMenu* sources = menu->addMenu(c_icon_painter::svg_icon(QStringLiteral("db_dbms")), tr("Data Source"));
    for (const QString& kind : c_data_source_store::available_kinds())
    {
        sources->addAction(c_icon_painter::svg_icon(QStringLiteral("db_dbms")), c_data_source_store::kind_title(kind),
                           this, [this, kind]() { edit_sources({}, kind); });
    }
    if (sources->isEmpty())
    {
        sources->addAction(tr("No Qt SQL drivers installed"))->setEnabled(false);
    }
    QAction* console =
        menu->addAction(c_icon_painter::svg_icon(QStringLiteral("db_console")), tr("Query Console"), this,
                        [this]()
                        {
                            if (const data_source_t* s = source_of(m_tree->currentItem()))
                            {
                                open_console(*s);
                            }
                        });
    console->setEnabled(source_of(m_tree->currentItem()) != nullptr);
}

void c_database_tools::add_explorer_options(QMenu* menu)
{
    // The reference DatabaseViewOptions: Filter, then the view options.
    QMenu* filter = menu->addMenu(c_icon_painter::svg_icon(QStringLiteral("filter")), tr("Filter"));
    for (const auto& [kind, title] : filter_kinds())
    {
        QAction* action = filter->addAction(title);
        action->setCheckable(true);
        action->setChecked(!m_hidden_kinds.contains(kind));
        connect(action, &QAction::toggled, this,
                [this, kind = kind](bool on)
                {
                    if (on)
                    {
                        m_hidden_kinds.removeAll(kind);
                    }
                    else
                    {
                        m_hidden_kinds << kind;
                    }
                    QSettings().setValue(QStringLiteral("database/hidden_kinds"), m_hidden_kinds);
                    rebuild_tree();
                });
    }
}

void c_database_tools::rebuild_tree()
{
    m_tree->clear();
    for (const data_source_t& s : m_sources)
    {
        auto* item = new QTreeWidgetItem(m_tree);
        item->setText(0, s.name);
        item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("db_dbms")));
        item->setData(0, role_kind, QStringLiteral("source"));
        item->setData(0, role_source, s.id);
        item->setToolTip(0, QStringLiteral("%1\n%2%3")
                                .arg(c_data_source_store::kind_title(s.kind), c_data_source_store::url(s),
                                     s.comment.isEmpty() ? QString() : QLatin1Char('\n') + s.comment));
        item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    }
    m_explorer_pages->setCurrentIndex(m_sources.isEmpty() ? 0 : 1);
    update_actions();
}

data_source_t* c_database_tools::source_by_id(const QString& id)
{
    for (data_source_t& s : m_sources)
    {
        if (s.id == id)
        {
            return &s;
        }
    }
    return nullptr;
}

data_source_t* c_database_tools::source_of(QTreeWidgetItem* item)
{
    return item ? source_by_id(item->data(0, role_source).toString()) : nullptr;
}

bool c_database_tools::connect_source(const data_source_t& s)
{
    const QString name = c_data_source_store::connection_name(s);
    if (QSqlDatabase::contains(name) && QSqlDatabase::database(name, false).isOpen())
    {
        return true;
    }
    QString password = m_session_passwords.value(s.id, c_data_source_store::password(m_root, s.id));
    QString error;
    QSqlDatabase db = c_data_source_store::open(s, password, &error);
    if (!db.isOpen() && s.kind != QLatin1String("sqlite") && password.isEmpty())
    {
        bool ok = false;
        password = QInputDialog::getText(m_tree, tr("Connect to %1").arg(s.name), tr("Password:"), QLineEdit::Password,
                                         {}, &ok);
        if (ok)
        {
            m_session_passwords.insert(s.id, password);
            db = c_data_source_store::open(s, password, &error);
        }
    }
    if (!db.isOpen())
    {
        log(tr("%1: connection failed: %2").arg(s.name, error), true);
        return false;
    }
    log(tr("%1: connected (%2)").arg(s.name, c_data_source_store::url(s)));
    return true;
}

void c_database_tools::load_children(QTreeWidgetItem* item)
{
    if (!item || item->data(0, role_loaded).toBool())
    {
        return;
    }
    item->setData(0, role_loaded, true);
    data_source_t* s = source_of(item);
    if (!s)
    {
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = connect_source(*s);
    QApplication::restoreOverrideCursor();
    if (!ok)
    {
        item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
        item->setExpanded(false);
        return;
    }
    QSqlDatabase db = QSqlDatabase::database(c_data_source_store::connection_name(*s), false);
    const QString driver = db.driverName();
    const bool sqlite = driver == QLatin1String("QSQLITE");
    const bool pg = driver == QLatin1String("QPSQL");
    const bool my = driver == QLatin1String("QMYSQL");
    const QString kind = item->data(0, role_kind).toString();
    const QString schema = item->data(0, role_schema).toString();
    const QString name = item->data(0, role_name).toString();
    const auto add = [item](const QString& text, const QString& node_kind, const QString& svg,
                            const QString& detail = {}, bool expandable = false)
    {
        auto* child = new QTreeWidgetItem(item);
        child->setText(0, text);
        child->setIcon(0, c_icon_painter::svg_icon(svg));
        child->setData(0, role_kind, node_kind);
        child->setData(0, role_source, item->data(0, role_source));
        child->setData(0, role_schema, item->data(0, role_schema));
        child->setData(0, role_name, item->data(0, role_name));
        child->setData(0, role_detail, detail);
        child->setChildIndicatorPolicy(expandable ? QTreeWidgetItem::ShowIndicator
                                                  : QTreeWidgetItem::DontShowIndicatorWhenChildless);
        return child;
    };
    const auto group = [&](const QString& title, const QString& group_kind, const QList<QTreeWidgetItem*>& children)
    {
        if (children.isEmpty())
        {
            return;
        }
        auto* g =
            add(title, QStringLiteral("group"), QStringLiteral("db_objectGroup"), QString::number(children.size()));
        g->setData(0, role_name, group_kind);
        g->setData(0, role_loaded, true);
        g->addChildren(children);
    };
    const QString hidden_qualified = sqlite || schema.isEmpty() ? name : schema + QLatin1Char('.') + name;

    if (kind == QLatin1String("source"))
    {
        QStringList schemas;
        if (sqlite)
        {
            for (const QStringList& row : rows(db, QStringLiteral("pragma database_list")))
            {
                schemas << row.value(1);
            }
        }
        else if (pg)
        {
            for (const QStringList& row :
                 rows(db, QStringLiteral("select schema_name from information_schema.schemata where schema_name not in "
                                         "('pg_catalog','information_schema') and schema_name not like 'pg_toast%' "
                                         "and schema_name not like 'pg_temp%' order by 1")))
            {
                schemas << row.value(0);
            }
        }
        else if (my)
        {
            for (const QStringList& row :
                 rows(db, QStringLiteral("select schema_name from information_schema.schemata where schema_name not in "
                                         "('mysql','performance_schema','information_schema','sys') order by 1")))
            {
                schemas << row.value(0);
            }
        }
        if (schemas.isEmpty())
        {
            schemas << (db.databaseName().isEmpty() ? QStringLiteral("default") : db.databaseName());
        }
        for (const QString& sc : schemas)
        {
            auto* child = add(sc, QStringLiteral("schema"), QStringLiteral("db_schema"), {}, true);
            child->setData(0, role_schema, sc);
        }
        if (schemas.size() == 1 || (pg && schemas.contains(QStringLiteral("public"))))
        {
            for (int i = 0; i < item->childCount(); ++i)
            {
                if (schemas.size() == 1 || item->child(i)->text(0) == QLatin1String("public"))
                {
                    item->child(i)->setExpanded(true);
                }
            }
        }
    }
    else if (kind == QLatin1String("schema"))
    {
        QList<QTreeWidgetItem*> tables;
        QList<QTreeWidgetItem*> views;
        QList<QTreeWidgetItem*> routines;
        QList<QTreeWidgetItem*> sequences;
        const auto sequence = [&](const QString& sequence_name, const QString& type)
        {
            auto* node = new QTreeWidgetItem();
            node->setText(0, sequence_name);
            node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("db_sequence")));
            node->setData(0, role_kind, QStringLiteral("sequence"));
            node->setData(0, role_source, s->id);
            node->setData(0, role_schema, schema);
            node->setData(0, role_name, sequence_name);
            node->setData(0, role_detail, type);
            sequences << node;
        };
        const auto object = [&](const QString& object_name, bool view)
        {
            auto* node = new QTreeWidgetItem();
            node->setText(0, object_name);
            node->setIcon(
                0, c_icon_painter::svg_icon(view ? QStringLiteral("db_virtualView") : QStringLiteral("db_table")));
            node->setData(0, role_kind, view ? QStringLiteral("view") : QStringLiteral("table"));
            node->setData(0, role_source, s->id);
            node->setData(0, role_schema, schema);
            node->setData(0, role_name, object_name);
            node->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
            (view ? views : tables) << node;
        };
        if (sqlite)
        {
            const QString master =
                schema == QLatin1String("temp")
                    ? QStringLiteral("sqlite_temp_master")
                    : db.driver()->escapeIdentifier(schema, QSqlDriver::TableName) + QStringLiteral(".sqlite_master");
            for (const QStringList& row :
                 rows(db, QStringLiteral("select name, type from %1 where type in ('table','view') and name not like "
                                         "'sqlite_%' order by name")
                              .arg(master)))
            {
                object(row.value(0), row.value(1) == QLatin1String("view"));
            }
        }
        else if (pg || my)
        {
            for (const QStringList& row :
                 rows(db,
                      QStringLiteral("select table_name, table_type from information_schema.tables where "
                                     "table_schema = ? order by table_name"),
                      { schema }))
            {
                if (row.value(1) == QLatin1String("SEQUENCE"))
                {
                    sequence(row.value(0), {}); // MariaDB lists its sequences as tables.
                    continue;
                }
                object(row.value(0), row.value(1).contains(QLatin1String("VIEW")));
            }
            if (pg)
            {
                for (const QStringList& row :
                     rows(db,
                          QStringLiteral("select sequence_name, data_type from information_schema.sequences where "
                                         "sequence_schema = ? order by sequence_name"),
                          { schema }))
                {
                    sequence(row.value(0), row.value(1));
                }
            }
            for (const QStringList& row :
                 rows(db,
                      QStringLiteral("select routine_name, routine_type, max(data_type) from "
                                     "information_schema.routines where routine_schema = ? group by routine_name, "
                                     "routine_type order by routine_name"),
                      { schema }))
            {
                auto* node = new QTreeWidgetItem();
                node->setText(0, row.value(0));
                node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("db_function")));
                node->setData(0, role_kind, QStringLiteral("routine"));
                node->setData(0, role_source, s->id);
                node->setData(0, role_schema, schema);
                node->setData(0, role_name, row.value(0));
                node->setData(0, role_detail,
                              row.value(1).toLower() == QLatin1String("function") && !row.value(2).isEmpty()
                                  ? row.value(2)
                                  : row.value(1).toLower());
                routines << node;
            }
        }
        else
        {
            for (const QString& t : db.tables(QSql::Tables))
            {
                object(t, false);
            }
            for (const QString& t : db.tables(QSql::Views))
            {
                object(t, true);
            }
        }
        group(tr("tables"), QStringLiteral("tables"), tables);
        if (!m_hidden_kinds.contains(QStringLiteral("view")))
        {
            group(tr("views"), QStringLiteral("views"), views);
        }
        else
        {
            qDeleteAll(views);
        }
        if (!m_hidden_kinds.contains(QStringLiteral("routine")))
        {
            group(tr("routines"), QStringLiteral("routines"), routines);
        }
        else
        {
            qDeleteAll(routines);
        }
        if (!m_hidden_kinds.contains(QStringLiteral("sequence")))
        {
            group(tr("sequences"), QStringLiteral("sequences"), sequences);
        }
        else
        {
            qDeleteAll(sequences);
        }
        if (item->childCount() > 0 && item->child(0)->data(0, role_name) == QLatin1String("tables"))
        {
            item->child(0)->setExpanded(true);
        }
    }
    else if (kind == QLatin1String("table") || kind == QLatin1String("view"))
    {
        // Columns with their types; the primary-key columns get the gold key icon.
        QSet<QString> key_columns;
        const QSqlIndex primary = db.primaryIndex(hidden_qualified);
        for (int i = 0; i < primary.count(); ++i)
        {
            key_columns << primary.fieldName(i);
        }
        QList<QPair<QString, QString>> columns;
        if (sqlite)
        {
            for (const QStringList& row :
                 rows(db, QStringLiteral("select name, type, \"notnull\" from pragma_table_info(?, ?)"),
                      { name, schema }))
            {
                columns << qMakePair(row.value(0), row.value(1).toLower() + (row.value(2) == QLatin1String("1")
                                                                                 ? QStringLiteral(" not null")
                                                                                 : QString()));
            }
        }
        else if (pg || my)
        {
            for (const QStringList& row :
                 rows(db,
                      QStringLiteral("select column_name, coalesce(%1, data_type), is_nullable from "
                                     "information_schema.columns where table_schema = ? and table_name = ? order "
                                     "by ordinal_position")
                          .arg(my ? QStringLiteral("column_type") : QStringLiteral("udt_name")),
                      { schema, name }))
            {
                columns << qMakePair(row.value(0), row.value(1).toLower() + (row.value(2) == QLatin1String("NO")
                                                                                 ? QStringLiteral(" not null")
                                                                                 : QString()));
            }
        }
        else
        {
            const QSqlRecord record = db.record(hidden_qualified);
            for (int i = 0; i < record.count(); ++i)
            {
                columns << qMakePair(record.fieldName(i),
                                     QString::fromLatin1(record.field(i).metaType().name()).toLower());
            }
        }
        QList<QTreeWidgetItem*> column_nodes;
        QList<QTreeWidgetItem*> key_nodes;
        QList<QTreeWidgetItem*> index_nodes;
        QList<QTreeWidgetItem*> foreign_nodes;
        QList<QTreeWidgetItem*> trigger_nodes;
        const auto leaf = [&](QList<QTreeWidgetItem*>& list, const QString& text, const QString& node_kind,
                              const QString& svg, const QString& detail)
        {
            auto* node = new QTreeWidgetItem();
            node->setText(0, text);
            node->setIcon(0, c_icon_painter::svg_icon(svg));
            node->setData(0, role_kind, node_kind);
            node->setData(0, role_source, s->id);
            node->setData(0, role_schema, schema);
            node->setData(0, role_name, name);
            node->setData(0, role_detail, detail);
            list << node;
        };
        for (const auto& [column, type] : columns)
        {
            leaf(column_nodes, column, QStringLiteral("column"),
                 key_columns.contains(column) ? QStringLiteral("db_columnGoldKey") : QStringLiteral("db_column"), type);
        }
        if (!primary.isEmpty())
        {
            QStringList fields;
            for (int i = 0; i < primary.count(); ++i)
            {
                fields << primary.fieldName(i);
            }
            leaf(key_nodes, primary.name().isEmpty() ? name + QStringLiteral("_pk") : primary.name(),
                 QStringLiteral("key"), QStringLiteral("db_goldKey"),
                 QStringLiteral("(%1)").arg(fields.join(QStringLiteral(", "))));
        }
        if (sqlite)
        {
            QMap<QString, QStringList> fks;
            QMap<QString, QString> targets;
            for (const QStringList& row : rows(db,
                                               QStringLiteral("select id, \"table\", \"from\", \"to\" from "
                                                              "pragma_foreign_key_list(?, ?)"),
                                               { name, schema }))
            {
                fks[row.value(0)] << row.value(2);
                targets[row.value(0)] = row.value(1);
            }
            for (auto it = fks.begin(); it != fks.end(); ++it)
            {
                leaf(foreign_nodes, QStringLiteral("%1_%2_fk").arg(name, targets[it.key()]), QStringLiteral("key"),
                     QStringLiteral("db_blueKey"),
                     QStringLiteral("(%1) → %2").arg(it.value().join(QStringLiteral(", ")), targets[it.key()]));
            }
            for (const QStringList& row : rows(db,
                                               QStringLiteral("select name, \"unique\", origin from "
                                                              "pragma_index_list(?, ?)"),
                                               { name, schema }))
            {
                QStringList cols;
                for (const QStringList& c :
                     rows(db, QStringLiteral("select name from pragma_index_info(?, ?)"), { row.value(0), schema }))
                {
                    cols << c.value(0);
                }
                leaf(index_nodes, row.value(0), QStringLiteral("index"), QStringLiteral("db_index"),
                     QStringLiteral("(%1)%2").arg(cols.join(QStringLiteral(", ")), row.value(1) == QLatin1String("1")
                                                                                       ? QStringLiteral(" UNIQUE")
                                                                                       : QString()));
            }
        }
        else if (pg || my)
        {
            for (const QStringList& row :
                 rows(db,
                      QStringLiteral("select tc.constraint_name, kcu.column_name from "
                                     "information_schema.table_constraints tc join "
                                     "information_schema.key_column_usage kcu on tc.constraint_name = "
                                     "kcu.constraint_name and tc.table_schema = kcu.table_schema and tc.table_name = "
                                     "kcu.table_name where tc.constraint_type = 'FOREIGN KEY' and tc.table_schema = ? "
                                     "and tc.table_name = ?"),
                      { schema, name }))
            {
                leaf(foreign_nodes, row.value(0), QStringLiteral("key"), QStringLiteral("db_blueKey"),
                     QStringLiteral("(%1)").arg(row.value(1)));
            }
            const QString sql =
                pg ? QStringLiteral("select indexname, indexdef from pg_indexes where schemaname = ? and tablename = ? "
                                    "order by 1")
                   : QStringLiteral("select index_name, concat('(', group_concat(column_name order by seq_in_index), "
                                    "')', if(min(non_unique) = 0, ' UNIQUE', '')) from information_schema.statistics "
                                    "where table_schema = ? and table_name = ? group by index_name order by 1");
            for (const QStringList& row : rows(db, sql, { schema, name }))
            {
                QString detail = row.value(1);
                if (pg)
                {
                    const int open = detail.lastIndexOf(QLatin1Char('('));
                    detail = detail.mid(open) +
                             (detail.contains(QLatin1String("UNIQUE")) ? QStringLiteral(" UNIQUE") : QString());
                }
                leaf(index_nodes, row.value(0), QStringLiteral("index"), QStringLiteral("db_index"), detail);
            }
        }
        if (!m_hidden_kinds.contains(QStringLiteral("column")))
        {
            group(tr("columns"), QStringLiteral("columns"), column_nodes);
        }
        if (!m_hidden_kinds.contains(QStringLiteral("key")))
        {
            group(tr("keys"), QStringLiteral("keys"), key_nodes);
            group(tr("foreign keys"), QStringLiteral("foreign keys"), foreign_nodes);
        }
        if (!m_hidden_kinds.contains(QStringLiteral("index")))
        {
            group(tr("indexes"), QStringLiteral("indexes"), index_nodes);
        }
        if (!m_hidden_kinds.contains(QStringLiteral("trigger")))
        {
            // Triggers with their timing and events ("after insert").
            QList<QStringList> triggers;
            if (sqlite)
            {
                const QString master = schema == QLatin1String("temp")
                                           ? QStringLiteral("sqlite_temp_master")
                                           : db.driver()->escapeIdentifier(schema, QSqlDriver::TableName) +
                                                 QStringLiteral(".sqlite_master");
                for (const QStringList& row :
                     rows(db,
                          QStringLiteral("select name, sql from %1 where type = 'trigger' and tbl_name = ? order by "
                                         "name")
                              .arg(master),
                          { name }))
                {
                    static const QRegularExpression timing(
                        QStringLiteral(R"(\b(before|after|instead\s+of)\s+(insert|update|delete)\b)"),
                        QRegularExpression::CaseInsensitiveOption);
                    const QRegularExpressionMatch m = timing.match(row.value(1));
                    triggers << QStringList { row.value(0),
                                              m.hasMatch() ? m.captured(0).toLower().simplified() : QString() };
                }
            }
            else if (pg || my)
            {
                triggers = rows(db,
                                QStringLiteral("select trigger_name, lower(concat(max(action_timing), ' ', "
                                               "%1)) from information_schema.triggers where event_object_schema = ? "
                                               "and event_object_table = ? group by trigger_name order by 1")
                                    .arg(pg ? QStringLiteral("string_agg(event_manipulation, ' or ')")
                                            : QStringLiteral("group_concat(event_manipulation separator ' or ')")),
                                { schema, name });
            }
            for (const QStringList& row : triggers)
            {
                leaf(trigger_nodes, row.value(0), QStringLiteral("trigger"), QStringLiteral("db_trigger"),
                     row.value(1));
            }
            group(tr("triggers"), QStringLiteral("triggers"), trigger_nodes);
        }
    }
    if (item->childCount() == 0)
    {
        item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
    }
    update_actions();
}

void c_database_tools::update_actions()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    const bool source = source_of(item) != nullptr;
    const QString kind = item ? item->data(0, role_kind).toString() : QString();
    const bool object = kind == QLatin1String("table") || kind == QLatin1String("view");
    bool connected = false;
    if (const data_source_t* s = source_of(item))
    {
        const QString name = c_data_source_store::connection_name(*s);
        connected = QSqlDatabase::contains(name) && QSqlDatabase::database(name, false).isOpen();
    }
    m_actions[0]->setEnabled(true);                 // Properties.
    m_actions[1]->setEnabled(!m_sources.isEmpty()); // Refresh.
    m_actions[2]->setEnabled(connected);            // Deactivate.
    m_actions[3]->setEnabled(source);               // Console.
    m_actions[4]->setEnabled(object);               // Edit Data.
    m_actions[5]->setEnabled(object || kind == QLatin1String("routine") || kind == QLatin1String("trigger")); // DDL.
}

void c_database_tools::show_context_menu(const QPoint& pos)
{
    QTreeWidgetItem* item = m_tree->itemAt(pos);
    if (item)
    {
        m_tree->setCurrentItem(item);
    }
    QMenu menu;
    const data_source_t* s = source_of(item);
    const QString kind = item ? item->data(0, role_kind).toString() : QString();
    QMenu* add = menu.addMenu(c_icon_painter::make_icon(e_icon::plus, &palette_t::icon), tr("New"));
    fill_new_menu(add);
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("db_manageDataSources")), tr("Properties"), this,
                   [this, s]() { edit_sources(s ? s->id : QString()); });
    menu.addSeparator();
    if (kind == QLatin1String("table") || kind == QLatin1String("view"))
    {
        menu.addAction(c_icon_painter::svg_icon(QStringLiteral("db_editData")), tr("Edit Data"), this,
                       [this, item]() { edit_data(item); });
    }
    if (kind == QLatin1String("table") || kind == QLatin1String("view") || kind == QLatin1String("routine") ||
        kind == QLatin1String("trigger"))
    {
        menu.addAction(tr("Go to DDL"), this, [this, item]() { go_to_ddl(item); });
    }
    if (s)
    {
        const data_source_t copy = *s;
        menu.addAction(c_icon_painter::svg_icon(QStringLiteral("db_console")), tr("Jump to Query Console…"), this,
                       [this, copy]() { jump_to_console(copy, nullptr); });
        menu.addAction(c_icon_painter::make_icon(e_icon::copy, &palette_t::icon), tr("Copy Reference"), this,
                       [item]()
                       {
                           const QString schema = item->data(0, role_schema).toString();
                           const QString name = item->data(0, role_name).toString();
                           QApplication::clipboard()->setText(name.isEmpty()     ? item->text(0)
                                                              : schema.isEmpty() ? name
                                                                                 : schema + QLatin1Char('.') + name);
                       });
        menu.addSeparator();
        menu.addAction(c_icon_painter::make_icon(e_icon::refresh, &palette_t::icon), tr("Refresh"), m_actions[1],
                       &QAbstractButton::click);
        menu.addAction(c_icon_painter::svg_icon(QStringLiteral("db_killDataSourceProcess")), tr("Deactivate"),
                       m_actions[2], &QAbstractButton::click)
            ->setEnabled(m_actions[2]->isEnabled());
        if (kind == QLatin1String("source"))
        {
            menu.addSeparator();
            menu.addAction(c_icon_painter::make_icon(e_icon::remove, &palette_t::icon), tr("Delete"), this,
                           [this, copy]()
                           {
                               if (QMessageBox::question(m_tree, tr("Delete Data Source"),
                                                         tr("Delete data source \"%1\"?").arg(copy.name)) !=
                                   QMessageBox::Yes)
                               {
                                   return;
                               }
                               c_data_source_store::close(copy);
                               c_data_source_store::set_password(m_root, copy.id, {});
                               m_sources.erase(std::remove_if(m_sources.begin(), m_sources.end(),
                                                              [&](const data_source_t& o) { return o.id == copy.id; }),
                                               m_sources.end());
                               c_data_source_store::save(m_root, m_sources);
                               rebuild_tree();
                           });
        }
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void c_database_tools::edit_sources(const QString& selected, const QString& add_kind)
{
    if (m_root.isEmpty())
    {
        log(tr("Open a project to configure data sources"), true);
        emit activate_requested(e_window::output);
        return;
    }
    c_data_source_dialog dialog(m_root, m_sources, selected, m_parent);
    if (!add_kind.isEmpty())
    {
        dialog.add_source(add_kind);
    }
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    for (const data_source_t& s : m_sources)
    {
        c_data_source_store::close(s);
    }
    m_sources = dialog.sources();
    const QHash<QString, QString> passwords = dialog.passwords();
    for (const data_source_t& s : m_sources)
    {
        if (passwords.contains(s.id))
        {
            m_session_passwords.insert(s.id, passwords.value(s.id));
        }
        // "Save password" off forgets any stored password; on stores the newly typed one.
        if (!s.save_password)
        {
            c_data_source_store::set_password(m_root, s.id, {});
        }
        else if (passwords.contains(s.id))
        {
            c_data_source_store::set_password(m_root, s.id, passwords.value(s.id));
        }
    }
    c_data_source_store::save(m_root, m_sources);
    rebuild_tree();
    emit activate_requested(e_window::explorer);
}

// --- Consoles ---

QStringList c_database_tools::consoles_of(const data_source_t& s) const
{
    QStringList list;
    const QDir dir(QDir(m_root).filePath(QStringLiteral(".tside/consoles/") + s.id));
    for (const QString& name : dir.entryList({ QStringLiteral("*.sql") }, QDir::Files, QDir::Time))
    {
        list << dir.filePath(name);
    }
    return list;
}

void c_database_tools::jump_to_console(const data_source_t& s, QWidget* anchor)
{
    const QStringList consoles = consoles_of(s);
    if (consoles.isEmpty())
    {
        open_console(s);
        return;
    }
    // The reference "Jump to Query Console…" popup: the data source's consoles, then a new one.
    QMenu menu(anchor);
    const data_source_t copy = s;
    for (const QString& path : consoles)
    {
        menu.addAction(c_icon_painter::svg_icon(QStringLiteral("db_console")), QFileInfo(path).completeBaseName(), this,
                       [this, copy, path]() { open_console(copy, path); });
    }
    menu.addSeparator();
    menu.addAction(c_icon_painter::make_icon(e_icon::plus, &palette_t::icon), tr("Open New Query Console"), this,
                   [this, copy]() { open_console(copy); });
    const QPoint pos = anchor ? anchor->mapToGlobal(QPoint(0, anchor->height())) : QCursor::pos();
    menu.exec(pos);
}

void c_database_tools::open_console(const data_source_t& s, QString path)
{
    if (m_root.isEmpty() || !m_opener)
    {
        return;
    }
    // The reference keeps consoles as scratch files "console", "console_1", …; here they live in the project's
    // .tside/consoles/<data source id> folder, so attach_editor() recognises them however they are opened.
    if (path.isEmpty())
    {
        const QString dir = QDir(m_root).filePath(QStringLiteral(".tside/consoles/") + s.id);
        QDir().mkpath(dir);
        for (int n = 0;; ++n)
        {
            path = QDir(dir).filePath(n == 0 ? QStringLiteral("console.sql") : QStringLiteral("console_%1.sql").arg(n));
            if (!QFile::exists(path))
            {
                break;
            }
        }
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
        {
            file.write(QStringLiteral("-- Query console of \"%1\". Ctrl+Enter executes the statement at the caret.\n\n")
                           .arg(s.name)
                           .toUtf8());
        }
    }
    c_code_editor* editor = m_opener(path);
    if (!editor)
    {
        return;
    }
    attach_editor(editor);
    m_consoles.insert(editor, s.id);
    editor->setFocus();
}

void c_database_tools::attach_editor(c_code_editor* editor)
{
    if (!editor || m_root.isEmpty())
    {
        return;
    }
    const QString prefix = QDir(m_root).filePath(QStringLiteral(".tside/consoles/"));
    const QString path = editor->file_path();
    if (!path.startsWith(prefix))
    {
        return;
    }
    const QString id = path.mid(prefix.size()).section(QLatin1Char('/'), 0, 0);
    if (!source_by_id(id))
    {
        return;
    }
    if (!m_consoles.contains(editor))
    {
        editor->installEventFilter(this);
        connect(editor, &QObject::destroyed, this, [this, editor]() { m_consoles.remove(editor); });
    }
    m_consoles.insert(editor, id);
}

bool c_database_tools::eventFilter(QObject* watched, QEvent* event)
{
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) &&
        m_consoles.contains(watched))
    {
        auto* key = static_cast<QKeyEvent*>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && (key->modifiers() & Qt::ControlModifier))
        {
            event->accept();
            if (event->type() == QEvent::KeyPress)
            {
                execute_console(static_cast<c_code_editor*>(watched));
            }
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void c_database_tools::execute_console(c_code_editor* editor)
{
    data_source_t* s = source_by_id(m_consoles.value(editor));
    if (!s)
    {
        return;
    }
    const QTextCursor cursor = editor->textCursor();
    if (cursor.hasSelection())
    {
        run_statement(*s, cursor.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n')),
                      QFileInfo(editor->file_path()).completeBaseName());
        return;
    }
    // The reference "Ask what to execute": subqueries around the caret, the statement, and the whole script.
    const QString text = editor->toPlainText();
    int offset = 0;
    const QString raw = statement_at(text, cursor.position(), &offset);
    const QString statement = clean_statement(raw);
    if (statement.isEmpty())
    {
        return;
    }
    const QString title = QFileInfo(editor->file_path()).completeBaseName();
    QStringList candidates = subqueries_at(raw, cursor.position() - offset);
    candidates << statement;
    const QStringList script = split_statements(text);
    if (candidates.size() == 1 && script.size() <= 1)
    {
        run_statement(*s, statement, title);
        return;
    }
    QMenu menu(editor);
    const auto elide = [&menu](const QString& sql)
    { return menu.fontMetrics().elidedText(sql.simplified(), Qt::ElideRight, 480); };
    for (const QString& candidate : candidates)
    {
        menu.addAction(elide(candidate), this, [this, s, candidate, title]() { run_statement(*s, candidate, title); });
    }
    if (script.size() > 1)
    {
        menu.addSeparator();
        menu.addAction(tr("Whole script"), this,
                       [this, s, script, title]()
                       {
                           for (const QString& sql : script)
                           {
                               if (!run_statement(*s, sql, title))
                               {
                                   break;
                               }
                           }
                       });
    }
    menu.setActiveAction(menu.actions().value(candidates.size() - 1));
    const QRect caret = editor->cursorRect();
    menu.exec(editor->viewport()->mapToGlobal(caret.bottomLeft()));
}

bool c_database_tools::run_statement(const data_source_t& source, QString sql, const QString& title)
{
    data_source_t* s = source_by_id(source.id);
    sql = clean_statement(sql);
    if (!s || sql.isEmpty())
    {
        return false;
    }
    if (!connect_source(*s))
    {
        emit activate_requested(e_window::output);
        return false;
    }
    const QString connection = c_data_source_store::connection_name(*s);
    log(QStringLiteral("%1> %2").arg(s->name, sql));
    if (is_query(sql))
    {
        auto* page = new c_db_result_page(m_output_pages);
        page->set_source_id(s->id);
        page->model()->set_query(connection, sql);
        const QString error = page->reload();
        if (!error.isEmpty())
        {
            delete page;
            log(error, true);
            emit activate_requested(e_window::output);
            return false;
        }
        log(tr("%n row(s) retrieved starting from 1 in %1 ms", nullptr, page->model()->rowCount())
                .arg(page->model()->elapsed_ms()));
        add_result_tab(page, title);
        return true;
    }
    QElapsedTimer timer;
    timer.start();
    QSqlQuery query(QSqlDatabase::database(connection, false));
    const bool ok = query.exec(sql);
    if (!ok)
    {
        log(query.lastError().text(), true);
    }
    else
    {
        log(tr("%n row(s) affected in %1 ms", nullptr, qMax(0, query.numRowsAffected())).arg(timer.elapsed()));
        // DDL may have changed the tree.
        static const QRegularExpression ddl(QStringLiteral(R"(^\s*(create|drop|alter)\b)"),
                                            QRegularExpression::CaseInsensitiveOption);
        if (ddl.match(sql).hasMatch())
        {
            m_tree->setCurrentItem(m_tree->findItems(s->name, Qt::MatchExactly).value(0));
            m_actions[1]->click();
        }
    }
    m_output_tabs->setCurrentIndex(0);
    emit activate_requested(e_window::output);
    return ok;
}

// --- Data editor and DDL ---

void c_database_tools::edit_data(QTreeWidgetItem* item)
{
    if (!item)
    {
        return;
    }
    const QString kind = item->data(0, role_kind).toString();
    if (kind != QLatin1String("table") && kind != QLatin1String("view"))
    {
        return;
    }
    data_source_t* s = source_of(item);
    if (!s || !connect_source(*s))
    {
        return;
    }
    const QString schema = item->data(0, role_schema).toString();
    const QString name = item->data(0, role_name).toString();
    // Reuse an open editor of the same table.
    const bool read_only = s->read_only || kind == QLatin1String("view");
    const QString connection = c_data_source_store::connection_name(*s);
    const QString table_schema = s->kind == QLatin1String("sqlite") ? QString() : schema;
    const QString id = s->id;
    QString error;
    // The reference opens table data in an editor tab; the pseudo path keeps one tab per table.
    const auto create = [&]() -> QWidget*
    {
        auto* page = new c_db_result_page();
        page->set_source_id(id);
        page->model()->set_table(connection, table_schema, name, read_only);
        error = page->reload();
        if (!error.isEmpty())
        {
            delete page;
            return nullptr;
        }
        m_editor_pages << page;
        connect(page, &c_db_result_page::log, this, [this](const QString& text, bool failed) { log(text, failed); });
        connect(page->model(), &c_db_grid_model::changes_changed, this, &c_database_tools::refresh_changes);
        connect(page, &QObject::destroyed, this, [this]()
                { QMetaObject::invokeMethod(this, &c_database_tools::refresh_changes, Qt::QueuedConnection); });
        return page;
    };
    if (m_page_opener)
    {
        const QString key = QDir(m_root).filePath(
            QStringLiteral(".tside/db/%1/%2/%3").arg(id, schema.isEmpty() ? QStringLiteral("_") : schema, name));
        if (!m_page_opener(key, create,
                           kind == QLatin1String("view") ? QStringLiteral("db_virtualView")
                                                         : QStringLiteral("db_table")))
        {
            log(error, true);
            emit activate_requested(e_window::output);
        }
        return;
    }
    if (QWidget* page = create())
    {
        m_editor_pages.removeAll(page);
        page->setParent(m_output_pages);
        add_result_tab(static_cast<c_db_result_page*>(page), name);
    }
    else
    {
        log(error, true);
        emit activate_requested(e_window::output);
    }
}

void c_database_tools::go_to_ddl(QTreeWidgetItem* item)
{
    if (!item || !m_opener || m_root.isEmpty())
    {
        return;
    }
    data_source_t* s = source_of(item);
    if (!s || !connect_source(*s))
    {
        return;
    }
    QSqlDatabase db = QSqlDatabase::database(c_data_source_store::connection_name(*s), false);
    const QString kind = item->data(0, role_kind).toString();
    const QString schema = item->data(0, role_schema).toString();
    const QString name = kind == QLatin1String("trigger") ? item->text(0) : item->data(0, role_name).toString();
    QString ddl;
    if (db.driverName() == QLatin1String("QSQLITE"))
    {
        for (const QStringList& row : rows(db,
                                           QStringLiteral("select sql from sqlite_master where name = ? or "
                                                          "(tbl_name = ? and type in ('index','trigger') and sql "
                                                          "is not null) order by type = 'table' desc, type = "
                                                          "'view' desc"),
                                           { name, name }))
        {
            ddl += row.value(0) + QStringLiteral(";\n\n");
        }
    }
    else if (kind == QLatin1String("trigger") && db.driverName() == QLatin1String("QPSQL"))
    {
        for (const QStringList& row :
             rows(db,
                  QStringLiteral("select pg_get_triggerdef(t.oid, true) from pg_trigger t join pg_class c on c.oid = "
                                 "t.tgrelid join pg_namespace n on n.oid = c.relnamespace where n.nspname = ? and "
                                 "t.tgname = ?"),
                  { schema, name }))
        {
            ddl += row.value(0) + QStringLiteral(";\n");
        }
    }
    else if (kind == QLatin1String("routine") && db.driverName() == QLatin1String("QPSQL"))
    {
        for (const QStringList& row :
             rows(db,
                  QStringLiteral("select pg_get_functiondef(p.oid) from pg_proc p join pg_namespace n on n.oid = "
                                 "p.pronamespace where n.nspname = ? and p.proname = ?"),
                  { schema, name }))
        {
            ddl += row.value(0) + QStringLiteral(";\n\n");
        }
    }
    else if (db.driverName() == QLatin1String("QMYSQL"))
    {
        const QString what = kind == QLatin1String("routine")   ? QStringLiteral("function")
                             : kind == QLatin1String("trigger") ? QStringLiteral("trigger")
                             : kind == QLatin1String("view")    ? QStringLiteral("view")
                                                                : QStringLiteral("table");
        QSqlQuery query(db);
        if (query.exec(QStringLiteral("show create %1 `%2`.`%3`").arg(what, schema, name)) && query.next())
        {
            ddl =
                query
                    .value(query.record().count() > 2 && what != QLatin1String("table") && what != QLatin1String("view")
                               ? 2
                               : 1)
                    .toString() +
                QStringLiteral(";\n");
        }
    }
    if (ddl.isEmpty())
    {
        // Generic CREATE TABLE built from the record, for drivers without a DDL source.
        const QSqlRecord record = db.record(schema.isEmpty() ? name : schema + QLatin1Char('.') + name);
        QStringList columns;
        for (int i = 0; i < record.count(); ++i)
        {
            columns << QStringLiteral("    %1 %2")
                           .arg(record.fieldName(i), QString::fromLatin1(record.field(i).metaType().name()));
        }
        ddl = QStringLiteral("create table %1\n(\n%2\n);\n").arg(name, columns.join(QStringLiteral(",\n")));
    }
    const QString dir = QDir(m_root).filePath(QStringLiteral(".tside/ddl"));
    QDir().mkpath(dir);
    QString safe = (schema.isEmpty() ? name : schema + QLatin1Char('.') + name);
    safe.replace(QRegularExpression(QStringLiteral(R"([^A-Za-z0-9_.\-])")), QStringLiteral("_"));
    const QString path = QDir(dir).filePath(safe + QStringLiteral(".sql"));
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(ddl.toUtf8());
        file.close();
        if (c_code_editor* editor = m_opener(path))
        {
            m_consoles.insert(editor, s->id);
            editor->installEventFilter(this);
        }
    }
}

// --- Output ---

void c_database_tools::build_output()
{
    m_output_window = new c_tool_window(tr("Database Output"), false, m_parent);
    m_output_tabs = new QTabBar(m_output_window);
    m_output_tabs->setDocumentMode(true);
    m_output_tabs->setTabsClosable(true);
    m_output_tabs->setExpanding(false);
    m_output_tabs->setDrawBase(false);
    m_output_tabs->setUsesScrollButtons(true);
    m_output_tabs->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    on_theme_changed(m_output_tabs,
                     [this]()
                     {
                         const palette_t& p = get_palette();
                         m_output_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 0px 4px 0px 8px; margin: 0px 2px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; }
        QTabBar::tab:selected { background: %2; border-color: %3; }
        QTabBar::tab:hover:!selected { background: %4; }
        QTabBar::close-button { image: url(:/icons/close_small%5.svg); subcontrol-position: right; margin-left: 4px; }
        QTabBar::close-button:hover { background: %4; border-radius: 3px; })")
                                                          .arg(p.text.name(), p.tab_selected.name(),
                                                               p.tab_selected_border.name(), css_colour(p.button_hover),
                                                               p.dark ? QString() : QStringLiteral("_light")));
                     });
    m_output_window->add_header_widget(m_output_tabs);
    m_output_pages = new QStackedWidget(m_output_window);
    m_log = new QPlainTextEdit(m_output_pages);
    m_log->setReadOnly(true);
    m_log->setFrameShape(QFrame::NoFrame);
    m_log->setPlaceholderText(tr("Run a query to see its output here"));
    m_log->setMaximumBlockCount(5000);
    on_theme_changed(m_log,
                     [this]()
                     {
                         m_log->setStyleSheet(
                             QStringLiteral("QPlainTextEdit { background: %1; }").arg(get_palette().editor_bg.name()));
                     });
    m_output_pages->addWidget(m_log);
    m_output_tabs->addTab(tr("Output"));
    m_output_tabs->setTabButton(0, QTabBar::RightSide, nullptr);
    m_output_window->set_content(m_output_pages);
    c_flat_button* clear = m_output_window->add_action(e_icon::close_small, tr("Clear All"));
    connect(clear, &QAbstractButton::clicked, m_log, &QPlainTextEdit::clear);
    connect(m_output_tabs, &QTabBar::currentChanged, m_output_pages, &QStackedWidget::setCurrentIndex);
    connect(m_output_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                if (index == 0)
                {
                    return;
                }
                QWidget* page = m_output_pages->widget(index);
                m_output_tabs->removeTab(index);
                m_output_pages->removeWidget(page);
                page->deleteLater();
                m_output_pages->setCurrentIndex(m_output_tabs->currentIndex());
                QMetaObject::invokeMethod(this, &c_database_tools::refresh_changes, Qt::QueuedConnection);
            });
}

void c_database_tools::add_result_tab(c_db_result_page* page, const QString& title)
{
    m_output_pages->addWidget(page);
    const int index = m_output_tabs->addTab(
        c_icon_painter::svg_icon(page->model()->editable() ? QStringLiteral("db_table") : QStringLiteral("db_console")),
        title);
    m_output_tabs->setCurrentIndex(index);
    connect(page, &c_db_result_page::log, this, [this](const QString& text, bool error) { log(text, error); });
    connect(page->model(), &c_db_grid_model::changes_changed, this, &c_database_tools::refresh_changes);
    emit activate_requested(e_window::output);
}

void c_database_tools::log(const QString& text, bool error)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("[yyyy-MM-dd HH:mm:ss] "));
    QTextCharFormat format;
    format.setForeground(error ? get_palette().error : get_palette().text);
    QTextCursor cursor(m_log->document());
    cursor.movePosition(QTextCursor::End);
    if (!m_log->document()->isEmpty())
    {
        cursor.insertBlock();
    }
    QTextCharFormat muted;
    muted.setForeground(get_palette().text_muted);
    cursor.insertText(stamp, muted);
    cursor.insertText(text, format);
    m_log->ensureCursorVisible();
}

// --- Changes ---

void c_database_tools::build_changes()
{
    // The reference Database Changes header: Submit (Ctrl+K) and Roll back (Ctrl+Alt+Z).
    m_changes_window = new c_tool_window(tr("Database Changes"), false, m_parent);
    m_submit = m_changes_window->add_action(e_icon::none, tr("Submit"), QStringLiteral("Ctrl+K"),
                                            tr("Submit changes to database"));
    m_submit->set_svg(QStringLiteral("db_submitDB"));
    m_rollback = m_changes_window->add_action(e_icon::none, tr("Roll back"), QStringLiteral("Ctrl+Alt+Z"),
                                              tr("Revert selected changes"));
    m_rollback->set_svg(QStringLiteral("revert"));

    m_changes_pages = new QStackedWidget(m_changes_window);
    auto* empty = new QLabel(tr("No pending changes"), m_changes_pages);
    empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(empty, [empty]()
                     { empty->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    m_changes_pages->addWidget(empty);
    m_changes = new QTreeWidget(m_changes_pages);
    m_changes->setHeaderHidden(true);
    m_changes->setFrameShape(QFrame::NoFrame);
    m_changes->setItemDelegate(new c_detail_delegate(m_changes));
    m_changes_pages->addWidget(m_changes);
    m_changes_window->set_content(m_changes_pages);

    // Pages whose changes the selected items cover (all pages when nothing is selected).
    const auto selected_pages = [this]()
    {
        QList<c_db_result_page*> pages;
        for (QTreeWidgetItem* item : m_changes->selectedItems())
        {
            while (item->parent() && !item->data(0, Qt::UserRole).isValid())
            {
                item = item->parent();
            }
            if (auto* page = qobject_cast<c_db_result_page*>(item->data(0, Qt::UserRole).value<QObject*>()))
            {
                pages << page;
            }
        }
        if (pages.isEmpty())
        {
            pages = all_pages();
        }
        return pages;
    };
    connect(m_submit, &QAbstractButton::clicked, this,
            [this, selected_pages]()
            {
                for (c_db_result_page* page : selected_pages())
                {
                    const int count = page->model()->changes().size();
                    if (count == 0)
                    {
                        continue;
                    }
                    const QString error = page->model()->submit_changes();
                    log(error.isEmpty() ? tr("%n change(s) submitted to %1", nullptr, count).arg(page->model()->title())
                                        : error,
                        !error.isEmpty());
                }
                refresh_changes();
            });
    connect(m_rollback, &QAbstractButton::clicked, this,
            [this, selected_pages]()
            {
                for (c_db_result_page* page : selected_pages())
                {
                    page->model()->revert_changes();
                }
                refresh_changes();
            });
    for (const auto& [keys, button] :
         { qMakePair(QStringLiteral("Ctrl+K"), m_submit), qMakePair(QStringLiteral("Ctrl+Alt+Z"), m_rollback) })
    {
        auto* s = new QShortcut(QKeySequence(keys), m_changes, nullptr, nullptr, Qt::WidgetShortcut);
        connect(s, &QShortcut::activated, button, &QAbstractButton::click);
    }
    refresh_changes();
}

QList<c_db_result_page*> c_database_tools::all_pages() const
{
    QList<c_db_result_page*> pages;
    for (const QPointer<c_db_result_page>& page : m_editor_pages)
    {
        if (page)
        {
            pages << page;
        }
    }
    for (int i = 1; i < m_output_pages->count(); ++i)
    {
        if (auto* page = qobject_cast<c_db_result_page*>(m_output_pages->widget(i)))
        {
            pages << page;
        }
    }
    return pages;
}

void c_database_tools::refresh_changes()
{
    m_changes->clear();
    QHash<QString, QTreeWidgetItem*> sources;
    int total = 0;
    for (c_db_result_page* page : all_pages())
    {
        const QList<db_change_t> changes = page->model()->changes();
        if (changes.isEmpty())
        {
            continue;
        }
        const data_source_t* s = source_by_id(page->source_id());
        QTreeWidgetItem*& root = sources[page->source_id()];
        if (!root)
        {
            root = new QTreeWidgetItem(m_changes);
            root->setText(0, s ? s->name : page->source_id());
            root->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("db_dbms")));
            root->setExpanded(true);
        }
        auto* table = new QTreeWidgetItem(root);
        table->setText(0, page->model()->title());
        table->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("db_table")));
        table->setData(0, Qt::UserRole, QVariant::fromValue(static_cast<QObject*>(page)));
        table->setData(0, role_detail, tr("%n change(s)", nullptr, changes.size()));
        for (const db_change_t& change : changes)
        {
            auto* item = new QTreeWidgetItem(table);
            item->setText(0, change.display);
            item->setToolTip(0, change.display);
            item->setForeground(0, change.kind == 'i'   ? get_palette().vcs_added
                                   : change.kind == 'd' ? get_palette().vcs_deleted
                                                        : get_palette().vcs_modified);
        }
        table->setExpanded(true);
        root->setExpanded(true);
        total += changes.size();
    }
    m_changes_pages->setCurrentIndex(total > 0 ? 1 : 0);
    m_submit->setEnabled(total > 0);
    m_rollback->setEnabled(total > 0);
}

} // namespace ts_ide
