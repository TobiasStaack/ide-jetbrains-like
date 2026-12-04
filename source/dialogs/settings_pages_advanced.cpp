/**
 * @file dialogs/settings_pages_advanced.cpp
 * @brief Settings › Advanced Settings: searchable, sectioned list of low-level options ("advanced/<key>").
 */
#include "core/icon_painter.h"
#include "core/theme.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_ui.h"
#include "settings_pages_binder.h"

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

/** @brief Kind of control of one advanced option. */
enum class e_adv_kind
{
    check,  ///< Check box.
    number, ///< "Label: [field] suffix".
    combo,  ///< "Label: [combo]".
    note    ///< Section header without captured options.
};

/** @brief One advanced option (exactly as in the reference 2026.3, Settings › Advanced Settings). */
struct advanced_option_t
{
    const char* section; ///< Section title.
    const char* key;     ///< Key below "advanced/".
    const char* label;   ///< Label (check box text or field label).
    const char* comment; ///< Grey help text (may be empty).
    e_adv_kind kind;     ///< Control type.
    int fallback;        ///< Default (bool as 0/1, number value).
    const char* suffix;  ///< Text after a number field, or the default combo item.
};

// Captured from reference 2026.3 (scratchpad settings_ref/349_*.png). Only sections "Angular" .. "Editor" were
// captured.
// TODO: the sections after "Editor" (alphabetical) were not captured; add them once known - never guess.
// TODO: combo boxes show only their captured current value; the other items were not captured.
const advanced_option_t k_options[] = {
    { "Angular", "angular.navigation_popup", "Show navigation popup in editor",
      "Switch quickly between files or sections within an Angular component", e_adv_kind::check, 0, "" },
    { "Appearance", "ui.islands_custom_themes", "Enable Islands UI for custom themes", "Requires restart",
      e_adv_kind::check, 0, "" },
    { "Bookmarks", "bookmarks.only_lines", "Show only line bookmarks in popup", "", e_adv_kind::check, 1, "" },
    { "Bookmarks", "bookmarks.restore_context", "Restore bookmark context on branch switching", "", e_adv_kind::check,
      1, "" },
    { "C++ Projects", "cpp.compiler_info_timeout",
      "Timeout to execute compiler for collecting its information (in seconds):", "", e_adv_kind::number, 60, "" },
    { "C++ Projects", "cpp.show_all_external_sources", "Show all files in External Sources",
      "Show all filesystem contents in External Sources, not just project-referenced directories", e_adv_kind::check, 0,
      "" },
    { "CMake", "cmake.no_auto_reload", "Do not trigger CMake reload automatically",
      "CMake reload will be triggered only when explicitly requested", e_adv_kind::check, 0, "" },
    { "CMake", "cmake.initial_profile_configuration",
      "Perform initial profile configuration when a project is opened for the first time", "", e_adv_kind::check, 1,
      "" },
    { "CMake", "cmake.reload_sequentially", "Reload CMake profiles sequentially",
      "By default, CMake profiles are reloaded in parallel", e_adv_kind::check, 0, "" },
    { "CMake", "cmake.import_presets", "Automatically import CMake Presets:", "Create CMake profiles for presets",
      e_adv_kind::combo, 0, "Configure and Build" },
    { "CMake", "cmake.floating_reload_toolbar",
      "Use floating toolbar to notify when CMake project needs to be reloaded", "", e_adv_kind::check, 1, "" },
    { "CMake", "cmake.exclude_generated", "Exclude generated sources from project files", "", e_adv_kind::check, 0,
      "" },
    { "CMake", "cmake.group_by_folder", "Group CMake run configurations by FOLDER property", "", e_adv_kind::check, 1,
      "" },
    { "CMake", "cmake.pass_python", "Pass Python Interpreter to CMake", "", e_adv_kind::check, 1, "" },
    { "CMake", "cmake.compdb_fallback",
      "Use Compilation Database (compile_commands.json) as a fallback resolve configuration", "", e_adv_kind::check, 1,
      "" },
    { "Code Completion", "completion.cloud_indicator", "Enable code completion indicator for cloud models",
      "The caret will be highlighted during code completion", e_adv_kind::check, 1, "" },
    { "Code Completion", "completion.auto_on_typing", "Enable automatic completion on typing",
      "If disabled, completion suggestions can still be invoked via shortcut", e_adv_kind::check, 1, "" },
    { "Code Completion", "completion.formatting_only_edits", "Suggest formatting-only edits",
      "Include edits that only adjust indentation, spacing, or blank lines", e_adv_kind::check, 0, "" },
    { "Code Review Tools", "review.all_in_one_diff", "All-in-one Diff for Code Reviews",
      "If enabled, all changed files in code reviews are shown in a single scrollable Diff view", e_adv_kind::check, 0,
      "" },
    { "Code Review Tools", "review.increased_margins", "Keep increased margins for Diff threads", "", e_adv_kind::check,
      1, "" },
    { "Container Environments: WSL, Docker", "", "", "", e_adv_kind::note, 0, "" },
    { "Database", "db.search_everywhere_tab", "Show Database tab in Search Everywhere", "", e_adv_kind::check, 0, "" },
    { "Database", "db.reset_above_introspection", "Reset details of objects above the schema introspection level",
      "When on, the introspector drops details of all objects whose level is above their schema's introspection level "
      "down to it.",
      e_adv_kind::check, 1, "" },
    { "Database", "db.classes_tab", "Show Classes tab in Search Everywhere", "Shows Classes tab like in other IDEs",
      e_adv_kind::check, 0, "" },
    { "Database", "db.open_as_table", "Open file as table if detected by scripted loader:",
      "Automatically add \"Data\" tab with table representation if there is a scripted loader for that file",
      e_adv_kind::combo, 0, "Table-first formats" },
    { "Database", "db.related_rows", "Related Rows action behavior:", "", e_adv_kind::combo, 0,
      "Navigate and filter all" },
    { "Debugger", "debugger.recent_expressions", "Maximum number of recent expressions:", "", e_adv_kind::number, 50,
      "" },
    { "Debugger", "debugger.inlay_run_to_cursor", "Show inlay Run to Cursor popup",
      "Note, inlay Run to Cursor is implemented for the new UI only. In the classic UI, the click on line number will "
      "execute Run to Cursor.",
      e_adv_kind::check, 1, "" },
    { "Debugger", "debugger.keep_suspended", "Keep the process suspended after attaching", "", e_adv_kind::check, 0,
      "" },
    { "Debugger", "debugger.gdb_index", "Prepare GDB indexes for debug session", "", e_adv_kind::check, 0, "" },
    { "Debugger", "debugger.highlight_browser_element", "Highlight the current element in browser on caret change",
      "Hold Shift and hover an element to highlight it at any time", e_adv_kind::check, 1, "" },
    { "Dev Containers", "devcontainers.native", "Open devcontainer projects natively", "", e_adv_kind::check, 0, "" },
    { "Dev Containers", "devcontainers.shallow_clone", "Clone sources with --depth=1", "", e_adv_kind::check, 1, "" },
    { "Dev Containers", "devcontainers.auto_backend", "Choose the backend version automatically", "", e_adv_kind::check,
      1, "" },
    { "Dev Containers", "devcontainers.slow_deploy_notification",
      "Display notification if deployment of dev container backend / frontend takes more than 10 sec", "",
      e_adv_kind::check, 1, "" },
    { "Dev Containers", "devcontainers.no_recreate",
      "Use '--no-recreate' when rebuild Docker Compose Dev Container. The Main service will always be recreated.", "",
      e_adv_kind::check, 1, "" },
    { "Docker", "docker.auto_connect", "Connect to Docker automatically at restart", "", e_adv_kind::check, 1, "" },
    { "Docker", "docker.registry_limit", "Image registry entities loading limit:", "", e_adv_kind::number, 100, "" },
    { "Docker", "docker.log_tab_first", "The log tab should be the first tab for the docker container.", "",
      e_adv_kind::check, 1, "" },
    { "Docker", "docker.status_check_delay",
      "The delay between periodic Docker status checks for automatic reconnection:",
      "Set the value to 0 if you want to disable periodic checking of Docker status.", e_adv_kind::number, 3000,
      "milliseconds" },
    { "Docker", "docker.selinux_z", "Apply :z mount option to almost any bind volume for SELinux systems.",
      "This could be dangerous, you should understand what you're doing and read this one first: "
      "<a href=\"https://github.com/moby/moby/issues/30934\">https://github.com/moby/moby/issues/30934</a>",
      e_adv_kind::check, 0, "" },
    { "Docker Toolchain", "docker_toolchain.exec", "Use 'docker exec' to execute short-lived processes", "",
      e_adv_kind::check, 1, "" },
    { "Docker Toolchain", "docker_toolchain.cache",
      "Improve Docker toolchain performance by caching container associations", "", e_adv_kind::check, 1, "" },
    { "Documentation Components", "doc.inline_code", "Basic syntax highlighting of inline code:", "", e_adv_kind::combo,
      0, "As plain code" },
    { "Documentation Components", "doc.multiline_code", "Basic syntax highlighting of multiline code blocks", "",
      e_adv_kind::check, 1, "" },
    { "Documentation Components", "doc.link_highlighting", "Syntax highlighting of links on code elements", "",
      e_adv_kind::check, 0, "" },
    { "Documentation Components", "doc.code_background", "Add background to inline and multiline code blocks", "",
      e_adv_kind::check, 1, "" },
    { "Documentation Components", "doc.quickdoc_modal",
      "Show QuickDoc automatically during code completion in modal dialogs", "", e_adv_kind::check, 0, "" },
    { "Editor", "editor.undo_transparent_caret", "Use undo transparent caret movement", "", e_adv_kind::check, 0, "" },
    { "Editor", "editor.no_copy_line",
      "Don't copy/cut the current line when invoking the Copy or Cut action with no selection", "", e_adv_kind::check,
      0, "" },
    { "Editor", "editor.no_select_copied_line",
      "Don't select the copied line after invoking the Copy action with no selection", "", e_adv_kind::check, 0, "" },
    { "Editor", "editor.paste_line_position", "When pasting a line copied with no selection:", "", e_adv_kind::combo, 0,
      "Paste above the caret line" },
};

struct advanced_row_t
{
    QWidget* widget = nullptr;      ///< Row widget.
    QString text;                   ///< Searchable text.
    QString section;                ///< Section title.
    std::function<bool()> modified; ///< Differs from default.
};

} // namespace

void register_advanced_page(c_settings_dialog* dialog)
{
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
        if (option.kind == e_adv_kind::note)
        {
            continue; // Section header without captured options.
        }
        const QString key = QStringLiteral("advanced/") + QString::fromLatin1(option.key);
        advanced_row_t row;
        row.section = section;
        row.text =
            section + QLatin1Char(' ') + QObject::tr(option.label) + QLatin1Char(' ') + QObject::tr(option.comment);
        auto* w = new QWidget(content);
        auto* wv = new QVBoxLayout(w);
        wv->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        wv->setSpacing(2);
        if (option.kind == e_adv_kind::number)
        {
            auto* h = new QHBoxLayout();
            h->addWidget(new QLabel(QObject::tr(option.label), w));
            auto* spin = new QSpinBox(w);
            spin->setRange(0, 1000000);
            spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            spin->setFixedWidth(64);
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
        else if (option.kind == e_adv_kind::combo)
        {
            auto* h = new QHBoxLayout();
            h->addWidget(new QLabel(QObject::tr(option.label), w));
            auto* combo = new QComboBox(w);
            combo->addItem(QObject::tr(option.suffix));
            binder->combo(combo, key, QObject::tr(option.suffix));
            h->addWidget(combo);
            h->addStretch(1);
            wv->addLayout(h);
            const QString fallback = QObject::tr(option.suffix);
            row.modified = [combo, fallback]() { return combo->currentText() != fallback; };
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
            QLabel* comment = settings_ui::comment_label(
                QObject::tr(option.comment), w, option.kind == e_adv_kind::check ? settings_ui::k_checkbox_indent : 0);
            comment->setOpenExternalLinks(true);
            wv->addWidget(comment);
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
    on_theme_changed(nothing,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         nothing->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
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
    for (const advanced_option_t& option : k_options)
    {
        if (*option.label)
        {
            o.keywords << QObject::tr(option.label);
        }
    }
    bind_options(o, binder);
    dialog->register_page(QObject::tr("Advanced Settings"), page, o);
}

void register_extra_pages(c_settings_dialog* dialog, const QString& project_root)
{
    register_keymap_page(dialog);
    register_plugins_page(dialog);
    register_vcs_pages(dialog, project_root);
    register_ai_pages(dialog);
    register_tools_pages(dialog, project_root);
    register_backup_page(dialog);
    register_advanced_page(dialog);
}

} // namespace ts_ide::settings_pages
