/**
 * @file dialogs/project_structure_dialog.cpp
 * @brief The reference "Project Structure" dialog for Java projects.
 */
#include "dialogs/project_structure_dialog.h"
#include "app/java_actions.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Path of the Java settings file of a project.
 * @param root Project directory.
 * @return File path.
 */
QString settings_file(const QString& root)
{
    return QDir(root).filePath(QStringLiteral(".tside/java_project.json"));
}

/**
 * @brief A module of the project with its content roots.
 */
struct module_t
{
    QString name;                                   ///< Module name (directory name).
    QString directory;                              ///< Module directory.
    QString build_file;                             ///< pom.xml / build.gradle(.kts) or empty.
    std::vector<std::pair<QString, QString>> roots; ///< Source folder (relative) and its kind.
};

/**
 * @brief Detects the modules of a project: the root and every directory with a build file (two levels deep).
 * @param root Project directory.
 * @return Modules.
 */
std::vector<module_t> detect_modules(const QString& root)
{
    static const QStringList build_files = { QStringLiteral("pom.xml"), QStringLiteral("build.gradle"),
                                             QStringLiteral("build.gradle.kts") };
    QStringList directories = { root };
    for (const QFileInfo& level1 : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
    {
        if (level1.fileName().startsWith(QLatin1Char('.')) || level1.fileName() == QLatin1String("build") ||
            level1.fileName() == QLatin1String("target") || level1.fileName() == QLatin1String("out"))
        {
            continue;
        }
        for (const QString& file : build_files)
        {
            if (QFileInfo::exists(level1.absoluteFilePath() + QLatin1Char('/') + file))
            {
                directories << level1.absoluteFilePath();
                break;
            }
        }
    }
    const std::vector<std::pair<QString, QString>> known = {
        { QStringLiteral("src/main/java"), QObject::tr("Sources") },
        { QStringLiteral("src/main/kotlin"), QObject::tr("Sources") },
        { QStringLiteral("src/main/resources"), QObject::tr("Resources") },
        { QStringLiteral("src/test/java"), QObject::tr("Tests") },
        { QStringLiteral("src/test/kotlin"), QObject::tr("Tests") },
        { QStringLiteral("src/test/resources"), QObject::tr("Test Resources") },
        { QStringLiteral("test"), QObject::tr("Tests") },
    };
    std::vector<module_t> modules;
    for (const QString& directory : directories)
    {
        module_t m;
        m.directory = directory;
        m.name = QFileInfo(directory).fileName();
        for (const QString& file : build_files)
        {
            if (QFileInfo::exists(directory + QLatin1Char('/') + file))
            {
                m.build_file = file;
                break;
            }
        }
        for (const auto& [path, kind] : known)
        {
            if (QFileInfo(directory + QLatin1Char('/') + path).isDir())
            {
                m.roots.push_back({ path, kind });
            }
        }
        if (m.roots.empty() && QFileInfo(directory + QStringLiteral("/src")).isDir())
        {
            m.roots.push_back({ QStringLiteral("src"), QObject::tr("Sources") });
        }
        if (!m.roots.empty() || !m.build_file.isEmpty())
        {
            modules.push_back(m);
        }
    }
    return modules;
}

/**
 * @brief A library: a Maven/Gradle dependency or a jar in a lib folder.
 */
struct library_t
{
    QString name;   ///< "group:artifact:version" or the jar name.
    QString scope;  ///< Scope or configuration ("compile", "test", "implementation" ...).
    QString origin; ///< File that declares it.
};

/**
 * @brief Collects the libraries declared by the modules.
 * @param modules Modules.
 * @return Libraries.
 */
std::vector<library_t> detect_libraries(const std::vector<module_t>& modules)
{
    std::vector<library_t> libraries;
    static const QRegularExpression dependency(QStringLiteral("<dependency>(.*?)</dependency>"),
                                               QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression gradle(
        QStringLiteral("\\b(implementation|api|compileOnly|runtimeOnly|testImplementation|testRuntimeOnly|"
                       "testCompileOnly|annotationProcessor)\\s*\\(?\\s*[\"']([^\"':]+):([^\"':]+):?([^\"']*)[\"']"));
    auto tag = [](const QString& xml, const QString& name)
    {
        const QRegularExpression rx(QStringLiteral("<%1>\\s*([^<]*?)\\s*</%1>").arg(name));
        return rx.match(xml).captured(1);
    };
    for (const module_t& m : modules)
    {
        QFile file(m.directory + QLatin1Char('/') + m.build_file);
        if (!m.build_file.isEmpty() && file.open(QIODevice::ReadOnly))
        {
            const QString content = QString::fromUtf8(file.readAll());
            if (m.build_file == QLatin1String("pom.xml"))
            {
                QRegularExpressionMatchIterator it = dependency.globalMatch(content);
                while (it.hasNext())
                {
                    const QString d = it.next().captured(1);
                    library_t lib;
                    lib.name = QStringLiteral("Maven: %1:%2")
                                   .arg(tag(d, QStringLiteral("groupId")), tag(d, QStringLiteral("artifactId")));
                    const QString version = tag(d, QStringLiteral("version"));
                    if (!version.isEmpty())
                    {
                        lib.name += QLatin1Char(':') + version;
                    }
                    lib.scope = tag(d, QStringLiteral("scope"));
                    if (lib.scope.isEmpty())
                    {
                        lib.scope = QStringLiteral("compile");
                    }
                    lib.origin = m.name + QLatin1Char('/') + m.build_file;
                    libraries.push_back(lib);
                }
            }
            else
            {
                QRegularExpressionMatchIterator it = gradle.globalMatch(content);
                while (it.hasNext())
                {
                    const QRegularExpressionMatch g = it.next();
                    library_t lib;
                    lib.name = QStringLiteral("Gradle: %1:%2").arg(g.captured(2), g.captured(3));
                    if (!g.captured(4).isEmpty())
                    {
                        lib.name += QLatin1Char(':') + g.captured(4);
                    }
                    lib.scope = g.captured(1);
                    lib.origin = m.name + QLatin1Char('/') + m.build_file;
                    libraries.push_back(lib);
                }
            }
        }
        for (const QString& folder : { QStringLiteral("lib"), QStringLiteral("libs") })
        {
            for (const QFileInfo& jar :
                 QDir(m.directory + QLatin1Char('/') + folder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files))
            {
                libraries.push_back({ jar.fileName(), QStringLiteral("compile"), m.name + QLatin1Char('/') + folder });
            }
        }
    }
    return libraries;
}

/**
 * @brief Creates a bold section label of the navigation list.
 * @param list Navigation list.
 * @param text Section text.
 */
void add_nav_section(QListWidget* list, const QString& text)
{
    auto* item = new QListWidgetItem(text, list);
    item->setFlags(Qt::NoItemFlags);
    QFont font = item->font();
    font.setBold(true);
    item->setFont(font);
}

/**
 * @brief Creates a page title label.
 * @param text   Title.
 * @param parent Parent widget.
 * @return Label.
 */
QLabel* make_title(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    QFont font = label->font();
    font.setBold(true);
    if (font.pixelSize() > 0)
    {
        font.setPixelSize(font.pixelSize() + 3);
    }
    else
    {
        font.setPointSizeF(font.pointSizeF() + 2);
    }
    label->setFont(font);
    return label;
}

} // namespace

java_project_settings_t java_project_settings_t::load(const QString& root)
{
    java_project_settings_t s;
    s.language_level = QStringLiteral("SDK default");
    s.output = QStringLiteral("out");
    QFile file(settings_file(root));
    if (!file.open(QIODevice::ReadOnly))
    {
        return s;
    }
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    s.sdk_home = o.value(QStringLiteral("sdk")).toString();
    s.language_level = o.value(QStringLiteral("languageLevel")).toString(s.language_level);
    s.output = o.value(QStringLiteral("output")).toString(s.output);
    for (const QJsonValue& v : o.value(QStringLiteral("extraSdks")).toArray())
    {
        s.extra_sdks << v.toString();
    }
    return s;
}

bool java_project_settings_t::save(const QString& root) const
{
    QDir(root).mkpath(QStringLiteral(".tside"));
    QFile file(settings_file(root));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    const QJsonObject o { { "sdk", sdk_home },
                          { "languageLevel", language_level },
                          { "output", output },
                          { "extraSdks", QJsonArray::fromStringList(extra_sdks) } };
    file.write(QJsonDocument(o).toJson());
    return true;
}

QString java_project_settings_t::tool(const QString& root, const QString& tool)
{
    const java_project_settings_t s = load(root);
    if (!s.sdk_home.isEmpty())
    {
        const QString path = s.sdk_home + QStringLiteral("/bin/") + tool;
        if (QFileInfo(path).isExecutable())
        {
            return path;
        }
    }
    return QStandardPaths::findExecutable(tool);
}

c_project_structure_dialog::c_project_structure_dialog(const QString& root, QWidget* parent)
    : QDialog(parent), m_root(root), m_settings(java_project_settings_t::load(root))
{
    setWindowTitle(tr("Project Structure"));
    resize(1000, 680);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* splitter = new QSplitter(this);
    m_nav = new QListWidget(splitter);
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setMinimumWidth(190);
    m_pages = new QStackedWidget(splitter);
    splitter->addWidget(m_nav);
    splitter->addWidget(m_pages);
    splitter->setSizes({ 200, 800 });
    layout->addWidget(splitter, 1);

    add_nav_section(m_nav, tr("Project Settings"));
    const struct
    {
        QString name;
        QWidget* page;
    } pages[] = {
        { tr("Project"), create_project_page() },     { tr("Modules"), create_modules_page() },
        { tr("Libraries"), create_libraries_page() }, { QString(), nullptr },
        { tr("SDKs"), create_sdks_page() },
    };
    for (const auto& page : pages)
    {
        if (!page.page)
        {
            add_nav_section(m_nav, tr("Platform Settings"));
            continue;
        }
        auto* item = new QListWidgetItem(page.name, m_nav);
        item->setData(Qt::UserRole, m_pages->addWidget(page.page));
    }
    connect(m_nav, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* item)
            {
                if (item && item->data(Qt::UserRole).isValid())
                {
                    m_pages->setCurrentIndex(item->data(Qt::UserRole).toInt());
                }
            });
    m_nav->setCurrentRow(1);

    auto* buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    buttons->setContentsMargins(12, 8, 12, 12);
    connect(buttons, &QDialogButtonBox::accepted, this,
            [this]()
            {
                apply();
                accept();
            });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &c_project_structure_dialog::apply);
    layout->addWidget(buttons);
}

void c_project_structure_dialog::select_page(const QString& name)
{
    for (int i = 0; i < m_nav->count(); ++i)
    {
        if (m_nav->item(i)->text() == name)
        {
            m_nav->setCurrentRow(i);
        }
    }
}

void c_project_structure_dialog::apply()
{
    m_settings.sdk_home = m_sdk->currentData().toString();
    m_settings.language_level = m_level->currentText();
    m_settings.output = m_output->text().trimmed();
    m_settings.save(m_root);
}

void c_project_structure_dialog::refill_sdk_combo()
{
    const QString current = m_sdk->count() ? m_sdk->currentData().toString() : m_settings.sdk_home;
    m_sdk->clear();
    m_sdk->addItem(tr("<No SDK>"), QStringLiteral("none"));
    std::vector<java_jdk_t> jdks = java_detect_jdks();
    for (const QString& extra : m_settings.extra_sdks)
    {
        if (std::none_of(jdks.begin(), jdks.end(), [&extra](const java_jdk_t& j) { return j.home == extra; }))
        {
            jdks.push_back({ QFileInfo(extra).fileName(), extra, QString(), QString() });
        }
    }
    for (const java_jdk_t& jdk : jdks)
    {
        m_sdk->addItem(c_icon_painter::make_icon(e_icon::folder),
                       jdk.version.isEmpty() ? jdk.name : QStringLiteral("%1  %2").arg(jdk.name, jdk.version),
                       jdk.home);
    }
    const int index = m_sdk->findData(current);
    // Without a stored choice the first detected JDK is the project SDK, as in the reference.
    m_sdk->setCurrentIndex(current.isEmpty() ? qMin(1, m_sdk->count() - 1) : qMax(0, index));
}

QWidget* c_project_structure_dialog::create_project_page()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->addWidget(make_title(tr("Project"), page));
    auto* hint = new QLabel(tr("Default settings for all modules. Configure these parameters for each module on the "
                               "module page as needed."),
                            page);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignLeft);
    auto* name = new QLineEdit(QFileInfo(m_root).fileName(), page);
    name->setReadOnly(true);
    form->addRow(tr("Name:"), name);
    m_sdk = new QComboBox(page);
    refill_sdk_combo();
    auto* sdk_row = new QHBoxLayout();
    sdk_row->addWidget(m_sdk, 1);
    auto* edit = new QPushButton(tr("Edit"), page);
    connect(edit, &QPushButton::clicked, this, [this]() { select_page(tr("SDKs")); });
    sdk_row->addWidget(edit);
    form->addRow(tr("SDK:"), sdk_row);
    m_level = new QComboBox(page);
    m_level->addItem(QStringLiteral("SDK default"));
    for (int v : { 8, 11, 17, 21, 22, 23, 24, 25 })
    {
        m_level->addItem(QString::number(v));
    }
    m_level->setCurrentText(m_settings.language_level);
    form->addRow(tr("Language level:"), m_level);
    m_output = new QLineEdit(m_settings.output, page);
    form->addRow(tr("Compiler output:"), m_output);
    auto* output_hint = new QLabel(tr("Used for the modules' subdirectories, Production and Test directories for the "
                                      "corresponding sources."),
                                   page);
    output_hint->setWordWrap(true);
    on_theme_changed(
        output_hint, [output_hint]()
        { output_hint->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    form->addRow(QString(), output_hint);
    layout->addLayout(form);
    layout->addStretch(1);
    return page;
}

QWidget* c_project_structure_dialog::create_modules_page()
{
    auto* page = new QWidget(this);
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* list = new QListWidget(page);
    list->setMaximumWidth(220);
    auto* details = new QWidget(page);
    auto* details_layout = new QVBoxLayout(details);
    details_layout->setContentsMargins(20, 16, 20, 16);
    auto* title = make_title(QString(), details);
    auto* path = new QLabel(details);
    auto* tree = new QTreeWidget(details);
    tree->setHeaderLabels({ tr("Content Root / Folder"), tr("Kind") });
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    details_layout->addWidget(title);
    details_layout->addWidget(path);
    details_layout->addWidget(new QLabel(tr("Sources"), details));
    details_layout->addWidget(tree, 1);
    layout->addWidget(list);
    layout->addWidget(details, 1);

    const std::vector<module_t> modules = detect_modules(m_root);
    for (const module_t& m : modules)
    {
        list->addItem(new QListWidgetItem(c_icon_painter::make_icon(e_icon::folder), m.name));
    }
    connect(list, &QListWidget::currentRowChanged, this,
            [modules, title, path, tree](int row)
            {
                tree->clear();
                if (row < 0 || row >= static_cast<int>(modules.size()))
                {
                    return;
                }
                const module_t& m = modules[row];
                title->setText(m.name);
                path->setText(QObject::tr("Content root: %1%2")
                                  .arg(QDir::toNativeSeparators(m.directory),
                                       m.build_file.isEmpty()
                                           ? QString()
                                           : QObject::tr("   (imported from %1)").arg(m.build_file)));
                auto* root_item = new QTreeWidgetItem(tree, { QDir::toNativeSeparators(m.directory) });
                root_item->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
                for (const auto& [folder, kind] : m.roots)
                {
                    auto* item = new QTreeWidgetItem(root_item, { folder, kind });
                    const bool tests = kind.startsWith(QObject::tr("Test"));
                    item->setIcon(
                        0, c_icon_painter::make_icon(e_icon::folder, tests ? &palette_t::success : &palette_t::accent));
                }
                tree->expandAll();
            });
    if (modules.empty())
    {
        title->setText(tr("No modules"));
        path->setText(tr("No Java source folders or build files were found in the project."));
    }
    else
    {
        list->setCurrentRow(0);
    }
    return page;
}

QWidget* c_project_structure_dialog::create_libraries_page()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->addWidget(make_title(tr("Libraries"), page));
    auto* tree = new QTreeWidget(page);
    tree->setRootIsDecorated(false);
    tree->setHeaderLabels({ tr("Name"), tr("Scope"), tr("Declared in") });
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    const std::vector<library_t> libraries = detect_libraries(detect_modules(m_root));
    for (const library_t& lib : libraries)
    {
        auto* item = new QTreeWidgetItem(tree, { lib.name, lib.scope, lib.origin });
        item->setIcon(0, c_icon_painter::make_icon(e_icon::file_text));
    }
    if (libraries.empty())
    {
        auto* item = new QTreeWidgetItem(tree, { tr("Nothing to show") });
        item->setFlags(Qt::NoItemFlags);
    }
    layout->addWidget(tree, 1);
    return page;
}

QWidget* c_project_structure_dialog::create_sdks_page()
{
    auto* page = new QWidget(this);
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* left = new QWidget(page);
    auto* left_layout = new QVBoxLayout(left);
    left_layout->setContentsMargins(0, 0, 0, 0);
    auto* add = new QPushButton(c_icon_painter::make_icon(e_icon::plus), tr("Add JDK from disk..."), left);
    left_layout->addWidget(add);
    m_sdk_list = new QListWidget(left);
    left_layout->addWidget(m_sdk_list, 1);
    left->setMaximumWidth(240);
    auto* details = new QWidget(page);
    auto* form_layout = new QVBoxLayout(details);
    form_layout->setContentsMargins(20, 16, 20, 16);
    auto* title = make_title(QString(), details);
    form_layout->addWidget(title);
    auto* form = new QFormLayout();
    auto* name = new QLineEdit(details);
    name->setReadOnly(true);
    auto* home = new QLineEdit(details);
    home->setReadOnly(true);
    auto* version = new QLabel(details);
    auto* vendor = new QLabel(details);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("JDK home path:"), home);
    form->addRow(tr("Version:"), version);
    form->addRow(tr("Vendor:"), vendor);
    form_layout->addLayout(form);
    auto* classpath = new QTreeWidget(details);
    classpath->setHeaderLabels({ tr("Classpath") });
    form_layout->addWidget(classpath, 1);
    layout->addWidget(left);
    layout->addWidget(details, 1);

    auto refill = [this]()
    {
        m_sdk_list->clear();
        std::vector<java_jdk_t> jdks = java_detect_jdks();
        for (const QString& extra : m_settings.extra_sdks)
        {
            if (std::none_of(jdks.begin(), jdks.end(), [&extra](const java_jdk_t& j) { return j.home == extra; }))
            {
                jdks.push_back({ QFileInfo(extra).fileName(), extra, QString(), QString() });
            }
        }
        for (const java_jdk_t& jdk : jdks)
        {
            auto* item = new QListWidgetItem(c_icon_painter::make_icon(e_icon::folder), jdk.name, m_sdk_list);
            item->setData(Qt::UserRole, jdk.home);
            item->setData(Qt::UserRole + 1, jdk.version);
            item->setData(Qt::UserRole + 2, jdk.vendor);
        }
        m_sdk_list->setCurrentRow(0);
    };
    connect(m_sdk_list, &QListWidget::currentItemChanged, this,
            [title, name, home, version, vendor, classpath](QListWidgetItem* item)
            {
                classpath->clear();
                if (!item)
                {
                    return;
                }
                title->setText(item->text());
                name->setText(item->text());
                home->setText(item->data(Qt::UserRole).toString());
                version->setText(item->data(Qt::UserRole + 1).toString());
                vendor->setText(item->data(Qt::UserRole + 2).toString());
                // A modular JDK exposes its platform modules as jmods (or in lib/modules).
                const QDir jmods(item->data(Qt::UserRole).toString() + QStringLiteral("/jmods"));
                for (const QFileInfo& module : jmods.entryInfoList({ QStringLiteral("*.jmod") }, QDir::Files))
                {
                    new QTreeWidgetItem(classpath, { module.fileName() });
                }
                if (classpath->topLevelItemCount() == 0)
                {
                    new QTreeWidgetItem(classpath,
                                        { item->data(Qt::UserRole).toString() + QStringLiteral("/lib/modules") });
                }
            });
    connect(add, &QPushButton::clicked, this,
            [this, refill]()
            {
                const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Home Directory for JDK"));
                if (dir.isEmpty())
                {
                    return;
                }
                if (!QFileInfo::exists(dir + QStringLiteral("/bin/javac")))
                {
                    m_sdk_list->setToolTip(tr("The selected directory is not a valid home for JDK"));
                    return;
                }
                m_settings.extra_sdks << QFileInfo(dir).canonicalFilePath();
                refill();
                refill_sdk_combo();
            });
    refill();
    return page;
}

} // namespace ts_ide
