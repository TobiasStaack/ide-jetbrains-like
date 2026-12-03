/**
 * @file dialogs/settings_pages_advanced.cpp
 * @brief Settings › Advanced Settings: searchable, sectioned list of low-level options ("advanced/<key>").
 */
#include "settings_pages_binder.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_ui.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

#include <map>
#include <memory>

namespace ts_ide::settings_pages
{

namespace
{

/** @brief One advanced option. */
struct advanced_option_t
{
    const char* section; ///< Section title.
    const char* key;     ///< Key below "advanced/".
    const char* label;   ///< Label (check box text or number label).
    const char* comment; ///< Grey help text (may be empty).
    bool is_number;      ///< Number spinner instead of a check box.
    int fallback;        ///< Default (bool as 0/1).
    int minimum;         ///< Spinner minimum.
    int maximum;         ///< Spinner maximum.
    const char* suffix;  ///< Text after the spinner.
};

const advanced_option_t k_options[] = {
    { "Appearance", "ui.compact_tree_indent", "Use compact indents in trees", "", false, 0, 0, 0, "" },
    { "Appearance", "ui.tooltip_delay", "Tooltip initial delay (ms):", "", true, 1200, 0, 10000, "" },
    { "C++ Projects", "cpp.compiler_info_timeout",
      "Timeout to execute compiler for collecting its information (in seconds):", "", true, 60, 1, 3600, "" },
    { "C++ Projects", "cpp.show_all_external_sources", "Show all files in External Sources",
      "Show all filesystem contents in External Sources, not just project-referenced directories", false, 0, 0, 0, "" },
    { "CMake", "cmake.no_auto_reload", "Do not trigger CMake reload automatically",
      "CMake reload will be triggered only when explicitly requested", false, 0, 0, 0, "" },
    { "CMake", "cmake.show_file_api_errors", "Show CMake File API errors in the CMake tool window", "", false, 1, 0, 0,
      "" },
    { "Editor", "editor.line_number_font_delta", "Line number's font delta:",
      "This value determines the increase or decrease in the editor line number font size compared to the editor's "
      "font size",
      true, -1, -5, 5, "points" },
    { "Editor", "editor.max_tabs_closed_history", "Maximum number of recently closed tabs to remember:", "", true, 20, 1,
      200, "" },
    { "Editor", "editor.large_file_mb", "Maximum file size for code insight:", "", true, 2, 1, 100, "MB" },
    { "IDE", "ide.ask_before_exit", "Confirm application exit", "", false, 1, 0, 0, "" },
    { "Language Servers", "lsp.request_timeout", "Language server request timeout (in seconds):", "", true, 30, 1, 600,
      "" },
    { "Language Servers", "lsp.log_traffic", "Log language server traffic to the IDE log", "", false, 0, 0, 0, "" },
    { "Run/Debug", "run.max_console_lines", "Maximum number of lines in the run console:", "", true, 100000, 1000,
      10000000, "" },
    { "Run/Debug", "run.stop_timeout", "Process termination timeout (in milliseconds):", "", true, 1500, 100, 60000, "" },
    { "Terminal", "terminal.scrollback", "Terminal scrollback buffer size (lines):", "", true, 10000, 100, 1000000, "" },
    { "Version Control", "vcs.log_page_size", "Number of commits loaded per page in the Git log:", "", true, 1000, 100,
      100000, "" },
    { "Version Control", "vcs.show_ignored", "Show ignored files in the Commit tool window", "", false, 0, 0, 0, "" },
};

struct advanced_row_t
{
    QWidget* widget = nullptr;  ///< Row widget.
    QString text;               ///< Searchable text.
    QString section;            ///< Section title.
    std::function<bool()> modified; ///< Differs from default.
};

} // namespace

void register_advanced_page(c_settings_dialog* dialog)
{
    const palette_t& pal = get_palette();
    auto binder = std::make_shared<c_settings_binder>();
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto* header = new QHBoxLayout();
    auto* search = new QLineEdit(page);
    search->setPlaceholderText(QObject::tr("Search advanced settings"));
    search->setClearButtonEnabled(true);
    search->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    header->addWidget(search, 1);
    auto* modified_only = new QCheckBox(QObject::tr("Show modified only"), page);
    header->addWidget(modified_only);
    v->addLayout(header);

    auto* content = new QWidget(page);
    auto* cv = new QVBoxLayout(content);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(6);
    auto rows = std::make_shared<std::vector<advanced_row_t>>();
    std::map<QString, QWidget*> separators;
    QString last_section;
    for (const advanced_option_t& option : k_options)
    {
        const QString section = QObject::tr(option.section);
        if (section != last_section)
        {
            QWidget* sep = settings_ui::titled_separator(section, content);
            cv->addWidget(sep);
            separators[section] = sep;
            last_section = section;
        }
        const QString key = QStringLiteral("advanced/") + QString::fromLatin1(option.key);
        advanced_row_t row;
        row.section = section;
        row.text = section + QLatin1Char(' ') + QObject::tr(option.label) + QLatin1Char(' ') + QObject::tr(option.comment);
        auto* w = new QWidget(content);
        auto* wv = new QVBoxLayout(w);
        wv->setContentsMargins(0, 0, 0, 0);
        wv->setSpacing(2);
        if (option.is_number)
        {
            auto* h = new QHBoxLayout();
            h->addWidget(new QLabel(QObject::tr(option.label), w));
            auto* spin = new QSpinBox(w);
            spin->setRange(option.minimum, option.maximum);
            binder->number(spin, key, option.fallback);
            h->addWidget(spin);
            if (*option.suffix)
            {
                h->addWidget(new QLabel(QObject::tr(option.suffix), w));
            }
            h->addStretch(1);
            wv->addLayout(h);
            const int fallback = option.fallback;
            row.modified = [spin, fallback]() { return spin->value() != fallback; };
        }
        else
        {
            auto* box = new QCheckBox(QObject::tr(option.label), w);
            binder->check(box, key, option.fallback != 0);
            wv->addWidget(box);
            const bool fallback = option.fallback != 0;
            row.modified = [box, fallback]() { return box->isChecked() != fallback; };
        }
        if (*option.comment)
        {
            wv->addWidget(settings_ui::comment_label(QObject::tr(option.comment), w,
                                                     option.is_number ? 0 : settings_ui::k_checkbox_indent));
        }
        cv->addWidget(w);
        row.widget = w;
        rows->push_back(row);
    }
    cv->addStretch(1);
    auto* scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);
    v->addWidget(scroll, 1);
    auto* nothing = new QLabel(QObject::tr("Nothing to show"), page);
    nothing->setAlignment(Qt::AlignCenter);
    nothing->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    nothing->hide();
    v->addWidget(nothing, 1);

    auto filter = [rows, separators, search, modified_only, scroll, nothing]()
    {
        const QString text = search->text().trimmed();
        std::map<QString, bool> visible_sections;
        bool any = false;
        for (advanced_row_t& row : *rows)
        {
            const bool show = (text.isEmpty() || row.text.contains(text, Qt::CaseInsensitive)) &&
                              (!modified_only->isChecked() || row.modified());
            row.widget->setVisible(show);
            visible_sections[row.section] |= show;
            any |= show;
        }
        for (const auto& [section, sep] : separators)
        {
            sep->setVisible(visible_sections[section]);
        }
        scroll->setVisible(any);
        nothing->setVisible(!any);
    };
    QObject::connect(search, &QLineEdit::textChanged, page, filter);
    QObject::connect(modified_only, &QCheckBox::toggled, page, filter);

    settings_page_options_t o;
    o.description = QObject::tr("Configure low-level settings.");
    for (const advanced_option_t& option : k_options)
    {
        o.keywords << QObject::tr(option.label);
    }
    bind_options(o, binder);
    dialog->register_page(QObject::tr("Advanced Settings"), page, o);
}

void register_extra_pages(c_settings_dialog* dialog, const QString& project_root)
{
    register_keymap_page(dialog);
    register_plugins_page(dialog);
    register_vcs_pages(dialog, project_root);
    register_tools_pages(dialog, project_root);
    register_advanced_page(dialog);
}

} // namespace ts_ide::settings_pages
