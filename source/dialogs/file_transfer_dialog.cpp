/**
 * @file dialogs/file_transfer_dialog.cpp
 * @brief Implementation of c_file_transfer_dialog.
 */
#include "dialogs/file_transfer_dialog.h"
#include "widgets/flat_button.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace ts_ide
{

c_file_transfer_dialog::c_file_transfer_dialog(e_file_transfer kind, const QStringList& sources,
                                               const QString& directory, QWidget* parent)
    : QDialog(parent)
{
    const bool move = kind == e_file_transfer::move;
    setWindowTitle(move ? tr("Move") : tr("Copy"));
    setMinimumWidth(480);

    // The headline names the single entry like the reference ("Move file main.cpp").
    QString headline;
    if (sources.size() == 1)
    {
        const QFileInfo info(sources.first());
        headline = (move ? (info.isDir() ? tr("Move directory %1") : tr("Move file %1"))
                         : (info.isDir() ? tr("Copy directory %1") : tr("Copy file %1")))
                       .arg(QDir::toNativeSeparators(info.absoluteFilePath()));
    }
    else
    {
        headline = move ? tr("Move specified files") : tr("Copy specified files");
    }

    auto* layout = new QVBoxLayout(this);
    // The reference DialogWrapper content insets; the style default left the buttons touching the bottom edge.
    layout->setContentsMargins(16, 12, 16, 16);
    layout->setSpacing(10);
    auto* label = new QLabel(headline, this);
    label->setTextFormat(Qt::PlainText);
    layout->addWidget(label);

    auto* form = new QFormLayout();
    if (!move && sources.size() == 1)
    {
        m_name = new QLineEdit(QFileInfo(sources.first()).fileName(), this);
        form->addRow(tr("New name:"), m_name);
        connect(m_name, &QLineEdit::textChanged, this, &c_file_transfer_dialog::validate);
    }
    auto* row = new QHBoxLayout();
    m_directory = new QLineEdit(QDir::toNativeSeparators(directory), this);
    auto* browse = new c_flat_button(e_icon::folder, {}, e_button_style::ghost, this);
    browse->setFixedSize(28, 28);
    row->addWidget(m_directory, 1);
    row->addWidget(browse);
    form->addRow(tr("To directory:"), row);
    layout->addLayout(form);
    connect(m_directory, &QLineEdit::textChanged, this, &c_file_transfer_dialog::validate);
    connect(browse, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString chosen =
                    QFileDialog::getExistingDirectory(this, tr("Choose Destination Directory"), this->directory());
                if (!chosen.isEmpty())
                {
                    m_directory->setText(QDir::toNativeSeparators(chosen));
                }
            });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_ok = buttons->addButton(move ? tr("Refactor") : tr("OK"), QDialogButtonBox::AcceptRole);
    m_ok->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    validate();

    if (m_name)
    {
        // The reference preselects the base name so typing replaces it but keeps the extension.
        const QString base = QFileInfo(sources.first()).completeBaseName();
        m_name->setFocus();
        m_name->setSelection(0, base.isEmpty() ? m_name->text().size() : base.size());
    }
    else
    {
        m_directory->setFocus();
        m_directory->selectAll();
    }
}

QString c_file_transfer_dialog::directory() const
{
    return QDir::cleanPath(QDir::fromNativeSeparators(m_directory->text().trimmed()));
}

QString c_file_transfer_dialog::new_name() const
{
    return m_name ? m_name->text().trimmed() : QString();
}

void c_file_transfer_dialog::validate()
{
    const QString name = new_name();
    const bool name_ok = !m_name || (!name.isEmpty() && !name.contains(QLatin1Char('/')) &&
                                     name != QLatin1String(".") && name != QLatin1String(".."));
    m_ok->setEnabled(name_ok && QFileInfo(directory()).isDir());
}

} // namespace ts_ide
