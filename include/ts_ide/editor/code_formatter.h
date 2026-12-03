/**
 * @file ts_ide/editor/code_formatter.h
 * @brief "Reformat Code": formats source text with the matching external formatter per language.
 */
#pragma once

#include <QString>
#include <QStringList>

namespace ts_ide
{

/**
 * @brief Result of a formatting run.
 */
struct format_result_t
{
    bool ok = false; ///< True if the text was formatted (it may be unchanged).
    QString text;    ///< Formatted text (valid if ok).
    QString tool;    ///< Tool that was used ("clang-format", "black", "built-in", …).
    QString error;   ///< Error message if !ok.
};

/**
 * @brief Chooses and runs a formatter for a file.
 *
 * | Language                              | Tools tried (first available wins)      |
 * |---------------------------------------|-----------------------------------------|
 * | C, C++, Java, JS/TS, C#, JSON, Proto  | clang-format (then prettier for JS/TS)  |
 * | Python                                | ruff format, black, autopep8            |
 * | Go                                    | gofmt                                   |
 * | Rust                                  | rustfmt                                 |
 * | Shell                                 | shfmt                                   |
 * | HTML, CSS, YAML, Markdown             | prettier                                |
 * | anything else                         | built-in brace re-indenter              |
 */
class c_code_formatter
{
public:
    /**
     * @brief Default clang-format style used when no .clang-format file is found.
     *
     * Matches the TS IDE code style: Allman braces, 4 spaces, 120 columns.
     * @return Inline YAML style string for "--style=".
     */
    static QString fallback_clang_style();

    /**
     * @brief Formats text as if it were the content of a file.
     * @param file_path Path used for language detection and .clang-format lookup.
     * @param text      Text to format.
     * @return Result.
     */
    static format_result_t format(const QString& file_path, const QString& text);

    /**
     * @brief Formats a file on disk in place.
     * @param file_path File to format.
     * @return Result (text holds the new content).
     */
    static format_result_t format_file(const QString& file_path);

    /**
     * @brief Lists the formatter tools found on this system.
     * @return Tool names.
     */
    static QStringList available_tools();

    /**
     * @brief Built-in fallback: re-indents brace-based code with four spaces.
     * @param text Text to re-indent.
     * @return Re-indented text.
     */
    static QString reindent(const QString& text);

private:
    /**
     * @brief Runs a formatter that reads stdin and writes stdout.
     * @param program   Executable.
     * @param args      Arguments.
     * @param input     Text for stdin.
     * @param directory Working directory.
     * @param output    Receives stdout.
     * @param error     Receives stderr / failure text.
     * @return True on exit code 0.
     */
    static bool run_filter(const QString& program, const QStringList& args, const QString& input,
                           const QString& directory, QString& output, QString& error);
};

} // namespace ts_ide
