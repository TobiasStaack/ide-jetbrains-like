/**
 * @file dotnet/dotnet_settings_pages.cpp
 * @brief Implementation of the .NET settings pages.
 *
 * The reference product is not installed here: page layouts and texts follow the reference documentation
 * (Code Style › C# › File Layout, Code Cleanup, Inlay Hints › C#).
 */
#include "dotnet/dotnet_settings_pages.h"
#include "../dialogs/settings_pages_binder.h"
#include "core/icon_painter.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_spec_page.h"
#include "dialogs/settings_ui.h"
#include "widgets/flat_button.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

using settings_pages::binder_ptr;
using settings_pages::c_settings_binder;

namespace
{

/** @brief Settings store. */
QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

/** @brief Small toolbar icon button of the list editors. */
c_flat_button* tool_button(e_icon icon, const QString& tooltip, QWidget* parent)
{
    auto* button = new c_flat_button(icon, {}, e_button_style::ghost, parent);
    button->setFixedSize(26, 26);
    button->setToolTip(tooltip);
    return button;
}

/** @brief Built-in Code Cleanup profiles of the reference. */
std::vector<code_cleanup_profile_t> built_in_profiles()
{
    QStringList all;
    QStringList style;
    for (const auto& [id, text] : code_cleanup_tasks())
    {
        if (!id.startsWith(QLatin1Char('#')))
        {
            all << id;
            if (id != QLatin1String("reformat") && id != QLatin1String("redundancies") &&
                id != QLatin1String("file_layout") && id != QLatin1String("file_header"))
            {
                style << id;
            }
        }
    }
    return { { QObject::tr("Built-in: Full Cleanup"), true, all },
             { QObject::tr("Built-in: Reformat Code"), true, { QStringLiteral("reformat") } },
             { QObject::tr("Built-in: Reformat & Apply Syntax Style"), true,
               style + QStringList { QStringLiteral("reformat") } } };
}

/**
 * @brief Binds a value widget of a spec page to the settings store.
 * @param binder Binder.
 * @param widget Value widget.
 * @param key    Settings key.
 */
void bind_widget(const binder_ptr& binder, QWidget* widget, const QString& key)
{
    if (auto* check = qobject_cast<QCheckBox*>(widget))
    {
        binder->check(check, key, check->isChecked());
    }
    else if (auto* radio = qobject_cast<QRadioButton*>(widget))
    {
        const bool fallback = radio->isChecked();
        const auto load = [radio, key, fallback]() { radio->setChecked(store().value(key, fallback).toBool()); };
        load();
        binder->on_apply([radio, key](QSettings& s) { s.setValue(key, radio->isChecked()); },
                         [radio]() { return QString::number(radio->isChecked()); }, load);
    }
    else if (auto* combo = qobject_cast<QComboBox*>(widget))
    {
        binder->combo(combo, key, combo->currentText());
    }
    else if (auto* spin = qobject_cast<QSpinBox*>(widget))
    {
        binder->number(spin, key, spin->value());
    }
    else if (auto* edit = qobject_cast<QLineEdit*>(widget))
    {
        binder->text(edit, key, edit->text());
    }
}

/**
 * @brief Builds a spec page bound to the settings store.
 * @param text   Transcription (see settings_spec_page.h).
 * @param prefix Key prefix.
 * @param binder Binder.
 * @return Page.
 */
QWidget* spec(const QString& text, const QString& prefix, const binder_ptr& binder)
{
    return spec_page::build(text, prefix, [binder](QWidget* w, const QString& key) { bind_widget(binder, w, key); });
}

/** @brief Default member order of the File Layout patterns. */
QHash<QString, QStringList> default_layouts()
{
    return {
        { QObject::tr("Non-reorderable types"), { QObject::tr("All Members (not reordered)") } },
        { QObject::tr("xUnit.net Test Classes"),
          { QObject::tr("Setup/Teardown Methods"), QObject::tr("All Other Members"), QObject::tr("Test Methods") } },
        { QObject::tr("NUnit Test Fixtures"),
          { QObject::tr("Setup/Teardown Methods"), QObject::tr("All Other Members"), QObject::tr("Test Methods") } },
        { QObject::tr("Default Pattern"),
          { QObject::tr("Public Delegates"), QObject::tr("Public Enums"), QObject::tr("Static Fields and Constants"),
            QObject::tr("Fields"), QObject::tr("Constructors"), QObject::tr("Properties, Indexers"),
            QObject::tr("Interface Implementations"), QObject::tr("All Other Members"), QObject::tr("Nested Types") } },
    };
}

/** @brief Pattern names in the reference order. */
QStringList layout_patterns()
{
    return { QObject::tr("Non-reorderable types"), QObject::tr("xUnit.net Test Classes"),
             QObject::tr("NUnit Test Fixtures"), QObject::tr("Default Pattern") };
}

/**
 * @brief The File Layout tab: patterns on the left, the ordered entries of the selected pattern on the right.
 * @param binder Binder.
 * @return Tab.
 */
QWidget* file_layout_tab(const binder_ptr& binder)
{
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 8, 0, 0);
    auto* intro = new QLabel(QObject::tr("File layout patterns define the order of type members. They are applied "
                                         "by Code Cleanup when the \"Apply file layout\" task is enabled."),
                             page);
    intro->setWordWrap(true);
    v->addWidget(intro);
    auto* split = new QSplitter(Qt::Horizontal, page);
    auto* patterns = new QListWidget(split);
    auto* right = new QWidget(split);
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(8, 0, 0, 0);
    auto* toolbar = new QHBoxLayout();
    auto* add = tool_button(e_icon::plus, QObject::tr("Add Entry"), right);
    auto* remove = tool_button(e_icon::minus, QObject::tr("Remove Entry"), right);
    auto* up = tool_button(e_icon::chevron_up, QObject::tr("Move Up"), right);
    auto* down = tool_button(e_icon::chevron_down, QObject::tr("Move Down"), right);
    for (QWidget* button : { static_cast<QWidget*>(add), static_cast<QWidget*>(remove), static_cast<QWidget*>(up),
                             static_cast<QWidget*>(down) })
    {
        toolbar->addWidget(button);
    }
    toolbar->addStretch();
    rv->addLayout(toolbar);
    auto* entries = new QListWidget(right);
    entries->setDragDropMode(QAbstractItemView::InternalMove);
    rv->addWidget(entries, 1);
    split->addWidget(patterns);
    split->addWidget(right);
    split->setStretchFactor(1, 2);
    v->addWidget(split, 1);

    // Working copy of all patterns; saved on Apply.
    auto model = std::make_shared<QHash<QString, QStringList>>();
    const auto load = [model]()
    {
        const QHash<QString, QStringList> defaults = default_layouts();
        QSettings s = store();
        for (const QString& pattern : layout_patterns())
        {
            model->insert(
                pattern,
                s.value(QStringLiteral("dotnet/file_layout/") + pattern, defaults.value(pattern)).toStringList());
        }
    };
    load();
    for (const QString& pattern : layout_patterns())
    {
        patterns->addItem(new QListWidgetItem(c_icon_painter::make_icon(e_icon::symbol_class), pattern));
    }
    auto current = std::make_shared<QString>();
    const auto store_entries = [entries, model, current]()
    {
        if (current->isEmpty())
        {
            return;
        }
        QStringList list;
        for (int i = 0; i < entries->count(); ++i)
        {
            list << entries->item(i)->text();
        }
        model->insert(*current, list);
    };
    const auto show = [entries, model, current, store_entries](const QString& pattern)
    {
        store_entries();
        *current = pattern;
        entries->clear();
        for (const QString& entry : model->value(pattern))
        {
            entries->addItem(entry);
        }
    };
    QObject::connect(patterns, &QListWidget::currentTextChanged, page, show);
    QObject::connect(entries->model(), &QAbstractItemModel::rowsMoved, page, store_entries);
    QObject::connect(add, &QAbstractButton::clicked, page,
                     [page, entries, store_entries]()
                     {
                         bool ok = false;
                         const QString text = QInputDialog::getItem(
                             page, QObject::tr("Add Entry"), QObject::tr("Members:"),
                             { QObject::tr("Fields"), QObject::tr("Constants"), QObject::tr("Constructors"),
                               QObject::tr("Destructors"), QObject::tr("Events"), QObject::tr("Properties, Indexers"),
                               QObject::tr("Methods"), QObject::tr("Operators"), QObject::tr("Nested Types"),
                               QObject::tr("All Other Members") },
                             0, true, &ok);
                         if (ok && !text.isEmpty())
                         {
                             entries->addItem(text);
                             store_entries();
                         }
                     });
    QObject::connect(remove, &QAbstractButton::clicked, page,
                     [entries, store_entries]()
                     {
                         delete entries->currentItem();
                         store_entries();
                     });
    const auto move = [entries, store_entries](int delta)
    {
        const int row = entries->currentRow();
        if (row < 0 || row + delta < 0 || row + delta >= entries->count())
        {
            return;
        }
        QListWidgetItem* item = entries->takeItem(row);
        entries->insertItem(row + delta, item);
        entries->setCurrentRow(row + delta);
        store_entries();
    };
    QObject::connect(up, &QAbstractButton::clicked, page, [move]() { move(-1); });
    QObject::connect(down, &QAbstractButton::clicked, page, [move]() { move(1); });
    patterns->setCurrentRow(layout_patterns().size() - 1);
    binder->on_apply(
        [model, store_entries](QSettings& s)
        {
            store_entries();
            for (auto it = model->constBegin(); it != model->constEnd(); ++it)
            {
                s.setValue(QStringLiteral("dotnet/file_layout/") + it.key(), it.value());
            }
        },
        [model, store_entries]()
        {
            store_entries();
            QStringList all;
            for (const QString& pattern : layout_patterns())
            {
                all << model->value(pattern).join(QLatin1Char(','));
            }
            return all.join(QLatin1Char(';'));
        },
        [load, patterns, show]()
        {
            load();
            if (patterns->currentItem())
            {
                show(patterns->currentItem()->text());
            }
        });
    return page;
}

/**
 * @brief Editor › Code Style › C#: the language tabs with the reference-only File Layout tab.
 * @param binder Binder.
 * @return Page.
 */
QWidget* csharp_style_page(const binder_ptr& binder)
{
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    auto* tabs = new settings_ui::c_wrapping_tab_widget(page);
    const QString prefix = QStringLiteral("dotnet/style/");
    tabs->addTab(spec(QStringLiteral(R"([ ] Use tab character
Tab size: ¦ {4}
Indent: ¦ {4}
Continuation indent: ¦ {4}
[ ] Keep indents on empty lines
## Nested statements
[x] Indent nested 'using' statements
[x] Indent nested 'fixed' statements
[ ] Indent nested 'lock' statements)"),
                      prefix + QStringLiteral("indents"), binder),
                 QObject::tr("Tabs and Indents"));
    tabs->addTab(spec(QStringLiteral(R"(## Braces layout
Type and namespace declaration: ¦ <*At next line (BSD style)|At end of line (K&R style)|At next line indented (Whitesmiths style)>
Method declaration: ¦ <*At next line (BSD style)|At end of line (K&R style)|At next line indented (Whitesmiths style)>
Lambda and delegate: ¦ <*At next line (BSD style)|At end of line (K&R style)>
Other: ¦ <*At next line (BSD style)|At end of line (K&R style)>
[x] Allow single-line accessor bodies)"),
                      prefix + QStringLiteral("braces"), binder),
                 QObject::tr("Braces Layout"));
    tabs->addTab(spec(QStringLiteral(R"(## 'var' usage in declarations
For built-in types: ¦ <Use explicit type|*Use 'var' when evident|Use 'var'>
For simple types: ¦ <Use explicit type|*Use 'var' when evident|Use 'var'>
Elsewhere: ¦ <Use explicit type|Use 'var' when evident|*Use 'var'>
## Instance members qualification
Use 'this.' qualifier for: ¦ <*Nothing|Fields|Properties|Methods|Events|All members>
## Modifiers
[x] Prefer explicit/implicit private modifier for type members
[ ] Prefer explicit/implicit internal modifier for types
## Code body
Methods and operators: ¦ <*Block body|Expression body|Expression body when possible>
Properties, indexers and events: ¦ <Block body|*Expression body>
## Trailing comma
[ ] Before a new line in multiline lists
[ ] When the last element is not followed by a new line)"),
                      prefix + QStringLiteral("syntax"), binder),
                 QObject::tr("Syntax Style"));
    tabs->addTab(file_layout_tab(binder), QObject::tr("File Layout"));
    v->addWidget(tabs);
    return page;
}

/**
 * @brief Editor › Code Cleanup: profile list, the tasks of the selected profile and the default profile.
 * @param binder Binder.
 * @return Page.
 */
QWidget* code_cleanup_page(const binder_ptr& binder)
{
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 8, 0, 0);
    auto* split = new QSplitter(Qt::Horizontal, page);
    auto* left = new QWidget(split);
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    auto* toolbar = new QHBoxLayout();
    auto* duplicate = tool_button(e_icon::copy, QObject::tr("Duplicate"), left);
    auto* remove = tool_button(e_icon::minus, QObject::tr("Delete"), left);
    toolbar->addWidget(duplicate);
    toolbar->addWidget(remove);
    toolbar->addStretch();
    lv->addLayout(toolbar);
    auto* profiles = new QListWidget(left);
    lv->addWidget(profiles, 1);
    auto* right = new QWidget(split);
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(8, 0, 0, 0);
    auto* note = new QLabel(right);
    note->setWordWrap(true);
    rv->addWidget(note);
    auto* tasks = new QTreeWidget(right);
    tasks->setHeaderHidden(true);
    rv->addWidget(tasks, 1);
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(1, 2);
    v->addWidget(split, 1);
    auto* default_row = new QHBoxLayout();
    default_row->addWidget(new QLabel(QObject::tr("Default profile for silent cleanup:"), page));
    auto* default_combo = new QComboBox(page);
    default_row->addWidget(default_combo);
    default_row->addStretch();
    v->addLayout(default_row);
    auto* run_note = new QLabel(QObject::tr("Run Code Cleanup with Code | Code Cleanup.... The tasks are "
                                            "carried out by \"dotnet format\" (whitespace, style and analyzers)."),
                                page);
    run_note->setWordWrap(true);
    v->addWidget(run_note);

    auto model = std::make_shared<std::vector<code_cleanup_profile_t>>(load_code_cleanup_profiles());
    auto updating = std::make_shared<bool>(false);
    const auto fill_profiles = [profiles, default_combo, model]()
    {
        const QString current = profiles->currentItem() ? profiles->currentItem()->text() : QString();
        profiles->clear();
        const QString selected_default = default_combo->currentText();
        default_combo->clear();
        for (const code_cleanup_profile_t& profile : *model)
        {
            auto* item = new QListWidgetItem(profile.name, profiles);
            if (profile.name == current)
            {
                profiles->setCurrentItem(item);
            }
            default_combo->addItem(profile.name);
        }
        default_combo->setCurrentText(selected_default.isEmpty() ? default_code_cleanup_profile() : selected_default);
        if (!profiles->currentItem() && profiles->count() > 0)
        {
            profiles->setCurrentRow(0);
        }
    };
    const auto show_tasks = [tasks, profiles, model, note, remove, updating]()
    {
        *updating = true;
        tasks->clear();
        const int row = profiles->currentRow();
        if (row < 0 || row >= static_cast<int>(model->size()))
        {
            *updating = false;
            return;
        }
        const code_cleanup_profile_t& profile = (*model)[row];
        note->setText(profile.built_in ? QObject::tr("Built-in profiles cannot be changed. Duplicate a profile to "
                                                     "configure its tasks.")
                                       : QObject::tr("Select the tasks of the profile."));
        remove->setEnabled(!profile.built_in);
        QTreeWidgetItem* group = nullptr;
        for (const auto& [id, text] : code_cleanup_tasks())
        {
            if (id.startsWith(QLatin1Char('#')))
            {
                group = new QTreeWidgetItem(tasks, { text });
                group->setExpanded(true);
                continue;
            }
            auto* item = new QTreeWidgetItem(group, { text });
            item->setData(0, Qt::UserRole, id);
            item->setCheckState(0, profile.tasks.contains(id) ? Qt::Checked : Qt::Unchecked);
            if (profile.built_in)
            {
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            }
        }
        tasks->expandAll();
        *updating = false;
    };
    QObject::connect(profiles, &QListWidget::currentRowChanged, page, show_tasks);
    QObject::connect(tasks, &QTreeWidget::itemChanged, page,
                     [profiles, model, updating](QTreeWidgetItem* item)
                     {
                         const int row = profiles->currentRow();
                         if (*updating || row < 0 || (*model)[row].built_in)
                         {
                             return;
                         }
                         const QString id = item->data(0, Qt::UserRole).toString();
                         QStringList& list = (*model)[row].tasks;
                         list.removeAll(id);
                         if (item->checkState(0) == Qt::Checked)
                         {
                             list << id;
                         }
                     });
    QObject::connect(duplicate, &QAbstractButton::clicked, page,
                     [page, profiles, model, fill_profiles]()
                     {
                         const int row = profiles->currentRow();
                         if (row < 0)
                         {
                             return;
                         }
                         QString name = (*model)[row].name;
                         name.remove(QObject::tr("Built-in: "));
                         bool ok = false;
                         name = QInputDialog::getText(page, QObject::tr("Duplicate Profile"), QObject::tr("Name:"),
                                                      QLineEdit::Normal, name + QObject::tr(" (copy)"), &ok);
                         if (!ok || name.trimmed().isEmpty())
                         {
                             return;
                         }
                         code_cleanup_profile_t copy = (*model)[row];
                         copy.name = name.trimmed();
                         copy.built_in = false;
                         model->push_back(copy);
                         fill_profiles();
                         profiles->setCurrentRow(static_cast<int>(model->size()) - 1);
                     });
    QObject::connect(remove, &QAbstractButton::clicked, page,
                     [profiles, model, fill_profiles]()
                     {
                         const int row = profiles->currentRow();
                         if (row < 0 || (*model)[row].built_in)
                         {
                             return;
                         }
                         model->erase(model->begin() + row);
                         fill_profiles();
                     });
    fill_profiles();
    show_tasks();
    binder->on_apply(
        [model, default_combo](QSettings& s)
        {
            s.beginWriteArray(QStringLiteral("dotnet/cleanup_profiles"));
            int index = 0;
            for (const code_cleanup_profile_t& profile : *model)
            {
                if (profile.built_in)
                {
                    continue;
                }
                s.setArrayIndex(index++);
                s.setValue(QStringLiteral("name"), profile.name);
                s.setValue(QStringLiteral("tasks"), profile.tasks);
            }
            s.endArray();
            s.setValue(QStringLiteral("dotnet/cleanup_default"), default_combo->currentText());
        },
        [model, default_combo]()
        {
            QStringList all;
            for (const code_cleanup_profile_t& profile : *model)
            {
                all << profile.name + QLatin1Char(':') + profile.tasks.join(QLatin1Char(','));
            }
            return all.join(QLatin1Char(';')) + QLatin1Char('|') + default_combo->currentText();
        },
        [model, fill_profiles, show_tasks, default_combo]()
        {
            *model = load_code_cleanup_profiles();
            default_combo->clear();
            fill_profiles();
            show_tasks();
        });
    return page;
}

} // namespace

const std::vector<std::pair<QString, QString>>& code_cleanup_tasks()
{
    static const std::vector<std::pair<QString, QString>> tasks = {
        { QStringLiteral("#csharp"), QStringLiteral("C#") },
        { QStringLiteral("usings"), QObject::tr("Optimize 'using' directives") },
        { QStringLiteral("qualified_references"), QObject::tr("Shorten qualified references") },
        { QStringLiteral("redundancies"), QObject::tr("Remove code redundancies") },
        { QStringLiteral("auto_property"), QObject::tr("Use auto-property, if possible") },
        { QStringLiteral("readonly_field"), QObject::tr("Make field read-only, if possible") },
        { QStringLiteral("modifiers"), QObject::tr("Use explicit or implicit modifier definition for types") },
        { QStringLiteral("sort_modifiers"), QObject::tr("Sort modifiers") },
        { QStringLiteral("var_style"), QObject::tr("Apply 'var' style") },
        { QStringLiteral("this_qualifier"), QObject::tr("Arrange 'this' qualifier") },
        { QStringLiteral("braces"), QObject::tr("Arrange braces") },
        { QStringLiteral("attributes"), QObject::tr("Arrange attributes") },
        { QStringLiteral("trailing_commas"), QObject::tr("Arrange trailing commas") },
        { QStringLiteral("code_body"), QObject::tr("Arrange code body") },
        { QStringLiteral("namespaces"), QObject::tr("Arrange namespaces") },
        { QStringLiteral("null_checking"), QObject::tr("Arrange null checking") },
        { QStringLiteral("#common"), QObject::tr("Common") },
        { QStringLiteral("file_header"), QObject::tr("Update file header") },
        { QStringLiteral("file_layout"), QObject::tr("Apply file layout") },
        { QStringLiteral("reformat"), QObject::tr("Reformat code") },
    };
    return tasks;
}

std::vector<code_cleanup_profile_t> load_code_cleanup_profiles()
{
    std::vector<code_cleanup_profile_t> result = built_in_profiles();
    QSettings s = store();
    const int count = s.beginReadArray(QStringLiteral("dotnet/cleanup_profiles"));
    for (int i = 0; i < count; ++i)
    {
        s.setArrayIndex(i);
        result.push_back(
            { s.value(QStringLiteral("name")).toString(), false, s.value(QStringLiteral("tasks")).toStringList() });
    }
    s.endArray();
    return result;
}

QString default_code_cleanup_profile()
{
    return store().value(QStringLiteral("dotnet/cleanup_default"), QObject::tr("Built-in: Full Cleanup")).toString();
}

std::vector<QStringList> code_cleanup_commands(const code_cleanup_profile_t& profile)
{
    // "dotnet format" has three subcommands; style and analyzer fixes run before whitespace formatting so the
    // final layout is the formatter's.
    std::vector<QStringList> result;
    bool style = false;
    for (const QString& task : profile.tasks)
    {
        style = style || (task != QLatin1String("reformat") && task != QLatin1String("redundancies") &&
                          task != QLatin1String("file_layout") && task != QLatin1String("file_header"));
    }
    if (style)
    {
        result.push_back({ QStringLiteral("style") });
    }
    if (profile.tasks.contains(QStringLiteral("redundancies")))
    {
        result.push_back({ QStringLiteral("analyzers") });
    }
    if (profile.tasks.contains(QStringLiteral("reformat")))
    {
        result.push_back({ QStringLiteral("whitespace") });
    }
    return result;
}

void register_dotnet_settings_pages(c_settings_dialog* dialog)
{
    const auto add =
        [dialog](const QString& path, const std::function<QWidget*(const binder_ptr&)>& make, QStringList keywords)
    {
        auto binder = std::make_shared<c_settings_binder>();
        dialog->register_lazy_page(
            path, [make, binder]() { return make(binder); },
            [&]()
            {
                settings_page_options_t o;
                o.keywords = std::move(keywords);
                settings_pages::bind_options(o, binder);
                return o;
            }());
    };
    const QString editor = QObject::tr("Editor");
    add(editor + QStringLiteral("|") + QObject::tr("Code Style") + QStringLiteral("|C#"), &csharp_style_page,
        { QObject::tr("file layout"), QObject::tr("member order"), QObject::tr("var"), QObject::tr("braces") });
    add(editor + QStringLiteral("|") + QObject::tr("Code Cleanup"), &code_cleanup_page,
        { QObject::tr("profile"), QObject::tr("cleanup"), QObject::tr("dotnet format") });

    // Editor › Inlay Hints › C# in the layout of the reference: one page per hint kind with its visibility mode.
    const QString hints = editor + QStringLiteral("|") + QObject::tr("Inlay Hints") + QStringLiteral("|C#");
    const QString visibility = QStringLiteral(R"(Default visibility: ¦ <*Push-to-Hint|Always show|Never show>
-- Push-to-Hint: press Ctrl twice and hold it to view the hints)");
    const auto spec_page_of = [](const QString& text, const QString& key)
    { return [text, key](const binder_ptr& binder) { return spec(text, key, binder); }; };
    add(hints,
        spec_page_of(QStringLiteral(R"([x] Enable C# inlay hints
-- The hints are provided by the C# language server (inlay hint requests)
## Visibility of the hint kinds
text: Each kind has its own page below with the default visibility and the cases where it is shown.)"),
                     QStringLiteral("dotnet/hints")),
        { QObject::tr("inlay"), QObject::tr("hints") });
    add(hints + QStringLiteral("|") + QObject::tr("Parameter Name Hints"),
        spec_page_of(visibility + QStringLiteral(R"(
## Show parameter name hints for
[x] Literal arguments
[x] 'null' and 'default' arguments
[x] Object creation expressions
[ ] Member access expressions
[ ] Invocation expressions
[ ] Other arguments
## Do not show
[x] When the parameter name matches the argument name
[x] When the method name ends with the parameter name
[x] For methods with a single parameter
[x] For methods with numbered or similar parameter names)"),
                     QStringLiteral("dotnet/hints/parameters")),
        { QObject::tr("parameter") });
    add(hints + QStringLiteral("|") + QObject::tr("Type Name Hints"),
        spec_page_of(visibility + QStringLiteral(R"(
## Show type name hints for
[x] Implicitly typed variables ('var')
[x] Lambda expression parameters
[ ] Lambda expression return types
[x] Pattern matching declarations
[x] Deconstruction declarations
[ ] Linq query range variables
## Do not show
[x] When the type is evident from the usage)"),
                     QStringLiteral("dotnet/hints/types")),
        { QObject::tr("type") });
    add(hints + QStringLiteral("|") + QObject::tr("Type Conversion Hints"),
        spec_page_of(visibility + QStringLiteral(R"(
## Show hints for
[x] Implicit numeric conversions
[x] Implicit user-defined conversions
[ ] Boxing conversions)"),
                     QStringLiteral("dotnet/hints/conversions")),
        { QObject::tr("conversion") });
    add(hints + QStringLiteral("|") + QObject::tr("Tuple Component Name Hints"),
        spec_page_of(visibility + QStringLiteral(R"(
[x] Show tuple component names in tuple literals
[ ] Show component names of deconstructed tuples)"),
                     QStringLiteral("dotnet/hints/tuples")),
        { QObject::tr("tuple") });
    add(hints + QStringLiteral("|") + QObject::tr("Other"),
        spec_page_of(QStringLiteral(R"(## Code Vision
[x] Show usages
[x] Show derived types and implementations
[ ] Show exposing APIs
## Other hints
[x] Show hints for end of long blocks ('// end of class Foo')
Minimal block length: ¦ {20})"),
                     QStringLiteral("dotnet/hints/other")),
        { QObject::tr("code vision") });
}

} // namespace ts_ide
