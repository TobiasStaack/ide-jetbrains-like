/**
 * @file cmake/cmake_settings_pages.cpp
 * @brief Implementation of the Toolchains and CMake settings pages.
 */
#include "cmake/cmake_settings_pages.h"
#include "cmake/cmake_profiles.h"
#include "core/theme.h"
#include "dialogs/settings_icons.h"
#include "dialogs/settings_ui.h"
#include "run/run_field_dialogs.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

QToolButton* tool_button(QWidget* parent, const QString& text, const QString& tip)
{
    auto* b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFixedSize(24, 22);
    settings_icons::apply_glyph_icon(b);
    return b;
}

QLabel* hint_label(QWidget* parent, const QString& text = {})
{
    auto* l = new QLabel(text, parent);
    QFont f = l->font();
    f.setPointSizeF(f.pointSizeF() * 0.9);
    l->setFont(f);
    on_theme_changed(l, [=]() { l->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    l->setWordWrap(true);
    return l;
}

/** @brief Item data role holding whether a profile is shared. */
constexpr int k_shared_role = Qt::UserRole + 1;

/** @brief Profile list delegate: the name, then the reference grey small "shared" subscript for shared profiles. */
class c_profile_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        if (!index.data(k_shared_role).toBool())
        {
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
        const QRect text_rect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);
        const int name_width = opt.fontMetrics.horizontalAdvance(opt.text);
        QFont small = opt.font;
        small.setPointSizeF(small.pointSizeF() * 0.9);
        painter->save();
        painter->setFont(small);
        painter->setPen(get_palette().text_muted);
        const QRect rect =
            text_rect.adjusted(name_width + opt.fontMetrics.horizontalAdvance(QLatin1Char(' ')) + 2, 0, 0, 0);
        painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, QObject::tr("shared"));
        painter->restore();
    }
};

/**
 * @brief Adds a comment under the previous form row, as the reference UI DSL places cell comments: directly below the
 *        field (the form spacing is taken back) with a 2 px bottom gap before the next row.
 */
void add_comment_row(QFormLayout* form, QWidget* parent, const QString& text)
{
    auto* box = new QWidget(parent);
    auto* v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 2);
    // The reference wraps comments at DEFAULT_COMMENT_WIDTH (70 characters); explicit breaks are kept.
    QStringList lines;
    for (const QString& paragraph : text.split(QLatin1Char('\n')))
    {
        QString line;
        for (const QString& word : paragraph.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        {
            if (!line.isEmpty() && line.size() + 1 + word.size() > 70)
            {
                lines << line;
                line.clear();
            }
            line += (line.isEmpty() ? QString() : QStringLiteral(" ")) + word;
        }
        lines << line;
    }
    QLabel* l = hint_label(box, lines.join(QLatin1Char('\n')));
    l->setWordWrap(false);
    l->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    // Take back the form spacing (normalised to 8 px by the settings dialog) so the comment hugs the field.
    l->setContentsMargins(0, -2, 0, 0);
    v->addWidget(l);
    form->addRow(QString(), box);
}

QLabel* link_label(QWidget* parent, const QString& text)
{
    auto* l = new QLabel(parent);
    on_theme_changed(l,
                     [=]()
                     {
                         l->setText(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                        .arg(get_palette().link.name(), text.toHtmlEscaped()));
                     });
    l->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    return l;
}

/** @brief Line edit + folder button in one row. */
QWidget* with_browse(QWidget* parent, QWidget* field, bool directory, const std::function<void(const QString&)>& set)
{
    auto* row = new QWidget(parent);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(4);
    h->addWidget(field, 1);
    auto* browse = tool_button(row, QStringLiteral("📁"), QObject::tr("Browse"));
    h->addWidget(browse);
    QObject::connect(browse, &QToolButton::clicked, row,
                     [row, directory, set]()
                     {
                         const QString path =
                             directory ? QFileDialog::getExistingDirectory(row) : QFileDialog::getOpenFileName(row);
                         if (!path.isEmpty())
                         {
                             set(path);
                         }
                     });
    return row;
}

/** @brief the reference status line under Toolset / CMake: green check + "Version: x" or red cross + "Not found". */
void show_version(QLabel* label, const QString& version)
{
    if (version.isEmpty())
    {
        settings_icons::set_status(label, false, QObject::tr("Not found"));
    }
    else
    {
        settings_icons::set_status(label, true, QObject::tr("Version: %1").arg(version));
    }
}

/** @brief Form label for a field that belongs to the row above (Build Tool / C / C++ Compiler under CMake). */
QLabel* sub_label(QWidget* parent, const QString& text)
{
    auto* l = new QLabel(text, parent);
    l->setContentsMargins(8, 0, 0, 0);
    return l;
}

} // namespace

list_toolbar_t list_toolbar_t::create(QWidget* parent)
{
    list_toolbar_t t;
    t.bar = new QWidget(parent);
    auto* h = new QHBoxLayout(t.bar);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    t.add = tool_button(t.bar, QStringLiteral("+"), QObject::tr("Add"));
    t.remove = tool_button(t.bar, QStringLiteral("−"), QObject::tr("Remove"));
    t.copy = tool_button(t.bar, QStringLiteral("⧉"), QObject::tr("Copy"));
    t.up = tool_button(t.bar, QStringLiteral("↑"), QObject::tr("Move Up"));
    t.down = tool_button(t.bar, QStringLiteral("↓"), QObject::tr("Move Down"));
    for (QToolButton* b : { t.add, t.remove, t.copy, t.up, t.down })
    {
        h->addWidget(b);
    }
    h->addStretch(1);
    return t;
}

// ---------------------------------------------------------------------------------------------------------------
// Toolchains

c_toolchains_page::c_toolchains_page(QWidget* parent) : QWidget(parent), m_items(c_toolchains::load())
{
    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 8, 0, 0);

    auto* left = new QWidget(this);
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(2);
    list_toolbar_t bar = list_toolbar_t::create(left);
    lv->addWidget(bar.bar);
    m_list = new QListWidget(left);
    m_list->setFixedWidth(150);
    m_list->setIconSize(QSize(16, 16));
    lv->addWidget(m_list, 1);
    root->addWidget(left);
    root->addSpacing(8);

    m_form = new QWidget(this);
    auto* form = new QFormLayout(m_form);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(6);
    root->addWidget(m_form, 1);

    // Name + "Add environment ▾"
    auto* name_row = new QWidget(m_form);
    auto* nh = new QHBoxLayout(name_row);
    nh->setContentsMargins(0, 0, 0, 0);
    m_name = new QLineEdit(name_row);
    nh->addWidget(m_name, 1);
    auto* add_env = new QToolButton(name_row);
    add_env->setText(tr("Add environment") + QStringLiteral(" \u25BE"));
    add_env->setAutoRaise(true);
    add_env->setPopupMode(QToolButton::InstantPopup);
    on_theme_changed(
        add_env,
        [=]() { add_env->setStyleSheet(QStringLiteral("QToolButton { color: %1; }").arg(get_palette().link.name())); });
    auto* env_menu = new QMenu(add_env);
    env_menu->addAction(tr("From file"), this,
                        [this]()
                        {
                            const QString file =
                                QFileDialog::getOpenFileName(this, tr("Environment File"), QString(),
                                                             tr("Scripts (*.bat *.cmd *.sh);;All files (*)"));
                            if (!file.isEmpty() && m_current >= 0)
                            {
                                m_items[static_cast<size_t>(m_current)].environment_file = file;
                                show_item(m_current);
                            }
                        });
    env_menu->addAction(tr("Remove environment"), this,
                        [this]()
                        {
                            if (m_current >= 0)
                            {
                                m_items[static_cast<size_t>(m_current)].environment_file.clear();
                                show_item(m_current);
                            }
                        });
    add_env->setMenu(env_menu);
    nh->addWidget(add_env);
    form->addRow(tr("Name:"), name_row);
    m_env_file = hint_label(m_form);
    form->addRow(QString(), m_env_file);

    m_toolset = new QComboBox(m_form);
    m_toolset->setEditable(true);
    form->addRow(tr("Toolset:"), with_browse(m_form, m_toolset, true, [this](const QString& p)
                                             { m_toolset->setEditText(QDir::fromNativeSeparators(p)); }));
    m_toolset_hint = new QLabel(m_form);
    {
        auto* row = new QWidget(m_form);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(m_toolset_hint);
        h->addStretch(1);
        QLabel* download = link_label(row, tr("Download..."));
        download->setToolTip(tr("Download a MinGW-w64 toolset"));
        connect(download, &QLabel::linkActivated, this,
                []() { QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.mingw-w64.org/downloads/"))); });
        h->addWidget(download);
        form->addRow(QString(), row);
    }

    m_vs_row = new QWidget(m_form);
    auto* vg = new QHBoxLayout(m_vs_row);
    vg->setContentsMargins(0, 0, 0, 0);
    auto column = [this, vg](const QString& label, QComboBox*& combo, const QStringList& items, bool editable)
    {
        auto* box = new QVBoxLayout();
        box->setSpacing(2);
        box->addWidget(new QLabel(label, m_vs_row));
        combo = new QComboBox(m_vs_row);
        combo->addItems(items);
        combo->setEditable(editable);
        box->addWidget(combo);
        vg->addLayout(box);
    };
    column(tr("Architecture:"), m_arch,
           { QStringLiteral("amd64"), QStringLiteral("x86"), QStringLiteral("arm64"), QStringLiteral("amd64_x86"),
             QStringLiteral("amd64_arm64"), QStringLiteral("x86_amd64") },
           false);
    column(tr("Platform:"), m_platform, { QString(), QStringLiteral("store"), QStringLiteral("uwp") }, false);
    column(tr("Version:"), m_sdk, { QString() }, true);
    m_sdk->lineEdit()->setPlaceholderText(tr("8.1 or Windows 10 SDK version"));
    form->addRow(QString(), m_vs_row);

    m_cmake = new QComboBox(m_form);
    m_cmake->setEditable(true);
    m_cmake->addItem(QStringLiteral("Bundled"));
    form->addRow(tr("CMake:"), with_browse(m_form, m_cmake, false, [this](const QString& p)
                                           { m_cmake->setEditText(QDir::fromNativeSeparators(p)); }));
    m_cmake_hint = new QLabel(m_form);
    form->addRow(QString(), m_cmake_hint);

    auto browse_line = [this, form](const QString& label, QLineEdit*& edit)
    {
        edit = new QLineEdit(m_form);
        QLineEdit* e = edit;
        form->addRow(sub_label(m_form, label), with_browse(m_form, edit, false, [e](const QString& p)
                                                           { e->setText(QDir::fromNativeSeparators(p)); }));
    };
    browse_line(tr("Build Tool:"), m_build_tool);
    browse_line(tr("C Compiler:"), m_cc);
    browse_line(tr("C++ Compiler:"), m_cxx);

    m_debugger = new QComboBox(m_form);
    m_debugger->setEditable(true);
    // The reference order: bundled debuggers, the GDB found on PATH, then the custom entries.
    m_debugger->addItems({ QStringLiteral("Bundled GDB"), QStringLiteral("Bundled LLDB") });
    if (const QString gdb = QStandardPaths::findExecutable(QStringLiteral("gdb")); !gdb.isEmpty())
    {
        m_debugger->addItem(QDir::toNativeSeparators(gdb));
    }
    m_debugger->addItems({ tr("Custom GDB executable"), tr("Custom LLDB executable") });
    connect(m_debugger, &QComboBox::activated, this,
            [this](int index)
            {
                const QString text = m_debugger->itemText(index);
                if (text != tr("Custom GDB executable") && text != tr("Custom LLDB executable"))
                {
                    return;
                }
                const QString path =
                    QFileDialog::getOpenFileName(this, tr("Select %1").arg(text.section(QLatin1Char(' '), 1, 1)));
                m_debugger->setEditText(path.isEmpty() ? QStringLiteral("Bundled GDB")
                                                       : QDir::fromNativeSeparators(path));
                store_form();
                refresh_hints();
            });
    form->addItem(new QSpacerItem(0, 10));
    form->addRow(tr("Debugger:"), m_debugger);
    m_debugger_hint = new QLabel(m_form);
    form->addRow(QString(), m_debugger_hint);
    {
        auto* deprecated = new QLabel(m_form);
        deprecated->setTextFormat(Qt::RichText);
        deprecated->setWordWrap(true);
        deprecated->setText(QStringLiteral("<img src=\":/icons/warning.svg\" width=\"12\" height=\"12\" "
                                           "style=\"vertical-align:middle\">&nbsp;") +
                            tr("The toolchain Debugger is deprecated. Use Debug Profiles instead."));
        form->addRow(QString(), deprecated);
    }

    // Master list toolbar.
    auto* add_menu = new QMenu(bar.add);
    for (e_toolchain_kind kind : toolchain_t::all_kinds())
    {
        QAction* a = add_menu->addAction(toolchain_t::kind_name(kind), this,
                                         [this, kind]()
                                         {
                                             store_form();
                                             toolchain_t t = c_toolchains::create(kind);
                                             QString name = t.name;
                                             for (int i = 2;; ++i)
                                             {
                                                 bool taken = false;
                                                 for (const toolchain_t& o : m_items)
                                                 {
                                                     taken |= o.name == name;
                                                 }
                                                 if (!taken)
                                                 {
                                                     break;
                                                 }
                                                 name = t.name + QStringLiteral(" %1").arg(i);
                                             }
                                             t.name = name;
                                             m_items.push_back(t);
                                             rebuild_list();
                                             m_list->setCurrentRow(static_cast<int>(m_items.size()) - 1);
                                             emit changed();
                                         });
        a->setEnabled(toolchain_t::kind_supported(kind));
    }
    bar.add->setMenu(add_menu);
    bar.add->setPopupMode(QToolButton::InstantPopup);
    connect(bar.remove, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                m_items.erase(m_items.begin() + m_current);
                m_current = -1;
                rebuild_list();
                m_list->setCurrentRow(qMin(m_list->count() - 1, 0));
                emit changed();
            });
    connect(bar.copy, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                store_form();
                toolchain_t t = m_items[static_cast<size_t>(m_current)];
                t.name += tr(" (copy)");
                m_items.push_back(t);
                rebuild_list();
                m_list->setCurrentRow(static_cast<int>(m_items.size()) - 1);
                emit changed();
            });
    auto move = [this](int delta)
    {
        const int to = m_current + delta;
        if (m_current < 0 || to < 0 || to >= static_cast<int>(m_items.size()))
        {
            return;
        }
        store_form();
        std::swap(m_items[static_cast<size_t>(m_current)], m_items[static_cast<size_t>(to)]);
        m_current = -1;
        rebuild_list();
        m_list->setCurrentRow(to);
        emit changed();
    };
    connect(bar.up, &QToolButton::clicked, this, [move]() { move(-1); });
    connect(bar.down, &QToolButton::clicked, this, [move]() { move(1); });

    connect(m_list, &QListWidget::currentRowChanged, this,
            [this](int row)
            {
                store_form();
                show_item(row);
            });
    for (QLineEdit* e : { m_name, m_build_tool, m_cc, m_cxx })
    {
        connect(e, &QLineEdit::editingFinished, this,
                [this]()
                {
                    store_form();
                    refresh_hints();
                });
    }
    connect(m_name, &QLineEdit::textEdited, this,
            [this](const QString& text)
            {
                if (m_current >= 0)
                {
                    m_items[static_cast<size_t>(m_current)].name = text;
                    const bool is_default = m_current == 0;
                    m_list->item(m_current)->setText(is_default ? text + tr(" (default)") : text);
                    emit changed();
                }
            });
    for (QComboBox* c : { m_toolset, m_cmake, m_arch, m_platform, m_sdk, m_debugger })
    {
        connect(c, &QComboBox::currentTextChanged, this,
                [this]()
                {
                    store_form();
                    refresh_hints();
                });
    }

    rebuild_list();
    m_list->setCurrentRow(m_items.empty() ? -1 : 0);
    if (m_items.empty())
    {
        m_form->setEnabled(false);
    }
}

void c_toolchains_page::rebuild_list()
{
    m_loading = true;
    m_list->clear();
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        m_list->addItem(i == 0 ? m_items[i].name + tr(" (default)") : m_items[i].name);
    }
    m_loading = false;
}

void c_toolchains_page::show_item(int index)
{
    m_current = index;
    m_form->setEnabled(index >= 0);
    if (index < 0 || index >= static_cast<int>(m_items.size()))
    {
        return;
    }
    m_loading = true;
    const toolchain_t& t = m_items[static_cast<size_t>(index)];
    m_name->setText(t.name);
    m_toolset->clear();
    if (t.kind == e_toolchain_kind::visual_studio)
    {
        m_toolset->addItems(c_toolchains::visual_studio_installations());
    }
    else if (t.kind == e_toolchain_kind::mingw)
    {
        m_toolset->addItem(c_toolchains::create(e_toolchain_kind::mingw).toolset);
    }
    m_toolset->setEditText(t.toolset);
    m_vs_row->setVisible(t.kind == e_toolchain_kind::visual_studio);
    m_arch->setCurrentText(t.architecture);
    m_platform->setCurrentText(t.platform);
    m_sdk->setEditText(t.sdk_version);
    m_cmake->setEditText(t.cmake.isEmpty() ? QStringLiteral("Bundled") : t.cmake);
    m_build_tool->setText(t.build_tool);
    m_cc->setText(t.c_compiler);
    m_cxx->setText(t.cxx_compiler);
    m_debugger->setEditText(c_toolchains::debugger_name(t));
    m_env_file->setText(t.environment_file.isEmpty() ? QString() : tr("Environment: %1").arg(t.environment_file));
    m_env_file->setVisible(!t.environment_file.isEmpty());
    m_loading = false;
    refresh_hints();
}

void c_toolchains_page::store_form()
{
    if (m_loading || m_current < 0 || m_current >= static_cast<int>(m_items.size()))
    {
        return;
    }
    toolchain_t& t = m_items[static_cast<size_t>(m_current)];
    t.name = m_name->text().trimmed();
    t.toolset = QDir::fromNativeSeparators(m_toolset->currentText().trimmed());
    t.architecture = m_arch->currentText();
    t.platform = m_platform->currentText();
    t.sdk_version = m_sdk->currentText().trimmed();
    const QString cmake = m_cmake->currentText().trimmed();
    t.cmake = cmake == QLatin1String("Bundled") ? QString() : cmake;
    t.build_tool = m_build_tool->text().trimmed();
    t.c_compiler = m_cc->text().trimmed();
    t.cxx_compiler = m_cxx->text().trimmed();
    const QString dbg = m_debugger->currentText().trimmed();
    t.debugger = dbg.startsWith(QLatin1String("Bundled")) ? QString() : dbg;
}

void c_toolchains_page::refresh_hints()
{
    if (m_current < 0 || m_current >= static_cast<int>(m_items.size()))
    {
        return;
    }
    const toolchain_t& t = m_items[static_cast<size_t>(m_current)];
    if (t.kind == e_toolchain_kind::system)
    {
        m_toolset_hint->clear();
    }
    else
    {
        show_version(m_toolset_hint, c_toolchains::toolset_version(t));
    }
    show_version(m_cmake_hint, c_toolchains::tool_version(c_toolchains::cmake_program(t)));
    toolchain_t current = t;
    current.debugger = m_debugger->currentText().trimmed();
    show_version(m_debugger_hint, c_toolchains::tool_version(c_toolchains::debugger_program(current)));
    // The reference shows "Let CMake detect" for an empty build tool and "Detect automatically" for empty compilers.
    m_build_tool->setPlaceholderText(tr("Let CMake detect"));
    m_cc->setPlaceholderText(tr("Detect automatically"));
    m_cxx->setPlaceholderText(tr("Detect automatically"));
}

std::vector<toolchain_t> c_toolchains_page::toolchains()
{
    store_form();
    return m_items;
}

void c_toolchains_page::save()
{
    c_toolchains::save(toolchains());
}

QString c_toolchains_page::fingerprint()
{
    QStringList parts;
    for (const toolchain_t& t : toolchains())
    {
        parts << QStringList { t.name,       toolchain_t::kind_id(t.kind),
                               t.toolset,    t.architecture,
                               t.platform,   t.sdk_version,
                               t.cmake,      t.build_tool,
                               t.c_compiler, t.cxx_compiler,
                               t.debugger,   t.environment_file }
                     .join(QChar(0x1f));
    }
    return parts.join(QChar(0x1e));
}

void c_toolchains_page::revert()
{
    m_items = c_toolchains::load();
    m_current = -1;
    rebuild_list();
    m_list->setCurrentRow(-1);
    m_list->setCurrentRow(m_items.empty() ? -1 : 0);
    emit changed();
}

// ---------------------------------------------------------------------------------------------------------------
// CMake profiles

c_cmake_profiles_page::c_cmake_profiles_page(const QString& project_root, c_toolchains_page* toolchains,
                                             QWidget* parent)
    : QWidget(parent), m_root(project_root), m_toolchains_page(toolchains),
      m_project(cmake_project_t::load(project_root))
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 8, 0, 0);
    // "Revert changes" is shown by the settings dialog header (c_settings_dialog).
    m_reload =
        new QCheckBox(tr("Reload CMake project on editing CMakeLists.txt or other CMake configuration files"), this);
    m_reload->setChecked(m_project.reload_on_edit);
    root->addWidget(m_reload);
    auto* reload_hint = hint_label(this, tr("External changes, such as VCS update, always trigger project reload"));
    reload_hint->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
    root->addWidget(reload_hint);
    root->addSpacing(10);
    root->addWidget(settings_ui::titled_separator(tr("Profiles"), this));
    root->addWidget(new QLabel(tr("Profile is a named set of build options. For example, create separate profiles for "
                                  "Debug and Release builds and switch between them when needed."),
                               this));
    qobject_cast<QLabel*>(root->itemAt(root->count() - 1)->widget())->setWordWrap(true);

    auto* body = new QHBoxLayout();
    root->addLayout(body, 1);
    auto* left = new QWidget(this);
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(2);
    list_toolbar_t bar = list_toolbar_t::create(left);
    lv->addWidget(bar.bar);
    m_list = new QListWidget(left);
    m_list->setFixedWidth(130);
    m_list->setIconSize(QSize(16, 16));
    m_list->setItemDelegate(new c_profile_delegate(m_list));
    lv->addWidget(m_list, 1);
    body->addWidget(left);
    body->addSpacing(8);

    m_form = new QWidget(this);
    auto* form = new QFormLayout(m_form);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(6);
    body->addWidget(m_form, 1);
    // Empty states of the reference master-details panel.
    m_form_empty = new QLabel(this);
    m_form_empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(
        m_form_empty,
        [this]() { m_form_empty->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    body->addWidget(m_form_empty, 1);
    m_list_empty = new QLabel(m_list->viewport());
    m_list_empty->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_list_empty->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    on_theme_changed(m_list_empty,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         m_list_empty->setText(
                             QStringLiteral("<div style=\"color:%1\">%2</div><div><a href=\"#\" style=\"color:%3; "
                                            "text-decoration:none;\">%4</a></div>")
                                 .arg(pal.text_muted.name(), tr("No profiles added.").toHtmlEscaped(), pal.link.name(),
                                      tr("Add profile").toHtmlEscaped()));
                     });

    m_enabled = new QCheckBox(tr("Enable profile"), m_form);
    form->addRow(m_enabled);

    auto* name_row = new QWidget(m_form);
    auto* nh = new QHBoxLayout(name_row);
    nh->setContentsMargins(0, 0, 0, 0);
    m_name = new QLineEdit(name_row);
    nh->addWidget(m_name, 1);
    m_share = new QCheckBox(tr("Share"), name_row);
    m_share->setToolTip(tr("Shared profiles are stored in .tside/cmake.json, which can be shared through VCS"));
    nh->addWidget(m_share);
    {
        auto* help = new QLabel(name_row);
        on_theme_changed(help, [help]()
                         { help->setPixmap(settings_icons::icon(QStringLiteral("help"), 14).pixmap(14, 14)); });
        help->setToolTip(tr("Shared profiles are stored in the project directory and can be committed to VCS"));
        nh->addWidget(help);
    }
    form->addRow(tr("Name:"), name_row);

    auto* type_row = new QWidget(m_form);
    auto* th = new QHBoxLayout(type_row);
    th->setContentsMargins(0, 0, 0, 0);
    m_build_type = new QComboBox(type_row);
    m_build_type->setEditable(true);
    m_build_type->addItems({ QStringLiteral("Default"), QStringLiteral("Debug"), QStringLiteral("Release"),
                             QStringLiteral("RelWithDebInfo"), QStringLiteral("MinSizeRel") });
    th->addWidget(m_build_type, 1);
    th->addWidget(hint_label(type_row, tr("Corresponds to CMAKE_BUILD_TYPE")));
    form->addRow(tr("Build type:"), type_row);

    auto* tc_row = new QWidget(m_form);
    auto* tch = new QHBoxLayout(tc_row);
    tch->setContentsMargins(0, 0, 0, 0);
    m_toolchain = new QComboBox(tc_row);
    tch->addWidget(m_toolchain, 1);
    QLabel* manage = link_label(tc_row, tr("Manage toolchains..."));
    connect(manage, &QLabel::linkActivated, this, &c_cmake_profiles_page::manage_toolchains);
    tch->addWidget(manage);
    form->addRow(tr("Toolchain:"), tc_row);

    m_generator = new QComboBox(m_form);
    form->addRow(tr("Generator:"), m_generator);

    auto* options_head = new QWidget(m_form);
    auto* oh = new QHBoxLayout(options_head);
    oh->setContentsMargins(0, 0, 0, 0);
    oh->addWidget(new QLabel(tr("CMake options:"), options_head));
    oh->addStretch(1);
    QLabel* all_options = link_label(options_head, tr("All CMake options") + QStringLiteral(" \u2197"));
    connect(all_options, &QLabel::linkActivated, this,
            []()
            {
                QDesktopServices::openUrl(
                    QUrl(QStringLiteral("https://cmake.org/cmake/help/latest/manual/cmake.1.html")));
            });
    oh->addWidget(all_options);
    form->addRow(options_head);
    m_options = new QLineEdit(m_form);
    form->addRow(attach_expand_button(m_options, tr("CMake options")));

    // Cache variables (collapsible).
    m_cache_toggle = new QToolButton(m_form);
    m_cache_toggle->setText(tr("Cache variables"));
    m_cache_toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_cache_toggle->setIcon(settings_icons::icon(QStringLiteral("chevron_right"), 12));
    m_cache_toggle->setAutoRaise(true);
    m_cache_toggle->setCheckable(true);
    form->addRow(m_cache_toggle);
    m_cache_box = new QWidget(m_form);
    auto* cv = new QVBoxLayout(m_cache_box);
    cv->setContentsMargins(0, 0, 0, 0);
    auto* cache_bar = new QHBoxLayout();
    QToolButton* reset = tool_button(m_cache_box, QStringLiteral("⟲"), tr("Reset all to cached values"));
    QToolButton* undo = tool_button(m_cache_box, QStringLiteral("↶"), tr("Revert selected variable"));
    cache_bar->addWidget(reset);
    cache_bar->addWidget(undo);
    cache_bar->addStretch(1);
    m_show_advanced = new QCheckBox(tr("Show advanced"), m_cache_box);
    cache_bar->addWidget(m_show_advanced);
    cv->addLayout(cache_bar);
    m_cache = new QTreeWidget(m_cache_box);
    m_cache->setColumnCount(2);
    m_cache->setHeaderLabels({ tr("Name"), tr("Value") });
    m_cache->setRootIsDecorated(false);
    m_cache->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_cache->header()->resizeSection(0, 220);
    m_cache->setMinimumHeight(140);
    cv->addWidget(m_cache);
    m_cache_box->setVisible(false);
    form->addRow(m_cache_box);
    connect(m_cache_toggle, &QToolButton::toggled, this,
            [this](bool on)
            {
                m_cache_toggle->setIcon(
                    settings_icons::icon(on ? QStringLiteral("chevron_down") : QStringLiteral("chevron_right"), 12));
                m_cache_box->setVisible(on);
                if (on)
                {
                    refresh_cache();
                }
            });
    connect(m_show_advanced, &QCheckBox::toggled, this, [this]() { refresh_cache(); });
    auto set_define = [this](const QString& name, const QString& value, bool remove_only)
    {
        QStringList args = c_cmake::split_arguments(m_options->text());
        const QString prefix = QStringLiteral("-D") + name;
        args.erase(std::remove_if(
                       args.begin(), args.end(), [&prefix](const QString& a)
                       { return a.startsWith(prefix + QLatin1Char('=')) || a.startsWith(prefix + QLatin1Char(':')); }),
                   args.end());
        if (!remove_only)
        {
            args << prefix + QLatin1Char('=') + value;
        }
        for (QString& a : args)
        {
            if (a.contains(QLatin1Char(' ')))
            {
                a = QLatin1Char('"') + a + QLatin1Char('"');
            }
        }
        m_options->setText(args.join(QLatin1Char(' ')));
        store_form();
    };
    connect(m_cache, &QTreeWidget::itemChanged, this,
            [this, set_define](QTreeWidgetItem* item, int column)
            {
                if (m_loading || column != 1)
                {
                    return;
                }
                const bool is_bool = item->data(1, Qt::UserRole).toBool();
                const QString value =
                    is_bool ? (item->checkState(1) == Qt::Checked ? QStringLiteral("ON") : QStringLiteral("OFF"))
                            : item->text(1);
                if (is_bool)
                {
                    m_loading = true;
                    item->setText(1, value);
                    m_loading = false;
                }
                QFont f = item->font(0);
                f.setBold(true);
                item->setFont(0, f);
                set_define(item->text(0), value, false);
            });
    connect(undo, &QToolButton::clicked, this,
            [this, set_define]()
            {
                if (QTreeWidgetItem* item = m_cache->currentItem())
                {
                    set_define(item->text(0), QString(), true);
                    refresh_cache();
                }
            });
    connect(reset, &QToolButton::clicked, this,
            [this, set_define]()
            {
                for (int i = 0; i < m_cache->topLevelItemCount(); ++i)
                {
                    set_define(m_cache->topLevelItem(i)->text(0), QString(), true);
                }
                refresh_cache();
            });

    m_build_dir = new QLineEdit(m_form);
    form->addRow(tr("Build directory:"),
                 with_browse(m_form, m_build_dir, true,
                             [this](const QString& p)
                             {
                                 const QString rel = QDir(m_root).relativeFilePath(p);
                                 m_build_dir->setText(rel.startsWith(QLatin1String("..")) ? p : rel);
                                 store_form();
                             }));
    add_comment_row(form, m_form,
                    tr("You can specify an absolute path or relative to the project root\n"
                       "Available macros '$PROJECT_DIR$', '$PROJECT_NAME$' and "
                       "'$USER_HOME$'"));
    m_build_options = new QLineEdit(m_form);
    form->addRow(tr("Build options:"), attach_expand_button(m_build_options, tr("Build options")));
    add_comment_row(form, m_form,
                    tr("Arguments after '--' are passed to the build, other arguments are "
                       "CMake command line parameters. Default options depend on the "
                       "toolchain's environment."));
    m_environment = new QLineEdit(m_form);
    m_environment->setPlaceholderText(tr("Environment variables"));
    form->addRow(tr("Environment:"), attach_environment_button(m_environment));
    add_comment_row(form, m_form,
                    tr("Additional variables for CMake generation and build. The values "
                       "are added to system and toolchain variables."));

    // Toolbar.
    connect(bar.add, &QToolButton::clicked, this,
            [this]()
            {
                store_form();
                // The reference collects CMAKE_CONFIGURATION_TYPES from the loaded profiles' caches.
                QStringList registered;
                for (const cmake_profile_t& existing : m_project.profiles)
                {
                    for (const cmake_cache_entry_t& e : c_cmake::cache(existing.build_path(m_root)))
                    {
                        if (e.name != QLatin1String("CMAKE_CONFIGURATION_TYPES"))
                        {
                            continue;
                        }
                        for (const QString& type : e.value.split(QLatin1Char(';'), Qt::SkipEmptyParts))
                        {
                            if (!registered.contains(type.trimmed()))
                            {
                                registered << type.trimmed();
                            }
                        }
                    }
                }
                cmake_profile_t p = cmake_profiles::create_next(m_project, registered);
                m_project.profiles.push_back(p);
                rebuild_list();
                m_list->setCurrentRow(static_cast<int>(m_project.profiles.size()) - 1);
            });
    connect(m_list_empty, &QLabel::linkActivated, bar.add, &QToolButton::click);
    connect(bar.remove, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                m_project.profiles.erase(m_project.profiles.begin() + m_current);
                const int next = qMin(m_current, static_cast<int>(m_project.profiles.size()) - 1);
                m_current = -1;
                rebuild_list();
                m_list->setCurrentRow(next);
                show_item(next);
            });
    connect(bar.copy, &QToolButton::clicked, this,
            [this]()
            {
                if (m_current < 0)
                {
                    return;
                }
                store_form();
                cmake_profile_t p =
                    cmake_profiles::copy_of(m_project, m_project.profiles[static_cast<size_t>(m_current)]);
                m_project.profiles.push_back(p);
                rebuild_list();
                m_list->setCurrentRow(static_cast<int>(m_project.profiles.size()) - 1);
            });
    auto move = [this](int delta)
    {
        const int to = m_current + delta;
        if (m_current < 0 || to < 0 || to >= static_cast<int>(m_project.profiles.size()))
        {
            return;
        }
        store_form();
        std::swap(m_project.profiles[static_cast<size_t>(m_current)], m_project.profiles[static_cast<size_t>(to)]);
        m_current = -1;
        rebuild_list();
        m_list->setCurrentRow(to);
    };
    connect(bar.up, &QToolButton::clicked, this, [move]() { move(-1); });
    connect(bar.down, &QToolButton::clicked, this, [move]() { move(1); });
    connect(m_list, &QListWidget::currentRowChanged, this,
            [this](int row)
            {
                store_form();
                show_item(row);
            });
    connect(m_name, &QLineEdit::textEdited, this,
            [this](const QString& text)
            {
                if (m_current < 0)
                {
                    return;
                }
                m_project.profiles[static_cast<size_t>(m_current)].name = text;
                m_list->item(m_current)->setText(text);
                refresh_placeholders();
            });
    for (QLineEdit* e : { m_options, m_build_dir, m_build_options, m_environment })
    {
        connect(e, &QLineEdit::textChanged, this, [this]() { store_form(); });
    }
    // The reference renames a profile whose name is still the generated "<build type>[-<toolchain>]".
    for (QComboBox* c : { m_build_type, m_toolchain })
    {
        connect(c, &QComboBox::currentTextChanged, this,
                [this]()
                {
                    if (m_loading || m_current < 0 || m_current >= static_cast<int>(m_project.profiles.size()))
                    {
                        return;
                    }
                    const cmake_profile_t& p = m_project.profiles[static_cast<size_t>(m_current)];
                    static const QRegularExpression numbered(QStringLiteral(R"(\s*\(\d+\)$)"));
                    QString base = p.name;
                    base.remove(numbered);
                    if (base != cmake_profiles::generated_name(p.build_type, p.toolchain))
                    {
                        return;
                    }
                    const QString type = m_build_type->currentText().trimmed();
                    cmake_project_t others = m_project;
                    others.profiles.erase(others.profiles.begin() + m_current);
                    QString name = cmake_profiles::generated_name(type == QLatin1String("Default") ? QString() : type,
                                                                  m_toolchain->currentData().toString());
                    for (int i = 1; cmake_profiles::find(others, name); ++i)
                    {
                        name = QStringLiteral("%1 (%2)")
                                   .arg(cmake_profiles::generated_name(type, m_toolchain->currentData().toString()))
                                   .arg(i);
                    }
                    m_name->setText(name);
                    m_project.profiles[static_cast<size_t>(m_current)].name = name;
                    m_list->item(m_current)->setText(name);
                });
    }
    for (QComboBox* c : { m_build_type, m_toolchain, m_generator })
    {
        connect(c, &QComboBox::currentTextChanged, this,
                [this]()
                {
                    // Filling the generator combo in refresh_placeholders() must not re-enter it.
                    if (m_loading)
                    {
                        return;
                    }
                    store_form();
                    refresh_placeholders();
                });
    }
    connect(m_enabled, &QCheckBox::toggled, this,
            [this]()
            {
                store_form();
                rebuild_list();
                m_list->setCurrentRow(m_current);
            });
    connect(m_share, &QCheckBox::toggled, this,
            [this](bool on)
            {
                store_form();
                if (!m_loading && m_current >= 0 && m_list->item(m_current))
                {
                    m_list->item(m_current)->setData(k_shared_role, on);
                }
            });
    if (m_toolchains_page)
    {
        connect(m_toolchains_page, &c_toolchains_page::changed, this, &c_cmake_profiles_page::refresh_toolchains);
    }

    refresh_toolchains();
    rebuild_list();
    int selected = 0;
    for (size_t i = 0; i < m_project.profiles.size(); ++i)
    {
        if (m_project.profiles[i].name == m_project.selected)
        {
            selected = static_cast<int>(i);
        }
    }
    m_list->setCurrentRow(selected);
    // The list may already be at the row (no signal): show it explicitly, -1 when there are no profiles.
    show_item(m_project.profiles.empty() ? -1 : selected);
    setEnabled(!m_root.isEmpty());
}

QString c_cmake_profiles_page::fingerprint()
{
    const cmake_project_t p = project();
    QStringList parts { p.reload_on_edit ? QStringLiteral("1") : QStringLiteral("0") };
    for (const cmake_profile_t& f : p.profiles)
    {
        parts << QStringList { f.enabled ? QStringLiteral("1") : QStringLiteral("0"),
                               f.name,
                               f.shared ? QStringLiteral("1") : QStringLiteral("0"),
                               f.build_type,
                               f.toolchain,
                               f.generator,
                               f.options,
                               f.build_directory,
                               f.build_options,
                               f.environment }
                     .join(QChar(0x1f));
    }
    return parts.join(QChar(0x1e));
}

void c_cmake_profiles_page::revert()
{
    m_project = cmake_project_t::load(m_root);
    m_loading = true;
    m_reload->setChecked(m_project.reload_on_edit);
    m_loading = false;
    m_current = -1;
    rebuild_list();
    int selected = 0;
    for (size_t i = 0; i < m_project.profiles.size(); ++i)
    {
        if (m_project.profiles[i].name == m_project.selected)
        {
            selected = static_cast<int>(i);
        }
    }
    m_list->setCurrentRow(-1);
    m_list->setCurrentRow(selected);
    show_item(m_project.profiles.empty() ? -1 : selected);
}

void c_cmake_profiles_page::refresh_toolchains()
{
    const bool was_loading = m_loading;
    m_loading = true;
    const std::vector<toolchain_t> list = m_toolchains_page ? m_toolchains_page->toolchains() : c_toolchains::load();
    m_toolchain->clear();
    m_toolchain->addItem(tr("Use default  %1").arg(list.empty() ? tr("<none>") : list.front().name), QString());
    for (const toolchain_t& t : list)
    {
        m_toolchain->addItem(t.name, t.name);
    }
    m_loading = was_loading;
    if (m_current >= 0)
    {
        const QString name = m_project.profiles[static_cast<size_t>(m_current)].toolchain;
        const int index = m_toolchain->findData(name);
        m_toolchain->setCurrentIndex(index < 0 ? 0 : index);
    }
    refresh_placeholders();
}

void c_cmake_profiles_page::rebuild_list()
{
    m_loading = true;
    m_list->clear();
    for (const cmake_profile_t& p : m_project.profiles)
    {
        auto* item = new QListWidgetItem(QIcon(QStringLiteral(":/icons/ft_cmake.svg")), p.name, m_list);
        item->setData(k_shared_role, p.shared);
        if (!p.enabled)
        {
            set_themed_foreground(item, &palette_t::text_muted);
        }
    }
    m_loading = false;
}

void c_cmake_profiles_page::show_item(int index)
{
    m_current = index;
    const bool valid = index >= 0 && index < static_cast<int>(m_project.profiles.size());
    m_form->setVisible(valid);
    m_form_empty->setVisible(!valid);
    m_form_empty->setText(m_project.profiles.empty() ? tr("Add profile to configure")
                                                     : tr("Select profile to configure"));
    m_list_empty->setVisible(m_project.profiles.empty());
    m_list_empty->setGeometry(0, 24, m_list->viewport()->width(), 40);
    m_form->setEnabled(index >= 0);
    if (index < 0 || index >= static_cast<int>(m_project.profiles.size()))
    {
        return;
    }
    m_loading = true;
    const cmake_profile_t& p = m_project.profiles[static_cast<size_t>(index)];
    m_enabled->setChecked(p.enabled);
    m_name->setText(p.name);
    m_share->setChecked(p.shared);
    m_build_type->setCurrentText(p.build_type.isEmpty() ? QStringLiteral("Default") : p.build_type);
    const int tc = m_toolchain->findData(p.toolchain);
    m_toolchain->setCurrentIndex(tc < 0 ? 0 : tc);
    m_options->setText(p.options);
    m_build_dir->setText(p.build_directory);
    m_build_options->setText(p.build_options);
    m_environment->setText(p.environment);
    m_loading = false;
    refresh_placeholders();
    const int gen = m_generator->findData(p.generator);
    m_loading = true;
    m_generator->setCurrentIndex(gen < 0 ? 0 : gen);
    m_loading = false;
    if (m_cache_box->isVisible())
    {
        refresh_cache();
    }
}

void c_cmake_profiles_page::store_form()
{
    if (m_loading || m_current < 0 || m_current >= static_cast<int>(m_project.profiles.size()))
    {
        return;
    }
    cmake_profile_t& p = m_project.profiles[static_cast<size_t>(m_current)];
    p.enabled = m_enabled->isChecked();
    p.name = m_name->text().trimmed();
    p.shared = m_share->isChecked();
    const QString type = m_build_type->currentText().trimmed();
    p.build_type = type == QLatin1String("Default") ? QString() : type;
    p.toolchain = m_toolchain->currentData().toString();
    p.generator = m_generator->currentData().toString();
    p.options = m_options->text().trimmed();
    p.build_directory = m_build_dir->text().trimmed();
    p.build_options = m_build_options->text().trimmed();
    p.environment = m_environment->text().trimmed();
}

void c_cmake_profiles_page::refresh_placeholders()
{
    if (m_current < 0 || m_current >= static_cast<int>(m_project.profiles.size()))
    {
        return;
    }
    const cmake_profile_t& p = m_project.profiles[static_cast<size_t>(m_current)];
    const std::vector<toolchain_t> list = m_toolchains_page ? m_toolchains_page->toolchains() : c_toolchains::load();
    const toolchain_t* t = c_toolchains::find(list, p.toolchain);
    const toolchain_t fallback;
    const toolchain_t& tc = t ? *t : fallback;

    // Generator combo: "Use default <gen>", "Let CMake decide", then the supported generators.
    const bool was_loading = m_loading;
    m_loading = true;
    const QString current = m_generator->currentData().toString();
    m_generator->clear();
    m_generator->addItem(tr("Use default  %1").arg(c_cmake::default_generator(tc)), QString());
    m_generator->addItem(tr("Let CMake decide  Don't pass any generator explicitly"),
                         QString::fromLatin1(k_let_cmake_decide));
    m_generator->insertSeparator(m_generator->count());
    for (const QString& g : c_cmake::generators())
    {
        m_generator->addItem(g, g);
    }
    const int gi = m_generator->findData(p.generator.isEmpty() ? current : p.generator);
    m_generator->setCurrentIndex(gi < 0 ? 0 : gi);
    m_loading = was_loading;

    // CMake options placeholder: the effective command line, like the reference' greyed text.
    cmake_profile_t shown = p;
    shown.options.clear();
    QStringList args = c_cmake::configure_arguments(shown, tc, m_root);
    args = args.mid(4); // drop -S <root> -B <dir>
    args.removeAll(QStringLiteral("-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"));
    for (int i = 0; i + 1 < args.size(); ++i)
    {
        if (args[i] == QLatin1String("-G") && args[i + 1].contains(QLatin1Char(' ')))
        {
            args[i + 1] = QLatin1Char('"') + args[i + 1] + QLatin1Char('"');
        }
    }
    m_options->setPlaceholderText(args.join(QLatin1Char(' ')));
    m_build_dir->setPlaceholderText(cmake_profile_t::default_build_directory(p.name));
    m_build_options->setPlaceholderText(cmake_profile_t::default_build_options());
}

void c_cmake_profiles_page::refresh_cache()
{
    if (m_current < 0)
    {
        return;
    }
    m_loading = true;
    m_cache->clear();
    const cmake_profile_t& p = m_project.profiles[static_cast<size_t>(m_current)];
    const QMap<QString, QString> overrides = [&p]()
    {
        QMap<QString, QString> map;
        for (const QString& a : c_cmake::split_arguments(p.options))
        {
            if (a.startsWith(QLatin1String("-D")) && a.contains(QLatin1Char('=')))
            {
                QString key = a.mid(2).section(QLatin1Char('='), 0, 0).section(QLatin1Char(':'), 0, 0);
                map.insert(key, a.section(QLatin1Char('='), 1));
            }
        }
        return map;
    }();
    for (const cmake_cache_entry_t& e : c_cmake::cache(p.build_path(m_root)))
    {
        if (e.advanced && !m_show_advanced->isChecked())
        {
            continue;
        }
        const QString value = overrides.value(e.name, e.value);
        auto* item = new QTreeWidgetItem(m_cache, { e.name, value });
        item->setToolTip(0, e.help);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        if (e.type == QLatin1String("BOOL"))
        {
            const QString v = value.toUpper();
            const bool on = v == QLatin1String("ON") || v == QLatin1String("TRUE") || v == QLatin1String("1") ||
                            v == QLatin1String("YES");
            item->setData(1, Qt::UserRole, true);
            item->setCheckState(1, on ? Qt::Checked : Qt::Unchecked);
            item->setText(1, on ? QStringLiteral("ON") : QStringLiteral("OFF"));
            item->setFlags((item->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        }
        if (overrides.contains(e.name))
        {
            QFont f = item->font(0);
            f.setBold(true);
            item->setFont(0, f);
        }
    }
    if (m_cache->topLevelItemCount() == 0)
    {
        auto* empty = new QTreeWidgetItem(m_cache, { tr("Nothing to show") });
        empty->setFlags(Qt::NoItemFlags);
    }
    m_loading = false;
}

cmake_project_t c_cmake_profiles_page::project()
{
    store_form();
    m_project.reload_on_edit = m_reload->isChecked();
    return m_project;
}

void c_cmake_profiles_page::save()
{
    project().save(m_root);
}

} // namespace ts_ide
