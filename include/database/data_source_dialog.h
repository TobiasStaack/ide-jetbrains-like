/**
 * @file database/data_source_dialog.h
 * @brief The reference "Data Sources and Drivers" dialog, reduced to the data source pages.
 */
#pragma once

#include "database/db_store.h"

#include <QDialog>
#include <QHash>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QStackedWidget;

namespace ts_ide
{

/**
 * @brief Edits the list of data sources: a list on the left and the General page of the selected one on the right.
 */
class c_data_source_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param project  Project root (passwords are keyed by it).
     * @param sources  Data sources to edit.
     * @param selected Id of the data source to select first (may be empty).
     * @param parent   Owning widget.
     */
    c_data_source_dialog(const QString& project, const QList<data_source_t>& sources, const QString& selected,
                         QWidget* parent = nullptr);

    /**
     * @brief Adds a new data source of a product and selects it.
     * @param kind Product key ("sqlite", "postgresql", …).
     */
    void add_source(const QString& kind);

    /**
     * @brief Returns the edited data sources.
     * @return Data sources.
     */
    QList<data_source_t> sources() const;

    /**
     * @brief Returns the passwords typed in the dialog, by data source id.
     * @return Passwords (only entries the user changed).
     */
    QHash<QString, QString> passwords() const;

private:
    /**
     * @brief Copies the form into the current data source.
     */
    void store_form();

    /**
     * @brief Shows a data source in the form.
     * @param row Row in the list.
     */
    void load_form(int row);

    /**
     * @brief Shows or hides the server and file fields for the current product.
     */
    void update_kind_fields();

    /**
     * @brief Updates the URL line from the form.
     */
    void update_url();

    /**
     * @brief Connects with the form values and shows the result below the button.
     */
    void test_connection();

    QString m_project;                    ///< Project root.
    QList<data_source_t> m_sources;       ///< Edited copies.
    QHash<QString, QString> m_passwords;  ///< Changed passwords by id.
    int m_current = -1;                   ///< Row shown in the form.
    bool m_loading = false;               ///< Suppresses form-change handlers while loading.
    QListWidget* m_list = nullptr;        ///< Data source list.
    QStackedWidget* m_pages = nullptr;    ///< Empty page / form.
    QLineEdit* m_name = nullptr;          ///< Name.
    QLineEdit* m_comment = nullptr;       ///< Comment.
    QComboBox* m_kind = nullptr;          ///< Product ("Driver").
    QWidget* m_server = nullptr;          ///< Host / port / user / password rows.
    QWidget* m_file_row = nullptr;        ///< SQLite file row.
    QLineEdit* m_host = nullptr;          ///< Host.
    QSpinBox* m_port = nullptr;           ///< Port.
    QLineEdit* m_user = nullptr;          ///< User.
    QLineEdit* m_password = nullptr;      ///< Password.
    QCheckBox* m_save_password = nullptr; ///< "Save password".
    QLineEdit* m_database = nullptr;      ///< Database name.
    QLineEdit* m_file = nullptr;          ///< SQLite file.
    QLineEdit* m_options = nullptr;       ///< Connect options.
    QCheckBox* m_read_only = nullptr;     ///< Read-only.
    QLineEdit* m_url = nullptr;           ///< URL (read-only).
    QLabel* m_test_result = nullptr;      ///< Test Connection result.
};

} // namespace ts_ide
