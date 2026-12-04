/**
 * @file views/usages_view.h
 * @brief Result tree of the "Find" tool window (usages, implementations, call / type hierarchy).
 */
#pragma once

#include <QTreeWidget>

#include <functional>
#include <vector>

class QAbstractButton;
class QMenu;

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

    /** @brief Releases the toolbar state bindings before the child widgets are destroyed. */
    ~c_usages_view() override;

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

    /**
     * @brief Keeps Previous / Next Occurrence buttons enabled like the reference UsageViewImpl navigator.
     * @param previous Previous Occurrence button.
     * @param next     Next Occurrence button.
     */
    void bind_occurrence_buttons(QAbstractButton* previous, QAbstractButton* next);

    /**
     * @brief Returns whether a node is a usage (an occurrence of the navigator).
     * @param item Node.
     * @return True for result rows with a location.
     */
    static bool is_usage(const QTreeWidgetItem* item);

    /**
     * @brief Returns whether Next Occurrence applies (a usage after the selection, or any usage without one).
     * @return True if a next usage exists.
     */
    bool has_next_occurrence() const;

    /**
     * @brief Returns whether Previous Occurrence applies (a usage before the selected node).
     * @return True if a previous usage exists.
     */
    bool has_previous_occurrence() const;

    /**
     * @brief Sets how the current results are searched again (the reference UsageView.Rerun); empty disables Rerun.
     * @param rerun Repeats the search, or an empty function.
     */
    void set_rerun(std::function<void()> rerun);

    /**
     * @brief Returns whether Rerun is enabled.
     * @return True while a search can be repeated.
     */
    bool can_rerun() const;

    /** @brief Repeats the search that produced the current results. */
    void rerun();

    /**
     * @brief Groups the file nodes under their directories (the reference "Group by › Directory").
     * @param on True to group by directory.
     */
    void set_group_by_directory(bool on);

    /**
     * @brief Appends the "Group by" toggles to a menu.
     * @param menu Menu to fill.
     */
    void fill_group_options(QMenu* menu);

signals:
    /** @brief The results or the selection changed, so has_next/has_previous_occurrence() may differ. */
    void occurrences_changed();

    /** @brief Rerun became available or unavailable. */
    void rerun_changed();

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

    /**
     * @brief Classifies a usage line like the reference usage types (Import, Value write, Function call, Value read).
     * @param line Text of the usage line.
     * @param word Searched name.
     * @return Usage type label.
     */
    static QString usage_type(const QString& line, const QString& word);

    /**
     * @brief Returns the name of the top-level declaration enclosing a line (Group by › File Structure).
     * @param lines File lines.
     * @param line  0-based usage line.
     * @return Declaration name or empty.
     */
    static QString enclosing_declaration(const QStringList& lines, int line);

    /**
     * @brief Sets a grouping rule, stores it and rebuilds the results.
     * @param rule Rule member.
     * @param key  Settings key.
     * @param on   New value.
     */
    void set_grouping(bool* rule, const QString& key, bool on);

    QString m_title;                        ///< Title of the current results.
    std::vector<location_t> m_locations;    ///< Current results.
    QString m_root;                         ///< Project root of the current results.
    bool m_hierarchy = false;               ///< Current results are a hierarchy.
    bool m_group_by_directory = false;      ///< Group by › Directory.
    bool m_group_by_usage_type = false;     ///< Group by › Usage Type.
    bool m_group_by_module = false;         ///< Group by › Module.
    bool m_group_by_file_structure = false; ///< Group by › File Structure.
    std::function<void()> m_rerun;          ///< Repeats the search.
};

} // namespace ts_ide
