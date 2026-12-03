/**
 * @file dialogs/settings_dialog.cpp
 * @brief Implementation of ide_settings_t and c_settings_dialog.
 */
#include "dialogs/settings_dialog.h"
#include "dialogs/cpp_settings_pages.h"
#include "cmake/cmake_settings_pages.h"
#include "core/menu_model.h"
#include "core/theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

/**
 * @brief Converts a project root into a QSettings-safe key.
 * @param root Project root.
 * @return Key fragment.
 */
static QString project_key(const QString& root)
{
    return QStringLiteral("projects/") + QString::fromLatin1(root.toUtf8().toBase64(QByteArray::Base64UrlEncoding));
}

ide_settings_t ide_settings_t::load(const QString& project_root)
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    ide_settings_t s;
    s.font_size = store.value(QStringLiteral("editor/font_size"), 13).toInt();
    s.line_numbers = store.value(QStringLiteral("editor/line_numbers"), true).toBool();
    s.autosave = store.value(QStringLiteral("general/autosave"), true).toBool();
    s.status_bar = store.value(QStringLiteral("view/status_bar"), true).toBool();
    s.tool_strips = store.value(QStringLiteral("view/tool_strips"), true).toBool();
    if (!project_root.isEmpty())
    {
        s.build_override = store.value(project_key(project_root) + QStringLiteral("/build")).toString();
    }
    return s;
}

void ide_settings_t::save(const QString& project_root) const
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.setValue(QStringLiteral("editor/font_size"), font_size);
    store.setValue(QStringLiteral("editor/line_numbers"), line_numbers);
    store.setValue(QStringLiteral("general/autosave"), autosave);
    store.setValue(QStringLiteral("view/status_bar"), status_bar);
    store.setValue(QStringLiteral("view/tool_strips"), tool_strips);
    if (!project_root.isEmpty())
    {
        store.setValue(project_key(project_root) + QStringLiteral("/build"), build_override);
    }
}

/**
 * @brief Creates a page with a bold title and a form layout.
 * @param form Receives the form layout.
 * @return Page widget.
 */
static QWidget* make_form_page(QFormLayout*& form)
{
    auto* page = new QWidget();
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignLeft);
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(10);
    outer->addLayout(form);
    outer->addStretch(1);
    return page;
}

/**
 * @brief Runs "<tool> --version" synchronously and returns the first output line.
 * @param program Executable.
 * @param args    Version arguments.
 * @return Version string or "not found".
 */
static QString tool_version(const QString& program, const QStringList& args)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, args);
    if (!process.waitForFinished(3000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        return QObject::tr("not found");
    }
    return QString::fromUtf8(process.readAll()).section(QLatin1Char('\n'), 0, 0).trimmed();
}

c_settings_dialog::c_settings_dialog(const ide_settings_t& settings, const QString& project_root, QWidget* parent)
    : QDialog(parent)
{
    const palette_t& pal = get_palette();
    setWindowTitle(project_root.isEmpty() ? tr("Settings")
                                          : tr("Settings – %1").arg(project_root.section(QLatin1Char('/'), -1)));
    resize(1000, 700);
    setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));

    auto* root = new QVBoxLayout(this);
    auto* splitter = new QSplitter(this);
    root->addWidget(splitter, 1);

    // Left: search + tree.
    auto* left = new QWidget(splitter);
    auto* left_layout = new QVBoxLayout(left);
    left_layout->setContentsMargins(0, 0, 0, 0);
    auto* search = new QLineEdit(left);
    search->setPlaceholderText(tr("Search settings"));
    search->setClearButtonEnabled(true);
    left_layout->addWidget(search);
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setStyleSheet(QStringLiteral("QTreeView { background: %1; }").arg(pal.window_bg.name()));
    left_layout->addWidget(m_tree);

    // Right: breadcrumb + pages.
    auto* right = new QWidget(splitter);
    auto* right_layout = new QVBoxLayout(right);
    right_layout->setContentsMargins(16, 4, 8, 0);
    m_breadcrumb = new QLabel(right);
    QFont bold = m_breadcrumb->font();
    bold.setWeight(QFont::DemiBold);
    m_breadcrumb->setFont(bold);
    right_layout->addWidget(m_breadcrumb);
    m_pages = new QStackedWidget(right);
    right_layout->addWidget(m_pages, 1);
    splitter->setSizes({ 260, 740 });

    // --- Appearance ---
    QFormLayout* form = nullptr;
    QWidget* appearance = make_form_page(form);
    auto* theme = new QComboBox(appearance);
    theme->addItem(QStringLiteral("Islands Dark"));
    form->addRow(tr("Theme:"), theme);
    auto* scheme = new QComboBox(appearance);
    scheme->addItem(QStringLiteral("Islands Dark (Theme default)"));
    form->addRow(tr("Editor color scheme:"), scheme);
    m_status_bar = new QCheckBox(tr("Show status bar"), appearance);
    m_status_bar->setChecked(settings.status_bar);
    form->addRow(m_status_bar);
    m_tool_strips = new QCheckBox(tr("Show tool window bars"), appearance);
    m_tool_strips->setChecked(settings.tool_strips);
    form->addRow(m_tool_strips);

    // --- System settings ---
    QWidget* system = make_form_page(form);
    m_autosave = new QCheckBox(tr("Save files if the IDE is idle or the window is deactivated"), system);
    m_autosave->setChecked(settings.autosave);
    form->addRow(m_autosave);

    // --- Keymap: every shortcut from the menu model ---
    auto* keymap = new QTreeWidget();
    keymap->setColumnCount(2);
    keymap->setHeaderLabels({ tr("Action"), tr("Shortcut") });
    keymap->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    keymap->setFrameShape(QFrame::NoFrame);
    std::function<void(QTreeWidgetItem*, const std::vector<menu_entry_t>&)> add_entries =
        [&](QTreeWidgetItem* parent_item, const std::vector<menu_entry_t>& entries)
    {
        for (const menu_entry_t& entry : entries)
        {
            if (entry.text.isEmpty())
            {
                continue;
            }
            QString label = entry.text;
            label.remove(QLatin1Char('&'));
            auto* item = new QTreeWidgetItem(parent_item, { label, entry.shortcut });
            item->setForeground(1, pal.link);
            add_entries(item, entry.children);
        }
    };
    for (const top_menu_t& top : main_menus())
    {
        QString title = top.title;
        title.remove(QLatin1Char('&'));
        auto* group = new QTreeWidgetItem(keymap, { title });
        add_entries(group, top.entries);
    }

    // --- Editor / Font ---
    QWidget* font_page = make_form_page(form);
    auto* font_name = new QLabel(QStringLiteral("JetBrains Mono"), font_page);
    form->addRow(tr("Font:"), font_name);
    m_font_size = new QSpinBox(font_page);
    m_font_size->setRange(8, 40);
    m_font_size->setValue(settings.font_size);
    form->addRow(tr("Size:"), m_font_size);

    QWidget* editor_general = make_form_page(form);
    m_line_numbers = new QCheckBox(tr("Show line numbers"), editor_general);
    m_line_numbers->setChecked(settings.line_numbers);
    form->addRow(m_line_numbers);

    // --- Version Control / Git ---
    QWidget* git_page = make_form_page(form);
    form->addRow(tr("Path to Git executable:"), new QLabel(QStringLiteral("git"), git_page));
    form->addRow(tr("Version:"),
                 new QLabel(tool_version(QStringLiteral("git"), { QStringLiteral("--version") }), git_page));

    // --- Build tools: per-project overrides ---
    QWidget* build_page = make_form_page(form);
    m_build = new QLineEdit(settings.build_override, build_page);
    m_build->setPlaceholderText(
        tr("Detected automatically (CMake, Make, Cargo, Maven, Gradle, npm, Go, .NET, Python)"));
    m_build->setEnabled(!project_root.isEmpty());
    form->addRow(tr("Build command:"), m_build);
    form->addRow(new QLabel(tr("Runs with bash in the project directory. What gets run is defined per project in\n"
                               "Run › Edit Configurations… (stored in .tside/run_configurations.json)."),
                            build_page));

    // --- Languages & Frameworks: detected toolchains ---
    auto* toolchains = new QTreeWidget();
    toolchains->setColumnCount(3);
    toolchains->setHeaderLabels({ tr("Language"), tr("Tool"), tr("Version") });
    toolchains->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    toolchains->setRootIsDecorated(false);
    toolchains->setFrameShape(QFrame::NoFrame);
    const struct
    {
        const char* language;
        const char* tool;
        const char* arg;
    } tools[] = { { "C", "gcc", "--version" },
                  { "C++", "g++", "--version" },
                  { "C/C++", "clang", "--version" },
                  { "C/C++", "cmake", "--version" },
                  { "C/C++", "make", "--version" },
                  { "C/C++", "meson", "--version" },
                  { "Java", "java", "-version" },
                  { "Java", "javac", "-version" },
                  { "Java", "mvn", "-v" },
                  { "Java", "gradle", "-v" },
                  { "Kotlin", "kotlinc", "-version" },
                  { "Python", "python3", "--version" },
                  { "Python", "pip3", "--version" },
                  { "JavaScript", "node", "--version" },
                  { "JavaScript", "npm", "--version" },
                  { "TypeScript", "npx", "--version" },
                  { "Go", "go", "version" },
                  { "Rust", "cargo", "--version" },
                  { "Rust", "rustc", "--version" },
                  { "C#", "dotnet", "--version" },
                  { "Ruby", "ruby", "--version" },
                  { "PHP", "php", "--version" },
                  { "Lua", "lua", "-v" } };
    for (const auto& t : tools)
    {
        const QString version = tool_version(QString::fromLatin1(t.tool), { QString::fromLatin1(t.arg) });
        auto* item =
            new QTreeWidgetItem(toolchains, { QString::fromLatin1(t.language), QString::fromLatin1(t.tool), version });
        item->setForeground(2, version == tr("not found") ? pal.text_muted : QColor(0x73, 0xbd, 0x79));
    }

    // --- Plugins: built-in language support ---
    auto* plugins = new QTreeWidget();
    plugins->setHeaderHidden(true);
    plugins->setRootIsDecorated(false);
    plugins->setFrameShape(QFrame::NoFrame);
    for (const char* plugin : { "C/C++ (CMake, Meson, Make)", "Java / Kotlin (Maven, Gradle)", "Python",
                                "JavaScript / TypeScript (npm)", "Go", "Rust (Cargo)", "C# (.NET)", "Shell Script",
                                "Markdown", "JSON / YAML / TOML / XML", "Git", "Terminal" })
    {
        auto* item = new QTreeWidgetItem(plugins, { QString::fromLatin1(plugin) + QStringLiteral("   — bundled") });
        item->setCheckState(0, Qt::Checked);
        item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
    }

    add_page({}, tr("Appearance & Behavior"), nullptr);
    add_page(tr("Appearance & Behavior"), tr("Appearance"), appearance);
    add_page(tr("Appearance & Behavior"), tr("System Settings"), system);
    add_page({}, tr("Keymap"), keymap);
    add_page({}, tr("Editor"), nullptr);
    add_page(tr("Editor"), tr("General"), editor_general);
    add_page(tr("Editor"), tr("Font"), font_page);
    add_page({}, tr("Plugins"), plugins);
    add_page({}, tr("Version Control"), nullptr);
    add_page(tr("Version Control"), tr("Git"), git_page);
    add_page({}, tr("Build, Execution, Deployment"), nullptr);
    m_toolchains = new c_toolchains_page();
    m_cmake = new c_cmake_profiles_page(project_root, m_toolchains);
    connect(m_cmake, &c_cmake_profiles_page::manage_toolchains, this, [this]() { select_page(tr("Toolchains")); });
    add_page(tr("Build, Execution, Deployment"), tr("Toolchains"), m_toolchains);
    add_page(tr("Build, Execution, Deployment"), tr("CMake"), m_cmake);
    m_cpp = new c_cpp_settings_pages(project_root, this);
    connect(m_cpp, &c_cpp_settings_pages::open_page, this, &c_settings_dialog::select_page);
    add_page(tr("Build, Execution, Deployment"), tr("Compilation Database"), m_cpp->compilation_database_page());
    add_page(tr("Build, Execution, Deployment"), tr("Custom Build Targets"), m_cpp->custom_targets_page());
    add_page(tr("Build, Execution, Deployment"), tr("Makefile"), m_cpp->makefile_page());
    add_page(tr("Build, Execution, Deployment"), tr("Build Tools"), build_page);
    add_page(tr("Build, Execution, Deployment"), tr("Debugger"), m_cpp->debugger_page());
    add_page(tr("Debugger"), tr("Data Views"), m_cpp->data_views_page());
    add_page(tr("Debugger"), tr("Stepping"), m_cpp->stepping_page());
    add_page(tr("Debugger"), tr("Symbol Servers"), m_cpp->symbol_servers_page());
    add_page({}, tr("Languages & Frameworks"), toolchains);
    add_page(tr("Languages & Frameworks"), tr("C/C++"), m_cpp->cpp_page());
    add_page(tr("C/C++"), tr("Clang-Tidy"), m_cpp->clang_tidy_page());
    add_page(tr("C/C++"), tr("Clangd"), m_cpp->clangd_page());
    m_tree->expandAll();

    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                if (!item)
                {
                    return;
                }
                const int page = item->data(0, Qt::UserRole).toInt();
                if (page < 0 && item->childCount() > 0)
                {
                    m_tree->setCurrentItem(item->child(0));
                    return;
                }
                m_pages->setCurrentIndex(page);
                QStringList path;
                for (QTreeWidgetItem* p = item; p; p = p->parent())
                {
                    path.prepend(p->text(0));
                }
                m_breadcrumb->setText(path.join(QStringLiteral("  ›  ")));
            });
    connect(search, &QLineEdit::textChanged, this,
            [this](const QString& text)
            {
                for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
                {
                    const bool match = text.isEmpty() || (*it)->text(0).contains(text, Qt::CaseInsensitive);
                    bool child_match = false;
                    for (int i = 0; i < (*it)->childCount(); ++i)
                    {
                        child_match |= (*it)->child(i)->text(0).contains(text, Qt::CaseInsensitive);
                    }
                    (*it)->setHidden(
                        !match && !child_match &&
                        !((*it)->parent() && (*it)->parent()->text(0).contains(text, Qt::CaseInsensitive)));
                }
            });
    m_tree->setCurrentItem(m_tree->topLevelItem(0)->child(0));

    // Bottom buttons.
    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* ok = new QPushButton(tr("OK"), this);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    auto* apply = new QPushButton(tr("Apply"), this);
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    root->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this,
            [this]()
            {
                emit applied(this->settings());
                m_toolchains->save();
                m_cmake->save();
                m_cpp->save();
                emit cmake_settings_changed();
                accept();
            });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this,
            [this]()
            {
                emit applied(this->settings());
                m_toolchains->save();
                m_cmake->save();
                m_cpp->save();
                emit cmake_settings_changed();
            });
}

ide_settings_t c_settings_dialog::settings() const
{
    ide_settings_t s;
    s.font_size = m_font_size->value();
    s.line_numbers = m_line_numbers->isChecked();
    s.autosave = m_autosave->isChecked();
    s.status_bar = m_status_bar->isChecked();
    s.tool_strips = m_tool_strips->isChecked();
    s.build_override = m_build->text().trimmed();
    return s;
}

void c_settings_dialog::select_page(const QString& title)
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->text(0) == title)
        {
            m_tree->setCurrentItem(*it);
            return;
        }
    }
}

void c_settings_dialog::add_page(const QString& parent_title, const QString& title, QWidget* page)
{
    QTreeWidgetItem* item = nullptr;
    if (parent_title.isEmpty())
    {
        item = new QTreeWidgetItem(m_tree, { title });
    }
    else
    {
        const QList<QTreeWidgetItem*> parents =
            m_tree->findItems(parent_title, Qt::MatchExactly | Qt::MatchRecursive);
        item = new QTreeWidgetItem(parents.value(0), { title });
    }
    if (page)
    {
        page->setParent(m_pages);
        item->setData(0, Qt::UserRole, m_pages->addWidget(page));
    }
    else
    {
        item->setData(0, Qt::UserRole, -1);
    }
}

} // namespace ts_ide
