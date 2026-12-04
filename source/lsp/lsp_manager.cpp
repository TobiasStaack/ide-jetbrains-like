/**
 * @file lsp/lsp_manager.cpp
 * @brief Implementation of c_lsp_manager.
 */
#include "lsp/lsp_manager.h"
#include "core/user_prefs.h"
#include "dialogs/cpp_settings_pages.h"
#include "lsp/lsp_client.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace ts_ide
{

c_lsp_manager::c_lsp_manager(QObject* parent) : QObject(parent)
{
    m_change_timer = new QTimer(this);
    m_change_timer->setSingleShot(true);
    m_change_timer->setInterval(250);
    connect(m_change_timer, &QTimer::timeout, this,
            [this]()
            {
                const QSet<c_code_editor*> dirty = m_dirty;
                for (c_code_editor* editor : dirty)
                {
                    send_change(editor);
                }
            });
}

c_lsp_manager::~c_lsp_manager()
{
    qDeleteAll(m_clients);
}

const std::vector<lsp_server_t>& c_lsp_manager::servers()
{
    static const std::vector<lsp_server_t> list = {
        { "clangd",
          "clangd (C/C++)",
          { { "clangd", "--background-index", "--clang-tidy", "--header-insertion=never",
              "--completion-style=detailed" } },
          { "c", "h", "cpp", "cc", "cxx", "c++", "hpp", "hh", "hxx", "h++", "ipp", "inl", "m", "mm", "cu" },
          "pacman -S clang" },
        { "python",
          "Pyright (Python)",
          { { "basedpyright-langserver", "--stdio" }, { "pyright-langserver", "--stdio" }, { "pylsp" } },
          { "py", "pyi" },
          "npm i -g pyright" },
        { "typescript",
          "TypeScript Language Server (JS/TS)",
          { { "typescript-language-server", "--stdio" } },
          { "js", "mjs", "cjs", "jsx", "ts", "mts", "cts", "tsx" },
          "npm i -g typescript typescript-language-server" },
        { "gopls", "gopls (Go)", { { "gopls" } }, { "go" }, "go install golang.org/x/tools/gopls@latest" },
        { "rust", "rust-analyzer (Rust)", { { "rust-analyzer" } }, { "rs" }, "rustup component add rust-analyzer" },
        { "java",
          "Eclipse JDT LS (Java)",
          { { "jdtls" } },
          { "java" },
          "pacman -S jdtls (AUR) or download from eclipse.org" },
        { "kotlin",
          "Kotlin Language Server",
          { { "kotlin-lsp", "--stdio" }, { "kotlin-language-server" } },
          { "kt", "kts" },
          "AUR: kotlin-language-server" },
        { "csharp",
          "csharp-ls (C#)",
          { { "csharp-ls" }, { "OmniSharp", "-lsp" } },
          { "cs" },
          "dotnet tool install -g csharp-ls" },
        { "bash",
          "bash-language-server",
          { { "bash-language-server", "start" } },
          { "sh", "bash", "zsh" },
          "npm i -g bash-language-server" },
        { "lua", "lua-language-server", { { "lua-language-server" } }, { "lua" }, "pacman -S lua-language-server" },
        { "json",
          "JSON Language Server",
          { { "vscode-json-language-server", "--stdio" } },
          { "json", "jsonc" },
          "npm i -g vscode-langservers-extracted" },
        { "html",
          "HTML Language Server",
          { { "vscode-html-language-server", "--stdio" } },
          { "html", "htm" },
          "npm i -g vscode-langservers-extracted" },
        { "css",
          "CSS Language Server",
          { { "vscode-css-language-server", "--stdio" } },
          { "css", "scss", "less" },
          "npm i -g vscode-langservers-extracted" },
        { "yaml",
          "YAML Language Server",
          { { "yaml-language-server", "--stdio" } },
          { "yaml", "yml" },
          "npm i -g yaml-language-server" },
        { "cmake",
          "CMake Language Server",
          { { "cmake-language-server" } },
          { "cmake" },
          "pip install cmake-language-server" },
        { "markdown", "Marksman (Markdown)", { { "marksman", "server" } }, { "md", "markdown" }, "pacman -S marksman" },
        { "zig", "ZLS (Zig)", { { "zls" } }, { "zig" }, "pacman -S zls" },
        { "php", "Intelephense (PHP)", { { "intelephense", "--stdio" } }, { "php" }, "npm i -g intelephense" },
        { "ruby", "Ruby LSP", { { "ruby-lsp" } }, { "rb" }, "gem install ruby-lsp" },
    };
    return list;
}

QStringList c_lsp_manager::resolve_command(const lsp_server_t& server)
{
    // Settings > Plugins: a disabled language server plugin is never started.
    if (!plugins::enabled(server.key))
    {
        return {};
    }
    const QString custom = QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"))
                               .value(QStringLiteral("lsp/") + server.key)
                               .toString()
                               .trimmed();
    if (!custom.isEmpty())
    {
        return QProcess::splitCommand(custom);
    }
    // Servers downloaded by the IDE live in <data dir>/ts-ide/lsp/<key>/bin (the reference "Download" flow).
    const QString downloaded = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                               QStringLiteral("/ts-ide/lsp/") + server.key + QStringLiteral("/bin/");
    for (const QStringList& candidate : server.commands)
    {
        if (QFileInfo(downloaded + candidate.first()).isExecutable())
        {
            QStringList command = candidate;
            command[0] = downloaded + candidate.first();
            return command;
        }
    }
    for (const QStringList& candidate : server.commands)
    {
        if (!QStandardPaths::findExecutable(candidate.first()).isEmpty())
        {
            QStringList command = candidate;
            // Settings > C/C++ > Clangd > "Use clang-tidy via clangd".
            if (server.key == QLatin1String("clangd") && !QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"))
                                                              .value(QStringLiteral("cpp/clangd_tidy"), true)
                                                              .toBool())
            {
                command.removeAll(QStringLiteral("--clang-tidy"));
            }
            return command;
        }
    }
    return {};
}

const lsp_server_t* c_lsp_manager::server_for(const QString& path)
{
    QString suffix = QFileInfo(path).suffix().toLower();
    if (QFileInfo(path).fileName() == QLatin1String("CMakeLists.txt"))
    {
        suffix = QStringLiteral("cmake");
    }
    for (const lsp_server_t& server : servers())
    {
        if (server.extensions.contains(suffix))
        {
            return &server;
        }
    }
    return nullptr;
}

QString c_lsp_manager::language_id(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QHash<QString, QString> ids = {
        { "c", "c" },
        { "h", "cpp" },
        { "m", "objective-c" },
        { "mm", "objective-cpp" },
        { "py", "python" },
        { "pyi", "python" },
        { "js", "javascript" },
        { "mjs", "javascript" },
        { "cjs", "javascript" },
        { "jsx", "javascriptreact" },
        { "ts", "typescript" },
        { "mts", "typescript" },
        { "cts", "typescript" },
        { "tsx", "typescriptreact" },
        { "go", "go" },
        { "rs", "rust" },
        { "java", "java" },
        { "kt", "kotlin" },
        { "kts", "kotlin" },
        { "cs", "csharp" },
        { "sh", "shellscript" },
        { "bash", "shellscript" },
        { "zsh", "shellscript" },
        { "lua", "lua" },
        { "json", "json" },
        { "jsonc", "jsonc" },
        { "html", "html" },
        { "htm", "html" },
        { "css", "css" },
        { "scss", "scss" },
        { "less", "less" },
        { "yaml", "yaml" },
        { "yml", "yaml" },
        { "cmake", "cmake" },
        { "md", "markdown" },
        { "zig", "zig" },
        { "php", "php" },
        { "rb", "ruby" },
    };
    if (QFileInfo(path).fileName() == QLatin1String("CMakeLists.txt"))
    {
        return QStringLiteral("cmake");
    }
    return ids.value(suffix, QStringLiteral("cpp"));
}

void c_lsp_manager::set_root(const QString& root)
{
    if (root == m_root)
    {
        return;
    }
    qDeleteAll(m_clients);
    m_clients.clear();
    m_reported_missing.clear();
    m_versions.clear();
    m_diagnostics.clear();
    m_dirty.clear();
    m_root = root;
}

c_lsp_client* c_lsp_manager::client_for(const QString& path)
{
    const lsp_server_t* server = server_for(path);
    if (!server)
    {
        return nullptr;
    }
    if (c_lsp_client* existing = m_clients.value(server->key))
    {
        return existing;
    }
    const QStringList command = resolve_command(*server);
    if (command.isEmpty())
    {
        if (!m_reported_missing.contains(server->key))
        {
            m_reported_missing.insert(server->key);
            emit server_missing(server->display_name, server->install_hint);
        }
        return nullptr;
    }
    const QString root = m_root.isEmpty() ? QFileInfo(path).absolutePath() : m_root;
    auto* client = new c_lsp_client(server->display_name, command, root);
    if (server->key == QLatin1String("clangd"))
    {
        // Settings > Languages & Frameworks > C/C++ > Clangd (diagnostic flags / show diagnostics).
        client->set_environment(c_cpp_settings_pages::clangd_environment());
    }
    connect(client, &c_lsp_client::diagnostics, this,
            [this](const QString& file, const QJsonArray& list)
            {
                std::vector<diagnostic_t> result;
                for (const QJsonValue& value : list)
                {
                    const QJsonObject d = value.toObject();
                    const QJsonObject range = d.value("range").toObject();
                    diagnostic_t item;
                    item.line = range.value("start").toObject().value("line").toInt();
                    item.column = range.value("start").toObject().value("character").toInt();
                    item.end_line = range.value("end").toObject().value("line").toInt();
                    item.end_column = range.value("end").toObject().value("character").toInt();
                    item.severity = d.value("severity").toInt(1);
                    item.message = d.value("message").toString();
                    item.source = d.value("source").toString();
                    result.push_back(item);
                }
                m_diagnostics.insert(file, result);
                emit diagnostics_changed(file);
            });
    connect(client, &c_lsp_client::log_message, this, &c_lsp_manager::log_message);
    connect(client, &c_lsp_client::progress, this, &c_lsp_manager::progress);
    connect(client, &c_lsp_client::apply_edit, this, &c_lsp_manager::apply_edit);
    const QString key = server->key;
    connect(client, &c_lsp_client::finished, this,
            [this, key, client](int code)
            {
                if (m_clients.value(key) == client)
                {
                    m_clients.remove(key);
                    client->deleteLater();
                    emit log_message(tr("Language server %1 stopped (exit code %2)").arg(client->name()).arg(code),
                                     code != 0);
                }
            });
    if (!client->start())
    {
        emit log_message(tr("Could not start %1 (%2)").arg(server->display_name, command.join(QLatin1Char(' '))), true);
        delete client;
        return nullptr;
    }
    m_clients.insert(server->key, client);
    return client;
}

void c_lsp_manager::attach(c_code_editor* editor)
{
    const QString path = editor->file_path();
    c_lsp_client* client = path.isEmpty() ? nullptr : client_for(path);
    if (!client)
    {
        return;
    }
    m_versions.insert(path, 1);
    client->notify(QStringLiteral("textDocument/didOpen"),
                   QJsonObject { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(path) },
                                                                 { "languageId", language_id(path) },
                                                                 { "version", 1 },
                                                                 { "text", editor->toPlainText() } } } });
    connect(editor->document(), &QTextDocument::contentsChanged, this,
            [this, editor]()
            {
                m_dirty.insert(editor);
                m_change_timer->start();
            });
    connect(editor, &QObject::destroyed, this,
            [this, editor, path]()
            {
                m_dirty.remove(editor);
                m_versions.remove(path);
                if (c_lsp_client* c = m_clients.value(server_for(path) ? server_for(path)->key : QString()))
                {
                    c->notify(QStringLiteral("textDocument/didClose"),
                              QJsonObject { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(path) } } } });
                }
            });
    if (const auto it = m_diagnostics.constFind(path); it != m_diagnostics.constEnd())
    {
        editor->set_diagnostics(*it);
    }
}

void c_lsp_manager::send_change(c_code_editor* editor)
{
    m_dirty.remove(editor);
    const QString path = editor->file_path();
    if (!m_versions.contains(path))
    {
        return;
    }
    c_lsp_client* client = client_for(path);
    if (!client)
    {
        return;
    }
    const int version = m_versions.value(path) + 1;
    m_versions.insert(path, version);
    // Full-document sync: simple and robust for files of IDE size.
    client->notify(
        QStringLiteral("textDocument/didChange"),
        QJsonObject { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(path) }, { "version", version } } },
                      { "contentChanges", QJsonArray { QJsonObject { { "text", editor->toPlainText() } } } } });
}

void c_lsp_manager::flush(c_code_editor* editor)
{
    if (m_dirty.contains(editor))
    {
        send_change(editor);
    }
}

void c_lsp_manager::saved(const QString& path)
{
    if (!m_versions.contains(path))
    {
        return;
    }
    if (c_lsp_client* client = client_for(path))
    {
        client->notify(QStringLiteral("textDocument/didSave"),
                       QJsonObject { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(path) } } } });
    }
}

std::vector<diagnostic_t> c_lsp_manager::diagnostics(const QString& path) const
{
    return m_diagnostics.value(path);
}

QStringList c_lsp_manager::files_with_diagnostics() const
{
    QStringList files;
    for (auto it = m_diagnostics.constBegin(); it != m_diagnostics.constEnd(); ++it)
    {
        if (!it.value().empty())
        {
            files << it.key();
        }
    }
    return files;
}

} // namespace ts_ide
