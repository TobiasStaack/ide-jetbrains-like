/**
 * @file web/web_linters.h
 * @brief ESLint, Prettier and Stylelint integration: inspections, fixes, run on save and "Reformat with Prettier".
 *
 * The tools are resolved from node_modules/.bin next to the file (or any parent folder), then from PATH. When a tool
 * is enabled but missing, the reference "Install the '…' package" message is shown once per session and nothing runs.
 */
#pragma once

#include <QObject>
#include <QSet>
#include <QString>

#include <functional>

namespace ts_ide
{

class c_code_editor;
class c_editor_area;

/**
 * @brief One of the web code quality tools.
 */
enum class e_web_linter
{
    eslint,    ///< ESLint (Languages & Frameworks › JavaScript › Code Quality Tools › ESLint).
    prettier,  ///< Prettier (Languages & Frameworks › JavaScript › Prettier).
    stylelint, ///< Stylelint (Languages & Frameworks › Style Sheets › Stylelint).
};

/**
 * @brief Runs the web code quality tools for the editors of a window.
 */
class c_web_linters : public QObject
{
    Q_OBJECT

public:
    using notify_fn = std::function<void(const QString& text, bool error)>; ///< Balloon notification.

    /**
     * @brief Creates the service and connects it to the editors (save, current editor).
     * @param editors Editor area.
     * @param notify  Notification callback.
     * @param parent  Owner.
     */
    c_web_linters(c_editor_area* editors, notify_fn notify, QObject* parent = nullptr);

    /**
     * @brief Tells whether a tool is enabled in Settings and applies to a file ("Run for files").
     * @param linter Tool.
     * @param path   File.
     * @return True if the tool should run for the file.
     */
    static bool applies(e_web_linter linter, const QString& path);

    /**
     * @brief Finds the executable of a tool for a file.
     * @param linter Tool.
     * @param path   File.
     * @return Executable path, or an empty string when the package is not installed.
     */
    static QString executable(e_web_linter linter, const QString& path);

    /**
     * @brief Converts a "Run for files" glob ("**\/*.{js,ts}") into a regular expression pattern.
     * @param glob Glob.
     * @return Anchored regular expression pattern.
     */
    static QString glob_to_regex(const QString& glob);

    /**
     * @brief Reformats the editor text with Prettier ("Reformat with Prettier", Ctrl+Alt+Shift+P).
     * @param editor Editor.
     */
    void reformat_with_prettier(c_code_editor* editor);

    /**
     * @brief Runs ESLint and Stylelint on a file and shows their results as editor diagnostics.
     * @param path File.
     */
    void inspect(const QString& path);

    /**
     * @brief Applies the "on save" actions (eslint --fix, Prettier, stylelint --fix) to a saved file.
     * @param path File.
     */
    void file_saved(const QString& path);

private:
    /**
     * @brief Shows the reference "package not installed" message once per tool.
     * @param linter Tool.
     */
    void report_missing(e_web_linter linter);

    /**
     * @brief Replaces the diagnostics of one source in the editors of a file.
     * @param path        File.
     * @param source      Producer ("eslint" / "stylelint").
     * @param diagnostics JSON output of the tool.
     */
    void apply_diagnostics(const QString& path, const QString& source, const QByteArray& diagnostics);

    c_editor_area* m_editors = nullptr; ///< Editors.
    notify_fn m_notify;                 ///< Notifications.
    QSet<int> m_reported;               ///< Tools whose missing package was already reported.
    QSet<QString> m_fixing;             ///< Files whose on-save fixes are running (their reload must not recurse).
};

} // namespace ts_ide
