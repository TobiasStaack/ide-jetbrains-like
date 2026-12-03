/**
 * @file dialogs/settings_pages_editor.h
 * @brief Settings › Editor group (General, Appearance, Editor Tabs, Code Completion, Smart Keys, Font,
 *        Color Scheme, Code Style, Inspections, File and Code Templates, File Types, Inlay Hints) like the reference.
 */
#pragma once

#include "editor/editor_options.h"
#include "dialogs/settings_preview.h"

#include <QMap>
#include <QObject>
#include <QString>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QRadioButton;
class QSpinBox;
class QTabWidget;
class QTreeWidget;
class QWidget;

namespace ts_ide
{

class c_settings_dialog;

/**
 * @brief Builds and registers the Editor settings pages and persists editor_options_t.
 */
class c_editor_settings_pages : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the pages (owned by the dialog after register_pages()).
     * @param project_root Project directory (for .clang-format export).
     * @param parent       QObject parent (the dialog).
     */
    explicit c_editor_settings_pages(const QString& project_root, QObject* parent = nullptr);

    /**
     * @brief Registers all Editor pages in the dialog.
     * @param dialog Settings dialog.
     */
    void register_pages(c_settings_dialog* dialog);

    /** @return Editor font size as edited on the Font page (rounded). */
    int font_size() const;

    /** @return "Show line numbers" as edited on General › Appearance. */
    bool line_numbers() const;

    /** @brief Writes all edits (editor options, templates, stored-only values). */
    void apply();

private:
    QWidget* build_general();
    QWidget* build_appearance();
    QWidget* build_tabs();
    QWidget* build_font();
    QWidget* build_color_scheme();
    QWidget* build_color_child(const QString& name);
    QWidget* color_scheme_row();
    QWidget* style_option_tab(const QString& title, const QString& spec);
    QWidget* build_spec_page(const QString& path);
    QWidget* build_postfix();
    QWidget* build_scheme_font(bool console);
    QWidget* build_copyright_formatting(const QString& lang);
    QWidget* build_intentions();
    QWidget* build_live_templates_cpp();
    QWidget* build_live_templates_other();
    QWidget* build_textmate();
    static QStringList color_scheme_children();
    static QString spec_for(const QString& path);
    QWidget* build_code_style();
    QWidget* build_cpp_style();
    QWidget* build_inspections();
    QWidget* build_templates();
    QWidget* build_file_types();
    QWidget* build_inlay_hints();

    /** @brief Remembers a widget's value under a QSettings key for stored-only options. */
    void bind(QWidget* widget, const QString& key);

    /** @brief Re-renders every C/C++ code style preview from the current (unapplied) options. */
    void update_style_preview();

    /** @brief Collects the current code style options from the editors. */
    preview::cpp_style_t current_cpp_style() const;

    /** @brief Registers a code style option editor so changes refresh the previews. */
    void track_style(QWidget* editor, const QString& key);

    /** @brief Publishes the Font page values to the preview hub. */
    void publish_font();

    QString m_root;                ///< Project directory.
    editor_options_t m_options;    ///< Values loaded at construction.
    QList<QPair<QWidget*, QString>> m_bound; ///< Stored-only widgets and their keys.

    // Font
    QComboBox* m_font_family = nullptr;
    QDoubleSpinBox* m_font_size = nullptr;
    QDoubleSpinBox* m_line_height = nullptr;
    QCheckBox* m_ligatures = nullptr;
    QComboBox* m_font_main_weight = nullptr;
    QComboBox* m_font_bold_weight = nullptr;
    QComboBox* m_font_fallback = nullptr;
    preview::c_code_preview* m_font_preview = nullptr;

    // General
    QCheckBox* m_ctrl_wheel = nullptr;
    QCheckBox* m_soft_wrap = nullptr;
    QLineEdit* m_soft_wrap_patterns = nullptr;
    QCheckBox* m_smooth = nullptr;
    QSpinBox* m_v_offset = nullptr;
    QCheckBox* m_strip_enabled = nullptr;
    QComboBox* m_strip = nullptr;
    QCheckBox* m_keep_caret = nullptr;
    QCheckBox* m_remove_blank = nullptr;
    QCheckBox* m_ensure_newline = nullptr;

    // Appearance
    QCheckBox* m_blink = nullptr;
    QSpinBox* m_blink_ms = nullptr;
    QCheckBox* m_block_caret = nullptr;
    QCheckBox* m_line_numbers = nullptr;
    QCheckBox* m_whitespace = nullptr;
    QCheckBox* m_indent_guides = nullptr;
    QCheckBox* m_hard_wrap_guide = nullptr;

    // Tabs
    QComboBox* m_tab_placement = nullptr;
    QCheckBox* m_tab_icon = nullptr;
    QCheckBox* m_tab_ext = nullptr;
    QCheckBox* m_tab_modified = nullptr;
    QSpinBox* m_tab_limit = nullptr;

    // Code style
    QComboBox* m_line_separator = nullptr;
    QSpinBox* m_hard_wrap = nullptr;
    QComboBox* m_indent_style = nullptr;
    QSpinBox* m_indent_size = nullptr;
    QSpinBox* m_tab_width = nullptr;
    QRadioButton* m_engine_clangformat = nullptr;
    QList<preview::c_code_preview*> m_style_previews; ///< Every Code Style › C/C++ preview.
    QMap<QString, QWidget*> m_style_widgets;          ///< Code style option editors by key.
    QTreeWidget* m_naming_table = nullptr;           ///< Code Style › C/C++ › Naming rules.

    // Templates
    QMap<QString, QString> m_templates; ///< Edited template texts.
    std::function<void()> m_reload_templates; ///< Refreshes the template editor after revert.
};

} // namespace ts_ide
