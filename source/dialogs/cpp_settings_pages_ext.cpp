/**
 * @file dialogs/cpp_settings_pages_ext.cpp
 * @brief reference pages of c_cpp_settings_pages that are mostly stored settings: C/C++ General, Code Generation,
 *        Order of #includes, Toolchains › Custom Compiler, Meson, Coverage, Deployment, Dynamic Analysis Tools,
 *        Embedded Development, Run Targets — plus the bound-control helpers and the page registration in the reference
 *        order.
 */
#include "dialogs/cpp_settings_pages.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_icons.h"
#include "dialogs/settings_pages_misc.h"
#include "dialogs/settings_ui.h"

#include "core/theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QProcessEnvironment>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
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

/** @brief Page widget with the reference top-aligned column layout. */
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

/** @brief "Nothing configured" state centred in a page (the reference empty list text). */
QWidget* empty_state(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setAlignment(Qt::AlignCenter);
    on_theme_changed(label, [=]()
                     { label->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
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
    return QJsonArray { row("pch", "", "Precompiled header for the corresponding project (if available)"),
                        row("blank", "", ""),
                        row("main", "", "Main header for the current file"),
                        row("blank", "", ""),
                        row("regex", "^<.*", "#include <header>"),
                        row("blank", "", ""),
                        row("regex", "^\".*", "#include \"header\""),
                        row("blank", "", ""),
                        row("other", "", "Headers that do not match any pattern") };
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
        v->addWidget(
            bound_check(m_general, tr("Show popups for import actions"), QStringLiteral("cpp/import_popups"), true));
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
            auto* h = new QVBoxLayout(row);
            h->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
            h->setSpacing(4);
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
            auto* edit = new QLabel(row);
            on_theme_changed(edit,
                             [=]()
                             {
                                 edit->setText(
                                     QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                         .arg(get_palette().link.name(), tr("Edit")));
                             });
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
        f->addRow(
            tr("Comment style:"),
            bound_combo(defaults,
                        { QStringLiteral("/**"), QStringLiteral("/*!"), QStringLiteral("///"), QStringLiteral("//!") },
                        QStringLiteral("cpp/codegen/comment_style"), QStringLiteral("/**")));
        f->addRow(tr("Template:"), bound_combo(defaults, { QStringLiteral("Doxygen") },
                                               QStringLiteral("cpp/codegen/doc_template"), QStringLiteral("Doxygen")));
        f->addRow(tr("Tag prefix:"), bound_combo(defaults, { QStringLiteral("@param"), QStringLiteral("\\param") },
                                                 QStringLiteral("cpp/codegen/tag_prefix"), QStringLiteral("@param")));
        dv->addWidget(bound_check(defaults, tr("Add the @brief tag"), QStringLiteral("cpp/codegen/add_brief"), false));
        defaults->setEnabled(mode[1]->isChecked());
        connect(mode[1], &QRadioButton::toggled, defaults, &QWidget::setEnabled);
        v->addWidget(defaults);
        v->addSpacing(10);
        // reference has no header guard / accessor naming options here (cpp_codegen_t keeps reading the old keys with
        // their defaults); the section below is the reference "Other options" (capture 255).
        v->addWidget(settings_ui::titled_separator(tr("Other options"), m_codegen));
        v->addWidget(bound_check(m_codegen, tr("Declare converting constructors 'explicit'"),
                                 QStringLiteral("cpp/codegen/explicit_converting"), true));
        v->addWidget(bound_check(m_codegen, tr("Keep default arguments when generating an overriding function"),
                                 QStringLiteral("cpp/codegen/keep_default_args"), false));
        v->addStretch(1);
    }

    // --- Order of #includes ---
    {
        QVBoxLayout* v = nullptr;
        m_includes = page(v);
        v->addWidget(settings_ui::titled_separator(tr("Sort include directives"), m_includes));
        v->addWidget(bound_check(m_includes, tr("Preserve existing #include groups during a sort"),
                                 QStringLiteral("cpp/includes/preserve_groups"), true));
        v->addWidget(
            bound_check(m_includes, tr("Case-sensitive sort"), QStringLiteral("cpp/includes/case_sensitive"), false));
        v->addWidget(bound_check(m_includes, tr("Group headers by directory"),
                                 QStringLiteral("cpp/includes/group_by_dir"), false));
        v->addWidget(
            bound_check(m_includes, tr("Put files before folders"), QStringLiteral("cpp/includes/files_first"), true));
        v->addWidget(new QLabel(tr("Sort order:"), m_includes));
        auto* bar = new QHBoxLayout();
        bar->setSpacing(0);
        QToolButton* add_pattern = settings_icons::tool_button(m_includes, QStringLiteral("add"), tr("Add pattern"));
        QToolButton* add_blank = settings_icons::tool_button(m_includes, QStringLiteral("add"), tr("Add blank line"));
        QToolButton* remove = settings_icons::tool_button(m_includes, QStringLiteral("remove"), tr("Remove"));
        QToolButton* up = settings_icons::tool_button(m_includes, QStringLiteral("move_up"), tr("Move Up"));
        QToolButton* down = settings_icons::tool_button(m_includes, QStringLiteral("move_down"), tr("Move Down"));
        for (QToolButton* b : { add_pattern, add_blank, remove, up, down })
        {
            // reference shows icon + text buttons here ("+ Add pattern  + Add blank line  — Remove  ↑ Move Up …").
            b->setText(b->toolTip());
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            b->setMinimumSize(0, 22);
            b->setMaximumSize(QWIDGETSIZE_MAX, 22);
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
        connect(add_pattern, &QToolButton::clicked, this, [this, add_row]()
                { m_include_rules->editItem(add_row(QStringLiteral("regex"), QStringLiteral("^"), {}), 0); });
        connect(add_blank, &QToolButton::clicked, this,
                [this, add_row]()
                {
                    QTreeWidgetItem* item = add_row(QStringLiteral("blank"), tr("Blank line"), {});
                    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                    QFont f = item->font(0);
                    f.setItalic(true);
                    item->setFont(0, f);
                    set_themed_foreground(item, 0, &palette_t::text_muted);
                });
        connect(remove, &QToolButton::clicked, this,
                [this]()
                {
                    QTreeWidgetItem* item = m_include_rules->currentItem();
                    // Built-in rows (precompiled / main header) stay, like the reference.
                    const QString kind = item ? item->data(0, Qt::UserRole).toString() : QString();
                    if (item && kind != QLatin1String("pch") && kind != QLatin1String("main") &&
                        kind != QLatin1String("other"))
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
        auto* explain = new QLabel(tr("Specify a regular expression of suffixes that are allowed in the "
                                      "file-to-main-include mapping.\nA partial match is done, so that \"\" means "
                                      "\"arbitrary suffix\", and \"$\" means \"no suffix\".\nFor example, if "
                                      "configured to \"(_test)?$\", then a header a.h would be seen as the \"main\" "
                                      "include in both a.cc and a_test.cc."),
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
    QJsonArray rules =
        QJsonDocument::fromJson(store().value(QStringLiteral("cpp/includes/rules")).toByteArray()).array();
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
        // Built-in rows are shown in grey italics like the reference.
        item->setText(0, kind == QLatin1String("pch")     ? tr("Precompiled header")
                         : kind == QLatin1String("main")  ? tr("Header for the current file")
                         : kind == QLatin1String("other") ? tr("Other headers")
                                                          : tr("Blank line"));
        QFont df = item->font(1);
        df.setItalic(kind != QLatin1String("blank"));
        item->setFont(1, df);
        set_themed_foreground(item, 1, &palette_t::text_muted);
        QFont f = item->font(0);
        f.setItalic(true);
        item->setFont(0, f);
        set_themed_foreground(item, 0, &palette_t::text_muted);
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
    // The other Build, Execution, Deployment pages are transcribed from the reference captures in
    // dialogs/settings_pages_misc.cpp and registered from register_build_pages().
}

// -------------------------------------------------------------------------------------------------------------
// Registration (the reference tree order)

void c_cpp_settings_pages::register_build_pages(c_settings_dialog* dialog,
                                                const std::function<void()>& after_toolchains,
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
    extra_pages::custom_compiler(dialog, m_root);
    if (after_toolchains)
    {
        after_toolchains();
    }
    extra_pages::cmake_children(dialog);
    dialog->register_page(bed + tr("Compilation Database"), m_compdb,
                          opts(true, { QStringLiteral("compile_commands.json") }));
    extra_pages::meson(dialog, m_root);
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
    extra_pages::after_makefile(dialog);
    extra_pages::after_build_tools(dialog);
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
    extra_pages::languages(dialog);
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
        s.value(QStringLiteral("cpp/style/guard_pattern"), QStringLiteral("${PROJECT_NAME}_${FILE_NAME}_${EXT}"))
            .toString();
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
    const QString user_config = QDir(env.value(var, QDir::homePath() + QStringLiteral("/.config")))
                                    .filePath(QStringLiteral("clangd/config.yaml"));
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
    const QString base =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/clangd-config");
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
