/**
 * @file views/usages_view.h
 * @brief Result tree of the "Find" tool window (usages, implementations, call / type hierarchy).
 */
#pragma once

#include <QTreeWidget>

#include <vector>

namespace ts_ide
{

/**
 * @brief A location in a file (LSP Location, 0-based).
 */
struct location_t
{
    QString path;       ///< Absolute file path.
    int line = 0;       ///< 0-based line.
    int column = 0;     ///< 0-based column.
    int end_line = 0;   ///< 0-based end line.
    int end_column = 0; ///< 0-based end column.
    QString label;      ///< Optional label (hierarchy entries: symbol name).
    int depth = 0;      ///< Nesting depth for hierarchies (0 = flat list grouped by file).
};

/**
 * @brief Shows locations grouped by directory / file with the source line, like IntelliJ's usage view.
 */
class c_usages_view : public QTreeWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Parent widget.
     */
    explicit c_usages_view(QWidget* parent = nullptr);

    /**
     * @brief Shows results.
     * @param title     Root text ("Usages of 'foo'").
     * @param locations Results.
     * @param root      Project root (paths are shown relative to it).
     * @param hierarchy True to nest by location_t::depth instead of grouping by file.
     */
    void show_results(const QString& title, const std::vector<location_t>& locations, const QString& root, bool hierarchy = false);

    /**
     * @brief Moves to the next / previous result and opens it (F4-style navigation, Ctrl+Alt+Down/Up).
     * @param forward Direction.
     */
    void step(bool forward);

signals:
    /**
     * @brief A result was activated.
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void location_activated(const QString& path, int line, int column);

private:
    /**
     * @brief Reads one line of a file (open editors are not consulted; files are saved before searches).
     * @param path File.
     * @param line 0-based line.
     * @return Text (trimmed).
     */
    static QString line_text(const QString& path, int line);
};

} // namespace ts_ide
