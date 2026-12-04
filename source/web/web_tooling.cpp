#include "web/web_tooling.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

namespace ts_ide
{

namespace
{
/**
 * @brief Quotes a value for the shell with single quotes.
 * @param value Value.
 * @return Quoted value.
 */
QString shell_quote(const QString& value)
{
    QString quoted = value;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

/**
 * @brief Finds the script name of a line inside the "scripts" object of package.json.
 * @param document Document.
 * @param block_number Line number.
 * @return Script name, or an empty string.
 */
QString npm_script_at(const QTextDocument* document, int block_number)
{
    static const QRegularExpression key(QStringLiteral(R"re(^\s*"((?:[^"\\]|\\.)*)"\s*:)re"));
    const QRegularExpressionMatch line_match = key.match(document->findBlockByNumber(block_number).text());
    if (!line_match.hasMatch())
    {
        return {};
    }
    // Walks the document up to the line, tracking the JSON nesting and whether the "scripts" object is open.
    int depth = 0;
    int scripts_depth = -1;
    QString pending_key;
    for (QTextBlock block = document->begin(); block.isValid() && block.blockNumber() <= block_number;
         block = block.next())
    {
        const QString text = block.text();
        if (block.blockNumber() == block_number)
        {
            return scripts_depth >= 0 && depth == scripts_depth + 1 ? line_match.captured(1) : QString();
        }
        bool in_string = false;
        QString current;
        for (int i = 0; i < text.size(); ++i)
        {
            const QChar ch = text.at(i);
            if (in_string)
            {
                if (ch == QLatin1Char('\\'))
                {
                    current += ch;
                    if (i + 1 < text.size())
                    {
                        current += text.at(++i);
                    }
                }
                else if (ch == QLatin1Char('"'))
                {
                    in_string = false;
                    pending_key = current;
                }
                else
                {
                    current += ch;
                }
                continue;
            }
            if (ch == QLatin1Char('"'))
            {
                in_string = true;
                current.clear();
            }
            else if (ch == QLatin1Char('{') || ch == QLatin1Char('['))
            {
                if (ch == QLatin1Char('{') && depth == 1 && pending_key == QLatin1String("scripts"))
                {
                    scripts_depth = depth;
                }
                ++depth;
                pending_key.clear();
            }
            else if (ch == QLatin1Char('}') || ch == QLatin1Char(']'))
            {
                --depth;
                if (depth == scripts_depth)
                {
                    scripts_depth = -1;
                }
            }
            else if (ch == QLatin1Char(','))
            {
                pending_key.clear();
            }
        }
    }
    return {};
}
} // namespace

bool web_tooling::is_test_file(const QString& path)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\.(test|spec)\.(c|m)?(j|t)sx?$)"));
    const QString normalized = QDir::fromNativeSeparators(path);
    if (pattern.match(normalized).hasMatch())
    {
        return true;
    }
    static const QRegularExpression script(QStringLiteral(R"(\.(c|m)?(j|t)sx?$)"));
    return normalized.contains(QLatin1String("/__tests__/")) && script.match(normalized).hasMatch();
}

web_marker_t web_tooling::marker_at(const QString& path, const QTextDocument* document, int block_number)
{
    web_marker_t marker;
    if (!document)
    {
        return marker;
    }
    if (QFileInfo(path).fileName() == QLatin1String("package.json"))
    {
        marker.name = npm_script_at(document, block_number);
        if (!marker.name.isEmpty())
        {
            marker.kind = e_web_marker::npm_script;
        }
        return marker;
    }
    if (!is_test_file(path))
    {
        return marker;
    }
    static const QRegularExpression call(QStringLiteral(
        R"re(^\s*(describe|suite|it|test)(?:\.(?:only|skip|todo|concurrent|sequential|fails))*\s*\(\s*(['"`])((?:(?!\2)[^\\]|\\.)*)\2)re"));
    const QRegularExpressionMatch match = call.match(document->findBlockByNumber(block_number).text());
    if (match.hasMatch())
    {
        const QString fn = match.captured(1);
        marker.kind = fn == QLatin1String("describe") || fn == QLatin1String("suite") ? e_web_marker::test_suite
                                                                                      : e_web_marker::test_case;
        marker.name = match.captured(3);
    }
    return marker;
}

QString web_tooling::package_directory(const QString& path)
{
    QFileInfo info(path);
    QDir dir = info.isDir() ? QDir(info.absoluteFilePath()) : info.absoluteDir();
    while (true)
    {
        if (dir.exists(QStringLiteral("package.json")))
        {
            return dir.absolutePath();
        }
        if (!dir.cdUp())
        {
            return {};
        }
    }
}

QString web_tooling::package_manager(const QString& directory)
{
    // Lock files may sit in a workspace root above the package.
    QDir dir(directory);
    do
    {
        if (dir.exists(QStringLiteral("pnpm-lock.yaml")))
        {
            return QStringLiteral("pnpm");
        }
        if (dir.exists(QStringLiteral("yarn.lock")))
        {
            return QStringLiteral("yarn");
        }
        if (dir.exists(QStringLiteral("bun.lockb")) || dir.exists(QStringLiteral("bun.lock")))
        {
            return QStringLiteral("bun");
        }
        if (dir.exists(QStringLiteral("package-lock.json")))
        {
            return QStringLiteral("npm");
        }
    } while (dir.cdUp());
    return QStringLiteral("npm");
}

QString web_tooling::test_runner(const QString& directory)
{
    QFile file(QDir(directory).filePath(QStringLiteral("package.json")));
    if (file.open(QIODevice::ReadOnly))
    {
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        for (const char* section : { "devDependencies", "dependencies" })
        {
            const QJsonObject deps = root.value(QLatin1String(section)).toObject();
            if (deps.contains(QStringLiteral("vitest")))
            {
                return QStringLiteral("vitest");
            }
            if (deps.contains(QStringLiteral("jest")))
            {
                return QStringLiteral("jest");
            }
        }
        if (root.contains(QStringLiteral("jest")))
        {
            return QStringLiteral("jest");
        }
    }
    const QStringList entries = QDir(directory).entryList(QDir::Files);
    for (const QString& entry : entries)
    {
        if (entry.startsWith(QLatin1String("vitest.config.")))
        {
            return QStringLiteral("vitest");
        }
        if (entry.startsWith(QLatin1String("jest.config.")))
        {
            return QStringLiteral("jest");
        }
    }
    return {};
}

QString web_tooling::test_arguments(const QString& runner, const QString& file, const QString& test_name)
{
    QString args = runner == QLatin1String("vitest") ? QStringLiteral("vitest run --reporter=verbose ")
                                                     : QStringLiteral("jest --verbose ");
    args += shell_quote(file);
    if (!test_name.isEmpty())
    {
        // Both runners treat -t as a regular expression over the full test name.
        static const QRegularExpression special(QStringLiteral(R"(([.*+?^${}()|[\]\\]))"));
        QString pattern = test_name;
        pattern.replace(special, QStringLiteral("\\\\1"));
        args += QStringLiteral(" -t ") + shell_quote(pattern);
    }
    return args;
}

run_configuration_t web_tooling::configuration_for(const QString& path, const web_marker_t& marker, const QString& root)
{
    const QString directory = package_directory(path);
    if (directory.isEmpty() || marker.kind == e_web_marker::none)
    {
        return {};
    }
    const QString base = root.isEmpty() ? directory : root;
    QString program = QDir(base).relativeFilePath(directory);
    if (program == QLatin1String("."))
    {
        program.clear();
    }
    run_configuration_t c;
    if (marker.kind == e_web_marker::npm_script)
    {
        // The reference names npm script configurations after the script.
        c = run_configuration_t::create(e_config_type::npm, marker.name);
        c.extra = marker.name;
    }
    else
    {
        const QString runner = test_runner(directory);
        if (runner.isEmpty())
        {
            return {};
        }
        const QString file = QDir(directory).relativeFilePath(QFileInfo(path).absoluteFilePath());
        c = run_configuration_t::create(e_config_type::npm,
                                        marker.kind == e_web_marker::test_case || !marker.name.isEmpty()
                                            ? marker.name
                                            : QFileInfo(path).fileName());
        c.mode = QStringLiteral("exec");
        c.arguments = test_arguments(runner, file, marker.name);
        // An installed runner is started directly with Node.js, like the reference does, so that no package
        // manager lookup (which may contact the registry) is involved.
        const QString local = QDir(directory).filePath(QStringLiteral("node_modules/.bin/") + runner);
        if (QFileInfo::exists(local))
        {
            const QString name = c.name;
            c = run_configuration_t::create(e_config_type::node, name);
            c.program = QFileInfo(local).canonicalFilePath();
            c.arguments = test_arguments(runner, file, marker.name).section(QLatin1Char(' '), 1);
            c.working_directory = directory;
            c.temporary = true;
            return c;
        }
    }
    c.program = program;
    c.interpreter = package_manager(directory);
    c.temporary = true;
    return c;
}
} // namespace ts_ide
