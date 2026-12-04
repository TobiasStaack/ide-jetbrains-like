/**
 * @file dialogs/reformat_dialogs.cpp
 * @brief Implementation of the reformat dialogs.
 */
#include "dialogs/reformat_dialogs.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Height of a check box or radio button row (the reference's 24 px icon cell).
constexpr int k_option_height = 24;
/// Vertical gap of the reference GridLayoutManager (vgap -1).
constexpr int k_vgap = 5;
/// Horizontal gap of the reference GridLayoutManager (hgap -1).
constexpr int k_hgap = 10;

/**
 * @brief Creates a check box with the reference row height.
 * @param text   Text with '&' mnemonic.
 * @param parent Parent widget.
 * @return Check box.
 */
QCheckBox* make_check(const QString& text, QWidget* parent)
{
    auto* box = new QCheckBox(text, parent);
    box->setMinimumHeight(k_option_height);
    return box;
}

/**
 * @brief Creates a radio button with the reference row height.
 * @param text   Text with '&' mnemonic.
 * @param parent Parent widget.
 * @return Radio button.
 */
QRadioButton* make_radio(const QString& text, QWidget* parent)
{
    auto* button = new QRadioButton(text, parent);
    button->setMinimumHeight(k_option_height);
    return button;
}

/**
 * @brief Line of a titled separator, painted in Group.separatorColor.
 */
class c_separator_line : public QWidget
{
public:
    /**
     * @brief Creates the line.
     * @param parent Parent widget.
     */
    explicit c_separator_line(QWidget* parent) : QWidget(parent)
    {
        setFixedHeight(2);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

protected:
    /** @brief Paints the 1 px line at the top of the 2 px separator, like JSeparator. */
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(QRect(0, 0, width(), 1), get_palette().separator);
    }
};

/**
 * @brief Settings key of the recent file masks.
 */
const QString k_recent_masks = QStringLiteral("reformat/recent_file_masks");

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// c_titled_group
// ---------------------------------------------------------------------------------------------------------------

c_titled_group::c_titled_group(const QString& title, bool indent, QWidget* parent) : QWidget(parent)
{
    auto* column = new QVBoxLayout(this);
    // IdeaTitledBorder: outside insets 7 (top) and 10 (bottom), DEFAULT_VGAP 4 plus inside inset 5 below the title.
    column->setContentsMargins(0, 7, 0, 10);
    column->setSpacing(0);
    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(6); // TitledSeparator.SEPARATOR_LEFT_INSET
    auto* label = new QLabel(title, this);
    header->addWidget(label);
    header->addWidget(new c_separator_line(this), 1, Qt::AlignVCenter);
    column->addLayout(header);
    column->addSpacing(9);
    m_content = new QGridLayout();
    m_content->setContentsMargins(indent ? 20 : 0, 0, 0, 0); // IdeBorderFactory.TITLED_BORDER_INDENT
    m_content->setHorizontalSpacing(k_hgap);
    m_content->setVerticalSpacing(k_vgap);
    column->addLayout(m_content);
}

// ---------------------------------------------------------------------------------------------------------------
// c_reformat_dialog_base
// ---------------------------------------------------------------------------------------------------------------

c_reformat_dialog_base::c_reformat_dialog_base(const QString& title, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(title);
    auto* root = new QVBoxLayout(this);
    // DialogWrapper: UIUtil.getRegularPanelInsets() (8, 12, 8, 12) and 8 px above the south panel.
    root->setContentsMargins(12, 8, 12, 8);
    root->setSpacing(8);
    m_center = new QVBoxLayout();
    m_center->setContentsMargins(0, 0, 0, 0);
    m_center->setSpacing(0);
    root->addLayout(m_center, 1);

    auto* south = new QHBoxLayout();
    south->setContentsMargins(0, 0, 0, 0);
    south->setSpacing(8);
    south->addStretch(1);
    m_run = new QPushButton(tr("Run"), this);
    m_run->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    south->addWidget(m_run);
    south->addWidget(cancel);
    root->addLayout(south);
    connect(m_run, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

// ---------------------------------------------------------------------------------------------------------------
// c_layout_code_dialog
// ---------------------------------------------------------------------------------------------------------------

c_layout_code_dialog::c_layout_code_dialog(const file_state_t& state, QWidget* parent)
    : c_reformat_dialog_base(tr("Reformat File: %1").arg(QFileInfo(state.file_path).fileName()), parent), m_state(state)
{
    auto* panel = new QWidget(this);
    panel->setMinimumSize(400, 222);
    auto* grid = new QVBoxLayout(panel);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(k_vgap);

    // Scope.
    auto* scope = new c_titled_group(tr("Scope"), false, panel);
    m_only_vcs_changed_text = make_radio(tr("Only changes uncommitted to &VCS"), scope);
    m_selected_text = make_radio(tr("&Selected text"), scope);
    m_whole_file = make_radio(tr("&Whole file"), scope);
    scope->content()->addWidget(m_only_vcs_changed_text, 0, 0, Qt::AlignLeft);
    scope->content()->addWidget(m_selected_text, 1, 0, Qt::AlignLeft);
    scope->content()->addWidget(m_whole_file, 2, 0, Qt::AlignLeft);
    auto* group = new QButtonGroup(this);
    group->addButton(m_selected_text);
    group->addButton(m_whole_file);
    group->addButton(m_only_vcs_changed_text);
    grid->addWidget(scope);

    // Options: two columns, "Optimize imports" / "Rearrange code" above "Code cleanup" / "Do not keep line breaks".
    auto* options = new c_titled_group(tr("Options"), false, panel);
    m_optimize_imports = make_check(tr("&Optimize imports"), options);
    m_rearrange_code = make_check(tr("Rearra&nge code"), options);
    m_code_cleanup = make_check(tr("Code cleanup"), options);
    m_do_not_keep_line_breaks = make_check(tr("Do not keep line &breaks"), options);
    options->content()->setColumnStretch(0, 1);
    options->content()->setColumnStretch(1, 1);
    grid->addWidget(options);
    grid->addStretch(1);
    center()->addWidget(panel);

    // setUpActions: options without an implementation for the language are hidden.
    const QString language = language_display_name(state.file_path);
    m_optimize_imports->setVisible(state.can_optimize);
    if (state.can_optimize)
    {
        m_optimize_imports->setChecked(last_run_reformat_options::optimize_imports());
    }
    m_rearrange_code->setVisible(state.can_rearrange);
    if (state.can_rearrange)
    {
        m_rearrange_code->setChecked(last_run_reformat_options::rearrange_code(language));
    }
    m_code_cleanup->setChecked(last_run_reformat_options::code_cleanup());
    if (!state.can_cleanup)
    {
        m_code_cleanup->setEnabled(false);
        m_code_cleanup->setToolTip(tr("Code cleanup is not available for this file type"));
    }
    m_do_not_keep_line_breaks->setVisible(state.keeps_line_breaks);
    if (state.keeps_line_breaks)
    {
        m_do_not_keep_line_breaks->setChecked(last_run_reformat_options::do_not_keep_line_breaks());
    }
    // Like the reference, the visible options fill the two columns in reading order, so hidden ones leave no gap.
    int slot = 0;
    for (QCheckBox* check : { m_optimize_imports, m_rearrange_code, m_code_cleanup, m_do_not_keep_line_breaks })
    {
        if (!check->isHidden())
        {
            options->content()->addWidget(check, slot / 2, slot % 2, Qt::AlignLeft);
            ++slot;
        }
    }

    // setUpTextRangeMode.
    m_selected_text->setEnabled(state.text_selected);
    if (!state.text_selected)
    {
        m_selected_text->setToolTip(tr("No text selected in editor"));
    }
    m_only_vcs_changed_text->setEnabled(state.has_changes);
    if (!state.has_changes)
    {
        m_only_vcs_changed_text->setToolTip(state.under_vcs ? tr("File was not changed since last revision")
                                                            : tr("File not under VCS root"));
    }
    if (state.text_selected)
    {
        m_selected_text->setChecked(true);
    }
    else if (last_run_reformat_options::text_range_type() == e_text_range_type::vcs_changed_text && state.has_changes)
    {
        m_only_vcs_changed_text->setChecked(true);
    }
    else
    {
        m_whole_file->setChecked(true);
    }
    m_run->setFocus();
}

layout_code_options_t c_layout_code_dialog::run_options() const
{
    layout_code_options_t options;
    options.range = m_only_vcs_changed_text->isChecked() ? e_text_range_type::vcs_changed_text
                    : m_selected_text->isChecked()       ? e_text_range_type::selected_text
                                                         : e_text_range_type::whole_file;
    options.optimize_imports = m_optimize_imports->isVisible() && m_optimize_imports->isChecked();
    options.rearrange_code = m_rearrange_code->isVisible() && m_rearrange_code->isChecked();
    options.code_cleanup = m_code_cleanup->isEnabled() && m_code_cleanup->isChecked();
    options.do_not_keep_line_breaks = m_do_not_keep_line_breaks->isVisible() && m_do_not_keep_line_breaks->isChecked();
    return options;
}

void c_layout_code_dialog::accept()
{
    // saveCurrentConfiguration: only options the dialog actually offered are stored.
    const layout_code_options_t options = run_options();
    if (m_state.can_optimize)
    {
        last_run_reformat_options::save_optimize_imports(options.optimize_imports);
    }
    if (m_state.can_rearrange)
    {
        last_run_reformat_options::save_rearrange_code(language_display_name(m_state.file_path),
                                                       options.rearrange_code);
    }
    if (m_code_cleanup->isEnabled())
    {
        last_run_reformat_options::save_code_cleanup(m_code_cleanup->isChecked());
    }
    if (!m_selected_text->isChecked() && m_only_vcs_changed_text->isEnabled())
    {
        last_run_reformat_options::save_process_vcs_changed_text(m_only_vcs_changed_text->isChecked());
    }
    if (m_state.keeps_line_breaks)
    {
        last_run_reformat_options::save_do_not_keep_line_breaks(m_do_not_keep_line_breaks->isChecked());
    }
    QDialog::accept();
}

// ---------------------------------------------------------------------------------------------------------------
// c_layout_directory_dialog
// ---------------------------------------------------------------------------------------------------------------

c_layout_directory_dialog::c_layout_directory_dialog(const QString& text, bool show_subdirs, bool has_subdirs,
                                                     bool has_vcs_changes, bool can_rearrange, QWidget* parent)
    : c_reformat_dialog_base(tr("Reformat Code"), parent), m_vcs_enabled(has_vcs_changes)
{
    auto* panel = new QWidget(this);
    auto* whole = new QVBoxLayout(panel);
    whole->setContentsMargins(0, 0, 0, 0);
    whole->setSpacing(k_vgap);

    // Row 0 is an empty panel in the reference; its 5 px gap stays above the headline.
    whole->addSpacing(0);
    auto* title = new QLabel(text, panel);
    title->setTextFormat(Qt::PlainText);
    whole->addWidget(title, 0, Qt::AlignLeft);

    // Options (titled border with indent).
    auto* options_row = new QHBoxLayout();
    options_row->setContentsMargins(0, 0, 0, 0);
    auto* options = new c_titled_group(tr("Options"), true, panel);
    m_include_subdirs = make_check(tr("&Include subdirectories"), options);
    m_optimize_imports = make_check(tr("&Optimize imports"), options);
    m_rearrange_entries = make_check(tr("&Rearrange entries"), options);
    m_only_vcs_changed = make_check(tr("Only changes uncommitted to &VCS"), options);
    m_cleanup_code = make_check(tr("Cleanup code"), options);
    int row = 0;
    for (QCheckBox* box :
         { m_include_subdirs, m_optimize_imports, m_rearrange_entries, m_only_vcs_changed, m_cleanup_code })
    {
        options->content()->addWidget(box, row++, 0, Qt::AlignLeft);
    }
    options_row->addWidget(options, 1);
    whole->addLayout(options_row);

    // Filters (titled border with indent): "Scope" + chooser, "File mask(s)" + editable combo, mask warning.
    auto* filters = new c_titled_group(tr("Filters"), true, panel);
    auto* scope_row = new QHBoxLayout();
    scope_row->setSpacing(k_hgap);
    m_use_scope = make_check(tr("&Scope"), filters);
    m_scope = new QComboBox(filters);
    m_scope->addItems(scope_names());
    m_scope->setEnabled(false);
    scope_row->addWidget(m_use_scope);
    scope_row->addWidget(m_scope);
    scope_row->addStretch(1);
    filters->content()->addLayout(scope_row, 0, 0, 1, 2);
    auto* mask_row = new QHBoxLayout();
    mask_row->setSpacing(k_hgap);
    m_use_file_mask = make_check(tr("&File mask(s)"), filters);
    m_file_mask = new QComboBox(filters);
    m_file_mask->setEditable(true);
    m_file_mask->setMinimumWidth(160);
    QStringList masks =
        QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")).value(k_recent_masks).toStringList();
    if (masks.isEmpty())
    {
        masks = { QStringLiteral("*.cpp"), QStringLiteral("*.h"), QStringLiteral("*.c"), QStringLiteral("*.hpp") };
    }
    m_file_mask->addItems(masks);
    m_file_mask->setEnabled(false);
    mask_row->addWidget(m_use_file_mask);
    mask_row->addWidget(m_file_mask);
    mask_row->addStretch(1);
    filters->content()->addLayout(mask_row, 1, 0, 1, 2);
    m_mask_warning = new QWidget(filters);
    auto* warning_row = new QHBoxLayout(m_mask_warning);
    warning_row->setContentsMargins(30, 0, 0, 0); // GridConstraints indent 3
    warning_row->setSpacing(4);
    auto* warning_icon = new QLabel(m_mask_warning);
    on_theme_changed(warning_icon, [warning_icon]()
                     { warning_icon->setPixmap(c_icon_painter::make_icon(e_icon::warning).pixmap(16, 16)); });
    warning_row->addWidget(warning_icon);
    warning_row->addWidget(new QLabel(tr("File mask is invalid"), m_mask_warning));
    m_mask_warning->setVisible(false);
    filters->content()->addWidget(m_mask_warning, 2, 0, Qt::AlignLeft);
    whole->addWidget(filters);
    whole->addSpacing(5); // Row 4: panel with a 5 px minimum height.
    whole->addStretch(1);
    center()->addWidget(panel);

    connect(m_use_scope, &QCheckBox::toggled, m_scope, &QWidget::setEnabled);
    connect(m_use_file_mask, &QCheckBox::toggled, this,
            [this](bool on)
            {
                m_file_mask->setEnabled(on);
                if (on)
                {
                    m_file_mask->lineEdit()->selectAll();
                    m_file_mask->setFocus();
                }
                update_mask_warning();
            });
    connect(m_file_mask, &QComboBox::editTextChanged, this, &c_layout_directory_dialog::update_mask_warning);

    // LayoutDirectoryDialog / restoreCbsStates.
    m_include_subdirs->setVisible(show_subdirs);
    m_include_subdirs->setEnabled(has_subdirs);
    m_include_subdirs->setChecked(has_subdirs);
    m_optimize_imports->setChecked(last_run_reformat_options::optimize_imports());
    m_rearrange_entries->setChecked(can_rearrange && last_run_reformat_options::last_rearrange_code());
    if (!can_rearrange)
    {
        m_rearrange_entries->setEnabled(false);
        m_rearrange_entries->setToolTip(tr("Rearranging is not available for these file types"));
    }
    m_cleanup_code->setChecked(last_run_reformat_options::code_cleanup());
    m_only_vcs_changed->setEnabled(has_vcs_changes);
    m_only_vcs_changed->setChecked(has_vcs_changes &&
                                   last_run_reformat_options::text_range_type() == e_text_range_type::vcs_changed_text);
    m_run->setFocus();
}

QStringList c_layout_directory_dialog::scope_names()
{
    return { tr("Project Files"), tr("Project Production Files"), tr("Project Test Files"), tr("Open Files"),
             tr("Local Changes") };
}

bool c_layout_directory_dialog::include_subdirectories() const
{
    return m_include_subdirs->isChecked();
}

layout_code_options_t c_layout_directory_dialog::run_options() const
{
    layout_code_options_t options;
    options.range = m_only_vcs_changed->isEnabled() && m_only_vcs_changed->isChecked()
                        ? e_text_range_type::vcs_changed_text
                        : e_text_range_type::whole_file;
    options.optimize_imports = m_optimize_imports->isChecked();
    options.rearrange_code = m_rearrange_entries->isEnabled() && m_rearrange_entries->isChecked();
    options.code_cleanup = m_cleanup_code->isChecked();
    return options;
}

QString c_layout_directory_dialog::search_scope() const
{
    return m_use_scope->isChecked() ? m_scope->currentText() : QString();
}

QString c_layout_directory_dialog::file_mask() const
{
    return m_use_file_mask->isChecked() ? m_file_mask->currentText().trimmed() : QString();
}

bool c_layout_directory_dialog::matches_mask(const QString& mask, const QString& file_name)
{
    bool any_include = false;
    bool included = false;
    for (QString pattern : mask.split(QLatin1Char(','), Qt::SkipEmptyParts))
    {
        pattern = pattern.trimmed();
        const bool exclude = pattern.startsWith(QLatin1Char('!'));
        if (exclude)
        {
            pattern = pattern.mid(1);
        }
        const QRegularExpression regex(QRegularExpression::wildcardToRegularExpression(pattern),
                                       QRegularExpression::CaseInsensitiveOption);
        const bool match = regex.match(file_name).hasMatch();
        if (exclude && match)
        {
            return false;
        }
        if (!exclude)
        {
            any_include = true;
            included = included || match;
        }
    }
    return !any_include || included;
}

void c_layout_directory_dialog::update_mask_warning()
{
    bool valid = true;
    if (m_use_file_mask->isChecked())
    {
        for (QString pattern : m_file_mask->currentText().split(QLatin1Char(','), Qt::SkipEmptyParts))
        {
            pattern = pattern.trimmed();
            if (pattern.startsWith(QLatin1Char('!')))
            {
                pattern = pattern.mid(1);
            }
            valid = valid && QRegularExpression(QRegularExpression::wildcardToRegularExpression(pattern)).isValid() &&
                    pattern.count(QLatin1Char('[')) == pattern.count(QLatin1Char(']'));
        }
    }
    m_mask_warning->setVisible(!valid);
    m_run->setEnabled(valid);
}

void c_layout_directory_dialog::accept()
{
    // The reference stores optimize imports, rearrange and the VCS scope here (not code cleanup).
    const layout_code_options_t options = run_options();
    last_run_reformat_options::save_optimize_imports(options.optimize_imports);
    last_run_reformat_options::save_last_rearrange_code(m_rearrange_entries->isChecked());
    if (m_vcs_enabled)
    {
        last_run_reformat_options::save_process_vcs_changed_text(options.range == e_text_range_type::vcs_changed_text);
    }
    if (m_use_file_mask->isChecked() && !file_mask().isEmpty())
    {
        QSettings settings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
        QStringList masks = settings.value(k_recent_masks).toStringList();
        masks.removeAll(file_mask());
        masks.prepend(file_mask());
        settings.setValue(k_recent_masks, masks.mid(0, 10));
    }
    QDialog::accept();
}

// ---------------------------------------------------------------------------------------------------------------
// c_reformat_files_dialog
// ---------------------------------------------------------------------------------------------------------------

c_reformat_files_dialog::c_reformat_files_dialog(bool has_vcs_changes, bool can_optimize, bool can_rearrange,
                                                 QWidget* parent)
    : c_reformat_dialog_base(tr("Reformat Files"), parent)
{
    auto* panel = new QWidget(this);
    auto* column = new QVBoxLayout(panel);
    column->setContentsMargins(4, 0, 0, 0);
    column->setSpacing(k_vgap);
    column->addWidget(new QLabel(tr("Reformat selected files?"), panel), 0, Qt::AlignLeft);
    m_optimize_imports = make_check(tr("&Optimize imports"), panel);
    m_rearrange_entries = make_check(tr("&Rearrange entries"), panel);
    m_only_changed_text = make_check(tr("Only changes uncommitted to &VCS"), panel);
    m_cleanup_code = make_check(tr("&Cleanup code"), panel);
    for (QCheckBox* box : { m_optimize_imports, m_rearrange_entries, m_only_changed_text, m_cleanup_code })
    {
        column->addWidget(box, 0, Qt::AlignLeft);
    }
    column->addStretch(1);
    center()->addWidget(panel);

    m_only_changed_text->setEnabled(has_vcs_changes);
    m_only_changed_text->setChecked(has_vcs_changes && last_run_reformat_options::text_range_type() ==
                                                           e_text_range_type::vcs_changed_text);
    m_optimize_imports->setEnabled(can_optimize);
    m_optimize_imports->setChecked(can_optimize && last_run_reformat_options::optimize_imports());
    m_cleanup_code->setChecked(last_run_reformat_options::code_cleanup());
    m_rearrange_entries->setChecked(last_run_reformat_options::last_rearrange_code());
    m_rearrange_entries->setEnabled(can_rearrange);
    m_run->setFocus();
}

layout_code_options_t c_reformat_files_dialog::run_options() const
{
    layout_code_options_t options;
    options.range = m_only_changed_text->isEnabled() && m_only_changed_text->isChecked()
                        ? e_text_range_type::vcs_changed_text
                        : e_text_range_type::whole_file;
    options.optimize_imports = m_optimize_imports->isEnabled() && m_optimize_imports->isChecked();
    options.rearrange_code = m_rearrange_entries->isEnabled() && m_rearrange_entries->isChecked();
    options.code_cleanup = m_cleanup_code->isChecked();
    return options;
}

void c_reformat_files_dialog::accept()
{
    const layout_code_options_t options = run_options();
    if (m_optimize_imports->isEnabled())
    {
        last_run_reformat_options::save_optimize_imports(options.optimize_imports);
    }
    last_run_reformat_options::save_code_cleanup(options.code_cleanup);
    if (m_rearrange_entries->isEnabled())
    {
        last_run_reformat_options::save_last_rearrange_code(m_rearrange_entries->isChecked());
    }
    if (m_only_changed_text->isEnabled())
    {
        last_run_reformat_options::save_process_vcs_changed_text(options.range == e_text_range_type::vcs_changed_text);
    }
    QDialog::accept();
}

} // namespace ts_ide
