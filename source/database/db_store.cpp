/**
 * @file database/db_store.cpp
 * @brief Implementation of c_data_source_store.
 */
#include "database/db_store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSqlError>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns the path of the data source file of a project.
 * @param project Project root.
 * @return File path.
 */
QString store_path(const QString& project)
{
    return QDir(project).filePath(QStringLiteral(".tside/data_sources.json"));
}

/**
 * @brief Returns the settings key of a stored password.
 * @param project Project root.
 * @param id      Data source id.
 * @return Settings key.
 */
QString password_key(const QString& project, const QString& id)
{
    const QByteArray hash = QCryptographicHash::hash(QDir(project).absolutePath().toUtf8(), QCryptographicHash::Sha1);
    return QStringLiteral("%1/%2").arg(QString::fromLatin1(hash.toHex().left(16)), id);
}

/**
 * @brief Opens the credential settings.
 * @return Settings object.
 */
QSettings credentials()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("database-credentials"));
}

} // namespace

QList<data_source_t> c_data_source_store::load(const QString& project)
{
    QList<data_source_t> list;
    if (project.isEmpty())
    {
        return list;
    }
    QFile file(store_path(project));
    if (!file.open(QIODevice::ReadOnly))
    {
        return list;
    }
    const QJsonArray array =
        QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("dataSources")).toArray();
    for (const QJsonValue& value : array)
    {
        const QJsonObject o = value.toObject();
        data_source_t s;
        s.id = o.value(QStringLiteral("id")).toString();
        s.name = o.value(QStringLiteral("name")).toString();
        s.kind = o.value(QStringLiteral("kind")).toString();
        s.host = o.value(QStringLiteral("host")).toString();
        s.port = o.value(QStringLiteral("port")).toInt();
        s.database = o.value(QStringLiteral("database")).toString();
        s.user = o.value(QStringLiteral("user")).toString();
        s.options = o.value(QStringLiteral("options")).toString();
        s.comment = o.value(QStringLiteral("comment")).toString();
        s.save_password = o.value(QStringLiteral("savePassword")).toBool(true);
        s.read_only = o.value(QStringLiteral("readOnly")).toBool(false);
        if (!s.id.isEmpty())
        {
            list << s;
        }
    }
    return list;
}

void c_data_source_store::save(const QString& project, const QList<data_source_t>& sources)
{
    if (project.isEmpty())
    {
        return;
    }
    QJsonArray array;
    for (const data_source_t& s : sources)
    {
        QJsonObject o;
        o.insert(QStringLiteral("id"), s.id);
        o.insert(QStringLiteral("name"), s.name);
        o.insert(QStringLiteral("kind"), s.kind);
        o.insert(QStringLiteral("host"), s.host);
        o.insert(QStringLiteral("port"), s.port);
        o.insert(QStringLiteral("database"), s.database);
        o.insert(QStringLiteral("user"), s.user);
        o.insert(QStringLiteral("options"), s.options);
        o.insert(QStringLiteral("comment"), s.comment);
        o.insert(QStringLiteral("savePassword"), s.save_password);
        o.insert(QStringLiteral("readOnly"), s.read_only);
        array.append(o);
    }
    QDir(project).mkpath(QStringLiteral(".tside"));
    QFile file(store_path(project));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        QJsonObject root;
        root.insert(QStringLiteral("dataSources"), array);
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    }
}

QString c_data_source_store::password(const QString& project, const QString& id)
{
    return credentials().value(password_key(project, id)).toString();
}

void c_data_source_store::set_password(const QString& project, const QString& id, const QString& password)
{
    QSettings settings = credentials();
    if (password.isEmpty())
    {
        settings.remove(password_key(project, id));
    }
    else
    {
        settings.setValue(password_key(project, id), password);
    }
}

QStringList c_data_source_store::available_kinds()
{
    const QStringList drivers = QSqlDatabase::drivers();
    QStringList kinds;
    for (const QString& kind : { QStringLiteral("postgresql"), QStringLiteral("mysql"), QStringLiteral("mariadb"),
                                 QStringLiteral("sqlite"), QStringLiteral("firebird"), QStringLiteral("odbc") })
    {
        if (drivers.contains(driver(kind)))
        {
            kinds << kind;
        }
    }
    return kinds;
}

QString c_data_source_store::kind_title(const QString& kind)
{
    if (kind == QLatin1String("postgresql"))
    {
        return QStringLiteral("PostgreSQL");
    }
    if (kind == QLatin1String("mysql"))
    {
        return QStringLiteral("MySQL");
    }
    if (kind == QLatin1String("mariadb"))
    {
        return QStringLiteral("MariaDB");
    }
    if (kind == QLatin1String("sqlite"))
    {
        return QStringLiteral("SQLite");
    }
    if (kind == QLatin1String("firebird"))
    {
        return QStringLiteral("Firebird");
    }
    if (kind == QLatin1String("odbc"))
    {
        return QStringLiteral("ODBC");
    }
    return kind;
}

QString c_data_source_store::driver(const QString& kind)
{
    if (kind == QLatin1String("postgresql"))
    {
        return QStringLiteral("QPSQL");
    }
    if (kind == QLatin1String("mysql") || kind == QLatin1String("mariadb"))
    {
        return QStringLiteral("QMYSQL");
    }
    if (kind == QLatin1String("firebird"))
    {
        return QStringLiteral("QIBASE");
    }
    if (kind == QLatin1String("odbc"))
    {
        return QStringLiteral("QODBC");
    }
    return QStringLiteral("QSQLITE");
}

int c_data_source_store::default_port(const QString& kind)
{
    if (kind == QLatin1String("postgresql"))
    {
        return 5432;
    }
    if (kind == QLatin1String("mysql") || kind == QLatin1String("mariadb"))
    {
        return 3306;
    }
    if (kind == QLatin1String("firebird"))
    {
        return 3050;
    }
    return 0;
}

QString c_data_source_store::url(const data_source_t& s)
{
    if (s.kind == QLatin1String("sqlite"))
    {
        return QStringLiteral("jdbc:sqlite:%1").arg(s.database);
    }
    if (s.kind == QLatin1String("odbc"))
    {
        return QStringLiteral("odbc:%1").arg(s.database);
    }
    const int port = s.port > 0 ? s.port : default_port(s.kind);
    return QStringLiteral("jdbc:%1://%2:%3/%4")
        .arg(s.kind, s.host.isEmpty() ? QStringLiteral("localhost") : s.host, QString::number(port), s.database);
}

QString c_data_source_store::connection_name(const data_source_t& source)
{
    return QStringLiteral("ts_ide_db_") + source.id;
}

QSqlDatabase c_data_source_store::open(const data_source_t& s, const QString& password, QString* error,
                                       const QString& name)
{
    const QString connection = name.isEmpty() ? connection_name(s) : name;
    if (QSqlDatabase::contains(connection))
    {
        QSqlDatabase db = QSqlDatabase::database(connection, false);
        if (db.isOpen())
        {
            return db;
        }
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connection);
    }
    QSqlDatabase db = QSqlDatabase::addDatabase(driver(s.kind), connection);
    if (!db.isValid())
    {
        if (error)
        {
            *error = QObject::tr("The Qt SQL driver %1 is not available").arg(driver(s.kind));
        }
        return QSqlDatabase();
    }
    db.setDatabaseName(s.database);
    if (s.kind != QLatin1String("sqlite"))
    {
        db.setHostName(s.host.isEmpty() ? QStringLiteral("localhost") : s.host);
        db.setPort(s.port > 0 ? s.port : default_port(s.kind));
        db.setUserName(s.user);
        db.setPassword(password);
    }
    QString options = s.options;
    if (s.read_only && s.kind == QLatin1String("sqlite"))
    {
        options += (options.isEmpty() ? QString() : QStringLiteral(";")) + QStringLiteral("QSQLITE_OPEN_READONLY");
    }
    db.setConnectOptions(options);
    if (!db.open())
    {
        if (error)
        {
            *error = db.lastError().text();
        }
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connection);
        return QSqlDatabase();
    }
    return db;
}

void c_data_source_store::close(const data_source_t& source)
{
    const QString connection = connection_name(source);
    if (!QSqlDatabase::contains(connection))
    {
        return;
    }
    {
        QSqlDatabase db = QSqlDatabase::database(connection, false);
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
}

} // namespace ts_ide
