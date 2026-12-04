/**
 * @file editor/code_formatter.h
 * @brief "Reformat Code": formats source text with the matching external formatter per language.
 */
#pragma once

#include <QString>
#include <QStringList>

#include <vector>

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
 * @brief Inclusive range of lines (0-based).
 */
struct line_range_t
{
    int first = 0; ///< First line.
    int last = 0;  ///< Last line (inclusive).
};

/**
 * @brief One hunk of a line diff: old_count lines at old_first were replaced by new_count lines at new_first.
 */
struct diff_hunk_t
{
    int old_first = 0; ///< First replaced line of the old text (0-based).
    int old_count = 0; ///< Number of replaced old lines (0 for a pure insertion).
    int new_first = 0; ///< First line of the replacement in the new text.
    int new_count = 0; ///< Number of new lines (0 for a pure deletion).
};

/**
 * @brief What a "Reformat Code" run does besides formatting (the reference's layout code options).
 */
struct format_request_t
{
    std::vector<line_range_t> lines;      ///< Lines to process; empty formats the whole text.
    bool optimize_imports = false;        ///< Sort includes / imports (and remove unused Python imports).
    bool do_not_keep_line_breaks = false; ///< Recompute line breaks the style would otherwise keep.
    bool code_cleanup = false;            ///< Apply cleanup fixes (clang-tidy, ruff) before formatting.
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
     * @brief Formats text with the extra options of the Reformat File dialog.
     *
     * Ranges use the formatter's own range option (clang-format --lines, ruff --range, black --line-ranges,
     * prettier --range-start/--range-end); formatters without one format the whole text and only the hunks that
     * touch the ranges are kept. Code cleanup runs first, the ranges are then moved along with its edits.
     * @param file_path Path used for language detection and configuration lookup.
     * @param text      Text to format.
     * @param request   Ranges and options.
     * @return Result (tool lists every tool that ran, error names the failing one).
     */
    static format_result_t format(const QString& file_path, const QString& text, const format_request_t& request);

    /**
     * @brief Returns whether "Optimize imports" has an implementation for a file type.
     * @param file_path File path.
     * @return True for clang-format languages and for Python with ruff installed.
     */
    static bool can_optimize_imports(const QString& file_path);

    /**
     * @brief Returns whether "Code cleanup" has an implementation for a file type.
     * @param file_path File path.
     * @return True for C / C++ with clang-tidy and for Python with ruff installed.
     */
    static bool can_cleanup(const QString& file_path);

    /**
     * @brief Returns whether entries of a file type can be rearranged (no formatter we use can).
     * @param file_path File path.
     * @return Always false.
     */
    static bool can_rearrange(const QString& file_path);

    /**
     * @brief Returns whether the file's style keeps the user's line breaks (clang-format with ColumnLimit 0),
     *        the condition for showing "Do not keep line breaks".
     * @param file_path File path.
     * @return True if the option applies.
     */
    static bool keeps_line_breaks(const QString& file_path);

    /**
     * @brief Computes a line diff.
     * @param before Old text.
     * @param after  New text.
     * @return Hunks in ascending order.
     */
    static std::vector<diff_hunk_t> diff_lines(const QString& before, const QString& after);

    /**
     * @brief Returns the changed or inserted line ranges of the new text (deletions are left out).
     * @param before Old text (e.g. the VCS base).
     * @param after  New text.
     * @return Ranges of the new text.
     */
    static std::vector<line_range_t> changed_ranges(const QString& before, const QString& after);

    /**
     * @brief Counts changed lines like the reference's "Formatted N lines" notification.
     * @param before Old text.
     * @param after  New text.
     * @return Sum over all hunks of the larger side.
     */
    static int changed_line_count(const QString& before, const QString& after);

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
     * @brief Applies code cleanup fixes.
     * @param file_path File path.
     * @param text      Text to clean up.
     * @param lines     Lines to restrict the fixes to (empty for all).
     * @param result    Receives the cleaned text or the error.
     */
    static void cleanup(const QString& file_path, const QString& text, const std::vector<line_range_t>& lines,
                        format_result_t& result);

    /**
     * @brief Returns the clang-format style argument for a file.
     * @param file_path            File path.
     * @param do_not_keep_breaks   True to override a ColumnLimit of 0.
     * @return "--style=..." argument.
     */
    static QString clang_style_argument(const QString& file_path, bool do_not_keep_breaks);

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
