/**
 * @file database/db_store.h
 * @brief Data source definitions of the Database tool windows and their per-project storage.
 */
#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace ts_ide
{

/**
 * @brief One configured data source (the reference LocalDataSource, reduced to what Qt SQL can connect to).
 */
struct data_source_t
{
    QString id;                ///< Stable identifier (UUID without braces).
    QString name;              ///< Display name in the Database tree.
    QString kind;              ///< Product key: "sqlite", "postgresql", "mysql", "mariadb", "odbc" or "firebird".
    QString host;              ///< Server host (ignored for SQLite).
    int port = 0;              ///< Server port, 0 for the driver default.
    QString database;          ///< Database name, or the database file for SQLite.
    QString user;              ///< User name.
    QString options;           ///< Qt SQL connect options (QSqlDatabase::setConnectOptions).
    QString comment;           ///< Free text shown in the tooltip.
    bool save_password = true; ///< Whether the password is kept in the user settings ("Forever").
    bool read_only = false;    ///< Rejects edits in the data editor.
};

/**
 * @brief Static helpers that load, save and connect data sources.
 *
 * Definitions live in `<project>/.tside/data_sources.json`. Passwords never go there: they are kept in the user
 * settings (QSettings "ts-ide/database-credentials"), keyed by project path and data source id. Those settings are a
 * plain configuration file of the user, so the password is protected by file permissions only, not encrypted.
 */
class c_data_source_store
{
public:
    /**
     * @brief Loads the data sources of a project.
     * @param project Project root (empty gives an empty list).
     * @return Data sources in stored order.
     */
    static QList<data_source_t> load(const QString& project);

    /**
     * @brief Writes the data sources of a project to `.tside/data_sources.json`.
     * @param project Project root.
     * @param sources Data sources to store.
     */
    static void save(const QString& project, const QList<data_source_t>& sources);

    /**
     * @brief Reads a stored password.
     * @param project Project root.
     * @param id      Data source id.
     * @return Password or an empty string.
     */
    static QString password(const QString& project, const QString& id);

    /**
     * @brief Stores or forgets a password in the user settings.
     * @param project  Project root.
     * @param id       Data source id.
     * @param password Password; an empty string removes the entry.
     */
    static void set_password(const QString& project, const QString& id, const QString& password);

    /**
     * @brief Returns the product keys whose Qt SQL driver is installed (QSqlDatabase::drivers()).
     * @return Product keys in menu order.
     */
    static QStringList available_kinds();

    /**
     * @brief Returns the display title of a product key ("PostgreSQL").
     * @param kind Product key.
     * @return Title.
     */
    static QString kind_title(const QString& kind);

    /**
     * @brief Returns the Qt SQL driver name of a product key ("QPSQL").
     * @param kind Product key.
     * @return Driver name.
     */
    static QString driver(const QString& kind);

    /**
     * @brief Returns the default port of a product key (0 when it has none).
     * @param kind Product key.
     * @return Port.
     */
    static int default_port(const QString& kind);

    /**
     * @brief Returns the JDBC-style URL that the reference shows for a data source.
     * @param source Data source.
     * @return URL text.
     */
    static QString url(const data_source_t& source);

    /**
     * @brief Returns the Qt SQL connection name used for a data source.
     * @param source Data source.
     * @return Connection name.
     */
    static QString connection_name(const data_source_t& source);

    /**
     * @brief Opens (or reuses) the connection of a data source.
     * @param source   Data source.
     * @param password Password to use.
     * @param error    Receives the driver error when the connection fails.
     * @param name     Connection name; empty uses connection_name().
     * @return Open database handle, or an invalid one on failure.
     */
    static QSqlDatabase open(const data_source_t& source, const QString& password, QString* error,
                             const QString& name = {});

    /**
     * @brief Closes and removes the connection of a data source ("Deactivate").
     * @param source Data source.
     */
    static void close(const data_source_t& source);
};

} // namespace ts_ide
