/**
 * @file run/run_field_dialogs.cpp
 * @brief Implementation of the field helper dialogs.
 */
#include "run/run_field_dialogs.h"
#include "dialogs/settings_icons.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

macro_provider_t& provider()
{
    static macro_provider_t p;
    return p;
}

QToolButton* small_button(QWidget* parent, const QString& text, const QString& tip)
{
    auto* b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFixedSize(22, 22);
    settings_icons::apply_glyph_icon(b);
    return b;
}

QWidget* row_with(QLineEdit* edit, const std::vector<QToolButton*>& buttons, QWidget* row)
{
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    edit->setParent(row);
    h->addWidget(edit, 1);
    for (QToolButton* b : buttons)
    {
        h->addWidget(b);
    }
    return row;
}

void open_expanded(QLineEdit* edit, const QString& title)
{
    QDialog dialog(edit->window());
    dialog.setWindowTitle(title);
    dialog.resize(560, 260);
    auto* v = new QVBoxLayout(&dialog);
    auto* text = new QPlainTextEdit(&dialog);
    // One argument per line, like the reference' expanded editor.
    text->setPlainText(edit->text());
    v->addWidget(text);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    v->addWidget(box);
    if (dialog.exec() == QDialog::Accepted)
    {
        edit->setText(text->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts).join(QLatin1Char(' ')));
    }
}

} // namespace

void set_macro_provider(macro_provider_t p)
{
    provider() = std::move(p);
}

QString expand_macros(const QString& text)
{
    if (!text.contains(QLatin1Char('$')) || !provider())
    {
        return text;
    }
    QString result = text;
    for (const macro_t& m : provider()())
    {
        result.replace(QLatin1Char('$') + m.name + QLatin1Char('$'), m.value);
    }
    return result;
}

QWidget* attach_expand_button(QLineEdit* edit, const QString& title)
{
    auto* row = new QWidget(edit->parentWidget());
    QToolButton* expand = small_button(row, QStringLiteral("⤢"), QObject::tr("Expand (Shift+Enter)"));
    QObject::connect(expand, &QToolButton::clicked, edit, [edit, title]() { open_expanded(edit, title); });
    return row_with(edit, { expand }, row);
}

QWidget* attach_macro_buttons(QLineEdit* edit, const QString& title)
{
    auto* row = new QWidget(edit->parentWidget());
    QToolButton* insert = small_button(row, QStringLiteral("+"), QObject::tr("Insert Macros"));
    QToolButton* expand = small_button(row, QStringLiteral("⤢"), QObject::tr("Expand (Shift+Enter)"));
    QObject::connect(expand, &QToolButton::clicked, edit, [edit, title]() { open_expanded(edit, title); });
    QObject::connect(insert, &QToolButton::clicked, edit,
                     [edit]()
                     {
                         QDialog dialog(edit->window());
                         dialog.setWindowTitle(QObject::tr("Macros"));
                         dialog.resize(560, 420);
                         auto* v = new QVBoxLayout(&dialog);
                         auto* list = new QListWidget(&dialog);
                         const std::vector<macro_t> macros = provider() ? provider()() : std::vector<macro_t>();
                         for (const macro_t& m : macros)
                         {
                             auto* item = new QListWidgetItem(m.name + QStringLiteral(" - ") + m.description, list);
                             item->setData(Qt::UserRole, m.name);
                             item->setData(Qt::UserRole + 1, m.value);
                         }
                         v->addWidget(list, 1);
                         v->addWidget(new QLabel(QObject::tr("Macro preview:"), &dialog));
                         auto* preview = new QPlainTextEdit(&dialog);
                         preview->setReadOnly(true);
                         preview->setMaximumHeight(70);
                         v->addWidget(preview);
                         QObject::connect(list, &QListWidget::currentItemChanged, preview,
                                          [preview](QListWidgetItem* item)
                                          {
                                              preview->setPlainText(item ? item->data(Qt::UserRole + 1).toString()
                                                                         : QString());
                                          });
                         auto* box = new QDialogButtonBox(&dialog);
                         box->addButton(QObject::tr("Insert"), QDialogButtonBox::AcceptRole);
                         box->addButton(QDialogButtonBox::Cancel);
                         QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                         QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                         QObject::connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
                         v->addWidget(box);
                         list->setCurrentRow(0);
                         if (dialog.exec() == QDialog::Accepted && list->currentItem())
                         {
                             edit->insert(QLatin1Char('$') + list->currentItem()->data(Qt::UserRole).toString() +
                                          QLatin1Char('$'));
                         }
                     });
    return row_with(edit, { insert, expand }, row);
}

QWidget* attach_environment_button(QLineEdit* edit)
{
    auto* row = new QWidget(edit->parentWidget());
    QToolButton* open = small_button(row, QStringLiteral("📄"), QObject::tr("Edit environment variables"));
    QObject::connect(open, &QToolButton::clicked, edit,
                     [edit]()
                     {
                         c_environment_dialog dialog(edit->text(), edit->window());
                         if (dialog.exec() == QDialog::Accepted)
                         {
                             edit->setText(dialog.text());
                         }
                     });
    return row_with(edit, { open }, row);
}

// ---------------------------------------------------------------------------------------------------------------

c_environment_dialog::c_environment_dialog(const QString& text, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Environment Variables"));
    resize(620, 520);
    auto* v = new QVBoxLayout(this);
    v->addWidget(new QLabel(tr("User environment variables:"), this));

    auto* bar = new QHBoxLayout();
    QToolButton* add = small_button(this, QStringLiteral("+"), tr("Add"));
    QToolButton* remove = small_button(this, QStringLiteral("−"), tr("Remove"));
    QToolButton* copy = small_button(this, QStringLiteral("⧉"), tr("Copy"));
    bar->addWidget(add);
    bar->addWidget(remove);
    bar->addWidget(copy);
    bar->addStretch(1);
    v->addLayout(bar);

    m_user = new QTableWidget(0, 2, this);
    m_user->setHorizontalHeaderLabels({ tr("Name"), tr("Value") });
    m_user->horizontalHeader()->setStretchLastSection(true);
    m_user->verticalHeader()->hide();
    v->addWidget(m_user, 1);

    QString body = text;
    QString file;
    if (body.startsWith(QLatin1Char('@')))
    {
        file = body.section(QLatin1Char(';'), 0, 0).mid(1);
        body = body.section(QLatin1Char(';'), 1);
    }
    for (const QString& part : body.split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq <= 0)
        {
            continue;
        }
        const int r = m_user->rowCount();
        m_user->insertRow(r);
        m_user->setItem(r, 0, new QTableWidgetItem(part.left(eq)));
        m_user->setItem(r, 1, new QTableWidgetItem(part.mid(eq + 1)));
    }
    connect(add, &QToolButton::clicked, this,
            [this]()
            {
                const int r = m_user->rowCount();
                m_user->insertRow(r);
                m_user->setItem(r, 0, new QTableWidgetItem());
                m_user->setItem(r, 1, new QTableWidgetItem());
                m_user->editItem(m_user->item(r, 0));
            });
    connect(remove, &QToolButton::clicked, this,
            [this]()
            {
                if (m_user->currentRow() >= 0)
                {
                    m_user->removeRow(m_user->currentRow());
                }
            });
    connect(copy, &QToolButton::clicked, this,
            [this]()
            {
                const int c = m_user->currentRow();
                if (c < 0)
                {
                    return;
                }
                const int r = m_user->rowCount();
                m_user->insertRow(r);
                m_user->setItem(r, 0, new QTableWidgetItem(m_user->item(c, 0)->text()));
                m_user->setItem(r, 1, new QTableWidgetItem(m_user->item(c, 1)->text()));
            });

    m_include_system = new QCheckBox(tr("Include system environment variables:"), this);
    m_include_system->setChecked(true);
    m_include_system->setEnabled(false);
    v->addWidget(m_include_system);
    auto* system = new QTableWidget(0, 2, this);
    system->setHorizontalHeaderLabels({ tr("Name"), tr("Value") });
    system->horizontalHeader()->setStretchLastSection(true);
    system->verticalHeader()->hide();
    system->setEditTriggers(QAbstractItemView::NoEditTriggers);
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QStringList keys = env.keys();
    keys.sort(Qt::CaseInsensitive);
    for (const QString& key : keys)
    {
        const int r = system->rowCount();
        system->insertRow(r);
        system->setItem(r, 0, new QTableWidgetItem(key));
        system->setItem(r, 1, new QTableWidgetItem(env.value(key)));
    }
    v->addWidget(system, 1);

    auto* file_row = new QHBoxLayout();
    file_row->addWidget(new QLabel(tr("Load variables from file:"), this));
    m_file = new QLineEdit(file, this);
    file_row->addWidget(m_file, 1);
    QToolButton* browse = small_button(this, QStringLiteral("📁"), tr("Browse"));
    connect(browse, &QToolButton::clicked, this,
            [this]()
            {
                const QString f = QFileDialog::getOpenFileName(this);
                if (!f.isEmpty())
                {
                    m_file->setText(f);
                }
            });
    file_row->addWidget(browse);
    v->addLayout(file_row);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
}

QString c_environment_dialog::text() const
{
    QStringList parts;
    if (!m_file->text().trimmed().isEmpty())
    {
        parts << QLatin1Char('@') + m_file->text().trimmed();
    }
    for (int r = 0; r < m_user->rowCount(); ++r)
    {
        const QString name = m_user->item(r, 0) ? m_user->item(r, 0)->text().trimmed() : QString();
        if (!name.isEmpty())
        {
            parts << name + QLatin1Char('=') + (m_user->item(r, 1) ? m_user->item(r, 1)->text() : QString());
        }
    }
    return parts.join(QLatin1Char(';'));
}

} // namespace ts_ide
