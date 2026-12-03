/**
 * @file run/run_configurations_dialog.cpp
 * @brief Implementation of c_run_configurations_dialog.
 */
#include "ts_ide/run/run_configurations_dialog.h"
#include "ts_ide/core/icon_painter.h"
#include "ts_ide/core/theme.h"
#include "ts_ide/widgets/flat_button.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Tree item role: index into m_items (-1 for type group nodes).
constexpr int k_index_role = Qt::UserRole + 1;

/**
 * @brief Renders an icon resource into a QIcon.
 * @param name Resource name.
 * @return Icon.
 */
QIcon svg_icon(const QString& name)
{
    QPixmap pixmap(32, 32);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), name);
    return QIcon(pixmap);
}

/**
 * @brief Describes a before-launch step for the list.
 * @param step Encoded step.
 * @return Display text.
 */
QString describe_step(const QString& step)
{
    if (step == QLatin1String("build"))
    {
        return QObject::tr("Build");
    }
    if (step.startsWith(QLatin1String("config:")))
    {
        return QObject::tr("Run Configuration '%1'").arg(step.mid(7));
    }
    if (step.startsWith(QLatin1String("cmd:")))
    {
        return QObject::tr("Run External Command: %1").arg(step.mid(4));
    }
    return step;
}

/**
 * @brief Creates "line edit + browse" row.
 * @param edit      Line edit.
 * @param directory True to browse for directories.
 * @param root      Start directory.
 * @param parent    Owner.
 * @return Row widget.
 */
QWidget* browse_row(QLineEdit* edit, bool directory, const QString& root, QWidget* parent)
{
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(edit, 1);
    auto* browse = new c_flat_button(e_icon::folder, {}, e_button_style::ghost, row);
    browse->setFixedSize(28, 28);
    layout->addWidget(browse);
    QObject::connect(browse, &QAbstractButton::clicked, row,
                     [edit, directory, root, row]()
                     {
                         QString start = edit->text();
                         start.replace(QLatin1String("$PROJECT_DIR$"), root);
                         if (start.isEmpty())
                         {
                             start = root;
                         }
                         const QString chosen =
                             directory ? QFileDialog::getExistingDirectory(row, QObject::tr("Select Directory"), start)
                                       : QFileDialog::getOpenFileName(row, QObject::tr("Select File"), start);
                         if (chosen.isEmpty())
                         {
                             return;
                         }
                         // Store project-relative paths with the $PROJECT_DIR$ macro so the file can be shared.
                         edit->setText(!root.isEmpty() && chosen.startsWith(root)
                                           ? QStringLiteral("$PROJECT_DIR$") + chosen.mid(root.size())
                                           : chosen);
                     });
    return row;
}

} // namespace

c_run_configurations_dialog::c_run_configurations_dialog(const std::vector<run_configuration_t>& configurations,
                                                         const QString& selected, const QString& project_root,
                                                         QWidget* parent)
    : QDialog(parent), m_items(configurations), m_root(project_root)
{
    const palette_t& pal = get_palette();
    setWindowTitle(tr("Run/Debug Configurations"));
    resize(1060, 720);
    setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));
    // Temporary configurations are edited like normal ones; saving them makes them permanent.

    auto* root = new QVBoxLayout(this);
    auto* splitter = new QSplitter(this);
    root->addWidget(splitter, 1);

    // ---- Left: toolbar + tree ----
    auto* left = new QWidget(splitter);
    auto* left_layout = new QVBoxLayout(left);
    left_layout->setContentsMargins(0, 0, 0, 0);
    auto* toolbar = new QHBoxLayout();
    toolbar->setSpacing(2);
    auto tool = [&](e_icon icon, const QString& tip)
    {
        auto* b = new c_flat_button(icon, {}, e_button_style::ghost, left);
        b->setFixedSize(28, 28);
        b->setToolTip(tip);
        toolbar->addWidget(b);
        return b;
    };
    c_flat_button* add = tool(e_icon::plus, tr("Add New Configuration"));
    c_flat_button* remove = tool(e_icon::minus, tr("Remove Configuration"));
    c_flat_button* copy = tool(e_icon::copy, tr("Copy Configuration"));
    c_flat_button* up = tool(e_icon::chevron_up, tr("Move Up"));
    c_flat_button* down = tool(e_icon::chevron_down, tr("Move Down"));
    toolbar->addStretch(1);
    left_layout->addLayout(toolbar);
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setStyleSheet(QStringLiteral("QTreeView { background: %1; }").arg(pal.window_bg.name()));
    left_layout->addWidget(m_tree, 1);

    // ---- Right: form ----
    auto* right = new QWidget(splitter);
    auto* right_layout = new QVBoxLayout(right);
    right_layout->setContentsMargins(16, 4, 8, 0);
    m_empty = new QLabel(tr("Click the + button to create a new configuration based on templates."), right);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    right_layout->addWidget(m_empty, 1);

    m_form_page = new QWidget(right);
    auto* page = new QVBoxLayout(m_form_page);
    page->setContentsMargins(0, 0, 0, 0);
    auto* name_row = new QHBoxLayout();
    name_row->addWidget(new QLabel(tr("Name:"), m_form_page));
    m_name = new QLineEdit(m_form_page);
    name_row->addWidget(m_name, 1);
    m_shared = new QCheckBox(tr("Store as project file"), m_form_page);
    m_shared->setToolTip(tr("Saved in .tside/run_configurations.json so it can be committed and shared"));
    name_row->addWidget(m_shared);
    page->addLayout(name_row);

    m_form = new QFormLayout();
    m_form->setVerticalSpacing(10);
    m_form->setHorizontalSpacing(14);
    m_form->setLabelAlignment(Qt::AlignLeft);
    m_mode = new QComboBox(m_form_page);
    m_program = new QLineEdit(m_form_page);
    m_program_row = browse_row(m_program, false, m_root, m_form_page);
    m_extra_combo = new QComboBox(m_form_page);
    m_extra_combo->setEditable(true);
    m_extra_text = new QPlainTextEdit(m_form_page);
    m_extra_text->setFont(editor_font());
    m_extra_text->setMinimumHeight(110);
    m_arguments = new QLineEdit(m_form_page);
    m_options = new QLineEdit(m_form_page);
    m_interpreter = new QLineEdit(m_form_page);
    m_working_directory = new QLineEdit(m_form_page);
    m_working_directory->setPlaceholderText(QStringLiteral("$PROJECT_DIR$"));
    m_wd_row = browse_row(m_working_directory, true, m_root, m_form_page);
    m_environment = new QLineEdit(m_form_page);
    m_environment->setPlaceholderText(QStringLiteral("KEY=value;OTHER=value"));
    m_compound = new QListWidget(m_form_page);
    m_compound->setMinimumHeight(140);
    m_form->addRow(tr("Mode:"), m_mode);
    m_form->addRow(tr("Program:"), m_program_row);
    m_form->addRow(tr("Extra:"), m_extra_combo);
    m_form->addRow(tr("Script:"), m_extra_text);
    m_form->addRow(tr("Arguments:"), m_arguments);
    m_form->addRow(tr("Options:"), m_options);
    m_form->addRow(tr("Interpreter:"), m_interpreter);
    m_form->addRow(tr("Working directory:"), m_wd_row);
    m_form->addRow(tr("Environment variables:"), m_environment);
    m_form->addRow(tr("Configurations:"), m_compound);
    page->addLayout(m_form);

    // Before launch.
    m_before_box = new QWidget(m_form_page);
    auto* before_layout = new QVBoxLayout(m_before_box);
    before_layout->setContentsMargins(0, 12, 0, 0);
    auto* before_title = new QLabel(tr("Before launch"), m_before_box);
    QFont bold = before_title->font();
    bold.setWeight(QFont::DemiBold);
    before_title->setFont(bold);
    before_layout->addWidget(before_title);
    auto* before_tools = new QHBoxLayout();
    auto* before_add = new c_flat_button(e_icon::plus, {}, e_button_style::ghost, m_before_box);
    auto* before_remove = new c_flat_button(e_icon::minus, {}, e_button_style::ghost, m_before_box);
    auto* before_up = new c_flat_button(e_icon::chevron_up, {}, e_button_style::ghost, m_before_box);
    auto* before_down = new c_flat_button(e_icon::chevron_down, {}, e_button_style::ghost, m_before_box);
    for (c_flat_button* b : { before_add, before_remove, before_up, before_down })
    {
        b->setFixedSize(26, 26);
        before_tools->addWidget(b);
    }
    before_tools->addStretch(1);
    before_layout->addLayout(before_tools);
    m_before = new QListWidget(m_before_box);
    m_before->setMaximumHeight(110);
    before_layout->addWidget(m_before);
    page->addWidget(m_before_box);

    m_parallel = new QCheckBox(tr("Allow multiple instances"), m_form_page);
    page->addWidget(m_parallel);
    m_preview = new QLabel(m_form_page);
    m_preview->setWordWrap(true);
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_preview->setFont(editor_font());
    m_preview->setStyleSheet(QStringLiteral("color: %1; padding-top: 8px;").arg(pal.text_muted.name()));
    page->addWidget(m_preview);
    page->addStretch(1);
    right_layout->addWidget(m_form_page, 1);
    splitter->setSizes({ 300, 760 });

    // ---- Bottom buttons ----
    m_error = new QLabel(this);
    m_error->setStyleSheet(QStringLiteral("color: #e55b4b;"));
    auto* buttons = new QHBoxLayout();
    buttons->addWidget(m_error, 1);
    auto* run = new QPushButton(tr("Run"), this);
    auto* ok = new QPushButton(tr("OK"), this);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    auto* apply = new QPushButton(tr("Apply"), this);
    for (QPushButton* b : { run, ok, cancel, apply })
    {
        buttons->addWidget(b);
    }
    root->addLayout(buttons);

    // ---- Behaviour ----
    connect(add, &QAbstractButton::clicked, this,
            [this, add]()
            {
                QMenu menu(this);
                menu.addSection(tr("Add New Configuration"));
                for (e_config_type type : run_configuration_t::all_types())
                {
                    menu.addAction(svg_icon(run_configuration_t::type_icon(type)), run_configuration_t::type_name(type),
                                   this, [this, type]() { add_configuration(type); });
                }
                menu.exec(add->mapToGlobal(QPoint(0, add->height())));
            });
    connect(remove, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                m_items.erase(m_items.begin() + m_current);
                m_current = -1;
                rebuild_tree();
            });
    connect(copy, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                store_form();
                run_configuration_t duplicate = m_items[static_cast<size_t>(m_current)];
                duplicate.name = unique_name(duplicate.name);
                duplicate.temporary = false;
                m_items.insert(m_items.begin() + m_current + 1, duplicate);
                m_current = m_current + 1;
                rebuild_tree();
            });
    auto move = [this](int delta)
    {
        if (m_current < 0)
        {
            return;
        }
        store_form();
        const int target = m_current + delta;
        if (target < 0 || target >= static_cast<int>(m_items.size()))
        {
            return;
        }
        std::swap(m_items[static_cast<size_t>(m_current)], m_items[static_cast<size_t>(target)]);
        m_current = target;
        rebuild_tree();
    };
    connect(up, &QAbstractButton::clicked, this, [move]() { move(-1); });
    connect(down, &QAbstractButton::clicked, this, [move]() { move(1); });

    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                if (m_loading)
                {
                    return;
                }
                store_form();
                show_configuration(item ? item->data(0, k_index_role).toInt() : -1);
            });

    // Live updates of name / preview.
    auto changed = [this]()
    {
        if (m_loading || m_current < 0)
        {
            return;
        }
        store_form();
        if (QTreeWidgetItem* item = m_tree->currentItem())
        {
            item->setText(0, m_items[static_cast<size_t>(m_current)].name);
        }
    };
    for (QLineEdit* edit :
         { m_name, m_program, m_arguments, m_options, m_interpreter, m_working_directory, m_environment })
    {
        connect(edit, &QLineEdit::textChanged, this, changed);
    }
    connect(m_extra_combo, &QComboBox::currentTextChanged, this, changed);
    connect(m_extra_text, &QPlainTextEdit::textChanged, this, changed);
    connect(m_mode, &QComboBox::currentTextChanged, this,
            [this, changed]()
            {
                changed();
                if (!m_loading && m_current >= 0)
                {
                    configure_form(m_items[static_cast<size_t>(m_current)].type);
                }
            });
    connect(m_shared, &QCheckBox::toggled, this, changed);
    connect(m_parallel, &QCheckBox::toggled, this, changed);
    connect(m_compound, &QListWidget::itemChanged, this, changed);

    connect(before_add, &QAbstractButton::clicked, this,
            [this, before_add]()
            {
                if (m_current < 0)
                {
                    return;
                }
                QMenu menu(this);
                menu.addAction(c_icon_painter::make_icon(e_icon::hammer), tr("Build"), this,
                               [this]()
                               {
                                   m_items[static_cast<size_t>(m_current)].before_launch << QStringLiteral("build");
                                   refresh_before_launch();
                               });
                QMenu* run_other =
                    menu.addMenu(c_icon_painter::make_icon(e_icon::run), tr("Run Another Configuration"));
                for (const run_configuration_t& other : m_items)
                {
                    if (other.name != m_items[static_cast<size_t>(m_current)].name)
                    {
                        run_other->addAction(svg_icon(run_configuration_t::type_icon(other.type)), other.name, this,
                                             [this, other]()
                                             {
                                                 m_items[static_cast<size_t>(m_current)].before_launch
                                                     << QStringLiteral("config:") + other.name;
                                                 refresh_before_launch();
                                             });
                    }
                }
                menu.addAction(c_icon_painter::make_icon(e_icon::terminal), tr("Run External Command..."), this,
                               [this]()
                               {
                                   bool accepted = false;
                                   const QString command =
                                       QInputDialog::getText(this, tr("External Command"), tr("Shell command:"),
                                                             QLineEdit::Normal, QString(), &accepted);
                                   if (accepted && !command.trimmed().isEmpty())
                                   {
                                       m_items[static_cast<size_t>(m_current)].before_launch
                                           << QStringLiteral("cmd:") + command.trimmed();
                                       refresh_before_launch();
                                   }
                               });
                menu.exec(before_add->mapToGlobal(QPoint(0, before_add->height())));
            });
    connect(before_remove, &QAbstractButton::clicked, this,
            [this]()
            {
                const int row = m_before->currentRow();
                if (m_current < 0 || row < 0)
                {
                    return;
                }
                m_items[static_cast<size_t>(m_current)].before_launch.removeAt(row);
                refresh_before_launch();
            });
    auto move_step = [this](int delta)
    {
        const int row = m_before->currentRow();
        if (m_current < 0 || row < 0)
        {
            return;
        }
        QStringList& steps = m_items[static_cast<size_t>(m_current)].before_launch;
        const int target = row + delta;
        if (target < 0 || target >= steps.size())
        {
            return;
        }
        steps.swapItemsAt(row, target);
        refresh_before_launch();
        m_before->setCurrentRow(target);
    };
    connect(before_up, &QAbstractButton::clicked, this, [move_step]() { move_step(-1); });
    connect(before_down, &QAbstractButton::clicked, this, [move_step]() { move_step(1); });

    auto apply_changes = [this]()
    {
        store_form();
        const QString error = validate();
        m_error->setText(error);
        if (!error.isEmpty())
        {
            return false;
        }
        emit applied(m_items);
        return true;
    };
    connect(apply, &QPushButton::clicked, this, apply_changes);
    connect(ok, &QPushButton::clicked, this,
            [this, apply_changes]()
            {
                if (apply_changes())
                {
                    accept();
                }
            });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(run, &QPushButton::clicked, this,
            [this, apply_changes]()
            {
                if (m_current < 0 || !apply_changes())
                {
                    return;
                }
                emit run_requested(m_items[static_cast<size_t>(m_current)].name);
                accept();
            });

    rebuild_tree();
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        if (m_items[i].name == selected)
        {
            m_current = static_cast<int>(i);
        }
    }
    if (m_current < 0 && !m_items.empty())
    {
        m_current = 0;
    }
    rebuild_tree();
}

const std::vector<run_configuration_t>& c_run_configurations_dialog::configurations() const
{
    return m_items;
}

QString c_run_configurations_dialog::selected_name() const
{
    return m_current >= 0 ? m_items[static_cast<size_t>(m_current)].name : QString();
}

void c_run_configurations_dialog::add_configuration(e_config_type type)
{
    store_form();
    run_configuration_t c = run_configuration_t::create(type, unique_name(tr("Unnamed")));
    c.working_directory = QStringLiteral("$PROJECT_DIR$");
    if (type == e_config_type::npm)
    {
        c.program = QStringLiteral("$PROJECT_DIR$");
    }
    if (type == e_config_type::cmake_application)
    {
        const QStringList targets = c_run_configuration_store::cmake_targets(m_root);
        if (!targets.isEmpty())
        {
            c.extra = targets.first();
            c.name = unique_name(targets.first());
        }
    }
    m_items.push_back(c);
    m_current = static_cast<int>(m_items.size()) - 1;
    rebuild_tree();
    m_name->setFocus();
    m_name->selectAll();
}

void c_run_configurations_dialog::rebuild_tree()
{
    m_loading = true;
    m_tree->clear();
    QTreeWidgetItem* current = nullptr;
    for (e_config_type type : run_configuration_t::all_types())
    {
        QTreeWidgetItem* group = nullptr;
        for (size_t i = 0; i < m_items.size(); ++i)
        {
            const run_configuration_t& c = m_items[i];
            if (c.type != type)
            {
                continue;
            }
            if (!group)
            {
                group = new QTreeWidgetItem(m_tree, { run_configuration_t::type_name(type) });
                group->setIcon(0, svg_icon(run_configuration_t::type_icon(type)));
                group->setData(0, k_index_role, -1);
                group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
            }
            auto* item = new QTreeWidgetItem(group, { c.name });
            item->setIcon(0, svg_icon(run_configuration_t::type_icon(type)));
            item->setData(0, k_index_role, static_cast<int>(i));
            if (c.temporary)
            {
                item->setForeground(0, get_palette().text_muted);
            }
            if (static_cast<int>(i) == m_current)
            {
                current = item;
            }
        }
    }
    m_tree->expandAll();
    // Select while still "loading" so the empty form is not stored into the configuration.
    if (current)
    {
        m_tree->setCurrentItem(current);
    }
    m_loading = false;
    show_configuration(current ? m_current : -1);
}

void c_run_configurations_dialog::show_configuration(int index)
{
    m_current = index;
    m_form_page->setVisible(index >= 0);
    m_empty->setVisible(index < 0);
    if (index < 0)
    {
        return;
    }

    m_loading = true;
    const run_configuration_t& c = m_items[static_cast<size_t>(index)];
    m_name->setText(c.name);
    m_shared->setChecked(c.shared && !c.temporary);
    configure_form(c.type);
    m_mode->setCurrentText(c.mode);
    m_program->setText(c.program);
    m_extra_combo->setCurrentText(c.extra);
    m_extra_text->setPlainText(c.extra);
    m_arguments->setText(c.arguments);
    m_options->setText(c.options);
    m_interpreter->setText(c.interpreter);
    m_working_directory->setText(c.working_directory);
    m_environment->setText(c.environment);
    m_parallel->setChecked(c.allow_parallel);
    m_compound->clear();
    for (const run_configuration_t& other : m_items)
    {
        if (other.name == c.name || other.type == e_config_type::compound)
        {
            continue;
        }
        auto* item = new QListWidgetItem(svg_icon(run_configuration_t::type_icon(other.type)), other.name, m_compound);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(c.compound_members.contains(other.name) ? Qt::Checked : Qt::Unchecked);
    }
    refresh_before_launch();
    m_loading = false;
    configure_form(c.type);
    store_form();
}

void c_run_configurations_dialog::store_form()
{
    if (m_loading || m_current < 0 || m_current >= static_cast<int>(m_items.size()))
    {
        return;
    }
    run_configuration_t& c = m_items[static_cast<size_t>(m_current)];
    c.name = m_name->text().trimmed();
    c.shared = m_shared->isChecked();
    if (c.shared)
    {
        c.temporary = false;
    }
    c.mode = m_mode->currentText();
    c.program = m_program->text().trimmed();
    const bool text_mode = c.type == e_config_type::shell_script && c.mode == QLatin1String("text");
    c.extra = text_mode ? m_extra_text->toPlainText() : m_extra_combo->currentText().trimmed();
    c.arguments = m_arguments->text();
    c.options = m_options->text();
    c.interpreter = m_interpreter->text().trimmed();
    c.working_directory = m_working_directory->text().trimmed();
    c.environment = m_environment->text().trimmed();
    c.allow_parallel = m_parallel->isChecked();
    if (c.type == e_config_type::compound)
    {
        c.compound_members.clear();
        for (int i = 0; i < m_compound->count(); ++i)
        {
            if (m_compound->item(i)->checkState() == Qt::Checked)
            {
                c.compound_members << m_compound->item(i)->text();
            }
        }
    }

    // Command preview, like the "command line" hint in IntelliJ.
    QString error;
    QString command;
    if (c.type != e_config_type::compound)
    {
        c_run_configuration_store scratch;
        scratch.set_configurations(m_items);
        command = scratch.command_line(c, m_root, QStringLiteral("<build project>"), error);
    }
    m_preview->setText(c.type == e_config_type::compound
                           ? tr("Starts: %1").arg(c.compound_members.join(QStringLiteral(", ")))
                       : command.isEmpty() ? error
                                           : QStringLiteral("$ ") + command);
}

void c_run_configurations_dialog::configure_form(e_config_type type)
{
    struct row_t
    {
        QWidget* field;
        QString label;
        QString placeholder;
    };
    const bool was_loading = m_loading;
    m_loading = true;
    const QString mode = m_mode->currentText();

    // Mode choices depend on the type.
    QStringList modes;
    switch (type)
    {
    case e_config_type::cmake_application:
        modes = { QStringLiteral("Debug"), QStringLiteral("Release"), QStringLiteral("RelWithDebInfo"),
                  QStringLiteral("MinSizeRel") };
        break;
    case e_config_type::python:
        modes = { QStringLiteral("script"), QStringLiteral("module") };
        break;
    case e_config_type::npm:
        modes = { QStringLiteral("run"),   QStringLiteral("install"), QStringLiteral("test"),
                  QStringLiteral("start"), QStringLiteral("ci"),      QStringLiteral("publish") };
        break;
    case e_config_type::go:
        modes = { QStringLiteral("run"), QStringLiteral("test"), QStringLiteral("build") };
        break;
    case e_config_type::shell_script:
        modes = { QStringLiteral("file"), QStringLiteral("text") };
        break;
    default:
        break;
    }
    m_mode->clear();
    m_mode->addItems(modes);
    if (modes.contains(mode))
    {
        m_mode->setCurrentText(mode);
    }

    // Combo choices for "extra".
    const QString extra = m_extra_combo->currentText();
    m_extra_combo->clear();
    if (type == e_config_type::cmake_application)
    {
        m_extra_combo->addItems(c_run_configuration_store::cmake_targets(m_root));
    }
    else if (type == e_config_type::npm)
    {
        m_extra_combo->addItems(c_run_configuration_store::npm_scripts(
            m_program->text().replace(QLatin1String("$PROJECT_DIR$"), m_root).isEmpty()
                ? m_root
                : m_program->text().replace(QLatin1String("$PROJECT_DIR$"), m_root)));
    }
    else if (type == e_config_type::cargo)
    {
        m_extra_combo->addItems({ QStringLiteral("run"), QStringLiteral("test"), QStringLiteral("build"),
                                  QStringLiteral("bench"), QStringLiteral("check"), QStringLiteral("clippy") });
    }
    else if (type == e_config_type::dotnet)
    {
        m_extra_combo->addItems(
            { QStringLiteral("run"), QStringLiteral("test"), QStringLiteral("build"), QStringLiteral("publish") });
    }
    else if (type == e_config_type::maven)
    {
        m_extra_combo->addItems({ QStringLiteral("compile exec:java"), QStringLiteral("test"),
                                  QStringLiteral("package"), QStringLiteral("clean install"),
                                  QStringLiteral("spring-boot:run") });
    }
    else if (type == e_config_type::gradle)
    {
        m_extra_combo->addItems({ QStringLiteral("run"), QStringLiteral("build"), QStringLiteral("test"),
                                  QStringLiteral("bootRun"), QStringLiteral("clean build") });
    }
    m_extra_combo->setCurrentText(extra);

    std::vector<row_t> rows;
    const bool text_mode = type == e_config_type::shell_script && m_mode->currentText() == QLatin1String("text");
    switch (type)
    {
    case e_config_type::application:
        rows = { { m_program_row, tr("Executable:"), tr("Path to the executable") },
                 { m_arguments, tr("Program arguments:"), {} } };
        break;
    case e_config_type::cmake_application:
        rows = { { m_extra_combo, tr("Target:"), {} },
                 { m_mode, tr("Build type:"), {} },
                 { m_program_row, tr("Executable:"), tr("Auto (built target)") },
                 { m_arguments, tr("Program arguments:"), {} },
                 { m_options, tr("CMake options:"), QStringLiteral("-DFOO=ON") } };
        break;
    case e_config_type::python:
        rows = { { m_mode, tr("Run:"), {} },
                 { m_program_row,
                   m_mode->currentText() == QLatin1String("module") ? tr("Module name:") : tr("Script path:"),
                   {} },
                 { m_arguments, tr("Script parameters:"), {} },
                 { m_interpreter, tr("Python interpreter:"), QStringLiteral("python3") },
                 { m_options, tr("Interpreter options:"), QStringLiteral("-X dev") } };
        break;
    case e_config_type::node:
        rows = { { m_interpreter, tr("Node interpreter:"), QStringLiteral("node") },
                 { m_options, tr("Node parameters:"), QStringLiteral("--inspect") },
                 { m_program_row, tr("JavaScript file:"), {} },
                 { m_arguments, tr("Application parameters:"), {} } };
        break;
    case e_config_type::npm:
        rows = { { m_program_row, tr("package.json directory:"), QStringLiteral("$PROJECT_DIR$") },
                 { m_mode, tr("Command:"), {} },
                 { m_extra_combo, tr("Scripts:"), {} },
                 { m_arguments, tr("Arguments:"), {} },
                 { m_interpreter, tr("Package manager:"), QStringLiteral("npm") } };
        break;
    case e_config_type::java:
        rows = { { m_program_row, tr("Main class / file:"),
                   QStringLiteral("org.example.Main  |  Main.java  |  app.jar") },
                 { m_extra_combo, tr("Classpath:"), QStringLiteral("target/classes") },
                 { m_options, tr("VM options:"), QStringLiteral("-Xmx512m") },
                 { m_arguments, tr("Program arguments:"), {} },
                 { m_interpreter, tr("JRE:"), QStringLiteral("java") } };
        break;
    case e_config_type::maven:
        rows = { { m_extra_combo, tr("Run (goals):"), {} },
                 { m_arguments, tr("Arguments:"), QStringLiteral("-DskipTests") },
                 { m_interpreter, tr("Maven executable:"), QStringLiteral("mvn") } };
        break;
    case e_config_type::gradle:
        rows = { { m_extra_combo, tr("Tasks:"), {} },
                 { m_arguments, tr("Arguments:"), QStringLiteral("--info") },
                 { m_interpreter, tr("Gradle executable:"), QStringLiteral("./gradlew") } };
        break;
    case e_config_type::cargo:
        rows = { { m_extra_combo, tr("Command:"), {} },
                 { m_options, tr("Cargo options:"), QStringLiteral("--release") },
                 { m_arguments, tr("Program arguments:"), {} } };
        break;
    case e_config_type::go:
        rows = { { m_mode, tr("Run kind:"), {} },
                 { m_program_row, tr("Package / file / directory:"), QStringLiteral(".") },
                 { m_options, tr("Go tool arguments:"), QStringLiteral("-race") },
                 { m_arguments, tr("Program arguments:"), {} } };
        break;
    case e_config_type::dotnet:
        rows = { { m_extra_combo, tr("Command:"), {} },
                 { m_program_row, tr("Project:"), tr("Auto") },
                 { m_arguments, tr("Program arguments:"), {} } };
        break;
    case e_config_type::shell_script:
        rows = { { m_mode, tr("Execute:"), {} },
                 text_mode ? row_t { m_extra_text, tr("Script text:"), {} }
                           : row_t { m_program_row, tr("Script path:"), {} },
                 { m_arguments, tr("Script options:"), {} },
                 { m_interpreter, tr("Interpreter path:"), QStringLiteral("bash") },
                 { m_options, tr("Interpreter options:"), QStringLiteral("-x") } };
        break;
    case e_config_type::make:
        rows = { { m_program_row, tr("Makefile:"), QStringLiteral("$PROJECT_DIR$/Makefile") },
                 { m_extra_combo, tr("Targets:"), QStringLiteral("all") },
                 { m_options, tr("Options:"), QStringLiteral("-j8") },
                 { m_arguments, tr("Arguments:"), {} } };
        break;
    case e_config_type::compound:
        rows = { { m_compound, tr("Configurations:"), {} } };
        break;
    }
    if (type != e_config_type::compound)
    {
        rows.push_back({ m_wd_row, tr("Working directory:"), {} });
        rows.push_back({ m_environment, tr("Environment variables:"), {} });
    }

    // Hide every row, then show / relabel the rows used by this type in order.
    for (int r = 0; r < m_form->rowCount(); ++r)
    {
        m_form->setRowVisible(r, false);
    }
    for (const row_t& row : rows)
    {
        int r = -1;
        QFormLayout::ItemRole role;
        m_form->getWidgetPosition(row.field, &r, &role);
        if (r < 0)
        {
            continue;
        }
        m_form->setRowVisible(r, true);
        if (auto* label = qobject_cast<QLabel*>(m_form->itemAt(r, QFormLayout::LabelRole)->widget()))
        {
            label->setText(row.label);
        }
        if (auto* edit = qobject_cast<QLineEdit*>(row.field))
        {
            edit->setPlaceholderText(row.placeholder);
        }
        else if (row.field == m_program_row)
        {
            m_program->setPlaceholderText(row.placeholder);
        }
        else if (row.field == m_extra_combo && m_extra_combo->lineEdit())
        {
            m_extra_combo->lineEdit()->setPlaceholderText(row.placeholder);
        }
    }
    m_before_box->setVisible(type != e_config_type::compound);
    m_parallel->setVisible(type != e_config_type::compound);
    m_loading = was_loading;
}

void c_run_configurations_dialog::refresh_before_launch()
{
    m_before->clear();
    if (m_current < 0)
    {
        return;
    }
    for (const QString& step : m_items[static_cast<size_t>(m_current)].before_launch)
    {
        const e_icon icon = step == QLatin1String("build")           ? e_icon::hammer
                            : step.startsWith(QLatin1String("cmd:")) ? e_icon::terminal
                                                                     : e_icon::run;
        new QListWidgetItem(c_icon_painter::make_icon(icon), describe_step(step), m_before);
    }
    store_form();
}

QString c_run_configurations_dialog::unique_name(const QString& base) const
{
    auto exists = [this](const QString& name)
    {
        return std::any_of(m_items.begin(), m_items.end(),
                           [&name](const run_configuration_t& c) { return c.name == name; });
    };
    if (!exists(base))
    {
        return base;
    }
    for (int i = 2;; ++i)
    {
        const QString name = QStringLiteral("%1 (%2)").arg(base).arg(i);
        if (!exists(name))
        {
            return name;
        }
    }
}

QString c_run_configurations_dialog::validate() const
{
    QStringList names;
    for (const run_configuration_t& c : m_items)
    {
        if (c.name.isEmpty())
        {
            return tr("Every configuration needs a name");
        }
        if (names.contains(c.name))
        {
            return tr("Duplicate configuration name '%1'").arg(c.name);
        }
        names << c.name;
    }
    return {};
}

} // namespace ts_ide
