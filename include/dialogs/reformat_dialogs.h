/**
 * @file dialogs/reformat_dialogs.h
 * @brief The reference's reformat dialogs: "Reformat File: <name>" (Ctrl+Alt+Shift+L), "Reformat Code" for a
 *        directory and "Reformat Files" for files selected in the Project tree.
 */
#pragma once

#include "editor/reformat_options.h"

#include <QDialog>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QRadioButton;
class QVBoxLayout;

namespace ts_ide
{

/**
 * @brief Group with a titled separator ("Options ────") above its content, the reference's IdeaTitledBorder.
 *
 * Geometry as in the reference: 7 px above the title, 6 px from the title to the line, 9 px between the title and
 * the content, 10 px below the content and a content indent of 20 px (or none for the "WithoutIndent" borders).
 */
class c_titled_group : public QWidget
{
public:
    /**
     * @brief Creates the group.
     * @param title  Title text.
     * @param indent True to indent the content by 20 px.
     * @param parent Parent widget.
     */
    c_titled_group(const QString& title, bool indent, QWidget* parent = nullptr);

    /**
     * @brief Returns the grid that holds the content.
     * @return Content layout (5 px vertical and 10 px horizontal gaps, the reference GridLayoutManager defaults).
     */
    QGridLayout* content() const { return m_content; }

private:
    QGridLayout* m_content = nullptr; ///< Content grid.
};

/**
 * @brief Base of the reformat dialogs: the reference DialogWrapper frame with a help button on the left and
 *        Run / Cancel on the right.
 */
class c_reformat_dialog_base : public QDialog
{
    Q_OBJECT

protected:
    /**
     * @brief Creates the frame.
     * @param title  Window title.
     * @param parent Parent widget.
     */
    c_reformat_dialog_base(const QString& title, QWidget* parent);

    /**
     * @brief Returns the layout the subclass fills with its center panel.
     * @return Center layout.
     */
    QVBoxLayout* center() const { return m_center; }

    QPushButton* m_run = nullptr; ///< "Run" (the reference OK button text).

private:
    QVBoxLayout* m_center = nullptr; ///< Center panel layout.
};

/**
 * @brief "Reformat File: <name>": scope radio buttons and options for the file in the editor.
 */
class c_layout_code_dialog : public c_reformat_dialog_base
{
    Q_OBJECT

public:
    /**
     * @brief What the dialog may offer for the file.
     */
    struct file_state_t
    {
        QString file_path;              ///< File path (title and language).
        bool text_selected = false;     ///< The editor has a selection.
        bool under_vcs = false;         ///< The file is tracked by VCS.
        bool has_changes = false;       ///< The file differs from the last revision.
        bool can_optimize = false;      ///< An import optimizer exists for the language.
        bool can_rearrange = false;     ///< A rearranger exists for the language.
        bool can_cleanup = false;       ///< Code cleanup is implemented for the language.
        bool keeps_line_breaks = false; ///< The style keeps line breaks ("Do not keep line breaks" applies).
    };

    /**
     * @brief Builds the dialog and restores the last-run options.
     * @param state  File state.
     * @param parent Parent widget.
     */
    c_layout_code_dialog(const file_state_t& state, QWidget* parent = nullptr);

    /**
     * @brief Returns the options chosen in the dialog.
     * @return Run options.
     */
    layout_code_options_t run_options() const;

protected:
    /** @brief Stores the last-run options, then closes the dialog. */
    void accept() override;

private:
    file_state_t m_state;                            ///< File state.
    QRadioButton* m_only_vcs_changed_text = nullptr; ///< "Only changes uncommitted to VCS".
    QRadioButton* m_selected_text = nullptr;         ///< "Selected text".
    QRadioButton* m_whole_file = nullptr;            ///< "Whole file".
    QCheckBox* m_optimize_imports = nullptr;         ///< "Optimize imports".
    QCheckBox* m_rearrange_code = nullptr;           ///< "Rearrange code".
    QCheckBox* m_code_cleanup = nullptr;             ///< "Code cleanup".
    QCheckBox* m_do_not_keep_line_breaks = nullptr;  ///< "Do not keep line breaks".
};

/**
 * @brief "Reformat Code" for a directory (LayoutDirectoryDialog) or the project (LayoutProjectCodeDialog):
 *        options and filters.
 */
class c_layout_directory_dialog : public c_reformat_dialog_base
{
    Q_OBJECT

public:
    /**
     * @brief Builds the dialog.
     * @param text             Headline ("Directory '/path'").
     * @param show_subdirs     True for a directory (shows "Include subdirectories").
     * @param has_subdirs      The directory has subdirectories (enables and selects "Include subdirectories").
     * @param has_vcs_changes  The directory has uncommitted changes (enables "Only changes uncommitted to VCS").
     * @param can_rearrange    A rearranger exists for one of the languages.
     * @param parent           Parent widget.
     */
    c_layout_directory_dialog(const QString& text, bool show_subdirs, bool has_subdirs, bool has_vcs_changes,
                              bool can_rearrange, QWidget* parent = nullptr);

    /** @return True if subdirectories are included. */
    bool include_subdirectories() const;

    /** @return Run options (range is whole file or VCS changed text). */
    layout_code_options_t run_options() const;

    /** @return Selected scope name, or an empty string without scope filtering. */
    QString search_scope() const;

    /** @return File mask, or an empty string without mask filtering. */
    QString file_mask() const;

    /**
     * @brief Returns whether a file name matches a reference file mask ("*.cpp, *.h, !test_*").
     * @param mask      Comma separated wildcards; a leading '!' excludes.
     * @param file_name File name.
     * @return True if the file passes.
     */
    static bool matches_mask(const QString& mask, const QString& file_name);

    /** @return Scope names offered by the Scope combo box. */
    static QStringList scope_names();

protected:
    /** @brief Stores the last-run options, then closes the dialog. */
    void accept() override;

private:
    /** @brief Shows "File mask is invalid" and disables Run for an invalid mask. */
    void update_mask_warning();

    bool m_vcs_enabled = false;               ///< "Only changes uncommitted to VCS" may be used.
    QCheckBox* m_include_subdirs = nullptr;   ///< "Include subdirectories".
    QCheckBox* m_optimize_imports = nullptr;  ///< "Optimize imports".
    QCheckBox* m_rearrange_entries = nullptr; ///< "Rearrange entries".
    QCheckBox* m_only_vcs_changed = nullptr;  ///< "Only changes uncommitted to VCS".
    QCheckBox* m_cleanup_code = nullptr;      ///< "Cleanup code".
    QCheckBox* m_use_scope = nullptr;         ///< "Scope".
    QComboBox* m_scope = nullptr;             ///< Scope chooser.
    QCheckBox* m_use_file_mask = nullptr;     ///< "File mask(s)".
    QComboBox* m_file_mask = nullptr;         ///< Editable file mask combo.
    QWidget* m_mask_warning = nullptr;        ///< Warning icon and "File mask is invalid".
};

/**
 * @brief "Reformat Files": confirmation with options for files selected in the Project tree.
 */
class c_reformat_files_dialog : public c_reformat_dialog_base
{
    Q_OBJECT

public:
    /**
     * @brief Builds the dialog.
     * @param has_vcs_changes One of the files has uncommitted changes.
     * @param can_optimize    An import optimizer exists for one of the files.
     * @param can_rearrange   One of the files can be rearranged.
     * @param parent          Parent widget.
     */
    c_reformat_files_dialog(bool has_vcs_changes, bool can_optimize, bool can_rearrange, QWidget* parent = nullptr);

    /** @return Run options (range is whole file or VCS changed text). */
    layout_code_options_t run_options() const;

protected:
    /** @brief Stores the last-run options, then closes the dialog. */
    void accept() override;

private:
    QCheckBox* m_optimize_imports = nullptr;  ///< "Optimize imports".
    QCheckBox* m_rearrange_entries = nullptr; ///< "Rearrange entries".
    QCheckBox* m_only_changed_text = nullptr; ///< "Only changes uncommitted to VCS".
    QCheckBox* m_cleanup_code = nullptr;      ///< "Cleanup code".
};

} // namespace ts_ide
