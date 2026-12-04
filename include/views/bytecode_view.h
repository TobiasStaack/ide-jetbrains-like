/**
 * @file views/bytecode_view.h
 * @brief The reference "Bytecode" tool window content: one closable tab per class file with the javap listing,
 *        the lines of the source line at the caret selected ("Sync with Editor") and an optional debug info view.
 */
#pragma once

#include <QHash>
#include <QString>
#include <QWidget>
#include <vector>

class QTabBar;
class QStackedWidget;
class QPlainTextEdit;
class QLabel;

namespace ts_ide
{

/**
 * @brief Bytecode listing of a class with its source line mapping.
 */
struct bytecode_listing_t
{
    QString text;                       ///< Listing shown in the tab.
    QHash<int, std::vector<int>> lines; ///< 1-based source line -> 0-based listing lines.
};

/**
 * @brief Turns javap -c -p -l output into the shown listing and its line mapping.
 * @param javap      javap output.
 * @param debug_info Keep the LineNumberTable / LocalVariableTable sections.
 * @return Listing.
 */
bytecode_listing_t parse_javap_listing(const QString& javap, bool debug_info);

/**
 * @brief Tabs of bytecode listings.
 */
class c_bytecode_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Parent widget.
     */
    explicit c_bytecode_view(QWidget* parent = nullptr);

    /**
     * @brief Returns the closable tab bar (placed in the tool window header).
     * @return Tab bar.
     */
    QTabBar* tab_bar() const { return m_tabs; }

    /**
     * @brief Shows (or refreshes) the tab of a class file.
     * @param source     Source file the class was compiled from.
     * @param class_file Class file.
     * @param javap      javap executable.
     * @return False when javap failed (the message is shown in the view).
     */
    bool show_class(const QString& source, const QString& class_file, const QString& javap);

    /**
     * @brief Selects the bytecode of a source line in the tab of that source ("Sync with Editor").
     * @param source Source file.
     * @param line   1-based line.
     */
    void sync(const QString& source, int line);

    /** @return "Show Debug Info" state. */
    bool show_debug_info() const { return m_debug; }

    /**
     * @brief Toggles "Show Debug Info" and reloads the tabs.
     * @param on New state.
     */
    void set_show_debug_info(bool on);

    /** @return "Sync with Editor" state. */
    bool sync_with_editor() const { return m_sync; }

    /**
     * @brief Toggles "Sync with Editor".
     * @param on New state.
     */
    void set_sync_with_editor(bool on);

    /** @return Number of open tabs. */
    int count() const;

private:
    /**
     * @brief One tab.
     */
    struct tab_t
    {
        QString source;             ///< Source file.
        QString class_file;         ///< Class file.
        QString javap;              ///< javap executable.
        QPlainTextEdit* editor;     ///< Listing editor.
        bytecode_listing_t listing; ///< Listing and mapping.
    };

    /**
     * @brief Runs javap for a tab and fills its editor.
     * @param tab Tab.
     * @return True on success.
     */
    bool load(tab_t& tab);

    /** @brief Applies the theme colours and the editor font. */
    void apply_style();

    QTabBar* m_tabs = nullptr;         ///< Closable tabs.
    QStackedWidget* m_pages = nullptr; ///< Editors.
    QLabel* m_empty = nullptr;         ///< Empty state text.
    std::vector<tab_t> m_tab_data;     ///< Tabs in tab order.
    bool m_debug = false;              ///< Show Debug Info.
    bool m_sync = true;                ///< Sync with Editor.
};

} // namespace ts_ide
