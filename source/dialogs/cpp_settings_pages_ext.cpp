/**
 * @file dialogs/cpp_settings_pages_ext.cpp
 * @brief CLion pages of c_cpp_settings_pages that are mostly stored settings: C/C++ General, Code Generation,
 *        Order of #includes, Toolchains › Custom Compiler, Meson, Coverage, Deployment, Dynamic Analysis Tools,
 *        Embedded Development, Run Targets — plus the bound-control helpers and the page registration in CLion's
 *        order.
 */
#include "dialogs/cpp_settings_pages.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_icons.h"
#include "dialogs/settings_ui.h"

#include "core/theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>
#include <QSettings>
#include <QThread>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

/** @brief Page widget with CLion's top-aligned column layout. */
QWidget* page(QVBoxLayout*& layout)
{
    auto* w = new QWidget();
    layout = new QVBoxLayout(w);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(6);
    return w;
}

/** @brief Form layout used inside sections (left aligned labels, 30 px rows). */
QFormLayout* form(QVBoxLayout* parent, int indent = 0)
{
    QFormLayout* f = settings_ui::form_layout();
    f->setContentsMargins(indent, 0, 0, 0);
    parent->addLayout(f);
    return f;
}

/** @brief "Nothing configured" state centred in a page (CLion's empty list text). */
QWidget* empty_state(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
    return label;
}

/** @brief Built-in "Order of #includes" rows (kind, pattern, description). */
QJsonArray default_include_rules()
{
    auto row = [](const char* kind, const char* pattern, const char* description)
    {
        return QJsonObject { { QStringLiteral("kind"), QString::fromLatin1(kind) },
                             { QStringLiteral("pattern"), QString::fromLatin1(pattern) },
                             { QStringLiteral("description"), QString::fromLatin1(description) } };
    };
    return QJsonArray { row("pch", "", "Precompiled header for the corresponding project"),
                        row("blank", "", ""),
                        row("main", "", "Main header for the current file"),
                        row("blank", "", ""),
                        row("regex", "^<.*", "#include <header>"),
                        row("blank", "", ""),
                        row("regex", "^\".*", "#include \"header\"") };
}

} // namespace

// -------------------------------------------------------------------------------------------------------------
// Bound controls

QCheckBox* c_cpp_settings_pages::bound_check(QWidget* parent, const QString& text, const QString& key, bool fallback)
{
    auto* box = new QCheckBox(text, parent);
    box->setChecked(store().value(key, fallback).toBool());
    m_savers.push_back([box, key](QSettings& s) { s.setValue(key, box->isChecked()); });
    return box;
}

std::vector<QRadioButton*> c_cpp_settings_pages::bound_radios(QWidget* parent, const QStringList& texts,
                                                              const QString& key, int fallback)
{
    std::vector<QRadioButton*> out;
    auto* group = new QButtonGroup(parent);
    const int value = store().value(key, fallback).toInt();
    for (int i = 0; i < texts.size(); ++i)
    {
        auto* r = new QRadioButton(texts[i], parent);
        group->addButton(r, i);
        r->setChecked(i == value);
        out.push_back(r);
    }
    m_savers.push_back([group, key](QSettings& s) { s.setValue(key, qMax(0, group->checkedId())); });
    return out;
}

QLineEdit* c_cpp_settings_pages::bound_line(QWidget* parent, const QString& key, const QString& fallback)
{
    auto* edit = new QLineEdit(store().value(key, fallback).toString(), parent);
    m_savers.push_back([edit, key](QSettings& s) { s.setValue(key, edit->text().trimmed()); });
    return edit;
}

QComboBox* c_cpp_settings_pages::bound_combo(QWidget* parent, const QStringList& items, const QString& key,
                                             const QString& fallback, bool editable)
{
    auto* combo = new QComboBox(parent);
    combo->addItems(items);
    combo->setEditable(editable);
    combo->setCurrentText(store().value(key, fallback).toString());
    m_savers.push_back([combo, key](QSettings& s) { s.setValue(key, combo->currentText()); });
    return combo;
}

// -------------------------------------------------------------------------------------------------------------
// Languages & Frameworks › C/C++ children

void c_cpp_settings_pages::build_language_pages()
{
    // --- General ---
    {
        QVBoxLayout* v = nullptr;
        m_general = page(v);
        v->addWidget(settings_ui::titled_separator(tr("General"), m_general));
        v->addWidget(bound_check(m_general, tr("Show popups for import actions"), QStringLiteral("cpp/import_popups"),
                                 true));
        v->addSpacing(10);
        v->addWidget(settings_ui::titled_separator(tr("Severity of inspections inside template code"), m_general));
        v->addWidget(bound_check(m_general, tr("Treat resolve errors as warnings in template code"),
                                 QStringLiteral("cpp/template_resolve_warnings"), true));
        v->addSpacing(10);
        v->addWidget(settings_ui::titled_separator(tr("Navigation"), m_general));
        QFormLayout* f = form(v);
        f->addRow(tr("Show gutter navigation marks:"),
                  bound_combo(m_general, { tr("All"), tr("Only for current file"), tr("None") },
                              QStringLiteral("cpp/gutter_marks"), tr("All")));
        v->addStretch(1);
    }

    // --- Code Generation ---
    {
        QVBoxLayout* v = nullptr;
        m_codegen = page(v);
        v->addWidget(settings_ui::titled_separator(tr("Bodies of generated functions"), m_codegen));
        auto radio_row = [this, v](const QString& label, const QStringList& texts, const QString& key)
        {
            v->addWidget(new QLabel(label, m_codegen));
            auto* row = new QWidget(m_codegen);
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
            h->setSpacing(16);
            for (QRadioButton* r : bound_radios(row, texts, key, 0))
            {
                h->addWidget(r);
            }
            h->addStretch(1);
            v->addWidget(row);
        };
        radio_row(tr("Default function body:"),
                  { tr("&Leave empty body"), tr("&Return default value"), tr("&Throw std::logic_error"),
                    tr("&Uncompilable code") },
                  QStringLiteral("cpp/codegen/default_body"));
        radio_row(tr("Body of empty constructors and destructors:"),
                  { tr("&Defaulted body"), tr("&Empty body"), tr("&Without body") },
                  QStringLiteral("cpp/codegen/special_body"));
        v->addWidget(bound_check(m_codegen, tr("Call the overridden function from the body of an overriding function"),
                                 QStringLiteral("cpp/codegen/call_overridden"), true));
        v->addWidget(bound_check(m_codegen, tr("Generate default operator implementation"),
                                 QStringLiteral("cpp/codegen/default_operators"), true));
        v->addSpacing(10);
        v->addWidget(settings_ui::titled_separator(tr("Documentation comment template"), m_codegen));
        const std::vector<QRadioButton*> mode =
            bound_radios(m_codegen, { tr("Use the 'doc' live template"), tr("Use the default template:") },
                         QStringLiteral("cpp/codegen/doc_mode"), 1);
        {
            auto* row = new QWidget(m_codegen);
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(0, 0, 0, 0);
            h->addWidget(mode[0]);
            auto* edit = new QLabel(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                        .arg(get_palette().link.name(), tr("Edit")),
                                    row);
            edit->setToolTip(tr("Live templates are edited in Editor › Live Templates"));
            h->addWidget(edit);
            h->addStretch(1);
            v->addWidget(row);
        }
        v->addWidget(mode[1]);
        auto* defaults = new QWidget(m_codegen);
        auto* dv = new QVBoxLayout(defaults);
        dv->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        dv->setSpacing(6);
        QFormLayout* f = settings_ui::form_layout();
        dv->addLayout(f);
        f->addRow(tr("Comment style:"),
                  bound_combo(defaults, { QStringLiteral("/**"), QStringLiteral("/*!"), QStringLiteral("///"),
                                          QStringLiteral("//!") },
                              QStringLiteral("cpp/codegen/comment_style"), QStringLiteral("/**")));
        f->addRow(tr("Template:"), bound_combo(defaults, { QStringLiteral("Doxygen") },
                                               QStringLiteral("cpp/codegen/doc_template"), QStringLiteral("Doxygen")));
        f->addRow(tr("Tag prefix:"),
                  bound_combo(defaults, { QStringLiteral("@param"), QStringLiteral("\\param") },
                              QStringLiteral("cpp/codegen/tag_prefix"), QStringLiteral("@param")));
        dv->addWidget(bound_check(defaults, tr("Add the @brief tag"), QStringLiteral("cpp/codegen/add_brief"), false));
        defaults->setEnabled(mode[1]->isChecked());
        connect(mode[1], &QRadioButton::toggled, defaults, &QWidget::setEnabled);
        v->addWidget(defaults);
        v->addSpacing(10);
        v->addWidget(settings_ui::titled_separator(tr("Header guards and accessors"), m_codegen));
        v->addWidget(bound_check(m_codegen, tr("Use #pragma once instead of #ifndef header guards"),
                                 QStringLiteral("cpp/style/pragma_once"), false));
        QFormLayout* g = form(v);
        g->addRow(tr("Header guard pattern:"),
                  bound_line(m_codegen, QStringLiteral("cpp/style/guard_pattern"),
                             QStringLiteral("${PROJECT_NAME}_${FILE_NAME}_${EXT}")));
        g->addRow(tr("Getter prefix:"), bound_line(m_codegen, QStringLiteral("cpp/style/getter_prefix"),
                                                   QStringLiteral("get")));
        g->addRow(tr("Setter prefix:"), bound_line(m_codegen, QStringLiteral("cpp/style/setter_prefix"),
                                                   QStringLiteral("set")));
        v->addWidget(bound_check(m_codegen, tr("Use snake_case for generated getters and setters (get_value)"),
                                 QStringLiteral("cpp/style/snake_case_accessors"), false));
        v->addStretch(1);
    }

    // --- Order of #includes ---
    {
        QVBoxLayout* v = nullptr;
        m_includes = page(v);
        v->addWidget(settings_ui::titled_separator(tr("Sort include directives"), m_includes));
        v->addWidget(bound_check(m_includes, tr("Preserve existing #include groups during a sort"),
                                 QStringLiteral("cpp/includes/preserve_groups"), true));
        v->addWidget(bound_check(m_includes, tr("Case-sensitive sort"), QStringLiteral("cpp/includes/case_sensitive"),
                                 false));
        v->addWidget(bound_check(m_includes, tr("Group headers by directory"),
                                 QStringLiteral("cpp/includes/group_by_dir"), false));
        v->addWidget(bound_check(m_includes, tr("Put files before folders"),
                                 QStringLiteral("cpp/includes/files_first"), true));
        v->addWidget(new QLabel(tr("Sort order:"), m_includes));
        auto* bar = new QHBoxLayout();
        bar->setSpacing(0);
        QToolButton* add_pattern = settings_icons::tool_button(m_includes, QStringLiteral("add"), tr("Add pattern"));
        QToolButton* add_blank =
            settings_icons::tool_button(m_includes, QStringLiteral("add_file"), tr("Add blank line"));
        QToolButton* remove = settings_icons::tool_button(m_includes, QStringLiteral("remove"), tr("Remove"));
        QToolButton* up = settings_icons::tool_button(m_includes, QStringLiteral("move_up"), tr("Move Up"));
        QToolButton* down = settings_icons::tool_button(m_includes, QStringLiteral("move_down"), tr("Move Down"));
        for (QToolButton* b : { add_pattern, add_blank, remove, up, down })
        {
            bar->addWidget(b);
        }
        bar->addStretch(1);
        v->addLayout(bar);
        m_include_rules = new QTreeWidget(m_includes);
        m_include_rules->setColumnCount(2);
        m_include_rules->setHeaderLabels({ tr("Regex pattern"), tr("Description") });
        m_include_rules->setRootIsDecorated(false);
        m_include_rules->header()->resizeSection(0, 220);
        m_include_rules->setMinimumHeight(170);
        v->addWidget(m_include_rules);
        load_include_rules();
        auto add_row = [this](const QString& kind, const QString& pattern, const QString& description)
        {
            auto* item = new QTreeWidgetItem();
            item->setData(0, Qt::UserRole, kind);
            item->setText(0, pattern);
            item->setText(1, description);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            const int at = m_include_rules->currentItem()
                               ? m_include_rules->indexOfTopLevelItem(m_include_rules->currentItem()) + 1
                               : m_include_rules->topLevelItemCount();
            m_include_rules->insertTopLevelItem(at, item);
            m_include_rules->setCurrentItem(item);
            return item;
        };
        connect(add_pattern, &QToolButton::clicked, this,
                [this, add_row]() { m_include_rules->editItem(add_row(QStringLiteral("regex"), QStringLiteral("^"), {}), 0); });
        connect(add_blank, &QToolButton::clicked, this,
                [this, add_row]()
                {
                    QTreeWidgetItem* item = add_row(QStringLiteral("blank"), tr("Blank line"), {});
                    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                    QFont f = item->font(0);
                    f.setItalic(true);
                    item->setFont(0, f);
                    item->setForeground(0, get_palette().text_muted);
                });
        connect(remove, &QToolButton::clicked, this,
                [this]()
                {
                    QTreeWidgetItem* item = m_include_rules->currentItem();
                    // Built-in rows (precompiled / main header) stay, like CLion.
                    if (item && item->data(0, Qt::UserRole).toString() != QLatin1String("pch") &&
                        item->data(0, Qt::UserRole).toString() != QLatin1String("main"))
                    {
                        delete item;
                    }
                });
        auto move = [this](int delta)
        {
            QTreeWidgetItem* item = m_include_rules->currentItem();
            if (!item)
            {
                return;
            }
            const int from = m_include_rules->indexOfTopLevelItem(item);
            const int to = from + delta;
            if (to < 0 || to >= m_include_rules->topLevelItemCount())
            {
                return;
            }
            m_include_rules->takeTopLevelItem(from);
            m_include_rules->insertTopLevelItem(to, item);
            m_include_rules->setCurrentItem(item);
        };
        connect(up, &QToolButton::clicked, this, [move]() { move(-1); });
        connect(down, &QToolButton::clicked, this, [move]() { move(1); });
        m_savers.push_back(
            [this](QSettings& s)
            {
                QJsonArray rules;
                for (int i = 0; i < m_include_rules->topLevelItemCount(); ++i)
                {
                    const QTreeWidgetItem* item = m_include_rules->topLevelItem(i);
                    const QString kind = item->data(0, Qt::UserRole).toString();
                    rules.append(QJsonObject {
                        { QStringLiteral("kind"), kind },
                        { QStringLiteral("pattern"), kind == QLatin1String("regex") ? item->text(0) : QString() },
                        { QStringLiteral("description"), item->text(1) } });
                }
                s.setValue(QStringLiteral("cpp/includes/rules"), QJsonDocument(rules).toJson(QJsonDocument::Compact));
            });

        v->addSpacing(10);
        v->addWidget(settings_ui::titled_separator(tr("Main source file suffix"), m_includes));
        auto* explain = new QLabel(tr("A header is considered the main header of a source file when their names match "
                                      "after the suffix below is removed from the source file name (e.g. foo_test.cpp "
                                      "→ foo.h)."),
                                   m_includes);
        explain->setWordWrap(true);
        v->addWidget(explain);
        QFormLayout* f = form(v);
        f->addRow(tr("Regular expression for main source file suffix:"),
                  bound_line(m_includes, QStringLiteral("cpp/includes/main_suffix"),
                             QStringLiteral("([-_](test|unittest))?$")));
        v->addWidget(bound_check(m_includes, tr("Consider only quoted includes as potential main headers"),
                                 QStringLiteral("cpp/includes/quoted_main_only"), true));
        v->addStretch(1);
    }
}

void c_cpp_settings_pages::load_include_rules()
{
    QJsonArray rules = QJsonDocument::fromJson(store().value(QStringLiteral("cpp/includes/rules")).toByteArray()).array();
    if (rules.isEmpty())
    {
        rules = default_include_rules();
    }
    m_include_rules->clear();
    for (const QJsonValue& value : rules)
    {
        const QJsonObject o = value.toObject();
        const QString kind = o.value(QStringLiteral("kind")).toString();
        auto* item = new QTreeWidgetItem(m_include_rules);
        item->setData(0, Qt::UserRole, kind);
        item->setText(1, o.value(QStringLiteral("description")).toString());
        if (kind == QLatin1String("regex"))
        {
            item->setText(0, o.value(QStringLiteral("pattern")).toString());
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            continue;
        }
        // Built-in rows are shown in grey italics like CLion.
        item->setText(0, kind == QLatin1String("pch")    ? tr("Precompiled header")
                         : kind == QLatin1String("main") ? tr("Header for the current file")
                                                         : tr("Blank line"));
        QFont f = item->font(0);
        f.setItalic(true);
        item->setFont(0, f);
        item->setForeground(0, get_palette().text_muted);
    }
}

QString c_cpp_settings_pages::includes_fingerprint() const
{
    QStringList parts;
    for (int i = 0; m_include_rules && i < m_include_rules->topLevelItemCount(); ++i)
    {
        const QTreeWidgetItem* item = m_include_rules->topLevelItem(i);
        parts << item->data(0, Qt::UserRole).toString() + QLatin1Char('\x1f') + item->text(0) + QLatin1Char('\x1f') +
                     item->text(1);
    }
    return parts.join(QLatin1Char('\x1e'));
}

// -------------------------------------------------------------------------------------------------------------
// Build, Execution, Deployment extras

void c_cpp_settings_pages::build_extra_build_pages()
{
    // --- Toolchains › Custom Compiler ---
    {
        QVBoxLayout* v = nullptr;
        m_custom_compiler = page(v);
        QCheckBox* use = bound_check(m_custom_compiler, tr("Use custom compiler"),
                                     QStringLiteral("toolchains/custom_compiler"), false);
        v->addWidget(use);
        auto* row = new QWidget(m_custom_compiler);
        auto* f = settings_ui::form_layout();
        row->setLayout(f);
        f->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        QLineEdit* file = nullptr;
        QWidget* field = settings_ui::browse_field(&file, tr("Custom Compiler Configuration"), false, row);
        file->setText(store().value(QStringLiteral("toolchains/custom_compiler_file")).toString());
        m_savers.push_back([file](QSettings& s)
                           { s.setValue(QStringLiteral("toolchains/custom_compiler_file"), file->text().trimmed()); });
        f->addRow(tr("Custom compiler config file:"), field);
        row->setEnabled(use->isChecked());
        connect(use, &QCheckBox::toggled, row, &QWidget::setEnabled);
        v->addWidget(row);
        v->addWidget(settings_ui::comment_label(
            tr("A YAML file that describes compilers unknown to the IDE (predefined macros, include paths, flags)."),
            m_custom_compiler, settings_ui::k_checkbox_indent));
        v->addStretch(1);
    }

    // --- Meson ---
    {
        QVBoxLayout* v = nullptr;
        m_meson = page(v);
        const bool has = !m_root.isEmpty() && QFileInfo::exists(QDir(m_root).filePath(QStringLiteral("meson.build")));
        v->addStretch(1);
        v->addWidget(empty_state(has ? tr("Meson project detected") : tr("No Meson project detected"), m_meson));
        v->addStretch(2);
    }

    // --- Coverage ---
    {
        QVBoxLayout* v = nullptr;
        m_coverage = page(v);
        v->addWidget(new QLabel(tr("When new coverage is gathered:"), m_coverage));
        auto* radios = new QWidget(m_coverage);
        auto* rv = new QVBoxLayout(radios);
        rv->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        for (QRadioButton* r : bound_radios(radios,
                                            { tr("Show options before applying coverage to the editor"),
                                              tr("Do not apply collected coverage"),
                                              tr("Replace active suites with the new one"),
                                              tr("Add to active suites") },
                                            QStringLiteral("coverage/when_gathered"), 0))
        {
            rv->addWidget(r);
        }
        v->addWidget(radios);
        v->addWidget(bound_check(m_coverage, tr("Activate Coverage View"), QStringLiteral("coverage/activate_view"),
                                 true));
        v->addSpacing(10);
        v->addWidget(settings_ui::titled_separator(tr("C/C++"), m_coverage));
        QFormLayout* f = form(v);
        auto tool = [this, f](const QString& label, const QString& key, const QString& placeholder)
        {
            QLineEdit* edit = nullptr;
            QWidget* field = settings_ui::browse_field(&edit, label, false, m_coverage);
            edit->setText(store().value(key).toString());
            edit->setPlaceholderText(placeholder);
            m_savers.push_back([edit, key](QSettings& s) { s.setValue(key, edit->text().trimmed()); });
            f->addRow(label, field);
        };
        tool(tr("gcov:"), QStringLiteral("coverage/gcov"), tr("Detected from the toolchain"));
        tool(tr("llvm-cov:"), QStringLiteral("coverage/llvm_cov"), tr("Detected from the toolchain"));
        tool(tr("llvm-profdata:"), QStringLiteral("coverage/llvm_profdata"), tr("Detected from the toolchain"));
        v->addWidget(bound_check(m_coverage, tr("Use branch coverage"), QStringLiteral("coverage/branch"), false));
        v->addStretch(1);
    }

    // --- Deployment ---
    {
        QVBoxLayout* v = nullptr;
        m_deployment = page(v);
        auto* bar = new QHBoxLayout();
        bar->setSpacing(0);
        QToolButton* add = settings_icons::tool_button(m_deployment, QStringLiteral("add"), tr("Add (Alt+Insert)"));
        add->setEnabled(false);
        bar->addWidget(add);
        bar->addStretch(1);
        v->addLayout(bar);
        v->addStretch(1);
        v->addWidget(empty_state(tr("Please add a web server to configure"), m_deployment));
        v->addStretch(2);
    }

    // --- Dynamic Analysis Tools (+ Valgrind, Sanitizers, Profiler) ---
    {
        QVBoxLayout* v = nullptr;
        m_dynamic = page(v);
        v->addWidget(bound_check(m_dynamic, tr("Show results in the editor gutter"),
                                 QStringLiteral("analysis/gutter"), true));
        v->addStretch(1);

        m_valgrind = page(v);
        QFormLayout* f = form(v);
        {
            QLineEdit* exe = nullptr;
            QWidget* field = settings_ui::browse_field(&exe, tr("Valgrind Executable"), false, m_valgrind);
            exe->setText(store().value(QStringLiteral("analysis/valgrind")).toString());
            exe->setPlaceholderText(tr("Not found"));
            m_savers.push_back([exe](QSettings& s) { s.setValue(QStringLiteral("analysis/valgrind"), exe->text().trimmed()); });
            f->addRow(tr("Valgrind executable:"), field);
        }
        v->addWidget(settings_ui::titled_separator(tr("Memcheck"), m_valgrind));
        QFormLayout* mf = form(v);
        mf->addRow(tr("Analysis options:"),
                   bound_line(m_valgrind, QStringLiteral("analysis/memcheck_options"),
                              QStringLiteral("--leak-check=full --leak-resolution=med --track-origins=yes --vgdb=no")));
        mf->addRow(tr("Suppression files:"), bound_line(m_valgrind, QStringLiteral("analysis/suppressions"), {}));
        v->addStretch(1);

        m_sanitizers = page(v);
        v->addWidget(bound_check(m_sanitizers, tr("Use visual representation for Sanitizer's output"),
                                 QStringLiteral("analysis/sanitizer_visual"), true));
        QFormLayout* sf = form(v);
        sf->addRow(tr("AddressSanitizer:"),
                   bound_line(m_sanitizers, QStringLiteral("analysis/asan"), QStringLiteral("detect_leaks=0")));
        sf->addRow(tr("LeakSanitizer:"), bound_line(m_sanitizers, QStringLiteral("analysis/lsan"), {}));
        sf->addRow(tr("ThreadSanitizer:"), bound_line(m_sanitizers, QStringLiteral("analysis/tsan"), {}));
        sf->addRow(tr("MemorySanitizer:"), bound_line(m_sanitizers, QStringLiteral("analysis/msan"), {}));
        sf->addRow(tr("UndefinedBehaviorSanitizer:"), bound_line(m_sanitizers, QStringLiteral("analysis/ubsan"), {}));
        v->addWidget(settings_ui::comment_label(
            tr("The options are passed in the corresponding *SAN_OPTIONS environment variables."), m_sanitizers));
        v->addStretch(1);

        m_profiler = page(v);
        QFormLayout* pf = form(v);
        auto* freq = bound_line(m_profiler, QStringLiteral("analysis/profiler_frequency"), QStringLiteral("1000"));
        pf->addRow(tr("Sampling frequency (Hz):"), freq);
        pf->addRow(tr("Maximum stack depth:"),
                   bound_line(m_profiler, QStringLiteral("analysis/profiler_depth"), QStringLiteral("128")));
        pf->addRow(tr("Profiler:"), bound_combo(m_profiler,
                                                { tr("Windows Performance Recorder"), QStringLiteral("perf"),
                                                  QStringLiteral("DTrace") },
                                                QStringLiteral("analysis/profiler"),
#ifdef Q_OS_WIN
                                                tr("Windows Performance Recorder")
#else
                                                QStringLiteral("perf")
#endif
                                                    ));
        v->addStretch(1);
    }

    // --- Embedded Development ---
    {
        QVBoxLayout* v = nullptr;
        m_embedded = page(v);
        QFormLayout* f = form(v);
        auto path_row = [this, f](const QString& label, const QString& key)
        {
            QLineEdit* edit = nullptr;
            QWidget* field = settings_ui::browse_field(&edit, label, true, m_embedded);
            edit->setText(store().value(key).toString());
            m_savers.push_back([edit, key](QSettings& s) { s.setValue(key, edit->text().trimmed()); });
            f->addRow(label, field);
        };
        path_row(tr("OpenOCD Location:"), QStringLiteral("embedded/openocd"));
        path_row(tr("STM32CubeMX Location:"), QStringLiteral("embedded/cubemx"));
        v->addStretch(1);
    }

    // --- Run Targets ---
    {
        QVBoxLayout* v = nullptr;
        m_run_targets = page(v);
        auto* bar = new QHBoxLayout();
        bar->setSpacing(0);
        QToolButton* add = settings_icons::tool_button(m_run_targets, QStringLiteral("add"), tr("Add (Alt+Insert)"));
        add->setEnabled(false);
        bar->addWidget(add);
        bar->addStretch(1);
        v->addLayout(bar);
        v->addStretch(1);
        v->addWidget(empty_state(tr("No targets configured"), m_run_targets));
        v->addStretch(2);
    }
}

// -------------------------------------------------------------------------------------------------------------
// Registration (CLion's tree order)

void c_cpp_settings_pages::register_build_pages(c_settings_dialog* dialog, const std::function<void()>& after_toolchains,
                                                const std::function<void()>& register_build_tools)
{
    const QString bed = tr("Build, Execution, Deployment") + QStringLiteral("|");
    auto opts = [this](bool project_level, QStringList keywords = {})
    {
        settings_page_options_t o;
        o.project_level = project_level;
        o.keywords = std::move(keywords);
        o.apply_group = QStringLiteral("cpp");
        o.apply = [this]() { save(); };
        return o;
    };
    dialog->register_page(bed + tr("Toolchains") + QStringLiteral("|") + tr("Custom Compiler"), m_custom_compiler,
                          opts(true, { QStringLiteral("yaml") }));
    if (after_toolchains)
    {
        after_toolchains();
    }
    dialog->register_page(bed + tr("Compilation Database"), m_compdb, opts(true, { QStringLiteral("compile_commands.json") }));
    dialog->register_page(bed + tr("Meson"), m_meson, opts(true));
    {
        settings_page_options_t o = opts(true);
        o.fingerprint = [this]() { return custom_targets_fingerprint(); };
        o.revert = [this]() { revert_custom_targets(); };
        dialog->register_page(bed + tr("Custom Build Targets"), m_custom, o);
    }
    dialog->register_page(bed + tr("Makefile"), m_makefile, opts(true, { QStringLiteral("make") }));
    if (register_build_tools)
    {
        register_build_tools();
    }
    dialog->register_page(bed + tr("Coverage"), m_coverage, opts(true, { QStringLiteral("gcov"), QStringLiteral("llvm-cov") }));
    dialog->register_page(bed + tr("Debugger"), m_debugger, opts(false, { QStringLiteral("breakpoint") }));
    dialog->register_page(bed + tr("Debugger") + QStringLiteral("|") + tr("Data Views"), m_data_views, opts(false));
    dialog->register_page(bed + tr("Debugger") + QStringLiteral("|") + tr("Stepping"), m_stepping, opts(false));
    dialog->register_page(bed + tr("Debugger") + QStringLiteral("|") + tr("Symbol Servers"), m_symbols, opts(false));
    dialog->register_page(bed + tr("Deployment"), m_deployment, opts(true, { QStringLiteral("SFTP"), QStringLiteral("FTP") }));
    dialog->register_page(bed + tr("Dynamic Analysis Tools"), m_dynamic, opts(false));
    dialog->register_page(bed + tr("Dynamic Analysis Tools") + QStringLiteral("|") + tr("Profiler"), m_profiler,
                          opts(false, { QStringLiteral("perf") }));
    dialog->register_page(bed + tr("Dynamic Analysis Tools") + QStringLiteral("|") + tr("Sanitizers"), m_sanitizers,
                          opts(false, { QStringLiteral("ASAN"), QStringLiteral("UBSAN") }));
    dialog->register_page(bed + tr("Dynamic Analysis Tools") + QStringLiteral("|") + tr("Valgrind"), m_valgrind,
                          opts(false, { QStringLiteral("memcheck") }));
    dialog->register_page(bed + tr("Embedded Development"), m_embedded, opts(false, { QStringLiteral("OpenOCD") }));
    dialog->register_page(bed + tr("Run Targets"), m_run_targets, opts(true, { QStringLiteral("WSL"), QStringLiteral("SSH") }));
}

void c_cpp_settings_pages::register_language_pages(c_settings_dialog* dialog)
{
    const QString cpp = tr("Languages & Frameworks") + QStringLiteral("|") + tr("C/C++");
    auto opts = [this](QStringList keywords = {})
    {
        settings_page_options_t o;
        o.project_level = true;
        o.keywords = std::move(keywords);
        o.apply_group = QStringLiteral("cpp");
        o.apply = [this]() { save(); };
        return o;
    };
    dialog->register_page(cpp, m_cpp, opts());
    dialog->register_page(cpp + QStringLiteral("|") + tr("General"), m_general, opts({ tr("gutter"), tr("template") }));
    dialog->register_page(cpp + QStringLiteral("|") + tr("Clang-Tidy"), m_clang_tidy,
                          opts({ QStringLiteral("clang-tidy"), tr("inspections") }));
    dialog->register_page(cpp + QStringLiteral("|") + tr("Clangd"), m_clangd,
                          opts({ QStringLiteral("clangd"), tr("diagnostics") }));
    dialog->register_page(cpp + QStringLiteral("|") + tr("Code Generation"), m_codegen,
                          opts({ tr("doxygen"), tr("pragma once"), tr("header guard"), tr("getter") }));
    {
        settings_page_options_t o = opts({ QStringLiteral("#include"), tr("sort") });
        o.fingerprint = [this]() { return includes_fingerprint(); };
        o.revert = [this]() { load_include_rules(); };
        dialog->register_page(cpp + QStringLiteral("|") + tr("Order of #includes"), m_includes, o);
    }
}

// -------------------------------------------------------------------------------------------------------------
// Static accessors used by the code generators and the language server

cpp_codegen_t cpp_codegen_t::load()
{
    QSettings s = store();
    cpp_codegen_t c;
    c.default_body = s.value(QStringLiteral("cpp/codegen/default_body"), 0).toInt();
    c.special_body = s.value(QStringLiteral("cpp/codegen/special_body"), 0).toInt();
    c.call_overridden = s.value(QStringLiteral("cpp/codegen/call_overridden"), true).toBool();
    c.default_operators = s.value(QStringLiteral("cpp/codegen/default_operators"), true).toBool();
    c.comment_style = s.value(QStringLiteral("cpp/codegen/comment_style"), QStringLiteral("/**")).toString();
    c.tag_prefix = s.value(QStringLiteral("cpp/codegen/tag_prefix"), QStringLiteral("@param")).toString();
    c.add_brief = s.value(QStringLiteral("cpp/codegen/add_brief"), false).toBool();
    c.pragma_once = s.value(QStringLiteral("cpp/style/pragma_once"), false).toBool();
    c.guard_pattern =
        s.value(QStringLiteral("cpp/style/guard_pattern"), QStringLiteral("${PROJECT_NAME}_${FILE_NAME}_${EXT}")).toString();
    c.getter_prefix = s.value(QStringLiteral("cpp/style/getter_prefix"), QStringLiteral("get")).toString();
    c.setter_prefix = s.value(QStringLiteral("cpp/style/setter_prefix"), QStringLiteral("set")).toString();
    c.snake_case_accessors = s.value(QStringLiteral("cpp/style/snake_case_accessors"), false).toBool();
    return c;
}

QProcessEnvironment c_cpp_settings_pages::clangd_environment()
{
    // clangd has no command line switch for extra compiler flags, but it merges a user config.yaml. Write one that
    // holds the Settings › C/C++ › Clangd values (after the user's own config) and point clangd at it.
    QSettings s = store();
    const bool show = s.value(QStringLiteral("cpp/clangd_diagnostics"), true).toBool();
    QStringList flags;
    for (const QString& flag :
         s.value(QStringLiteral("cpp/clangd_flags"), QStringLiteral("-Wno-unused-variable,-Wno-infinite-recursion,"
                                                                    "-Wno-array-bounds,-Wno-return-stack-address"))
             .toString()
             .split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts))
    {
        flags << QStringLiteral("\"%1\"").arg(QString(flag).replace(QLatin1Char('"'), QStringLiteral("\\\"")));
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    const QString var = QStringLiteral("LOCALAPPDATA");
    const QString user_config = QDir(env.value(var)).filePath(QStringLiteral("clangd/config.yaml"));
#else
    const QString var = QStringLiteral("XDG_CONFIG_HOME");
    const QString user_config =
        QDir(env.value(var, QDir::homePath() + QStringLiteral("/.config"))).filePath(QStringLiteral("clangd/config.yaml"));
#endif
    QString yaml;
    if (QFile original(user_config); original.open(QIODevice::ReadOnly))
    {
        yaml = QString::fromUtf8(original.readAll()).trimmed();
        if (!yaml.isEmpty())
        {
            yaml += QStringLiteral("\n---\n");
        }
    }
    if (show && !flags.isEmpty())
    {
        yaml += QStringLiteral("CompileFlags:\n  Add: [%1]\n").arg(flags.join(QStringLiteral(", ")));
    }
    if (!show)
    {
        yaml += QStringLiteral("Diagnostics:\n  Suppress: \"*\"\n");
    }
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                         QStringLiteral("/clangd-config");
    QDir().mkpath(base + QStringLiteral("/clangd"));
    QFile file(base + QStringLiteral("/clangd/config.yaml"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(yaml.toUtf8());
        file.close();
        env.insert(var, QDir::toNativeSeparators(base));
    }
    return env;
}

} // namespace ts_ide
