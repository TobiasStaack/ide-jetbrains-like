/**
 * @file run/run_configurations_dialog.cpp
 * @brief Implementation of c_run_configurations_dialog.
 */
#include "run/run_configurations_dialog.h"
#include "dotnet/dotnet_solution.h"

#include "core/icon_painter.h"
#include "core/theme.h"
#include "run/run_field_dialogs.h"
#include "run/run_launch.h"
#include "widgets/flat_button.h"
#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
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
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <functional>

namespace ts_ide
{

namespace
{

/// Tree item role: index into m_items (-1 for type group nodes).
constexpr int k_index_role = Qt::UserRole + 1;
/// Tree item role: configuration type (as int) of type, folder and configuration nodes.
constexpr int k_type_role = Qt::UserRole + 2;

/**
 * @brief Forwards drop events of the tree viewport to a callback.
 */
class c_drop_filter : public QObject
{
public:
    /**
     * @brief Creates the filter.
     * @param parent  Watched viewport (also the parent).
     * @param on_drop Called with the drop position; returns true when handled.
     */
    c_drop_filter(QObject* parent, std::function<bool(const QPoint&)> on_drop)
        : QObject(parent), m_on_drop(std::move(on_drop))
    {
    }

protected:
    /**
     * @brief Intercepts drops so the tree's own item move does not run.
     * @param watched Viewport.
     * @param event   Event.
     * @return True when the drop was handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Drop)
        {
            auto* drop = static_cast<QDropEvent*>(event);
            if (m_on_drop(drop->position().toPoint()))
            {
                drop->setDropAction(Qt::IgnoreAction);
                drop->accept();
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<bool(const QPoint&)> m_on_drop; ///< Drop handler.
};

/**
 * @brief Renders an icon resource into a QIcon.
 * @param name Resource name.
 * @return Icon.
 */
QIcon svg_icon(const QString& name)
{
    return c_icon_painter::svg_icon(name);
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
        return QObject::tr("Run External tool '%1'").arg(step.mid(4));
    }
    if (step.startsWith(QLatin1String("cmake:")))
    {
        return QObject::tr("Build CMake target '%1'").arg(step.mid(6));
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
                                                         QWidget* parent, bool templates)
    : QDialog(parent), m_templates(templates),
      m_items(templates ? c_run_configuration_store::load_templates(project_root) : configurations),
      m_root(project_root)
{
    const palette_t& pal = get_palette();
    setWindowTitle(templates ? tr("Run/Debug Configuration Templates") : tr("Run/Debug Configurations"));
    resize(1060, 720);
    on_theme_changed(this,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));
                     });
    // Temporary configurations are edited like normal ones; saving them makes them permanent.

    auto* root = new QVBoxLayout(this);
    if (templates)
    {
        auto* banner = new QLabel(tr("Templates are used to create new configurations. Changing a template does not "
                                     "affect the existing configurations."),
                                  this);
        banner->setWordWrap(true);
        on_theme_changed(banner,
                         [=]()
                         {
                             const palette_t& pal = get_palette();
                             banner->setStyleSheet(QStringLiteral("background: %1; color: %2; padding: 6px 10px;")
                                                       .arg(pal.selection.name(), pal.text.name()));
                         });
        root->addWidget(banner);
    }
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
    c_flat_button* save = tool(e_icon::save, tr("Save Configuration"));
    // The reference toolbar has no move buttons (drag and drop); it ends with the folder and sort actions.
    c_flat_button* folder = tool(e_icon::new_folder, tr("Create New Folder"));
    c_flat_button* sort = tool(e_icon::none, tr("Sort Configurations"));
    sort->set_svg(QStringLiteral("sort_alphabetically"));
    toolbar->addStretch(1);
    left_layout->addLayout(toolbar);
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    // Configurations are reordered and moved between folders by drag and drop, like the reference.
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->viewport()->installEventFilter(
        new c_drop_filter(m_tree->viewport(),
                          [this](const QPoint& pos)
                          {
                              QTreeWidgetItem* source = m_tree->currentItem();
                              const int index = source ? source->data(0, k_index_role).toInt() : -1;
                              if (index >= 0)
                              {
                                  drop_configuration(index, m_tree->itemAt(pos));
                              }
                              return true;
                          }));
    // The branch area used the active selection colour while the row used the idle one.
    on_theme_changed(
        m_tree,
        [=]()
        {
            const palette_t& pal = get_palette();
            m_tree->setStyleSheet(
                QStringLiteral("QTreeView { background: %1; show-decoration-selected: 0; }").arg(pal.window_bg.name()));
        });
    left_layout->addWidget(m_tree, 1);
    m_empty_left =
        new QLabel(tr("No run configurations added.<br><a href=\"add\" style=\"color:%1; text-decoration:none;\">"
                      "Add new...</a> <span style=\"color:%2\">Insert</span>")
                       .arg(pal.link.name(), pal.text_muted.name()),
                   m_tree);
    m_empty_left->setAlignment(Qt::AlignCenter);
    on_theme_changed(m_empty_left,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_empty_left->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    auto* tree_overlay = new QVBoxLayout(m_tree);
    tree_overlay->addWidget(m_empty_left);
    if (!templates)
    {
        auto* templates_link = new QLabel(left);
        on_theme_changed(templates_link,
                         [=]()
                         {
                             templates_link->setText(
                                 QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                     .arg(get_palette().link.name(), tr("Edit configuration templates...")));
                         });
        // ActionLink with JBUI.Borders.empty(10) below the tree in the reference.
        templates_link->setContentsMargins(10, 10, 10, 10);
        left_layout->addWidget(templates_link);
        connect(templates_link, &QLabel::linkActivated, this,
                [this]()
                {
                    c_run_configurations_dialog dialog({}, {}, m_root, this, true);
                    dialog.exec();
                });
    }
    else
    {
        for (c_flat_button* b : { add, remove, copy, save, folder, sort })
        {
            b->setVisible(false);
        }
    }

    // ---- Right: form ----
    auto* right = new QWidget(splitter);
    auto* right_layout = new QVBoxLayout(right);
    right_layout->setContentsMargins(16, 4, 8, 0);
    m_empty = new QLabel(tr("<a href=\"add\" style=\"color:%1; text-decoration:none;\">Add new run configuration...</a>"
                            "<br>or select run configuration to edit")
                             .arg(pal.link.name()),
                         right);
    m_empty->setTextFormat(Qt::RichText);
    m_empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(m_empty,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    right_layout->addWidget(m_empty, 1);

    // A selected folder shows its name, as in the reference.
    m_folder_page = new QWidget(right);
    auto* folder_layout = new QGridLayout(m_folder_page);
    folder_layout->setContentsMargins(0, 0, 0, 0);
    folder_layout->addWidget(new QLabel(tr("Folder name:"), m_folder_page), 0, 0);
    m_folder_name = new QLineEdit(m_folder_page);
    folder_layout->addWidget(m_folder_name, 0, 1);
    auto* folder_note = new QLabel(tr("Note: empty folders won't be saved"), m_folder_page);
    folder_layout->addWidget(folder_note, 1, 0, 1, 2);
    folder_layout->setRowStretch(2, 1);
    m_folder_page->setVisible(false);
    right_layout->addWidget(m_folder_page, 1);
    connect(m_folder_name, &QLineEdit::editingFinished, this,
            [this]()
            {
                const QString name = m_folder_name->text().trimmed();
                if (m_folder.isEmpty() || name.isEmpty() || name == m_folder)
                {
                    return;
                }
                for (run_configuration_t& c : m_items)
                {
                    if (static_cast<int>(c.type) == m_folder_type && c.folder == m_folder)
                    {
                        c.folder = name;
                    }
                }
                m_folder = name;
                const int type = m_folder_type;
                rebuild_tree();
                // Keep the renamed folder selected.
                for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
                {
                    if ((*it)->data(0, k_index_role).toInt() == -2 && (*it)->text(0) == name &&
                        (*it)->data(0, k_type_role).toInt() == type)
                    {
                        m_tree->setCurrentItem(*it);
                    }
                }
            });

    m_form_page = new QWidget(right);
    auto* page = new QVBoxLayout(m_form_page);
    page->setContentsMargins(0, 0, 0, 0);
    auto* name_row = new QHBoxLayout();
    name_row->addWidget(new QLabel(tr("Name:"), m_form_page));
    m_name = new QLineEdit(m_form_page);
    name_row->addWidget(m_name, 1);
    m_parallel = new QCheckBox(tr("Allow multiple instances"), m_form_page);
    name_row->addWidget(m_parallel);
    m_shared = new QCheckBox(tr("Store as project file"), m_form_page);
    m_shared->setToolTip(tr("Saved in .tside/run_configurations.json so it can be committed and shared"));
    name_row->addWidget(m_shared);
    page->addLayout(name_row);
    if (templates)
    {
        name_row->itemAt(0)->widget()->setVisible(false);
        m_name->setVisible(false);
        name_row->insertStretch(0, 1);
    }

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
    m_arguments_row = attach_macro_buttons(m_arguments, tr("Program Arguments"));
    m_form->addRow(tr("Arguments:"), m_arguments_row);
    m_form->addRow(tr("Options:"), m_options);
    m_form->addRow(tr("Interpreter:"), m_interpreter);
    m_form->addRow(tr("Working directory:"), m_wd_row);
    m_environment->setPlaceholderText(tr("Environment variables"));
    m_env_row = attach_environment_button(m_environment);
    m_form->addRow(tr("Environment variables:"), m_env_row);
    m_form->addRow(tr("Configurations:"), m_compound);
    page->addLayout(m_form);

    // the reference option block for native applications.
    m_native_box = new QWidget(m_form_page);
    auto* native = new QVBoxLayout(m_native_box);
    native->setContentsMargins(0, 6, 0, 0);
    native->setSpacing(6);
    auto* redirect_row = new QHBoxLayout();
    m_redirect = new QCheckBox(tr("Redirect input from:"), m_native_box);
    m_input_file = new QLineEdit(m_native_box);
    redirect_row->addWidget(m_redirect);
    redirect_row->addWidget(browse_row(m_input_file, false, m_root, m_native_box), 1);
    native->addLayout(redirect_row);
    // The reference uses "run.with.administrator.privileges" on Windows and "run.with.root.privileges" elsewhere.
#ifdef _WIN32
    m_admin = new QCheckBox(tr("Run with Administrator privileges"), m_native_box);
#else
    m_admin = new QCheckBox(tr("Run with root privileges"), m_native_box);
#endif
    m_external = new QCheckBox(tr("Run in external console"), m_native_box);
    m_emulate = new QCheckBox(tr("Emulate terminal in the output console"), m_native_box);
    native->addWidget(m_admin);
    native->addWidget(m_external);
    native->addWidget(m_emulate);
    // The link colour and the text both went into "%2" before, so the label showed the colour code.
    auto* limitations = new QLabel(m_native_box);
    on_theme_changed(limitations,
                     [=]()
                     {
                         limitations->setText(
                             QStringLiteral("<a href=\"https://www.jetbrains.com/help/clion/terminal-emulation.html\" "
                                            "style=\"color:%1; text-decoration:none;\">%2 ↗</a>")
                                 .arg(get_palette().link.name(), tr("Limitations")));
                     });
    limitations->setOpenExternalLinks(true);
    limitations->setContentsMargins(22, 0, 0, 0);
    native->addWidget(limitations);
    page->addWidget(m_native_box);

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
    auto* before_edit = new c_flat_button(e_icon::edit, {}, e_button_style::ghost, m_before_box);
    auto* before_up = new c_flat_button(e_icon::chevron_up, {}, e_button_style::ghost, m_before_box);
    auto* before_down = new c_flat_button(e_icon::chevron_down, {}, e_button_style::ghost, m_before_box);
    for (c_flat_button* b : { before_add, before_remove, before_edit, before_up, before_down })
    {
        b->setFixedSize(26, 26);
        before_tools->addWidget(b);
    }
    before_tools->addStretch(1);
    before_layout->addLayout(before_tools);
    m_before = new QListWidget(m_before_box);
    m_before->setMaximumHeight(110);
    before_layout->addWidget(m_before);
    auto* before_flags = new QHBoxLayout();
    m_show_page = new QCheckBox(tr("Show this page"), m_before_box);
    m_activate = new QCheckBox(tr("Activate tool window"), m_before_box);
    m_focus = new QCheckBox(tr("Focus tool window"), m_before_box);
    before_flags->addWidget(m_show_page);
    before_flags->addWidget(m_activate);
    before_flags->addWidget(m_focus);
    before_flags->addStretch(1);
    before_layout->addLayout(before_flags);
    page->addWidget(m_before_box);

    m_preview = new QLabel(m_form_page);
    m_preview->setWordWrap(true);
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_preview->setFont(editor_font());
    on_theme_changed(m_preview,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_preview->setStyleSheet(
                             QStringLiteral("color: %1; padding-top: 8px;").arg(pal.text_muted.name()));
                     });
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
    run->setVisible(!templates);
    root->addLayout(buttons);

    // ---- Behaviour ----
    auto add_popup = [this](QWidget* anchor)
    {
        QMenu menu(this);
        menu.addSection(tr("Add New Configuration"));
        std::vector<e_config_type> types = run_configuration_t::all_types();
        std::sort(types.begin(), types.end(),
                  [](e_config_type a, e_config_type b)
                  {
                      return run_configuration_t::type_name(a).compare(run_configuration_t::type_name(b),
                                                                       Qt::CaseInsensitive) < 0;
                  });
        for (e_config_type type : types)
        {
            menu.addAction(svg_icon(run_configuration_t::type_icon(type)), run_configuration_t::type_name(type), this,
                           [this, type]() { add_configuration(type); });
        }
        menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height() / 2)));
    };
    connect(m_empty, &QLabel::linkActivated, this, [this, add_popup]() { add_popup(m_empty); });
    connect(m_empty_left, &QLabel::linkActivated, this, [this, add_popup]() { add_popup(m_empty_left); });
    connect(add, &QAbstractButton::clicked, this,
            [this, add]()
            {
                QMenu menu(this);
                menu.addSection(tr("Add New Configuration"));
                std::vector<e_config_type> types = run_configuration_t::all_types();
                std::sort(types.begin(), types.end(),
                          [](e_config_type a, e_config_type b)
                          {
                              return run_configuration_t::type_name(a).compare(run_configuration_t::type_name(b),
                                                                               Qt::CaseInsensitive) < 0;
                          });
                for (e_config_type type : types)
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
    // "Save Configuration" turns a temporary configuration into a permanent one, like the reference's MySaveAction.
    connect(save, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_current < 0 || !m_items[static_cast<size_t>(m_current)].temporary)
                {
                    return;
                }
                store_form();
                m_items[static_cast<size_t>(m_current)].temporary = false;
                rebuild_tree();
            });
    connect(m_tree, &QTreeWidget::currentItemChanged, folder,
            [this, folder](QTreeWidgetItem* item)
            {
                // "Move into New Folder" when a configuration is selected, like the reference.
                const bool configuration = item && item->data(0, k_index_role).toInt() >= 0;
                folder->setToolTip(configuration ? tr("Move into New Folder") : tr("Create New Folder"));
                folder->setEnabled(configuration);
            });
    connect(folder, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                store_form();
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Create New Folder"), tr("Folder name:"),
                                                           QLineEdit::Normal, tr("New Folder"), &ok)
                                         .trimmed();
                if (!ok || name.isEmpty())
                {
                    return;
                }
                m_items[static_cast<size_t>(m_current)].folder = name;
                rebuild_tree();
            });
    connect(sort, &QAbstractButton::clicked, this,
            [this]()
            {
                store_form();
                const QString current = m_current >= 0 ? m_items[static_cast<size_t>(m_current)].name : QString();
                std::stable_sort(m_items.begin(), m_items.end(),
                                 [](const run_configuration_t& a, const run_configuration_t& b)
                                 { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
                m_current = -1;
                for (size_t i = 0; i < m_items.size(); ++i)
                {
                    if (m_items[i].name == current)
                    {
                        m_current = static_cast<int>(i);
                    }
                }
                rebuild_tree();
            });

    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                if (m_loading)
                {
                    return;
                }
                store_form();
                const bool folder = item && item->data(0, k_index_role).toInt() == -2;
                show_configuration(item ? std::max(-1, item->data(0, k_index_role).toInt()) : -1);
                m_folder = folder ? item->text(0) : QString();
                m_folder_type = folder ? item->data(0, k_type_role).toInt() : -1;
                if (folder)
                {
                    m_empty->setVisible(false);
                    m_folder_name->setText(m_folder);
                }
                m_folder_page->setVisible(folder);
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
    for (QCheckBox* box : { m_redirect, m_admin, m_external, m_emulate, m_show_page, m_activate, m_focus })
    {
        connect(box, &QCheckBox::toggled, this, changed);
    }
    connect(m_input_file, &QLineEdit::textChanged, this, changed);
    connect(m_compound, &QListWidget::itemChanged, this, changed);

    connect(before_add, &QAbstractButton::clicked, this,
            [this, before_add]()
            {
                if (m_current < 0)
                {
                    return;
                }
                QMenu menu(this);
                menu.addSection(tr("Add New Task"));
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
                QMenu* cmake_target = menu.addMenu(c_icon_painter::make_icon(e_icon::hammer), tr("CMake Target"));
                for (const QString& target : c_run_configuration_store::cmake_targets(m_root))
                {
                    cmake_target->addAction(target, this,
                                            [this, target]()
                                            {
                                                m_items[static_cast<size_t>(m_current)].before_launch
                                                    << QStringLiteral("cmake:") + target;
                                                refresh_before_launch();
                                            });
                }
                cmake_target->setEnabled(!cmake_target->isEmpty());
                menu.addAction(c_icon_painter::make_icon(e_icon::terminal), tr("Run External tool"), this,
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
    connect(before_edit, &QAbstractButton::clicked, this,
            [this]()
            {
                const int row = m_before->currentRow();
                if (m_current < 0 || row < 0)
                {
                    return;
                }
                QString& step = m_items[static_cast<size_t>(m_current)].before_launch[row];
                if (!step.startsWith(QLatin1String("cmd:")))
                {
                    return;
                }
                bool accepted = false;
                const QString command = QInputDialog::getText(this, tr("External Tool"), tr("Shell command:"),
                                                              QLineEdit::Normal, step.mid(4), &accepted);
                if (accepted && !command.trimmed().isEmpty())
                {
                    step = QStringLiteral("cmd:") + command.trimmed();
                    refresh_before_launch();
                }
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
        if (m_templates)
        {
            c_run_configuration_store::save_templates(m_root, m_items);
            return true;
        }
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
    run_configuration_t c = c_run_configuration_store::from_template(m_root, type, unique_name(tr("Unnamed")));
    if (is_cmake_based(type) && type != e_config_type::ctest && c.extra.isEmpty())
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

void c_run_configurations_dialog::drop_configuration(int index, QTreeWidgetItem* target)
{
    if (!target || index < 0 || index >= static_cast<int>(m_items.size()))
    {
        return;
    }
    store_form();
    run_configuration_t& moved = m_items[static_cast<size_t>(index)];
    // Configurations stay inside their type node.
    if (target->data(0, k_type_role).toInt() != static_cast<int>(moved.type))
    {
        return;
    }
    const int target_index = target->data(0, k_index_role).toInt();
    if (target_index == -1)
    {
        moved.folder.clear();
    }
    else if (target_index == -2)
    {
        moved.folder = target->text(0);
    }
    else if (target_index >= 0 && target_index != index)
    {
        // Dropped on another configuration: join its folder and take its place in the order.
        run_configuration_t copy = moved;
        copy.folder = m_items[static_cast<size_t>(target_index)].folder;
        m_items.erase(m_items.begin() + index);
        m_items.insert(m_items.begin() + target_index, copy);
        m_current = target_index;
        rebuild_tree();
        return;
    }
    m_current = index;
    rebuild_tree();
}

void c_run_configurations_dialog::rebuild_tree()
{
    m_loading = true;
    m_tree->clear();
    QTreeWidgetItem* current = nullptr;
    if (m_templates)
    {
        // Templates: one flat, alphabetical entry per type.
        std::vector<int> order;
        for (size_t i = 0; i < m_items.size(); ++i)
        {
            order.push_back(static_cast<int>(i));
        }
        std::sort(order.begin(), order.end(),
                  [this](int a, int b)
                  {
                      return run_configuration_t::type_name(m_items[static_cast<size_t>(a)].type)
                                 .compare(run_configuration_t::type_name(m_items[static_cast<size_t>(b)].type),
                                          Qt::CaseInsensitive) < 0;
                  });
        if (m_current < 0 && !order.empty())
        {
            m_current = order.front();
        }
        for (int i : order)
        {
            const e_config_type type = m_items[static_cast<size_t>(i)].type;
            auto* item = new QTreeWidgetItem(m_tree, { run_configuration_t::type_name(type) });
            item->setIcon(0, svg_icon(run_configuration_t::type_icon(type)));
            item->setData(0, k_index_role, i);
            if (i == m_current)
            {
                current = item;
            }
        }
        m_tree->setRootIsDecorated(false);
    }
    for (e_config_type type : m_templates ? std::vector<e_config_type> {} : run_configuration_t::all_types())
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
                group->setData(0, k_type_role, static_cast<int>(type));
                group->setFlags(group->flags() & ~(Qt::ItemIsSelectable | Qt::ItemIsDragEnabled));
            }
            QTreeWidgetItem* parent = group;
            if (!c.folder.isEmpty())
            {
                // Folders sit inside their type node and come before loose configurations.
                parent = nullptr;
                for (int f = 0; f < group->childCount(); ++f)
                {
                    QTreeWidgetItem* child = group->child(f);
                    if (child->data(0, k_index_role).toInt() == -2 && child->text(0) == c.folder)
                    {
                        parent = child;
                    }
                }
                if (!parent)
                {
                    int insert_at = 0;
                    while (insert_at < group->childCount() &&
                           group->child(insert_at)->data(0, k_index_role).toInt() == -2)
                    {
                        ++insert_at;
                    }
                    parent = new QTreeWidgetItem({ c.folder });
                    group->insertChild(insert_at, parent);
                    parent->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
                    parent->setData(0, k_index_role, -2);
                    parent->setData(0, k_type_role, static_cast<int>(type));
                    parent->setFlags((parent->flags() | Qt::ItemIsDropEnabled) & ~Qt::ItemIsDragEnabled);
                }
            }
            auto* item = new QTreeWidgetItem(parent, { c.name });
            item->setIcon(0, svg_icon(run_configuration_t::type_icon(type)));
            item->setData(0, k_index_role, static_cast<int>(i));
            item->setData(0, k_type_role, static_cast<int>(type));
            if (c.temporary)
            {
                set_themed_foreground(item, 0, &palette_t::text_muted);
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
    if (index >= 0)
    {
        m_folder_page->setVisible(false);
    }
    m_empty->setVisible(index < 0);
    m_empty_left->setVisible(m_items.empty());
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
    if (c.type == e_config_type::dotnet || c.type == e_config_type::dotnet_launch_profile)
    {
        // Target frameworks and launch profiles come from the project chosen in this configuration.
        const QString project =
            QDir(m_root).absoluteFilePath(QString(c.program).replace(QLatin1String("$PROJECT_DIR$"), m_root));
        if (c.type == e_config_type::dotnet)
        {
            m_mode->clear();
            m_mode->addItems(QStringList { QString() } + dotnet_load_project(project).frameworks);
            m_mode->setCurrentText(c.mode);
        }
        else
        {
            m_extra_combo->clear();
            m_extra_combo->addItems(dotnet_launch_profiles(project));
        }
    }
    m_extra_combo->setCurrentText(c.extra);
    m_extra_text->setPlainText(c.extra);
    m_arguments->setText(c.arguments);
    m_options->setText(c.options);
    m_interpreter->setText(c.interpreter);
    m_working_directory->setText(c.working_directory);
    m_environment->setText(c.environment);
    m_parallel->setChecked(c.allow_parallel);
    m_redirect->setChecked(c.redirect_input);
    m_input_file->setText(c.input_file);
    m_admin->setChecked(c.run_as_admin);
    m_external->setChecked(c.external_console);
    m_emulate->setChecked(c.emulate_terminal);
    m_show_page->setChecked(c.show_page);
    m_activate->setChecked(c.activate_tool_window);
    m_focus->setChecked(c.focus_tool_window);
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
    c.redirect_input = m_redirect->isChecked();
    c.input_file = m_input_file->text().trimmed();
    c.run_as_admin = m_admin->isChecked();
    c.external_console = m_external->isChecked();
    c.emulate_terminal = m_emulate->isChecked();
    c.show_page = m_show_page->isChecked();
    c.activate_tool_window = m_activate->isChecked();
    c.focus_tool_window = m_focus->isChecked();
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
    // the reference validation line under the form.
    if (m_templates)
    {
        m_error->clear();
    }
    else if (is_cmake_based(c.type) && c.type != e_config_type::ctest && c.extra.isEmpty())
    {
        m_error->setText(tr("Error: Target is not specified"));
    }
    else if (c.type == e_config_type::cmake_application && c.extra == QLatin1String("All targets") &&
             c.program.isEmpty())
    {
        m_error->setText(tr("Error: Executable is not specified"));
    }
    else
    {
        m_error->clear();
    }
    m_preview->setVisible(!is_cmake_based(c.type));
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
    case e_config_type::dotnet:
        // Target frameworks of the selected project; the empty entry builds the project's default.
        modes = QStringList { QString() } +
                dotnet_load_project(QDir(m_root).absoluteFilePath(QString(m_program->text()).replace(QLatin1String("$PROJECT_DIR$"), m_root)))
                    .frameworks;
        break;
    case e_config_type::google_test:
    case e_config_type::catch_test:
    case e_config_type::doctest:
        modes = { QStringLiteral("All in target"), QStringLiteral("Suite"), QStringLiteral("Test"),
                  QStringLiteral("Pattern") };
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
        m_extra_combo->addItem(tr("All targets"));
        m_extra_combo->addItems(c_run_configuration_store::cmake_targets(m_root));
    }
    else if (type == e_config_type::google_test || type == e_config_type::catch_test || type == e_config_type::doctest)
    {
        m_extra_combo->addItems(c_run_configuration_store::cmake_targets(m_root));
    }
    else if (type == e_config_type::ctest)
    {
        m_extra_combo->addItem(QStringLiteral("All CTest"));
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
    else if (type == e_config_type::dotnet_launch_profile)
    {
        m_extra_combo->addItems(
            dotnet_launch_profiles(QDir(m_root).absoluteFilePath(QString(m_program->text()).replace(QLatin1String("$PROJECT_DIR$"), m_root))));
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
        rows = { { m_extra_combo, tr("Target:"), tr("Not selected") },
                 { m_program_row, tr("Executable:"), tr("Not selected") },
                 { m_arguments, tr("Program arguments:"), {} } };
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
        rows = { { m_program_row, tr("Project:"), tr("Auto") },
                 { m_mode, tr("Target framework:"), {} },
                 { m_extra_combo, tr("Command:"), {} },
                 { m_arguments, tr("Program arguments:"), {} } };
        break;
    case e_config_type::dotnet_launch_profile:
        rows = { { m_program_row, tr("Project:"), {} },
                 { m_extra_combo, tr("Launch profile:"), {} },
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
    case e_config_type::google_test:
    case e_config_type::catch_test:
    case e_config_type::doctest:
    {
        const QString kind = m_mode->currentText();
        rows = { { m_extra_combo, tr("Target:"), tr("Not selected") },
                 { m_program_row, tr("Executable:"), tr("Not selected") },
                 { m_mode, tr("Test kind:"), {} } };
        if (kind != QLatin1String("All in target"))
        {
            rows.push_back({ m_options, kind + QLatin1Char(':'), {} });
        }
        rows.push_back({ m_arguments, tr("Program arguments:"), {} });
        break;
    }
    case e_config_type::ctest:
        rows = { { m_extra_combo, tr("Test:"), QStringLiteral("All CTest") },
                 { m_options, tr("CTest arguments:"), QStringLiteral("--extra-verbose") },
                 { m_arguments, tr("Program arguments:"), {} } };
        break;
    case e_config_type::custom_build:
        rows = { { m_extra_combo, tr("Build command:"), QStringLiteral("make -j8") },
                 { m_program_row, tr("Executable:"), tr("Not selected") },
                 { m_arguments, tr("Program arguments:"), {} } };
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
    // Move the used rows to the top in the order of this type, so the form follows the reference order
    // (for example Target before Executable).
    int position = 0;
    for (const row_t& row : rows)
    {
        int r = -1;
        QFormLayout::ItemRole role;
        QWidget* lookup = row.field == m_arguments     ? m_arguments_row
                          : row.field == m_environment ? m_env_row
                                                       : row.field;
        m_form->getWidgetPosition(lookup, &r, &role);
        if (r < 0)
        {
            continue;
        }
        if (r != position)
        {
            const QFormLayout::TakeRowResult taken = m_form->takeRow(r);
            m_form->insertRow(position, taken.labelItem ? taken.labelItem->widget() : nullptr,
                              taken.fieldItem->widget());
            delete taken.labelItem;
            delete taken.fieldItem;
        }
        m_form->setRowVisible(position, false);
        ++position;
    }
    for (const row_t& row : rows)
    {
        int r = -1;
        QFormLayout::ItemRole role;
        QWidget* lookup = row.field == m_arguments     ? m_arguments_row
                          : row.field == m_environment ? m_env_row
                                                       : row.field;
        m_form->getWidgetPosition(lookup, &r, &role);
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
    m_native_box->setVisible(type == e_config_type::application || type == e_config_type::custom_build ||
                             (is_cmake_based(type) && type != e_config_type::ctest));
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
        const e_icon icon = step == QLatin1String("build") || step.startsWith(QLatin1String("cmake:")) ? e_icon::hammer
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
