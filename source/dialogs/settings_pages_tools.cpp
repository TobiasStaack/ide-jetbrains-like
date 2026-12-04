/**
 * @file dialogs/settings_pages_tools.cpp
 * @brief Settings › Tools: group page, Actions on Save, External Tools and Terminal.
 */
#include "core/icon_painter.h"
#include "core/theme.h"
#include "core/user_prefs.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_pages_misc.h"
#include "dialogs/settings_ui.h"
#include "settings_pages_binder.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <memory>

namespace ts_ide::settings_pages
{

namespace
{

QVBoxLayout* page_layout(QWidget* page)
{
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    return v;
}

QWidget* row(QWidget* parent, const QString& label, std::initializer_list<QWidget*> widgets, bool stretch = true,
             int indent = 0)
{
    auto* w = new QWidget(parent);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(indent, 0, 0, 0);
    h->setSpacing(8);
    if (!label.isEmpty())
    {
        h->addWidget(new QLabel(label, w));
    }
    for (QWidget* child : widgets)
    {
        child->setParent(w);
        h->addWidget(child, stretch ? 0 : 1);
    }
    if (stretch)
    {
        h->addStretch(1);
    }
    return w;
}

QToolButton* tool_button(QWidget* parent, e_icon icon, const QString& tip)
{
    auto* b = new QToolButton(parent);
    b->setIcon(c_icon_painter::make_icon(icon));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    return b;
}

// --- Actions on Save -------------------------------------------------------------------------------------------

QWidget* make_actions_on_save_page(const binder_ptr& b)
{
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);
    auto* tree = new QTreeWidget(page);
    tree->setColumnCount(2);
    tree->setHeaderLabels({ QObject::tr("Action"), QObject::tr("Activated On") });
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->setRootIsDecorated(false);
    on_theme_changed(tree,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         tree->setStyleSheet(
                             QStringLiteral("QTreeWidget { border: 1px solid %1; }").arg(pal.separator.name()));
                     });

    // Rows as in the reference (capture 320): check box (or plain text for integrations that are off), grey comment
    // below, option links on the right, "Any save" in the second column.
    auto add = [&](const QString& text, const QString& key, const QString& comment, const QString& links, bool has_box)
    {
        auto* item = new QTreeWidgetItem(tree);
        auto* cell = new QWidget(tree);
        auto* h = new QHBoxLayout(cell);
        h->setContentsMargins(4, 4, 8, 4);
        auto* col = new QVBoxLayout();
        col->setSpacing(1);
        if (has_box)
        {
            auto* box = new QCheckBox(text, cell);
            box->setEnabled(!key.isEmpty());
            if (!key.isEmpty())
            {
                b->check(box, key, false);
            }
            col->addWidget(box);
        }
        else
        {
            auto* label = new QLabel(text, cell);
            label->setContentsMargins(settings_ui::k_checkbox_indent - 4, 0, 0, 0);
            col->addWidget(label);
        }
        if (!comment.isEmpty())
        {
            QLabel* c = settings_ui::comment_label(comment, cell, settings_ui::k_checkbox_indent - 4);
            col->addWidget(c);
        }
        h->addLayout(col);
        h->addStretch(1);
        if (!links.isEmpty())
        {
            auto* l = new QLabel(links, cell);
            on_theme_changed(l,
                             [=]()
                             {
                                 const palette_t& pal = get_palette();
                                 l->setStyleSheet(QStringLiteral("color: %1;").arg(pal.link.name()));
                             });
            h->addWidget(l);
        }
        tree->setItemWidget(item, 0, cell);
        item->setText(1, QObject::tr("Any save"));
        set_themed_foreground(item, 1, &palette_t::text_muted);
        item->setSizeHint(0, QSize(0, comment.isEmpty() ? 32 : 40));
    };
    add(QObject::tr("Reformat code"), QStringLiteral("on_save/reformat"), QString(),
        QObject::tr("All file types ▾    Whole file ▾"), true);
    add(QObject::tr("Optimize imports"), QStringLiteral("on_save/optimize_imports"), QString(),
        QObject::tr("All file types ▾"), true);
    add(QObject::tr("Rearrange code"), QStringLiteral("on_save/rearrange"), QString(), QString(), true);
    add(QObject::tr("Run code cleanup"), QStringLiteral("on_save/cleanup"),
        QObject::tr("Applies fixes from the code cleanup inspections"), QObject::tr("Project Profile ▾"), true);
    add(QObject::tr("Run stylelint --fix"), QString(), QObject::tr("Stylelint integration disabled"), QString(), false);
    add(QObject::tr("Run eslint --fix"), QString(), QObject::tr("ESLint integration disabled"), QString(), false);
    add(QObject::tr("Run Prettier"), QString(), QObject::tr("Prettier integration disabled"), QString(), false);
    add(QObject::tr("Upload to default server"), QStringLiteral("on_save/upload"),
        QObject::tr("Default server is not configured"), QString(), true);
    add(QObject::tr("Update copyright notice"), QString(), QObject::tr("No copyright is configured"),
        QObject::tr("Configure..."), false);
    v->addWidget(tree, 1);
    auto* autosave = new QLabel(page);
    on_theme_changed(autosave,
                     [=]()
                     {
                         autosave->setText(
                             QStringLiteral("<a href='x' style='color:%1;text-decoration:none'>%2</a>")
                                 .arg(get_palette().link.name(), QObject::tr("Configure autosave options...")));
                     });
    v->addWidget(autosave);
    return page;
}

// --- External Tools --------------------------------------------------------------------------------------------

/** @brief "Create Tool" / "Edit Tool" dialog. */
bool edit_tool(external_tool_t& tool, QWidget* parent, bool create)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(create ? QObject::tr("Create Tool") : QObject::tr("Edit Tool"));
    dialog.setMinimumWidth(560);
    auto* v = new QVBoxLayout(&dialog);
    QFormLayout* form = settings_ui::form_layout();
    auto* name = new QLineEdit(tool.name, &dialog);
    auto* group = new QComboBox(&dialog);
    group->setEditable(true);
    group->addItem(QObject::tr("External Tools"));
    group->setCurrentText(tool.group.isEmpty() ? QObject::tr("External Tools") : tool.group);
    auto* description = new QLineEdit(tool.description, &dialog);
    form->addRow(QObject::tr("Name:"), name);
    form->addRow(QObject::tr("Group:"), group);
    form->addRow(QObject::tr("Description:"), description);
    v->addLayout(form);
    v->addWidget(settings_ui::titled_separator(QObject::tr("Tool Settings"), &dialog));
    QFormLayout* tool_form = settings_ui::form_layout();
    QLineEdit* program = nullptr;
    tool_form->addRow(QObject::tr("Program:"),
                      settings_ui::browse_field(&program, QObject::tr("Program"), false, &dialog));
    program->setText(tool.program);
    QLineEdit* arguments = nullptr;
    tool_form->addRow(QObject::tr("Arguments:"),
                      settings_ui::expandable_field(&arguments, QObject::tr("Arguments"), &dialog));
    arguments->setText(tool.arguments);
    QLineEdit* directory = nullptr;
    tool_form->addRow(QObject::tr("Working directory:"),
                      settings_ui::browse_field(&directory, QObject::tr("Working Directory"), true, &dialog));
    directory->setText(tool.working_directory);
    v->addLayout(tool_form);
    // Macro insertion like the reference' "Insert Macro..." buttons.
    auto* macros = new QToolButton(&dialog);
    macros->setText(QObject::tr("Insert Macro..."));
    macros->setPopupMode(QToolButton::InstantPopup);
    auto* macro_menu = new QMenu(macros);
    for (const char* m :
         { "$FilePath$", "$FileDir$", "$FileName$", "$FileNameWithoutExtension$", "$ProjectFileDir$", "$LineNumber$",
           "$ColumnNumber$", "$SelectedText$", "$CMakeCurrentBuildDir$", "$CMakeCurrentProductFile$" })
    {
        const QString macro = QString::fromLatin1(m);
        QObject::connect(macro_menu->addAction(macro), &QAction::triggered, &dialog,
                         [arguments, macro]() { arguments->insert(macro); });
    }
    macros->setMenu(macro_menu);
    v->addWidget(row(&dialog, QString(), { macros }));
    v->addWidget(settings_ui::titled_separator(QObject::tr("Advanced Options"), &dialog));
    auto* sync = new QCheckBox(QObject::tr("Synchronize files after execution"), &dialog);
    sync->setChecked(tool.synchronize);
    v->addWidget(sync);
    auto* console = new QCheckBox(QObject::tr("Open console for tool output"), &dialog);
    console->setChecked(tool.open_console);
    v->addWidget(console);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    v->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto validate = [name, program, buttons]()
    {
        buttons->button(QDialogButtonBox::Ok)
            ->setEnabled(!name->text().trimmed().isEmpty() && !program->text().trimmed().isEmpty());
    };
    QObject::connect(name, &QLineEdit::textChanged, &dialog, validate);
    QObject::connect(program, &QLineEdit::textChanged, &dialog, validate);
    validate();
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }
    tool.name = name->text().trimmed();
    tool.group = group->currentText().trimmed();
    tool.description = description->text();
    tool.program = program->text().trimmed();
    tool.arguments = arguments->text();
    tool.working_directory = directory->text().trimmed();
    tool.synchronize = sync->isChecked();
    tool.open_console = console->isChecked();
    return true;
}

QWidget* make_external_tools_page(settings_page_options_t& options)
{
    auto tools = std::make_shared<std::vector<external_tool_t>>(external_tools::load());
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);
    auto* panel = new QWidget(page);
    panel->setObjectName(QStringLiteral("ext_panel"));
    on_theme_changed(panel,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         panel->setStyleSheet(
                             QStringLiteral("#ext_panel { border: 1px solid %1; }").arg(pal.separator.name()));
                     });
    auto* pv = new QVBoxLayout(panel);
    pv->setContentsMargins(1, 1, 1, 1);
    pv->setSpacing(0);
    auto* bar = new QHBoxLayout();
    bar->setContentsMargins(4, 2, 4, 2);
    QToolButton* add = tool_button(panel, e_icon::plus, QObject::tr("Add"));
    QToolButton* remove = tool_button(panel, e_icon::minus, QObject::tr("Remove"));
    QToolButton* edit = tool_button(panel, e_icon::edit, QObject::tr("Edit"));
    QToolButton* up = tool_button(panel, e_icon::chevron_up, QObject::tr("Move Up"));
    QToolButton* down = tool_button(panel, e_icon::chevron_down, QObject::tr("Move Down"));
    QToolButton* copy = tool_button(panel, e_icon::copy, QObject::tr("Copy"));
    for (QToolButton* b : { add, remove, edit, up, down, copy })
    {
        bar->addWidget(b);
    }
    bar->addStretch(1);
    pv->addLayout(bar);
    auto* tree = new QTreeWidget(panel);
    tree->setHeaderHidden(true);
    tree->setFrameShape(QFrame::NoFrame);
    pv->addWidget(tree, 1);
    auto* empty = new QLabel(QObject::tr("No external tools configured"), panel);
    empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(empty,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         empty->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    pv->addWidget(empty, 1);
    v->addWidget(panel, 1);

    auto rebuild = [tools, tree, empty](int select)
    {
        tree->clear();
        QHash<QString, QTreeWidgetItem*> groups;
        QTreeWidgetItem* selected = nullptr;
        for (size_t i = 0; i < tools->size(); ++i)
        {
            const external_tool_t& t = (*tools)[i];
            const QString g = t.group.isEmpty() ? QObject::tr("External Tools") : t.group;
            QTreeWidgetItem*& group = groups[g];
            if (!group)
            {
                group = new QTreeWidgetItem(tree, { g });
                group->setFlags(Qt::ItemIsEnabled);
                group->setExpanded(true);
            }
            auto* item = new QTreeWidgetItem(group, { t.name });
            item->setData(0, Qt::UserRole, static_cast<int>(i));
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, t.enabled ? Qt::Checked : Qt::Unchecked);
            if (static_cast<int>(i) == select)
            {
                selected = item;
            }
        }
        tree->expandAll();
        if (selected)
        {
            tree->setCurrentItem(selected);
        }
        tree->setVisible(!tools->empty());
        empty->setVisible(tools->empty());
    };
    auto current = [tree]()
    {
        QTreeWidgetItem* item = tree->currentItem();
        return item && item->data(0, Qt::UserRole).isValid() ? item->data(0, Qt::UserRole).toInt() : -1;
    };
    QObject::connect(add, &QToolButton::clicked, page,
                     [=]()
                     {
                         external_tool_t t;
                         if (edit_tool(t, page, true))
                         {
                             tools->push_back(t);
                             rebuild(static_cast<int>(tools->size()) - 1);
                         }
                     });
    auto edit_current = [=]()
    {
        const int i = current();
        if (i >= 0 && edit_tool((*tools)[static_cast<size_t>(i)], page, false))
        {
            rebuild(i);
        }
    };
    QObject::connect(edit, &QToolButton::clicked, page, edit_current);
    QObject::connect(tree, &QTreeWidget::itemDoubleClicked, page, edit_current);
    QObject::connect(remove, &QToolButton::clicked, page,
                     [=]()
                     {
                         const int i = current();
                         if (i >= 0)
                         {
                             tools->erase(tools->begin() + i);
                             rebuild(qMin(i, static_cast<int>(tools->size()) - 1));
                         }
                     });
    QObject::connect(copy, &QToolButton::clicked, page,
                     [=]()
                     {
                         const int i = current();
                         if (i >= 0)
                         {
                             external_tool_t t = (*tools)[static_cast<size_t>(i)];
                             t.name += QObject::tr(" (copy)");
                             tools->insert(tools->begin() + i + 1, t);
                             rebuild(i + 1);
                         }
                     });
    auto move = [=](int delta)
    {
        const int i = current();
        const int j = i + delta;
        if (i >= 0 && j >= 0 && j < static_cast<int>(tools->size()))
        {
            std::swap((*tools)[static_cast<size_t>(i)], (*tools)[static_cast<size_t>(j)]);
            rebuild(j);
        }
    };
    QObject::connect(up, &QToolButton::clicked, page, [=]() { move(-1); });
    QObject::connect(down, &QToolButton::clicked, page, [=]() { move(1); });
    QObject::connect(tree, &QTreeWidget::itemChanged, page,
                     [tools](QTreeWidgetItem* item)
                     {
                         const QVariant i = item->data(0, Qt::UserRole);
                         if (i.isValid())
                         {
                             (*tools)[static_cast<size_t>(i.toInt())].enabled = item->checkState(0) == Qt::Checked;
                         }
                     });
    rebuild(-1);

    options.fingerprint = [tools]()
    {
        QStringList parts;
        for (const external_tool_t& t : *tools)
        {
            parts << QStringList { t.name,
                                   t.group,
                                   t.description,
                                   t.program,
                                   t.arguments,
                                   t.working_directory,
                                   QString::number(t.enabled),
                                   QString::number(t.synchronize),
                                   QString::number(t.open_console) }
                         .join(QLatin1Char('\x1f'));
        }
        return parts.join(QLatin1Char('\x1e'));
    };
    options.apply = [tools]() { external_tools::save(*tools); };
    options.revert = [tools, rebuild]()
    {
        *tools = external_tools::load();
        rebuild(-1);
    };
    options.keywords = { QObject::tr("external"), QObject::tr("tool"), QObject::tr("program") };
    return page;
}

// --- Terminal --------------------------------------------------------------------------------------------------

QWidget* make_terminal_page(const binder_ptr& b, const QString& project_root)
{
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);

    auto* engine = new QComboBox(page);
    engine->addItems({ QObject::tr("Reworked"), QObject::tr("Classic") });
    b->combo(engine, QStringLiteral("terminal/engine"), QObject::tr("Reworked"));
    v->addWidget(row(page, QObject::tr("Terminal engine:"), { engine }));

    v->addWidget(settings_ui::titled_separator(QObject::tr("Command Completion"), page));
    auto* popup = b->check(new QCheckBox(QObject::tr("Show a completion popup as you type:"), page),
                           QStringLiteral("terminal/completion_popup"), true);
    auto* always = new QRadioButton(QObject::tr("Always"), page);
    auto* params = new QRadioButton(QObject::tr("Only for parameters"), page);
    b->radios({ always, params }, QStringLiteral("terminal/completion_mode"), 1);
    v->addWidget(row(page, QString(), { popup, always, params }));
    auto* with = b->check(new QCheckBox(QObject::tr("Show completion popup with:"), page),
                          QStringLiteral("terminal/completion_key_on"), true);
    auto* with_key = new QComboBox(page);
    with_key->addItems({ QStringLiteral("Ctrl+Space"), QStringLiteral("Tab") });
    b->combo(with_key, QStringLiteral("terminal/completion_key"), QStringLiteral("Ctrl+Space"));
    v->addWidget(row(page, QString(), { with, with_key }));
    auto* insert = new QComboBox(page);
    insert->addItems({ QStringLiteral("Enter"), QStringLiteral("Tab") });
    b->combo(insert, QStringLiteral("terminal/completion_insert"), QStringLiteral("Enter"));
    v->addWidget(row(page, QObject::tr("Insert suggestion with:"), { insert }));

    v->addWidget(settings_ui::titled_separator(QObject::tr("Project Settings"), page));
    QFormLayout* project_form = settings_ui::form_layout();
    QLineEdit* start = nullptr;
    project_form->addRow(QObject::tr("Start directory:"),
                         settings_ui::browse_field(&start, QObject::tr("Start Directory"), true, page));
    b->text(start, QStringLiteral("terminal/start_directory"));
    start->setPlaceholderText(QDir::toNativeSeparators(project_root.isEmpty() ? QDir::homePath() : project_root));
    QLineEdit* env = nullptr;
    project_form->addRow(QObject::tr("Environment variables:"),
                         settings_ui::expandable_field(&env, QObject::tr("Environment Variables"), page));
    b->text(env, QStringLiteral("terminal/environment"));
    env->setPlaceholderText(QObject::tr("Environment variables"));
    v->addLayout(project_form);

    v->addWidget(settings_ui::titled_separator(QObject::tr("Font Settings"), page));
    auto* font = new QComboBox(page);
    font->setEditable(true);
    font->addItems({ QStringLiteral("JetBrains Mono"), QStringLiteral("Consolas"), QStringLiteral("Cascadia Mono") });
    b->combo(font, QStringLiteral("terminal/font"), QStringLiteral("JetBrains Mono"));
    auto* fallback = new QComboBox(page);
    fallback->setEditable(true);
    fallback->addItems({ QStringLiteral("JetBrains Mono"), QStringLiteral("Consolas") });
    b->combo(fallback, QStringLiteral("terminal/font_fallback"), QStringLiteral("JetBrains Mono"));
    v->addWidget(row(page, QObject::tr("Font:"), { font, new QLabel(QObject::tr("Fallback:")), fallback }));
    auto* size = b->real(new QDoubleSpinBox(page), QStringLiteral("terminal/font_size"), 13.0);
    size->setRange(6, 72);
    size->setDecimals(1);
    auto* line_height = b->real(new QDoubleSpinBox(page), QStringLiteral("terminal/line_height"), 1.0);
    line_height->setRange(0.5, 3);
    line_height->setSingleStep(0.1);
    auto* column_width = b->real(new QDoubleSpinBox(page), QStringLiteral("terminal/column_width"), 1.0);
    column_width->setRange(0.5, 3);
    column_width->setSingleStep(0.1);
    v->addWidget(row(page, QObject::tr("Size:"),
                     { size, new QLabel(QObject::tr("Line height:")), line_height,
                       new QLabel(QObject::tr("Column width:")), column_width }));

    v->addWidget(settings_ui::titled_separator(QObject::tr("Application Settings"), page));
    auto* shell = new QComboBox(page);
    shell->setEditable(true);
#ifdef Q_OS_WIN
    for (const char* s : { "powershell.exe", "pwsh.exe", "cmd.exe" })
    {
        if (!QStandardPaths::findExecutable(QString::fromLatin1(s)).isEmpty())
        {
            shell->addItem(QString::fromLatin1(s));
        }
    }
    const QString git_bash = QStringLiteral("C:/Program Files/Git/bin/bash.exe");
    if (QFileInfo::exists(git_bash))
    {
        shell->addItem(QDir::toNativeSeparators(git_bash));
    }
#else
    for (const char* s : { "/bin/bash", "/bin/zsh", "/usr/bin/fish", "/bin/sh" })
    {
        if (QFileInfo::exists(QString::fromLatin1(s)))
        {
            shell->addItem(QString::fromLatin1(s));
        }
    }
#endif
    b->combo(shell, QStringLiteral("terminal/shell_path"), QString());
    shell->lineEdit()->setPlaceholderText(QObject::tr("Default shell"));
    auto* shell_browse = new QPushButton(QStringLiteral("..."), page);
    shell_browse->setFixedWidth(30);
    QObject::connect(shell_browse, &QPushButton::clicked, page,
                     [shell, page]()
                     {
                         const QString file = QFileDialog::getOpenFileName(page, QObject::tr("Shell Path"));
                         if (!file.isEmpty())
                         {
                             shell->setCurrentText(QDir::toNativeSeparators(file));
                         }
                     });
    auto* shell_row = new QWidget(page);
    auto* sh = new QHBoxLayout(shell_row);
    sh->setContentsMargins(0, 0, 0, 0);
    sh->addWidget(new QLabel(QObject::tr("Shell path:"), shell_row));
    sh->addWidget(shell, 1);
    sh->addWidget(shell_browse);
    v->addWidget(shell_row);
    auto* tab_name = b->text(new QLineEdit(page), QStringLiteral("terminal/tab_name"), QStringLiteral("Local"));
    tab_name->setFixedWidth(220);
    v->addWidget(row(page, QObject::tr("Default tab name:"), { tab_name }));
    auto* app_title = b->check(new QCheckBox(QObject::tr("Use application title as tab name:"), page),
                               QStringLiteral("terminal/app_title"), true);
    auto* when_running = new QRadioButton(QObject::tr("When command is running"), page);
    auto* title_always = new QRadioButton(QObject::tr("Always"), page);
    b->radios({ when_running, title_always }, QStringLiteral("terminal/app_title_mode"), 0);
    v->addWidget(row(page, QString(), { app_title, when_running, title_always }));
    auto* contrast = b->check(new QCheckBox(QObject::tr("Enforce minimum contrast ratio:"), page),
                              QStringLiteral("terminal/min_contrast"), true);
    auto* ratio = b->real(new QDoubleSpinBox(page), QStringLiteral("terminal/min_contrast_ratio"), 4.5);
    ratio->setRange(1, 21);
    ratio->setDecimals(1);
    v->addWidget(row(page, QString(), { contrast, ratio }));
    const struct
    {
        const char* text;
        const char* key;
        bool fallback;
    } checks[] = { { "Show separators between executed commands", "terminal/separators", true },
                   { "Audible bell", "terminal/bell", true },
                   { "Close session when it ends", "terminal/close_on_exit", true },
                   { "Mouse reporting", "terminal/mouse_reporting", true } };
    for (const auto& c : checks)
    {
        v->addWidget(b->check(new QCheckBox(QObject::tr(c.text), page), QString::fromLatin1(c.key), c.fallback));
    }
    auto* move_focus = b->check(new QCheckBox(QObject::tr("Move focus to the Editor with:"), page),
                                QStringLiteral("terminal/escape_to_editor"), false);
    auto* escape = new QComboBox(page);
    escape->addItem(QStringLiteral("Escape"));
    escape->setEnabled(move_focus->isChecked());
    QObject::connect(move_focus, &QCheckBox::toggled, escape, &QWidget::setEnabled);
    v->addWidget(row(page, QString(), { move_focus, escape }));
    const struct
    {
        const char* text;
        const char* key;
        bool fallback;
    } checks2[] = { { "Copy to clipboard on selection", "terminal/copy_on_selection", false },
                    { "Paste on middle mouse button click", "terminal/paste_middle", true },
                    { "Override IDE shortcuts", "terminal/override_shortcuts", true },
                    { "Shell integration", "terminal/shell_integration", true },
                    { "Highlight hyperlinks", "terminal/hyperlinks", true },
                    { "Activate virtualenv", "terminal/virtualenv", true },
                    { "Add 'node_modules/.bin' from the project root to %PATH%", "terminal/node_modules", true } };
    for (const auto& c : checks2)
    {
        v->addWidget(b->check(new QCheckBox(QObject::tr(c.text), page), QString::fromLatin1(c.key), c.fallback));
    }
    v->addStretch(1);
    return page;
}

} // namespace

void register_tools_pages(c_settings_dialog* dialog, const QString& project_root)
{
    const QString tools = QObject::tr("Tools");
    settings_page_options_t group;
    group.description = QObject::tr("Configure integration with third-party applications, specify the SSH Terminal "
                                    "connection settings, manage server certificates and tasks, configure diagrams "
                                    "layout, etc.");
    group.project_level = true;
    dialog->register_page(tools, nullptr, group);

    auto save_binder = std::make_shared<c_settings_binder>();
    settings_page_options_t save_options;
    save_options.project_level = true;
    save_options.keywords = { QObject::tr("reformat"), QObject::tr("save") };
    bind_options(save_options, save_binder);
    dialog->register_page(tools + QStringLiteral("|") + QObject::tr("Actions on Save"),
                          make_actions_on_save_page(save_binder), save_options);

    extra_pages::tools_before_external(dialog);

    settings_page_options_t ext_options;
    QWidget* ext = make_external_tools_page(ext_options);
    dialog->register_page(tools + QStringLiteral("|") + QObject::tr("External Tools"), ext, ext_options);

    extra_pages::tools_before_terminal(dialog);

    auto term_binder = std::make_shared<c_settings_binder>();
    settings_page_options_t term_options;
    term_options.project_level = true;
    term_options.keywords = { QObject::tr("shell"), QObject::tr("terminal"), QStringLiteral("powershell"),
                              QStringLiteral("bash") };
    bind_options(term_options, term_binder);
    dialog->register_page(tools + QStringLiteral("|") + QObject::tr("Terminal"),
                          make_terminal_page(term_binder, project_root), term_options);
    extra_pages::tools_after_terminal(dialog);
}

} // namespace ts_ide::settings_pages
