/**
 * @file editor/code_formatter.cpp
 * @brief Implementation of c_code_formatter.
 */
#include "ts_ide/editor/code_formatter.h"
#include "ts_ide/editor/syntax_highlighter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns whether an executable is on PATH.
 * @param program Executable name.
 * @return True if found.
 */
bool has_tool(const QString& program)
{
    return !QStandardPaths::findExecutable(program).isEmpty();
}

/**
 * @brief Searches a file in a directory and all its parents.
 * @param directory Start directory.
 * @param names     Candidate file names.
 * @return True if one of the names exists.
 */
bool find_upwards(QString directory, const QStringList& names)
{
    QDir dir(directory);
    for (int depth = 0; depth < 40; ++depth)
    {
        for (const QString& name : names)
        {
            if (dir.exists(name))
            {
                return true;
            }
        }
        if (!dir.cdUp())
        {
            break;
        }
    }
    return false;
}

} // namespace

QString c_code_formatter::fallback_clang_style()
{
    return QStringLiteral("{BasedOnStyle: LLVM, IndentWidth: 4, TabWidth: 4, UseTab: Never, ColumnLimit: 120, "
                          "BreakBeforeBraces: Allman, AccessModifierOffset: -4, NamespaceIndentation: None, "
                          "PointerAlignment: Left, AllowShortFunctionsOnASingleLine: Empty, "
                          "AllowShortIfStatementsOnASingleLine: Never, AllowShortLoopsOnASingleLine: false, "
                          "IndentCaseLabels: false, SortIncludes: Never, ReflowComments: false, "
                          "AlignTrailingComments: true, SpaceBeforeParens: ControlStatements}");
}

bool c_code_formatter::run_filter(const QString& program, const QStringList& args, const QString& input,
                                  const QString& directory, QString& output, QString& error)
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(program, args);
    if (!process.waitForStarted(3000))
    {
        error = QObject::tr("%1 could not be started").arg(program);
        return false;
    }
    process.write(input.toUtf8());
    process.closeWriteChannel();
    if (!process.waitForFinished(15000))
    {
        process.kill();
        error = QObject::tr("%1 timed out").arg(program);
        return false;
    }
    output = QString::fromUtf8(process.readAllStandardOutput());
    error = QString::fromUtf8(process.readAllStandardError()).trimmed();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

format_result_t c_code_formatter::format(const QString& file_path, const QString& text)
{
    const QFileInfo info(file_path);
    const QString directory = info.absolutePath();
    const QString suffix = info.suffix().toLower();
    const e_language language = c_syntax_highlighter::detect_language(file_path);
    format_result_t result;

    // Each candidate: program + arguments; the first installed one is used.
    struct candidate_t
    {
        QString program;
        QStringList args;
    };
    std::vector<candidate_t> candidates;

    const QString clang_style =
        find_upwards(directory, { QStringLiteral(".clang-format"), QStringLiteral("_clang-format") })
            ? QStringLiteral("--style=file")
            : QStringLiteral("--style=") + fallback_clang_style();
    const candidate_t clang = { QStringLiteral("clang-format"),
                                { clang_style, QStringLiteral("--assume-filename=") + info.absoluteFilePath() } };
    const candidate_t prettier = { QStringLiteral("prettier"),
                                   { QStringLiteral("--stdin-filepath"), info.absoluteFilePath() } };

    switch (language)
    {
    case e_language::cpp:
    case e_language::java:
    case e_language::csharp:
        candidates = { clang };
        break;
    case e_language::javascript:
        candidates = { prettier, clang };
        break;
    case e_language::json:
        candidates = { prettier, clang };
        break;
    case e_language::python:
        candidates = { { QStringLiteral("ruff"),
                         { QStringLiteral("format"), QStringLiteral("--stdin-filename"), info.fileName(),
                           QStringLiteral("-") } },
                       { QStringLiteral("black"), { QStringLiteral("-q"), QStringLiteral("-") } },
                       { QStringLiteral("autopep8"), { QStringLiteral("-") } } };
        break;
    case e_language::go:
        candidates = { { QStringLiteral("gofmt"), {} } };
        break;
    case e_language::rust:
        candidates = { { QStringLiteral("rustfmt"),
                         { QStringLiteral("--emit"), QStringLiteral("stdout"), QStringLiteral("--edition"),
                           QStringLiteral("2021") } } };
        break;
    case e_language::shell:
        candidates = { { QStringLiteral("shfmt"), { QStringLiteral("-i"), QStringLiteral("4") } } };
        break;
    case e_language::xml:
    case e_language::yaml:
    case e_language::markdown:
        if (suffix != QLatin1String("toml"))
        {
            candidates = { prettier };
        }
        break;
    default:
        if (suffix == QLatin1String("proto") || suffix == QLatin1String("m") || suffix == QLatin1String("mm"))
        {
            candidates = { clang };
        }
        else if (suffix == QLatin1String("css") || suffix == QLatin1String("scss") || suffix == QLatin1String("html") ||
                 suffix == QLatin1String("vue"))
        {
            candidates = { prettier };
        }
        break;
    }

    QStringList missing;
    for (const candidate_t& candidate : candidates)
    {
        if (!has_tool(candidate.program))
        {
            missing << candidate.program;
            continue;
        }
        QString output;
        QString error;
        if (run_filter(candidate.program, candidate.args, text, directory, output, error))
        {
            // rustfmt with --emit stdout prefixes nothing for stdin input; others return plain text.
            result.ok = true;
            result.text = output;
            result.tool = candidate.program;
            return result;
        }
        result.error = QStringLiteral("%1: %2").arg(candidate.program, error.left(500));
        return result;
    }

    // No external tool: built-in re-indenter for brace languages, otherwise leave text alone.
    result.ok = true;
    result.tool = QStringLiteral("built-in");
    const bool braces = language == e_language::cpp || language == e_language::java ||
                        language == e_language::javascript || language == e_language::csharp ||
                        language == e_language::go || language == e_language::rust || language == e_language::json;
    result.text = braces ? reindent(text) : text;
    if (!missing.isEmpty())
    {
        result.tool += QStringLiteral(" (install %1 for full formatting)").arg(missing.join(QStringLiteral(" / ")));
    }
    return result;
}

format_result_t c_code_formatter::format_file(const QString& file_path)
{
    format_result_t result;
    QFile file(file_path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        result.error = QObject::tr("Cannot read %1").arg(file_path);
        return result;
    }
    const QString original = QString::fromUtf8(file.readAll());
    file.close();
    result = format(file_path, original);
    if (!result.ok || result.text == original)
    {
        return result;
    }
    QSaveFile out(file_path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        result.ok = false;
        result.error = QObject::tr("Cannot write %1").arg(file_path);
        return result;
    }
    out.write(result.text.toUtf8());
    if (!out.commit())
    {
        result.ok = false;
        result.error = QObject::tr("Cannot write %1").arg(file_path);
    }
    return result;
}

QStringList c_code_formatter::available_tools()
{
    QStringList tools;
    for (const char* tool : { "clang-format", "prettier", "ruff", "black", "autopep8", "gofmt", "rustfmt", "shfmt" })
    {
        if (has_tool(QString::fromLatin1(tool)))
        {
            tools << QString::fromLatin1(tool);
        }
    }
    return tools;
}

QString c_code_formatter::reindent(const QString& text)
{
    QStringList lines = text.split(QLatin1Char('\n'));
    int depth = 0;
    bool in_comment = false;
    for (QString& line : lines)
    {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
        {
            line.clear();
            continue;
        }
        const bool comment_line = in_comment || trimmed.startsWith(QLatin1Char('*'));
        if ((trimmed.startsWith(QLatin1Char('}')) || trimmed.startsWith(QLatin1Char(']')) ||
             trimmed.startsWith(QLatin1Char(')'))) &&
            !comment_line)
        {
            depth = qMax(0, depth - 1);
        }
        const bool access = trimmed == QLatin1String("public:") || trimmed == QLatin1String("private:") ||
                            trimmed == QLatin1String("protected:") || trimmed.endsWith(QLatin1String("signals:")) ||
                            trimmed.endsWith(QLatin1String("slots:"));
        const bool preprocessor = trimmed.startsWith(QLatin1Char('#'));
        const int level = preprocessor ? 0 : access ? qMax(0, depth - 1) : depth;
        line = QString(level * 4, QLatin1Char(' ')) +
               (comment_line && trimmed.startsWith(QLatin1Char('*')) ? QLatin1Char(' ') + trimmed : trimmed);

        if (trimmed.contains(QLatin1String("/*")) && !trimmed.contains(QLatin1String("*/")))
        {
            in_comment = true;
        }
        else if (trimmed.contains(QLatin1String("*/")))
        {
            in_comment = false;
        }
        if (!comment_line && !trimmed.startsWith(QLatin1String("//")))
        {
            // Count brackets outside of string literals.
            bool in_string = false;
            QChar quote;
            for (int i = 0; i < trimmed.size(); ++i)
            {
                const QChar c = trimmed.at(i);
                if (in_string)
                {
                    if (c == QLatin1Char('\\'))
                    {
                        ++i;
                    }
                    else if (c == quote)
                    {
                        in_string = false;
                    }
                    continue;
                }
                if (c == QLatin1Char('"') || c == QLatin1Char('\''))
                {
                    in_string = true;
                    quote = c;
                }
                else if (c == QLatin1Char('/') && i + 1 < trimmed.size() && trimmed.at(i + 1) == QLatin1Char('/'))
                {
                    break;
                }
                else if (c == QLatin1Char('{') || c == QLatin1Char('[') || c == QLatin1Char('('))
                {
                    ++depth;
                }
                else if (c == QLatin1Char('}') || c == QLatin1Char(']') || c == QLatin1Char(')'))
                {
                    --depth;
                }
            }
            if (trimmed.startsWith(QLatin1Char('}')) || trimmed.startsWith(QLatin1Char(']')) ||
                trimmed.startsWith(QLatin1Char(')')))
            {
                ++depth;
            }
            depth = qMax(0, depth);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace ts_ide
