/**
 * @file dialogs/settings_dialog.h
 * @brief IDE settings: persisted values and the IDE-style "Settings" dialog.
 */
#pragma once

#include <QDialog>
#include <QPointer>
#include <QStringList>
#include <QVariant>

#include <functional>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QScrollArea;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QPushButton;

namespace ts_ide
{
class c_editor_settings_pages;
class c_toolchains_page;
class c_cmake_profiles_page;
class c_cpp_settings_pages;
} // namespace ts_ide

namespace ts_ide
{

/**
 * @brief Persisted IDE settings (QSettings "ts-ide").
 */
struct ide_settings_t
{
    int font_size = 13;       ///< Editor font pixel size.
    bool line_numbers = true; ///< Show line numbers in editors.
    bool autosave = true;     ///< Save files when the IDE window loses focus.
    bool status_bar = true;   ///< Show the status bar.
    bool tool_strips = true;  ///< Show the tool window bars.
    QString build_override;   ///< Custom build command for the current project.

    /**
     * @brief Loads the settings (project overrides keyed by root).
     * @param project_root Current project root (may be empty).
     * @return Loaded settings.
     */
    static ide_settings_t load(const QString& project_root);

    /**
     * @brief Writes the settings.
     * @param project_root Current project root (may be empty).
     */
    void save(const QString& project_root) const;
};

/**
 * @brief Options of a page registered with c_settings_dialog::register_page().
 *
 * Without a fingerprint hook the dialog detects modifications generically by comparing the values of the
 * page's line edits, check boxes, radio buttons, combo boxes, spin boxes and text edits with a snapshot; without a
 * revert hook "Revert changes" restores that snapshot. Pages whose form shows one item of a list (master/detail)
 * must provide both hooks.
 */
struct settings_page_options_t
{
    bool project_level = false;           ///< Shows the "project-level" icon in the tree and the header.
    QStringList keywords;                 ///< Extra search terms (labels on the page are searched anyway).
    QString description;                  ///< Description shown on group pages listing this page.
    std::function<QString()> fingerprint; ///< Serialised edited state (empty = generic widget scan).
    std::function<void()> apply;          ///< Persists the page (Apply / OK).
    std::function<void()> revert;         ///< Discards the edits ("Revert changes").
    QString apply_group;                  ///< Pages with the same group share one apply call.
};

/**
 * @brief Modal settings dialog with a searchable category tree, like IntelliJ / reference.
 *
 * Pages are registered by path ("Build, Execution, Deployment|CMake"); missing parents become group nodes that
 * show a description and links to their children. Modified pages are drawn in the link colour, the header offers
 * "Revert changes", Apply is enabled only while something is modified, and back / forward arrows walk the page
 * history. Size and the last page are remembered.
 */
class c_settings_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Creates the dialog.
     * @param settings     Current settings (copied).
     * @param project_root Current project (for the build overrides; may be empty).
     * @param parent       Parent window.
     */
    c_settings_dialog(const ide_settings_t& settings, const QString& project_root, QWidget* parent = nullptr);

    /** @brief Deletes the pages that were never shown (they have no parent yet). */
    ~c_settings_dialog() override;

    /**
     * @brief Returns the edited settings.
     * @return Settings as shown in the dialog.
     */
    ide_settings_t settings() const;

    /**
     * @brief Opens a page.
     * @param title Page title ("Keymap") or full path ("Build, Execution, Deployment|CMake").
     */
    void select_page(const QString& title);

    /**
     * @brief Adds a page to the tree.
     * @param path    Tree path separated by '|' ("Languages & Frameworks|C/C++|Clangd").
     * @param page    Page widget (nullptr registers a group node with a generated link page).
     * @param options Search keywords, project-level flag and apply / revert hooks.
     */
    void register_page(const QString& path, QWidget* page, const settings_page_options_t& options = {});

    /**
     * @brief Adds a page that is built on demand: when first shown, when a search needs its text, or in the
     *        background once the dialog is idle.
     * @param path    Tree path separated by '|'.
     * @param build   Creates the page widget (parentless); called once.
     * @param options Search keywords, project-level flag and apply / revert hooks.
     */
    void register_lazy_page(const QString& path, std::function<QWidget*()> build,
                            const settings_page_options_t& options = {});

    /**
     * @brief Forces the modified state of a page whose edits cannot be detected (e.g. a list reordered in place).
     * @param page     Registered page widget.
     * @param modified New state (cleared by Apply / Revert).
     */
    void mark_modified(QWidget* page, bool modified = true);

signals:
    /**
     * @brief Apply / OK was pressed.
     * @param settings New settings.
     */
    void applied(const ide_settings_t& settings);

    /** @brief Toolchains or CMake profiles were saved (Apply / OK). */
    void cmake_settings_changed();

protected:
    /** @brief Remembers geometry and the last page. */
    void done(int result) override;

private:
    /** @brief One registered tree node. */
    struct page_t
    {
        QStringList path;                                             ///< Tree path.
        QWidget* widget = nullptr;                                    ///< Page (or generated group page).
        bool group = false;                                           ///< Generated group page.
        settings_page_options_t options;                              ///< Registration options.
        QTreeWidgetItem* item = nullptr;                              ///< Tree node.
        QString baseline;                                             ///< Fingerprint after load / apply.
        bool forced = false;                                          ///< mark_modified() state.
        bool modified = false;                                        ///< Last computed state.
        std::vector<std::pair<QPointer<QWidget>, QVariant>> snapshot; ///< Generic revert values.
        QScrollArea* scroll = nullptr;                                ///< Scroll wrapper, created on first show.
        std::function<QWidget*()> build;                              ///< Pending builder (empty once built).
        QString highlighted;                                          ///< Search text the page is highlighted for.
        mutable QString text;                                         ///< Cached search text (null = not read).
    };

    /** @return Tree node for a path, creating group nodes as needed. */
    QTreeWidgetItem* node_for(const QStringList& path, bool project_level);
    /** @return Page record of a tree node (nullptr if none). */
    page_t* page_of(QTreeWidgetItem* item);
    /** @return Page record of a widget (nullptr if none). */
    page_t* page_of(QWidget* widget);
    /** @return Current fingerprint of a page. */
    QString fingerprint(page_t& page) const;
    /** @brief Records the current state of a page as unmodified. */
    void take_baseline(page_t& page);
    /** @brief Recomputes the modified state of every page (polled). */
    void refresh_modified();
    /** @brief Shows a tree node's page and updates header / history. */
    void show_item(QTreeWidgetItem* item, bool record_history);
    /**
     * @brief Moves a page into its scroll area in the page stack (once, on first show).
     * @param page Page record.
     * @return The scroll area wrapping the page.
     */
    QScrollArea* attach_page(page_t& page);
    /**
     * @brief Builds a lazily registered page and takes its baseline (no-op when built).
     * @param page Page record.
     */
    void ensure_built(page_t& page);
    /** @brief Builds the next pending lazy page (one per idle tick). */
    void build_next_pending();
    /** @brief Builds the generated page of a group node. */
    QWidget* group_page(QTreeWidgetItem* item);
    /** @brief Filters the tree and highlights matches on the current page. */
    void apply_search(const QString& text);
    /** @brief Highlights the search text on the current page. */
    void highlight_page(QWidget* page, const QString& text);
    /** @brief While searching, hides option rows / sections of a page that do not contain the search text. */
    void filter_page_rows(QWidget* page, const QString& text);
    /** @brief Applies every modified page. @return True if CMake/toolchain pages were applied. */
    bool apply_all();
    /** @brief Searchable text of a page (labels, check boxes, keywords). */
    QString page_text(const page_t& page) const;

    QString m_root;                          ///< Project root.
    std::vector<page_t> m_records;           ///< Registered pages (stable addresses via index).
    QTreeWidget* m_tree = nullptr;           ///< Category tree.
    QLineEdit* m_search = nullptr;           ///< Search field.
    QWidget* m_pages = nullptr;              ///< Page container (all pages in one grid cell).
    QWidget* m_current_page = nullptr;       ///< Page shown in m_pages.
    QLabel* m_breadcrumb = nullptr;          ///< "Group › Page" title.
    QLabel* m_project_icon = nullptr;        ///< Project-level icon in the header.
    QLabel* m_revert = nullptr;              ///< "Revert changes" link.
    QToolButton* m_back = nullptr;           ///< History back.
    QToolButton* m_forward = nullptr;        ///< History forward.
    QPushButton* m_apply = nullptr;          ///< Apply button.
    std::vector<QTreeWidgetItem*> m_history; ///< Visited nodes.
    int m_history_pos = -1;                  ///< Position in m_history.
    QString m_search_text;                   ///< Current search text.

    c_editor_settings_pages* m_editor = nullptr; ///< Editor group pages.
    QCheckBox* m_autosave = nullptr;             ///< Autosave toggle.
    QCheckBox* m_status_bar = nullptr;           ///< Status bar toggle.
    QCheckBox* m_tool_strips = nullptr;          ///< Tool window bars toggle.
    QLineEdit* m_build = nullptr;                ///< Build command override.
    c_toolchains_page* m_toolchains = nullptr;   ///< Build › Toolchains.
    c_cmake_profiles_page* m_cmake = nullptr;    ///< Build › CMake.
    c_cpp_settings_pages* m_cpp = nullptr;       ///< C/C++, Custom Build Targets, Debugger pages.
};

} // namespace ts_ide
