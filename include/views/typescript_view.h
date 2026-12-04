/**
 * @file views/typescript_view.h
 * @brief "TypeScript" tool window content: tsc --noEmit errors per file.
 */
#pragma once

#include <QPointer>
#include <QWidget>

#include <vector>

class QProcess;
class QTreeWidget;

namespace ts_ide
{

class c_tool_window;

/**
 * @brief One compiler diagnostic.
 */
struct ts_error_t
{
    QString file;         ///< Absolute file path.
    int line = 0;         ///< 1-based line.
    int column = 0;       ///< 1-based column.
    QString code;         ///< "TS2322".
    QString message;      ///< Message text.
    bool warning = false; ///< False for errors.
};

/**
 * @brief Runs "tsc --noEmit" for tsconfig.json and lists the errors per file ("Current File" / "Project Errors").
 */
class c_typescript_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_typescript_view(QWidget* parent = nullptr);

    ~c_typescript_view() override;

    /**
     * @brief Returns whether a directory has a tsconfig.json.
     * @param root Directory.
     * @return True if the TypeScript tool window applies.
     */
    static bool applies(const QString& root);

    /**
     * @brief Parses "tsc --pretty false" output.
     * @param output Compiler output.
     * @param root   Directory the paths are relative to.
     * @return Diagnostics.
     */
    static std::vector<ts_error_t> parse(const QString& output, const QString& root);

    /**
     * @brief Sets the project root (clears the results).
     * @param root Absolute directory.
     */
    void set_project(const QString& root);

    /**
     * @brief Sets the file of the "Current File" tab.
     * @param path Absolute path.
     */
    void set_current_file(const QString& path);

    /**
     * @brief Switches between "Current File" (false) and "Project Errors" (true).
     * @param project True for all files.
     */
    void set_project_scope(bool project);

    /**
     * @brief Adds the header actions to the tool window.
     * @param window Tool window hosting this view.
     */
    void install_actions(c_tool_window* window);

    /**
     * @brief Runs the compiler ("Compile All").
     */
    void compile();

    /**
     * @brief Shows diagnostics without running the compiler (used by tests and renders).
     * @param errors Diagnostics.
     */
    void set_errors(const std::vector<ts_error_t>& errors);

signals:
    /**
     * @brief An error was activated.
     * @param file   Absolute path.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& file, int line, int column);

private:
    /**
     * @brief Rebuilds the tree for the current scope.
     */
    void rebuild();

    QTreeWidget* m_tree = nullptr;    ///< Result tree.
    QPointer<QProcess> m_process;     ///< Running compiler.
    QString m_root;                   ///< Project root.
    QString m_current_file;           ///< File of the "Current File" tab.
    QString m_status;                 ///< Text shown while there are no rows.
    bool m_project_scope = false;     ///< True on "Project Errors".
    std::vector<ts_error_t> m_errors; ///< Last result.
};

} // namespace ts_ide
