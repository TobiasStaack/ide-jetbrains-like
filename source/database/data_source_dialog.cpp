/**
 * @file database/data_source_dialog.cpp
 * @brief Implementation of c_data_source_dialog.
 */
#include "database/data_source_dialog.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

namespace ts_ide
{

c_data_source_dialog::c_data_source_dialog(const QString& project, const QList<data_source_t>& sources,
                                           const QString& selected, QWidget* parent)
    : QDialog(parent), m_project(project), m_sources(sources)
{
    setWindowTitle(tr("Data Sources and Drivers"));
    resize(900, 560);

    auto* root = new QVBoxLayout(this);
    auto* body = new QHBoxLayout();
    root->addLayout(body, 1);

    // Left: "+" / "−" toolbar and the data source list.
    auto* left = new QVBoxLayout();
    auto* toolbar = new QHBoxLayout();
    auto* add = new QToolButton(this);
    add->setIcon(c_icon_painter::make_icon(e_icon::plus, &palette_t::icon));
    add->setToolTip(tr("Add"));
    add->setAutoRaise(true);
    add->setPopupMode(QToolButton::InstantPopup);
    auto* add_menu = new QMenu(add);
    for (const QString& kind : c_data_source_store::available_kinds())
    {
        add_menu->addAction(c_icon_painter::svg_icon(QStringLiteral("db_dbms")), c_data_source_store::kind_title(kind),
                            this, [this, kind]() { add_source(kind); });
    }
    add->setMenu(add_menu);
    auto* remove = new QToolButton(this);
    remove->setIcon(c_icon_painter::make_icon(e_icon::minus, &palette_t::icon));
    remove->setToolTip(tr("Remove"));
    remove->setAutoRaise(true);
    toolbar->addWidget(add);
    toolbar->addWidget(remove);
    toolbar->addStretch();
    left->addLayout(toolbar);
    m_list = new QListWidget(this);
    m_list->setFixedWidth(240);
    left->addWidget(m_list, 1);
    body->addLayout(left);

    // Right: the General tab of the reference data source page.
    m_pages = new QStackedWidget(this);
    auto* empty = new QLabel(tr("No data sources"), m_pages);
    empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(empty, [empty]()
                     { empty->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    m_pages->addWidget(empty);

    auto* form_page = new QWidget(m_pages);
    auto* form = new QFormLayout(form_page);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_name = new QLineEdit(form_page);
    m_comment = new QLineEdit(form_page);
    m_comment->setPlaceholderText(tr("Add a description of this data source"));
    m_kind = new QComboBox(form_page);
    for (const QString& kind : c_data_source_store::available_kinds())
    {
        m_kind->addItem(c_data_source_store::kind_title(kind), kind);
    }
    form->addRow(tr("Name:"), m_name);
    form->addRow(tr("Comment:"), m_comment);
    form->addRow(tr("Driver:"), m_kind);

    m_server = new QWidget(form_page);
    auto* server = new QFormLayout(m_server);
    server->setContentsMargins(0, 0, 0, 0);
    server->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* host_row = new QHBoxLayout();
    m_host = new QLineEdit(m_server);
    m_host->setPlaceholderText(QStringLiteral("localhost"));
    m_port = new QSpinBox(m_server);
    m_port->setRange(0, 65535);
    m_port->setSpecialValueText(tr("default"));
    m_port->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_port->setMinimumWidth(80);
    host_row->addWidget(m_host, 1);
    host_row->addWidget(new QLabel(tr("Port:"), m_server));
    host_row->addWidget(m_port);
    server->addRow(tr("Host:"), host_row);
    m_user = new QLineEdit(m_server);
    server->addRow(tr("User:"), m_user);
    auto* password_row = new QHBoxLayout();
    m_password = new QLineEdit(m_server);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("<hidden>"));
    m_save_password = new QCheckBox(tr("Save password"), m_server);
    m_save_password->setToolTip(
        tr("Kept in the user settings of TS IDE, not in the project folder; it is not encrypted"));
    password_row->addWidget(m_password, 1);
    password_row->addWidget(m_save_password);
    server->addRow(tr("Password:"), password_row);
    m_database = new QLineEdit(m_server);
    server->addRow(tr("Database:"), m_database);
    form->addRow(m_server);

    m_file_row = new QWidget(form_page);
    auto* file = new QFormLayout(m_file_row);
    file->setContentsMargins(0, 0, 0, 0);
    file->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* file_row = new QHBoxLayout();
    m_file = new QLineEdit(m_file_row);
    m_file->setPlaceholderText(tr("Select SQL database file"));
    auto* browse = new QToolButton(m_file_row);
    browse->setText(QStringLiteral("…"));
    file_row->addWidget(m_file, 1);
    file_row->addWidget(browse);
    file->addRow(tr("File:"), file_row);
    form->addRow(m_file_row);

    m_options = new QLineEdit(form_page);
    m_options->setPlaceholderText(tr("Driver connect options, e.g. connect_timeout=5"));
    form->addRow(tr("Options:"), m_options);
    m_read_only = new QCheckBox(tr("Read-only"), form_page);
    form->addRow(QString(), m_read_only);
    m_url = new QLineEdit(form_page);
    m_url->setReadOnly(true);
    form->addRow(tr("URL:"), m_url);

    auto* test_row = new QHBoxLayout();
    auto* test = new QPushButton(tr("Test Connection"), form_page);
    m_test_result = new QLabel(form_page);
    m_test_result->setWordWrap(true);
    test_row->addWidget(test);
    test_row->addWidget(m_test_result, 1);
    form->addRow(test_row);
    m_pages->addWidget(form_page);
    body->addWidget(m_pages, 1);

    auto* buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this,
            [this]()
            {
                store_form();
                accept();
            });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    buttons->button(QDialogButtonBox::Apply)->setEnabled(false);

    for (const data_source_t& s : m_sources)
    {
        m_list->addItem(new QListWidgetItem(c_icon_painter::svg_icon(QStringLiteral("db_dbms")), s.name));
    }
    connect(m_list, &QListWidget::currentRowChanged, this,
            [this](int row)
            {
                store_form();
                load_form(row);
            });
    connect(remove, &QToolButton::clicked, this,
            [this]()
            {
                const int row = m_list->currentRow();
                if (row < 0)
                {
                    return;
                }
                m_current = -1;
                m_sources.removeAt(row);
                delete m_list->takeItem(row);
                load_form(m_list->currentRow());
            });
    connect(browse, &QToolButton::clicked, this,
            [this]()
            {
                const QString path = QFileDialog::getSaveFileName(
                    this, tr("Select SQL database file"), m_file->text().isEmpty() ? m_project : m_file->text(),
                    tr("SQLite databases (*.sqlite *.sqlite3 *.db *.db3);;All files (*)"), nullptr,
                    QFileDialog::DontConfirmOverwrite);
                if (!path.isEmpty())
                {
                    m_file->setText(path);
                }
            });
    connect(m_kind, &QComboBox::currentIndexChanged, this,
            [this]()
            {
                update_kind_fields();
                update_url();
            });
    for (QLineEdit* edit : { m_host, m_database, m_file })
    {
        connect(edit, &QLineEdit::textChanged, this, &c_data_source_dialog::update_url);
    }
    connect(m_port, &QSpinBox::valueChanged, this, &c_data_source_dialog::update_url);
    connect(m_name, &QLineEdit::textChanged, this,
            [this](const QString& text)
            {
                if (!m_loading && m_list->currentItem())
                {
                    m_list->currentItem()->setText(text);
                }
            });
    connect(m_password, &QLineEdit::textEdited, this,
            [this](const QString& text)
            {
                if (m_current >= 0)
                {
                    m_passwords.insert(m_sources[m_current].id, text);
                }
            });
    connect(test, &QPushButton::clicked, this, &c_data_source_dialog::test_connection);

    int row = 0;
    for (int i = 0; i < m_sources.size(); ++i)
    {
        if (m_sources[i].id == selected)
        {
            row = i;
        }
    }
    m_list->setCurrentRow(m_sources.isEmpty() ? -1 : row);
    load_form(m_list->currentRow());
}

void c_data_source_dialog::add_source(const QString& kind)
{
    store_form();
    data_source_t s;
    s.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    s.kind = kind;
    int n = 0;
    QString name;
    do
    {
        name = n == 0 ? c_data_source_store::kind_title(kind)
                      : QStringLiteral("%1 [%2]").arg(c_data_source_store::kind_title(kind)).arg(n);
        ++n;
    } while (std::any_of(m_sources.begin(), m_sources.end(), [&](const data_source_t& o) { return o.name == name; }));
    s.name = name;
    if (kind == QLatin1String("sqlite"))
    {
        s.database = QDir(m_project).filePath(QStringLiteral("identifier.sqlite"));
    }
    else
    {
        s.host = QStringLiteral("localhost");
        s.port = c_data_source_store::default_port(kind);
    }
    m_sources << s;
    m_list->addItem(new QListWidgetItem(c_icon_painter::svg_icon(QStringLiteral("db_dbms")), s.name));
    m_current = -1;
    m_list->setCurrentRow(m_sources.size() - 1);
}

QList<data_source_t> c_data_source_dialog::sources() const
{
    return m_sources;
}

QHash<QString, QString> c_data_source_dialog::passwords() const
{
    return m_passwords;
}

void c_data_source_dialog::store_form()
{
    if (m_current < 0 || m_current >= m_sources.size())
    {
        return;
    }
    data_source_t& s = m_sources[m_current];
    s.name = m_name->text().trimmed().isEmpty() ? s.name : m_name->text().trimmed();
    s.comment = m_comment->text();
    s.kind = m_kind->currentData().toString();
    s.host = m_host->text().trimmed();
    s.port = m_port->value();
    s.user = m_user->text();
    s.save_password = m_save_password->isChecked();
    s.database = s.kind == QLatin1String("sqlite") ? m_file->text().trimmed() : m_database->text().trimmed();
    s.options = m_options->text().trimmed();
    s.read_only = m_read_only->isChecked();
}

void c_data_source_dialog::load_form(int row)
{
    m_current = row;
    m_pages->setCurrentIndex(row < 0 ? 0 : 1);
    if (row < 0)
    {
        return;
    }
    m_loading = true;
    const data_source_t& s = m_sources[row];
    m_name->setText(s.name);
    m_comment->setText(s.comment);
    m_kind->setCurrentIndex(qMax(0, m_kind->findData(s.kind)));
    m_host->setText(s.host);
    m_port->setValue(s.port);
    m_user->setText(s.user);
    m_password->setText(m_passwords.value(s.id, c_data_source_store::password(m_project, s.id)));
    m_save_password->setChecked(s.save_password);
    m_database->setText(s.kind == QLatin1String("sqlite") ? QString() : s.database);
    m_file->setText(s.kind == QLatin1String("sqlite") ? s.database : QString());
    m_options->setText(s.options);
    m_read_only->setChecked(s.read_only);
    m_test_result->clear();
    m_loading = false;
    update_kind_fields();
    update_url();
}

void c_data_source_dialog::update_kind_fields()
{
    const bool sqlite = m_kind->currentData().toString() == QLatin1String("sqlite");
    m_server->setVisible(!sqlite);
    m_file_row->setVisible(sqlite);
}

void c_data_source_dialog::update_url()
{
    if (m_loading)
    {
        return;
    }
    data_source_t s;
    s.kind = m_kind->currentData().toString();
    s.host = m_host->text();
    s.port = m_port->value();
    s.database = s.kind == QLatin1String("sqlite") ? m_file->text() : m_database->text();
    m_url->setText(c_data_source_store::url(s));
}

void c_data_source_dialog::test_connection()
{
    store_form();
    if (m_current < 0)
    {
        return;
    }
    const data_source_t& s = m_sources[m_current];
    const QString connection = QStringLiteral("ts_ide_db_test");
    QString error;
    QElapsedTimer timer;
    timer.start();
    QString text;
    bool ok = false;
    {
        QSqlDatabase db = c_data_source_store::open(s, m_password->text(), &error, connection);
        if (db.isOpen())
        {
            ok = true;
            QString version;
            QSqlQuery query(db);
            const QString sql = s.kind == QLatin1String("sqlite") ? QStringLiteral("select sqlite_version()")
                                                                  : QStringLiteral("select version()");
            if (query.exec(sql) && query.next())
            {
                version = query.value(0).toString();
            }
            text = tr("Succeeded\n%1 %2\nPing: %3 ms")
                       .arg(c_data_source_store::kind_title(s.kind), version)
                       .arg(timer.elapsed());
            db.close();
        }
    }
    if (QSqlDatabase::contains(connection))
    {
        QSqlDatabase::removeDatabase(connection);
    }
    if (!ok)
    {
        text = error;
    }
    m_test_result->setText(text);
    m_test_result->setStyleSheet(
        QStringLiteral("color: %1;").arg((ok ? get_palette().success : get_palette().error).name()));
}

} // namespace ts_ide
