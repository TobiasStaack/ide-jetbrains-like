/**
 * @file lsp/lsp_client.cpp
 * @brief Implementation of c_lsp_client.
 */
#include "lsp/lsp_client.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QUrl>

namespace ts_ide
{

c_lsp_client::c_lsp_client(const QString& name, const QStringList& command, const QString& root, QObject* parent)
    : QObject(parent), m_name(name), m_command(command), m_root(root)
{
}

c_lsp_client::~c_lsp_client()
{
    if (!m_process)
    {
        return;
    }
    m_process->disconnect(this);
    if (m_process->state() == QProcess::Running)
    {
        if (m_ready)
        {
            send(QJsonObject { { "jsonrpc", "2.0" }, { "id", m_next_id++ }, { "method", "shutdown" } });
            send(QJsonObject { { "jsonrpc", "2.0" }, { "method", "exit" } });
            m_process->waitForFinished(300);
        }
        m_process->kill();
        m_process->waitForFinished(300);
    }
}

QString c_lsp_client::uri(const QString& path)
{
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

QString c_lsp_client::path(const QString& uri)
{
    return QUrl(uri).toLocalFile();
}

bool c_lsp_client::supports(const QString& name) const
{
    const QJsonValue value = m_capabilities.value(name);
    return !value.isUndefined() && !value.isNull() && !(value.isBool() && !value.toBool());
}

void c_lsp_client::set_environment(const QProcessEnvironment& environment)
{
    m_environment = environment;
}

bool c_lsp_client::start()
{
    if (m_command.isEmpty())
    {
        return false;
    }
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(m_root);
    if (!m_environment.isEmpty())
    {
        m_process->setProcessEnvironment(m_environment);
    }
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &c_lsp_client::read);
    connect(m_process, &QProcess::readyReadStandardError, this,
            [this]()
            {
                m_process->readAllStandardError();
            });
    connect(m_process, &QProcess::finished, this,
            [this](int code)
            {
                m_ready = false;
                for (auto it = m_pending.begin(); it != m_pending.end(); ++it)
                {
                    it.value()({}, tr("Language server exited"));
                }
                m_pending.clear();
                emit finished(code);
            });
    m_process->start(m_command.first(), m_command.mid(1));
    if (!m_process->waitForStarted(3000))
    {
        return false;
    }

    const QJsonObject text_document {
        { "synchronization", QJsonObject { { "didSave", true }, { "willSave", false } } },
        { "completion",
          QJsonObject {
              { "completionItem",
                QJsonObject { { "snippetSupport", true },
                              { "documentationFormat", QJsonArray { "markdown", "plaintext" } },
                              { "resolveSupport",
                                QJsonObject { { "properties", QJsonArray { "documentation", "detail" } } } } } },
              { "contextSupport", true } } },
        { "hover", QJsonObject { { "contentFormat", QJsonArray { "markdown", "plaintext" } } } },
        { "signatureHelp",
          QJsonObject {
              { "signatureInformation",
                QJsonObject { { "documentationFormat", QJsonArray { "markdown", "plaintext" } },
                              { "parameterInformation", QJsonObject { { "labelOffsetSupport", true } } } } } } },
        { "definition", QJsonObject { { "linkSupport", true } } },
        { "declaration", QJsonObject { { "linkSupport", true } } },
        { "typeDefinition", QJsonObject { { "linkSupport", true } } },
        { "implementation", QJsonObject { { "linkSupport", true } } },
        { "references", QJsonObject {} },
        { "documentHighlight", QJsonObject {} },
        { "documentSymbol", QJsonObject { { "hierarchicalDocumentSymbolSupport", true } } },
        { "codeAction",
          QJsonObject {
              { "codeActionLiteralSupport",
                QJsonObject {
                    { "codeActionKind",
                      QJsonObject { { "valueSet", QJsonArray { "", "quickfix", "refactor", "refactor.extract",
                                                               "refactor.inline", "refactor.rewrite", "source",
                                                               "source.organizeImports", "source.fixAll" } } } } } },
              { "resolveSupport", QJsonObject { { "properties", QJsonArray { "edit" } } } } } },
        { "formatting", QJsonObject {} },
        { "rangeFormatting", QJsonObject {} },
        { "rename", QJsonObject { { "prepareSupport", true } } },
        { "publishDiagnostics", QJsonObject { { "relatedInformation", false } } },
        { "foldingRange", QJsonObject {} },
        { "callHierarchy", QJsonObject {} },
        { "typeHierarchy", QJsonObject {} },
    };
    const QJsonObject capabilities {
        { "textDocument", text_document },
        { "workspace", QJsonObject { { "applyEdit", true },
                                     { "workspaceEdit", QJsonObject { { "documentChanges", true } } },
                                     { "symbol", QJsonObject {} },
                                     { "configuration", true },
                                     { "workspaceFolders", true } } },
        { "window", QJsonObject { { "workDoneProgress", true }, { "showMessage", QJsonObject {} } } },
        { "general", QJsonObject { { "positionEncodings", QJsonArray { "utf-16" } } } },
    };
    const QJsonObject params {
        { "processId", static_cast<qint64>(QCoreApplication::applicationPid()) },
        { "clientInfo", QJsonObject { { "name", "TS IDE" } } },
        { "rootUri", uri(m_root) },
        { "rootPath", m_root },
        { "workspaceFolders",
          QJsonArray { QJsonObject { { "uri", uri(m_root) }, { "name", QUrl::fromLocalFile(m_root).fileName() } } } },
        { "capabilities", capabilities },
    };
    const int id = m_next_id++;
    m_pending.insert(
        id,
        [this](const QJsonValue& result, const QString& error)
        {
            if (!error.isEmpty())
            {
                emit log_message(tr("%1 failed to initialize: %2").arg(m_name, error), true);
                return;
            }
            m_capabilities = result.toObject().value("capabilities").toObject();
            m_ready = true;
            send(QJsonObject { { "jsonrpc", "2.0" }, { "method", "initialized" }, { "params", QJsonObject {} } });
            for (const QJsonObject& queued : std::as_const(m_queue))
            {
                send(queued);
            }
            m_queue.clear();
            emit ready();
        });
    send(QJsonObject { { "jsonrpc", "2.0" }, { "id", id }, { "method", "initialize" }, { "params", params } });
    return true;
}

int c_lsp_client::request(const QString& method, const QJsonValue& params, response_t callback)
{
    const int id = m_next_id++;
    m_pending.insert(id, std::move(callback));
    const QJsonObject message { { "jsonrpc", "2.0" }, { "id", id }, { "method", method }, { "params", params } };
    if (m_ready)
    {
        send(message);
    }
    else
    {
        m_queue << message;
    }
    return id;
}

void c_lsp_client::notify(const QString& method, const QJsonValue& params)
{
    const QJsonObject message { { "jsonrpc", "2.0" }, { "method", method }, { "params", params } };
    if (m_ready)
    {
        send(message);
    }
    else
    {
        m_queue << message;
    }
}

void c_lsp_client::cancel(int id)
{
    if (m_pending.remove(id) > 0)
    {
        notify(QStringLiteral("$/cancelRequest"), QJsonObject { { "id", id } });
    }
}

void c_lsp_client::send(const QJsonObject& message)
{
    if (!m_process || m_process->state() != QProcess::Running)
    {
        return;
    }
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    m_process->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
}

void c_lsp_client::read()
{
    m_buffer += m_process->readAllStandardOutput();
    for (;;)
    {
        const qsizetype header_end = m_buffer.indexOf("\r\n\r\n");
        if (header_end < 0)
        {
            return;
        }
        qsizetype length = -1;
        for (const QByteArray& line : m_buffer.left(header_end).split('\n'))
        {
            if (line.trimmed().toLower().startsWith("content-length:"))
            {
                length = line.mid(15).trimmed().toLongLong();
            }
        }
        if (length < 0)
        {
            m_buffer.remove(0, header_end + 4);
            continue;
        }
        if (m_buffer.size() < header_end + 4 + length)
        {
            return;
        }
        const QByteArray body = m_buffer.mid(header_end + 4, length);
        m_buffer.remove(0, header_end + 4 + length);
        const QJsonDocument document = QJsonDocument::fromJson(body);
        if (document.isObject())
        {
            handle(document.object());
        }
    }
}

void c_lsp_client::handle(const QJsonObject& message)
{
    const QJsonValue id = message.value("id");
    const QString method = message.value("method").toString();

    if (method.isEmpty())
    {
        const auto it = m_pending.find(id.toInt());
        if (it == m_pending.end())
        {
            return;
        }
        const response_t callback = it.value();
        m_pending.erase(it);
        if (message.contains("error"))
        {
            callback({}, message.value("error").toObject().value("message").toString());
        }
        else
        {
            callback(message.value("result"), {});
        }
        return;
    }

    const QJsonValue params = message.value("params");
    if (id.isUndefined())
    {
        if (method == QLatin1String("textDocument/publishDiagnostics"))
        {
            const QJsonObject p = params.toObject();
            emit diagnostics(path(p.value("uri").toString()), p.value("diagnostics").toArray());
        }
        else if (method == QLatin1String("window/showMessage"))
        {
            const QJsonObject p = params.toObject();
            emit log_message(QStringLiteral("%1: %2").arg(m_name, p.value("message").toString()),
                             p.value("type").toInt() == 1);
        }
        else if (method == QLatin1String("$/progress"))
        {
            const QJsonObject value = params.toObject().value("value").toObject();
            const QString kind = value.value("kind").toString();
            if (kind == QLatin1String("end"))
            {
                emit progress({});
            }
            else
            {
                const QString title = value.value("title").toString();
                const QString text = value.value("message").toString();
                emit progress(QStringLiteral("%1 %2").arg(title, text).trimmed());
            }
        }
        return;
    }

    QJsonValue result;
    if (method == QLatin1String("workspace/configuration"))
    {
        QJsonArray items;
        for (int i = 0; i < params.toObject().value("items").toArray().size(); ++i)
        {
            items.append(QJsonValue::Null);
        }
        result = items;
    }
    else if (method == QLatin1String("workspace/workspaceFolders"))
    {
        result =
            QJsonArray { QJsonObject { { "uri", uri(m_root) }, { "name", QUrl::fromLocalFile(m_root).fileName() } } };
    }
    else if (method == QLatin1String("workspace/applyEdit"))
    {
        emit apply_edit(params.toObject().value("edit").toObject());
        result = QJsonObject { { "applied", true } };
    }
    send(QJsonObject { { "jsonrpc", "2.0" }, { "id", id }, { "result", result } });
}

} // namespace ts_ide
