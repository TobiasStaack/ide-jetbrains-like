/**
 * @file dialogs/file_transfer_dialog.h
 * @brief The reference "Move" and "Copy" dialogs shown after dropping files in the Project tree.
 */
#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QLineEdit;
class QPushButton;

namespace ts_ide
{

/**
 * @brief Whether the dialog moves or copies.
 */
enum class e_file_transfer
{
    move, ///< "Move" with Refactor / Cancel.
    copy  ///< "Copy" with an optional new name and OK / Cancel.
};

/**
 * @brief Small "Move" / "Copy" confirmation dialog ("To directory:" field, new name for single copies).
 */
class c_file_transfer_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Builds the dialog.
     * @param kind      Move or copy.
     * @param sources   Absolute paths of the dragged files and folders.
     * @param directory Proposed target directory.
     * @param parent    Parent widget.
     */
    c_file_transfer_dialog(e_file_transfer kind, const QStringList& sources, const QString& directory,
                           QWidget* parent = nullptr);

    /**
     * @brief Returns the chosen target directory.
     * @return Absolute directory path.
     */
    QString directory() const;

    /**
     * @brief Returns the new name of a single copied entry.
     * @return New name (empty when several entries are transferred or the dialog moves).
     */
    QString new_name() const;

private:
    /**
     * @brief Enables the confirm button only for an existing directory and a valid name.
     */
    void validate();

    QLineEdit* m_name = nullptr;      ///< "New name:" field (copy of a single entry only).
    QLineEdit* m_directory = nullptr; ///< "To directory:" field.
    QPushButton* m_ok = nullptr;      ///< Refactor / OK button.
};

} // namespace ts_ide
