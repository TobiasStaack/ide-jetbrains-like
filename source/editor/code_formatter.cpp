/**
 * @file editor/code_formatter.cpp
 * @brief Implementation of c_code_formatter.
 */
#include "editor/code_formatter.h"
#include "editor/syntax_highlighter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>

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
    return format(file_path, text, format_request_t());
}

QString c_code_formatter::clang_style_argument(const QString& file_path, bool do_not_keep_breaks)
{
    const QString directory = QFileInfo(file_path).absolutePath();
    if (!find_upwards(directory, { QStringLiteral(".clang-format"), QStringLiteral("_clang-format") }))
    {
        // The fallback style has a column limit, so it never keeps line breaks.
        return QStringLiteral("--style=") + fallback_clang_style();
    }
    if (do_not_keep_breaks && keeps_line_breaks(file_path))
    {
        // A column limit of 0 makes clang-format keep the input's line breaks; the reference's right margin
        // (120) lets it recompute them. The rest of the style is inherited from the .clang-format file.
        return QStringLiteral("--style={BasedOnStyle: InheritParentConfig, ColumnLimit: 120}");
    }
    return QStringLiteral("--style=file");
}

bool c_code_formatter::keeps_line_breaks(const QString& file_path)
{
    const e_language language = c_syntax_highlighter::detect_language(file_path);
    const QString suffix = QFileInfo(file_path).suffix().toLower();
    const bool clang_language = language == e_language::cpp || language == e_language::java ||
                                language == e_language::csharp || suffix == QLatin1String("proto");
    const QString directory = QFileInfo(file_path).absolutePath();
    if (!clang_language || !has_tool(QStringLiteral("clang-format")) ||
        !find_upwards(directory, { QStringLiteral(".clang-format"), QStringLiteral("_clang-format") }))
    {
        return false;
    }
    QString output;
    QString error;
    if (!run_filter(QStringLiteral("clang-format"),
                    { QStringLiteral("--dump-config"), QStringLiteral("--style=file"),
                      QStringLiteral("--assume-filename=") + QFileInfo(file_path).absoluteFilePath() },
                    QString(), directory, output, error))
    {
        return false;
    }
    static const QRegularExpression column_limit(QStringLiteral("^ColumnLimit:\\s*(\\d+)"),
                                                 QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = column_limit.match(output);
    return match.hasMatch() && match.captured(1).toInt() == 0;
}

bool c_code_formatter::can_optimize_imports(const QString& file_path)
{
    const e_language language = c_syntax_highlighter::detect_language(file_path);
    const QString suffix = QFileInfo(file_path).suffix().toLower();
    if (language == e_language::python)
    {
        return has_tool(QStringLiteral("ruff"));
    }
    const bool clang_language = language == e_language::cpp || language == e_language::java ||
                                language == e_language::javascript || language == e_language::csharp ||
                                suffix == QLatin1String("proto");
    return clang_language && has_tool(QStringLiteral("clang-format"));
}

bool c_code_formatter::can_cleanup(const QString& file_path)
{
    const e_language language = c_syntax_highlighter::detect_language(file_path);
    if (language == e_language::python)
    {
        return has_tool(QStringLiteral("ruff"));
    }
    return language == e_language::cpp && has_tool(QStringLiteral("clang-tidy"));
}

bool c_code_formatter::can_rearrange(const QString& file_path)
{
    Q_UNUSED(file_path);
    return false;
}

format_result_t c_code_formatter::format(const QString& file_path, const QString& input,
                                         const format_request_t& request)
{
    const QFileInfo info(file_path);
    const QString directory = info.absolutePath();
    const QString suffix = info.suffix().toLower();
    const e_language language = c_syntax_highlighter::detect_language(file_path);
    format_result_t result;

    // Code cleanup runs first; the ranges then follow its edits.
    QString text = input;
    std::vector<line_range_t> lines = request.lines;
    QStringList tools_used;
    if (request.code_cleanup && can_cleanup(file_path))
    {
        format_result_t cleaned;
        cleanup(file_path, text, lines, cleaned);
        if (!cleaned.ok)
        {
            return cleaned;
        }
        if (!lines.empty() && cleaned.text != text)
        {
            const std::vector<diff_hunk_t> hunks = diff_lines(text, cleaned.text);
            const auto map_line = [&hunks](int line, bool last)
            {
                int shift = 0;
                for (const diff_hunk_t& hunk : hunks)
                {
                    if (line < hunk.old_first)
                    {
                        break;
                    }
                    if (line < hunk.old_first + hunk.old_count)
                    {
                        return last ? hunk.new_first + qMax(0, hunk.new_count - 1) : hunk.new_first;
                    }
                    shift += hunk.new_count - hunk.old_count;
                }
                return line + shift;
            };
            for (line_range_t& range : lines)
            {
                range.first = map_line(range.first, false);
                range.last = qMax(range.first, map_line(range.last, true));
            }
        }
        text = cleaned.text;
        tools_used << cleaned.tool;
    }
    const auto finish = [&](format_result_t& r)
    {
        if (!tools_used.isEmpty())
        {
            r.tool = (QStringList(r.tool) + tools_used).join(QStringLiteral(", "));
        }
        return r;
    };

    // Each candidate: program + arguments; the first installed one is used. native_ranges tells whether the
    // arguments already restrict the formatter to the requested lines.
    struct candidate_t
    {
        QString program;
        QStringList args;
        bool native_ranges = false;
    };
    std::vector<candidate_t> candidates;

    const QStringList all_lines = text.split(QLatin1Char('\n'));
    int range_min = 0;
    int range_max = 0;
    if (!lines.empty())
    {
        range_min = lines.front().first;
        range_max = lines.front().last;
        for (const line_range_t& range : lines)
        {
            range_min = qMin(range_min, range.first);
            range_max = qMax(range_max, range.last);
        }
    }

    candidate_t clang = { QStringLiteral("clang-format"),
                          { clang_style_argument(file_path, request.do_not_keep_line_breaks),
                            QStringLiteral("--assume-filename=") + info.absoluteFilePath() },
                          true };
    if (request.optimize_imports)
    {
        clang.args << QStringLiteral("--sort-includes");
    }
    for (const line_range_t& range : lines)
    {
        clang.args << QStringLiteral("--lines=%1:%2").arg(range.first + 1).arg(range.last + 1);
    }
    candidate_t prettier = { QStringLiteral("prettier"),
                             { QStringLiteral("--stdin-filepath"), info.absoluteFilePath() },
                             true };
    if (!lines.empty())
    {
        // Prettier takes one character range: the start of the first line to the end of the last one.
        int start = 0;
        for (int i = 0; i < range_min && i < all_lines.size(); ++i)
        {
            start += static_cast<int>(all_lines.at(i).size()) + 1;
        }
        int end = start;
        for (int i = range_min; i <= range_max && i < all_lines.size(); ++i)
        {
            end += static_cast<int>(all_lines.at(i).size()) + 1;
        }
        prettier.args << QStringLiteral("--range-start") << QString::number(start) << QStringLiteral("--range-end")
                      << QString::number(end);
    }

    candidate_t ruff = { QStringLiteral("ruff"),
                         { QStringLiteral("format"), QStringLiteral("--stdin-filename"), info.fileName() },
                         true };
    if (!lines.empty())
    {
        ruff.args << QStringLiteral("--range=%1-%2").arg(range_min + 1).arg(range_max + 1);
    }
    ruff.args << QStringLiteral("-");
    candidate_t black = { QStringLiteral("black"), { QStringLiteral("-q") }, true };
    for (const line_range_t& range : lines)
    {
        black.args << QStringLiteral("--line-ranges=%1-%2").arg(range.first + 1).arg(range.last + 1);
    }
    black.args << QStringLiteral("-");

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
        candidates = { ruff, black, { QStringLiteral("autopep8"), { QStringLiteral("-") } } };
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

    // Keeps only the hunks of a whole-text result that touch the requested lines.
    const auto restrict_to_lines = [&](const QString& formatted)
    {
        if (lines.empty())
        {
            return formatted;
        }
        const QStringList new_lines = formatted.split(QLatin1Char('\n'));
        QStringList merged;
        int old_line = 0;
        for (const diff_hunk_t& hunk : diff_lines(text, formatted))
        {
            while (old_line < hunk.old_first)
            {
                merged << all_lines.at(old_line++);
            }
            const int old_last = hunk.old_first + qMax(0, hunk.old_count - 1);
            bool touches = false;
            for (const line_range_t& range : lines)
            {
                touches = touches || (hunk.old_first <= range.last && old_last >= range.first);
            }
            for (int i = 0; i < (touches ? hunk.new_count : hunk.old_count); ++i)
            {
                merged << (touches ? new_lines.at(hunk.new_first + i) : all_lines.at(hunk.old_first + i));
            }
            old_line = hunk.old_first + hunk.old_count;
        }
        while (old_line < all_lines.size())
        {
            merged << all_lines.at(old_line++);
        }
        return merged.join(QLatin1Char('\n'));
    };

    QStringList missing;
    for (candidate_t& candidate : candidates)
    {
        if (!has_tool(candidate.program))
        {
            missing << candidate.program;
            continue;
        }
        QString source = text;
        QString error;
        if (request.optimize_imports && candidate.program == QLatin1String("ruff"))
        {
            // Python "Optimize imports": isort rules and unused imports, as ruff's fixes.
            QString sorted;
            if (run_filter(QStringLiteral("ruff"),
                           { QStringLiteral("check"), QStringLiteral("--select"), QStringLiteral("I,F401"),
                             QStringLiteral("--fix"), QStringLiteral("--exit-zero"), QStringLiteral("--quiet"),
                             QStringLiteral("--stdin-filename"), info.fileName(), QStringLiteral("-") },
                           source, directory, sorted, error))
            {
                source = sorted;
            }
        }
        QString output;
        if (run_filter(candidate.program, candidate.args, source, directory, output, error))
        {
            result.ok = true;
            result.text = candidate.native_ranges ? output : restrict_to_lines(output);
            result.tool = candidate.program;
            return finish(result);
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
    result.text = braces ? restrict_to_lines(reindent(text)) : text;
    if (!missing.isEmpty())
    {
        result.tool += QStringLiteral(" (install %1 for full formatting)").arg(missing.join(QStringLiteral(" / ")));
    }
    return finish(result);
}

void c_code_formatter::cleanup(const QString& file_path, const QString& text, const std::vector<line_range_t>& lines,
                               format_result_t& result)
{
    const QFileInfo info(file_path);
    const QString directory = info.absolutePath();
    QString output;
    QString error;
    if (c_syntax_highlighter::detect_language(file_path) == e_language::python)
    {
        // ruff's safe fixes are the Python counterpart of the reference's cleanup inspections.
        result.ok = run_filter(QStringLiteral("ruff"),
                               { QStringLiteral("check"), QStringLiteral("--fix"), QStringLiteral("--exit-zero"),
                                 QStringLiteral("--quiet"), QStringLiteral("--stdin-filename"), info.fileName(),
                                 QStringLiteral("-") },
                               text, directory, output, error);
        result.text = result.ok ? output : QString();
        result.tool = QStringLiteral("ruff check");
        result.error = result.ok ? QString() : QStringLiteral("ruff: ") + error.left(500);
        return;
    }

    // clang-tidy reads files only: fix a temporary copy with the compile flags of the real file.
    result.tool = QStringLiteral("clang-tidy");
    QTemporaryDir temp;
    if (!temp.isValid())
    {
        result.error = QObject::tr("clang-tidy: cannot create a temporary directory");
        return;
    }
    const QString copy = temp.filePath(info.fileName());
    {
        QFile out(copy);
        if (!out.open(QIODevice::WriteOnly))
        {
            result.error = QObject::tr("clang-tidy: cannot write %1").arg(copy);
            return;
        }
        out.write(text.toUtf8());
    }

    // Compile flags: the compilation database entry of the file, else of a source with the same base name or
    // in the same directory (headers), else plain C++17.
    QStringList flags;
    QDir dir(directory);
    for (int depth = 0; depth < 40 && flags.isEmpty(); ++depth)
    {
        QStringList databases = { dir.filePath(QStringLiteral("compile_commands.json")) };
        for (const QString& build : dir.entryList({ QStringLiteral("build*"), QStringLiteral("cmake-build-*") },
                                                  QDir::Dirs | QDir::NoDotAndDotDot))
        {
            databases << dir.filePath(build + QStringLiteral("/compile_commands.json"));
        }
        for (const QString& database : databases)
        {
            QFile file(database);
            if (!flags.isEmpty() || !file.open(QIODevice::ReadOnly))
            {
                continue;
            }
            const QJsonArray entries = QJsonDocument::fromJson(file.readAll()).array();
            QJsonObject best;
            int best_score = 0;
            for (const QJsonValue& value : entries)
            {
                const QJsonObject entry = value.toObject();
                const QFileInfo source(QDir(entry.value(QStringLiteral("directory")).toString())
                                           .absoluteFilePath(entry.value(QStringLiteral("file")).toString()));
                const int score = source.absoluteFilePath() == info.absoluteFilePath()           ? 4
                                  : source.completeBaseName() == info.completeBaseName()         ? 3
                                  : source.absolutePath() == info.absolutePath()                 ? 2
                                                                                                 : 1;
                if (score > best_score)
                {
                    best = entry;
                    best_score = score;
                }
            }
            if (best_score == 0)
            {
                continue;
            }
            QStringList arguments;
            for (const QJsonValue& argument : best.value(QStringLiteral("arguments")).toArray())
            {
                arguments << argument.toString();
            }
            if (arguments.isEmpty())
            {
                arguments = QProcess::splitCommand(best.value(QStringLiteral("command")).toString());
            }
            const QString source = best.value(QStringLiteral("file")).toString();
            for (int i = 1; i < arguments.size(); ++i)
            {
                const QString& argument = arguments.at(i);
                if (argument == QLatin1String("-o") || argument == QLatin1String("-MF") ||
                    argument == QLatin1String("-MT") || argument == QLatin1String("-MQ"))
                {
                    ++i;
                }
                else if (argument != QLatin1String("-c") && argument != source &&
                         !(QFileInfo(argument).isAbsolute() && QFileInfo(argument) == QFileInfo(source)) &&
                         !argument.startsWith(QLatin1String("-M")) && argument != QLatin1String("--"))
                {
                    // Relative include paths are relative to the entry's directory.
                    if (argument.startsWith(QLatin1String("-I")) && argument.size() > 2 &&
                        QDir::isRelativePath(argument.mid(2)))
                    {
                        flags << QStringLiteral("-I") +
                                     QDir(best.value(QStringLiteral("directory")).toString())
                                         .absoluteFilePath(argument.mid(2));
                    }
                    else
                    {
                        flags << argument;
                    }
                }
            }
            flags.removeAll(source);
        }
        if (!dir.cdUp())
        {
            break;
        }
    }
    if (flags.isEmpty())
    {
        flags << QStringLiteral("-std=c++17");
    }
    // Quoted includes of the real file resolve next to it, not next to the temporary copy.
    flags << QStringLiteral("-iquote") << directory;
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("h") || suffix == QLatin1String("hpp") || suffix == QLatin1String("hh") ||
        suffix == QLatin1String("hxx"))
    {
        flags << QStringLiteral("-x") << QStringLiteral("c++-header");
    }

    QStringList args = { QStringLiteral("--fix"), QStringLiteral("--quiet") };
    QString config;
    for (QDir up(directory);;)
    {
        if (up.exists(QStringLiteral(".clang-tidy")))
        {
            config = up.filePath(QStringLiteral(".clang-tidy"));
            break;
        }
        if (!up.cdUp())
        {
            break;
        }
    }
    if (!config.isEmpty())
    {
        args << QStringLiteral("--config-file=") + config;
    }
    else
    {
        // Without a project configuration: fixes that only remove redundancy, like the reference's cleanup set.
        args << QStringLiteral("--checks=-*,readability-redundant-*,modernize-use-nullptr,modernize-use-override,"
                               "modernize-redundant-void-arg,readability-simplify-boolean-expr");
    }
    if (!lines.empty())
    {
        QJsonArray ranges;
        for (const line_range_t& range : lines)
        {
            ranges.append(QJsonArray { range.first + 1, range.last + 1 });
        }
        const QJsonArray filter { QJsonObject { { QStringLiteral("name"), info.fileName() },
                                                { QStringLiteral("lines"), ranges } } };
        args << QStringLiteral("--line-filter=") + QString::fromUtf8(QJsonDocument(filter).toJson(QJsonDocument::Compact));
    }
    args << copy << QStringLiteral("--") << flags;

    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(QStringLiteral("clang-tidy"), args);
    if (!process.waitForStarted(3000) || !process.waitForFinished(120000))
    {
        process.kill();
        result.error = QObject::tr("clang-tidy did not finish");
        return;
    }
    // A non-zero exit code only reports remaining diagnostics or compile errors; the fixes are in the copy.
    QFile in(copy);
    if (!in.open(QIODevice::ReadOnly))
    {
        result.error = QObject::tr("clang-tidy: cannot read %1").arg(copy);
        return;
    }
    result.text = QString::fromUtf8(in.readAll());
    result.ok = true;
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

std::vector<diff_hunk_t> c_code_formatter::diff_lines(const QString& before, const QString& after)
{
    const QStringList a = before.split(QLatin1Char('\n'));
    const QStringList b = after.split(QLatin1Char('\n'));
    const int n = static_cast<int>(a.size());
    const int m = static_cast<int>(b.size());
    int prefix = 0;
    while (prefix < n && prefix < m && a.at(prefix) == b.at(prefix))
    {
        ++prefix;
    }
    int suffix = 0;
    while (suffix < n - prefix && suffix < m - prefix && a.at(n - 1 - suffix) == b.at(m - 1 - suffix))
    {
        ++suffix;
    }
    const int rows = n - prefix - suffix;
    const int cols = m - prefix - suffix;
    std::vector<diff_hunk_t> hunks;
    if (rows == 0 && cols == 0)
    {
        return hunks;
    }
    if (rows == 0 || cols == 0 || static_cast<qint64>(rows + 1) * (cols + 1) > 16'000'000)
    {
        // Pure insertion / deletion, or too large for the table: one hunk.
        hunks.push_back({ prefix, rows, prefix, cols });
        return hunks;
    }

    // Longest common subsequence of the middle part, then walk it to collect the hunks.
    std::vector<quint16> table(static_cast<size_t>(rows + 1) * (cols + 1), 0);
    const auto at = [&](int i, int j) -> quint16& { return table[static_cast<size_t>(i) * (cols + 1) + j]; };
    for (int i = rows - 1; i >= 0; --i)
    {
        for (int j = cols - 1; j >= 0; --j)
        {
            at(i, j) = a.at(prefix + i) == b.at(prefix + j) ? static_cast<quint16>(at(i + 1, j + 1) + 1)
                                                            : qMax(at(i + 1, j), at(i, j + 1));
        }
    }
    int i = 0;
    int j = 0;
    diff_hunk_t open { -1, 0, -1, 0 };
    const auto flush = [&]()
    {
        if (open.old_first >= 0)
        {
            hunks.push_back(open);
            open = { -1, 0, -1, 0 };
        }
    };
    while (i < rows || j < cols)
    {
        if (i < rows && j < cols && a.at(prefix + i) == b.at(prefix + j))
        {
            flush();
            ++i;
            ++j;
            continue;
        }
        if (open.old_first < 0)
        {
            open = { prefix + i, 0, prefix + j, 0 };
        }
        if (j < cols && (i == rows || at(i, j + 1) >= at(i + 1, j)))
        {
            ++open.new_count;
            ++j;
        }
        else
        {
            ++open.old_count;
            ++i;
        }
    }
    flush();
    return hunks;
}

std::vector<line_range_t> c_code_formatter::changed_ranges(const QString& before, const QString& after)
{
    std::vector<line_range_t> ranges;
    for (const diff_hunk_t& hunk : diff_lines(before, after))
    {
        if (hunk.new_count > 0)
        {
            ranges.push_back({ hunk.new_first, hunk.new_first + hunk.new_count - 1 });
        }
    }
    return ranges;
}

int c_code_formatter::changed_line_count(const QString& before, const QString& after)
{
    int count = 0;
    for (const diff_hunk_t& hunk : diff_lines(before, after))
    {
        count += qMax(hunk.old_count, hunk.new_count);
    }
    return count;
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
