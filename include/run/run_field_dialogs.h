/**
 * @file run/run_field_dialogs.h
 * @brief Helper dialogs used by IDE-style form fields: "Environment Variables", "Macros" and the
 *        expanded multi-line editor.
 */
#pragma once

#include <QDialog>
#include <QMap>
#include <QString>
#include <functional>

class QLineEdit;
class QTableWidget;
class QCheckBox;

namespace ts_ide
{

/**
 * @brief One macro offered by the "Insert Macros" dialog ($Name$).
 */
struct macro_t
{
    QString name;        ///< Macro name without dollars.
    QString description; ///< Description.
    QString value;       ///< Current expansion (preview).
};

/**
 * @brief "Environment Variables" dialog: user table, system table, file to load.
 */
class c_environment_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog from the field text "A=1;B=2" (and an optional "<file>" prefix "@path;").
     * @param text   Field value.
     * @param parent Parent.
     */
    explicit c_environment_dialog(const QString& text, QWidget* parent = nullptr);

    /** @return Field value for the edited variables. */
    QString text() const;

private:
    QTableWidget* m_user = nullptr;    ///< User variables.
    QCheckBox* m_include_system = nullptr; ///< Include system variables.
    QLineEdit* m_file = nullptr;       ///< Load from file.
};

/**
 * @brief Returns the macros known for run configurations (values computed by the provider).
 */
using macro_provider_t = std::function<std::vector<macro_t>()>;

/**
 * @brief Sets the global macro provider (installed by the IDE view).
 * @param provider Provider.
 */
void set_macro_provider(macro_provider_t provider);

/**
 * @brief Expands $Macro$ references in a text.
 * @param text Text.
 * @return Expanded text.
 */
QString expand_macros(const QString& text);

/**
 * @brief Wraps a line edit with an expand button that opens a multi-line editor.
 * @param edit  Field.
 * @param title Editor title.
 * @return Row widget.
 */
QWidget* attach_expand_button(QLineEdit* edit, const QString& title);

/**
 * @brief Wraps a line edit with "+" (insert macro) and expand buttons, like the reference' argument fields.
 * @param edit  Field.
 * @param title Editor title.
 * @return Row widget.
 */
QWidget* attach_macro_buttons(QLineEdit* edit, const QString& title);

/**
 * @brief Wraps a line edit with a button that opens the "Environment Variables" dialog.
 * @param edit Field.
 * @return Row widget.
 */
QWidget* attach_environment_button(QLineEdit* edit);

} // namespace ts_ide
