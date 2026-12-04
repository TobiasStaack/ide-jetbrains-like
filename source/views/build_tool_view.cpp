/**
 * @file views/build_tool_view.cpp
 * @brief Implementation of c_build_tool_view.
 */
#include "views/build_tool_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/action_state.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>

namespace ts_ide
{

namespace
{

constexpr int k_run_role = Qt::UserRole + 1;  ///< Task / goal to run (empty = not runnable).
constexpr int k_path_role = Qt::UserRole + 2; ///< File opened on double click.
constexpr int k_dir_role = Qt::UserRole + 3;  ///< Working directory of the task.

/**
 * @brief Returns the settings store.
 * @return Settings.
 */
QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

/**
 * @brief Tree that paints the reference empty text while it has no items.
 */
class c_empty_tree : public QTreeWidget
{
public:
    /**
     * @brief Creates the tree.
     * @param text   Empty text.
     * @param parent Owning widget.
     */
    c_empty_tree(const QString& text, QWidget* parent) : QTreeWidget(parent), m_text(text) {}

protected:
    /**
     * @brief Paints the items or the empty text.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        QTreeWidget::paintEvent(event);
        if (topLevelItemCount() > 0)
        {
            return;
        }
        QPainter painter(viewport());
        painter.setPen(get_palette().text_muted);
        painter.drawText(viewport()->rect().adjusted(16, 0, -16, 0), Qt::AlignCenter | Qt::TextWordWrap, m_text);
    }

private:
    QString m_text; ///< Empty text.
};

/**
 * @brief Creates a tree item with an SVG icon.
 * @param parent Parent item.
 * @param text   Text.
 * @param svg    Icon resource name (empty = none).
 * @return Item.
 */
QTreeWidgetItem* add_item(QTreeWidgetItem* parent, const QString& text, const QString& svg)
{
    auto* item = new QTreeWidgetItem(parent, { text });
    if (!svg.isEmpty())
    {
        item->setIcon(0, c_icon_painter::svg_icon(svg));
    }
    return item;
}

/**
 * @brief Standard Maven plugins of a jar project and their goals (the effective POM binds these).
 * @return Plugin artifact id and goals.
 */
const std::vector<std::pair<QString, QStringList>>& default_maven_plugins()
{
    static const std::vector<std::pair<QString, QStringList>> plugins {
        { QStringLiteral("clean"), { QStringLiteral("clean"), QStringLiteral("help") } },
        { QStringLiteral("resources"),
          { QStringLiteral("copy-resources"), QStringLiteral("help"), QStringLiteral("resources"),
            QStringLiteral("testResources") } },
        { QStringLiteral("compiler"),
          { QStringLiteral("compile"), QStringLiteral("help"), QStringLiteral("testCompile") } },
        { QStringLiteral("surefire"), { QStringLiteral("help"), QStringLiteral("test") } },
        { QStringLiteral("jar"), { QStringLiteral("help"), QStringLiteral("jar"), QStringLiteral("test-jar") } },
        { QStringLiteral("install"),
          { QStringLiteral("help"), QStringLiteral("install"), QStringLiteral("install-file") } },
        { QStringLiteral("deploy"),
          { QStringLiteral("deploy"), QStringLiteral("deploy-file"), QStringLiteral("help") } },
        { QStringLiteral("site"),
          { QStringLiteral("attach-descriptor"), QStringLiteral("deploy"), QStringLiteral("effective-site"),
            QStringLiteral("help"), QStringLiteral("jar"), QStringLiteral("run"), QStringLiteral("site"),
            QStringLiteral("stage"), QStringLiteral("stage-deploy") } },
    };
    return plugins;
}

/**
 * @brief Parsed parts of a pom.xml.
 */
struct pom_t
{
    QString name;                                    ///< <name> or <artifactId>.
    QStringList modules;                             ///< <modules>.
    QStringList profiles;                            ///< Profile ids.
    QStringList plugins;                             ///< Build plugin artifact ids.
    QList<std::pair<QString, QString>> dependencies; ///< "group:artifact:version" and scope.
};

/**
 * @brief Reads a pom.xml.
 * @param path File path.
 * @return Parsed values.
 */
pom_t read_pom(const QString& path)
{
    pom_t pom;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return pom;
    }
    QXmlStreamReader xml(&file);
    QStringList stack;
    QString artifact;
    QString name;
    QMap<QString, QString> current;
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isStartElement())
        {
            stack.push_back(xml.name().toString());
            current.remove(stack.back());
        }
        else if (xml.isCharacters() && !xml.isWhitespace() && !stack.isEmpty())
        {
            const QString path_text = stack.join(QLatin1Char('/'));
            const QString text = xml.text().toString().trimmed();
            if (path_text == QLatin1String("project/artifactId"))
            {
                artifact = text;
            }
            else if (path_text == QLatin1String("project/name"))
            {
                name = text;
            }
            else if (path_text == QLatin1String("project/modules/module"))
            {
                pom.modules.push_back(text);
            }
            else
            {
                current.insert(stack.back(), text);
            }
        }
        else if (xml.isEndElement())
        {
            const QString path_text = stack.join(QLatin1Char('/'));
            if (path_text == QLatin1String("project/dependencies/dependency"))
            {
                QString id = current.value(QStringLiteral("groupId")) + QLatin1Char(':') +
                             current.value(QStringLiteral("artifactId"));
                if (!current.value(QStringLiteral("version")).isEmpty())
                {
                    id += QLatin1Char(':') + current.value(QStringLiteral("version"));
                }
                pom.dependencies.push_back({ id, current.value(QStringLiteral("scope")) });
            }
            else if (path_text == QLatin1String("project/build/plugins/plugin"))
            {
                pom.plugins.push_back(current.value(QStringLiteral("artifactId")));
            }
            else if (path_text == QLatin1String("project/profiles/profile/id"))
            {
                pom.profiles.push_back(current.value(QStringLiteral("id")));
            }
            stack.pop_back();
        }
    }
    pom.name = name.isEmpty() ? artifact : name;
    if (pom.name.isEmpty())
    {
        pom.name = QFileInfo(path).dir().dirName();
    }
    return pom;
}

/**
 * @brief Returns the first existing file of a list in a directory.
 * @param dir   Directory.
 * @param names Candidate names.
 * @return Absolute path or empty.
 */
QString first_existing(const QDir& dir, const QStringList& names)
{
    for (const QString& name : names)
    {
        if (dir.exists(name))
        {
            return dir.filePath(name);
        }
    }
    return {};
}

const QStringList c_gradle_scripts { QStringLiteral("build.gradle.kts"), QStringLiteral("build.gradle") };
const QStringList c_gradle_settings { QStringLiteral("settings.gradle.kts"), QStringLiteral("settings.gradle") };

} // namespace

c_build_tool_view::c_build_tool_view(e_build_tool tool, QWidget* parent) : QWidget(parent), m_tool(tool)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tree = new c_empty_tree(tool == e_build_tool::maven ? tr("There are no Maven projects to display.")
                                                          : tr("There are no linked Gradle projects."),
                              this);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(m_tree);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { execute_item(item); });
    connect(m_tree, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                QTreeWidgetItem* item = m_tree->itemAt(pos);
                if (!item)
                {
                    return;
                }
                auto* menu = new QMenu(this);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                if (!item->data(0, k_run_role).toString().isEmpty())
                {
                    menu->addAction(c_icon_painter::make_icon(e_icon::run),
                                    tr("Run '%1'").arg(item->data(0, k_run_role).toString()), this,
                                    [this, item]() { execute_item(item); });
                }
                if (!item->data(0, k_path_role).toString().isEmpty())
                {
                    const QString path = item->data(0, k_path_role).toString();
                    menu->addAction(tr("Jump to Source"), this, [this, path]() { emit file_requested(path); });
                }
                if (!menu->isEmpty())
                {
                    menu->popup(m_tree->viewport()->mapToGlobal(pos));
                }
                else
                {
                    delete menu;
                }
            });
}

c_build_tool_view::~c_build_tool_view()
{
    release_view_states(this);
    if (m_process)
    {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

bool c_build_tool_view::applies(e_build_tool tool, const QString& root)
{
    if (root.isEmpty())
    {
        return false;
    }
    const QDir dir(root);
    if (tool == e_build_tool::maven)
    {
        return dir.exists(QStringLiteral("pom.xml"));
    }
    return !first_existing(dir, c_gradle_scripts + c_gradle_settings).isEmpty();
}

void c_build_tool_view::set_project(const QString& root)
{
    if (m_process)
    {
        m_process->kill();
    }
    m_root = root;
    m_loaded = false;
    reload();
}

QString c_build_tool_view::program() const
{
    const QDir dir(m_root);
    if (m_tool == e_build_tool::gradle)
    {
        return QFileInfo(dir.filePath(QStringLiteral("gradlew"))).isFile() ? QStringLiteral("./gradlew")
                                                                           : QStringLiteral("gradle");
    }
    return QFileInfo(dir.filePath(QStringLiteral("mvnw"))).isFile() ? QStringLiteral("./mvnw") : QStringLiteral("mvn");
}

QString c_build_tool_view::command_for(const QStringList& tasks) const
{
    QStringList parts { program() };
    if (m_tool == e_build_tool::gradle)
    {
        if (store().value(QStringLiteral("gradle/offline"), false).toBool())
        {
            parts << QStringLiteral("--offline");
        }
    }
    else
    {
        if (store().value(QStringLiteral("maven/offline"), false).toBool())
        {
            parts << QStringLiteral("-o");
        }
        if (store().value(QStringLiteral("maven/skip_tests"), false).toBool())
        {
            parts << QStringLiteral("-DskipTests");
        }
    }
    parts << tasks;
    return parts.join(QLatin1Char(' '));
}

QString c_build_tool_view::managed_key() const
{
    return QStringLiteral("maven/managed_files/") + QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|'));
}

QStringList c_build_tool_view::managed_files() const
{
    return store()
        .value(managed_key(), QStringList { QDir(m_root).filePath(QStringLiteral("pom.xml")) })
        .toStringList();
}

QStringList c_build_tool_view::selected_project_files() const
{
    QStringList files;
    for (const QTreeWidgetItem* item : m_tree->selectedItems())
    {
        const QString path = item->data(0, k_path_role).toString();
        if (path.endsWith(QLatin1String("pom.xml")))
        {
            files << path;
        }
    }
    return files;
}

bool c_build_tool_view::can_remove_managed_files() const
{
    const QStringList selected = selected_project_files();
    if (selected.isEmpty())
    {
        return false;
    }
    const QStringList managed = managed_files();
    for (const QTreeWidgetItem* item : m_tree->selectedItems())
    {
        if (!item->data(0, k_path_role).toString().endsWith(QLatin1String("pom.xml")))
        {
            continue;
        }
        const QTreeWidgetItem* aggregator = item;
        while (aggregator->parent())
        {
            aggregator = aggregator->parent();
        }
        const QString root_pom = aggregator->data(0, k_path_role).toString();
        if (aggregator != item && managed.contains(root_pom) && !selected.contains(root_pom))
        {
            return false;
        }
    }
    return true;
}

void c_build_tool_view::add_managed_file()
{
    const QString path =
        QFileDialog::getOpenFileName(this, tr("Select Maven Projects"), m_root, QStringLiteral("pom.xml (pom.xml)"));
    if (path.isEmpty())
    {
        return;
    }
    QStringList managed = managed_files();
    if (!managed.contains(path))
    {
        managed << path;
        store().setValue(managed_key(), managed);
    }
    reload();
}

void c_build_tool_view::remove_managed_files()
{
    if (!can_remove_managed_files())
    {
        return;
    }
    QStringList managed = managed_files();
    for (const QString& path : selected_project_files())
    {
        managed.removeAll(path);
    }
    store().setValue(managed_key(), managed);
    reload();
}

void c_build_tool_view::reload()
{
    m_tree->clear();
    m_tasks = nullptr;
    if (!applies(m_tool, m_root))
    {
        return;
    }
    if (m_tool == e_build_tool::maven)
    {
        for (const QString& pom : managed_files())
        {
            if (QFileInfo::exists(pom))
            {
                add_maven_project(pom, nullptr);
            }
        }
    }
    else if (!store()
                  .value(QStringLiteral("gradle/detached/") +
                             QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|')),
                         false)
                  .toBool())
    {
        build_gradle_tree();
    }
}

void c_build_tool_view::add_maven_project(const QString& pom_path, QTreeWidgetItem* parent)
{
    const pom_t pom = read_pom(pom_path);
    const QString dir = QFileInfo(pom_path).absolutePath();
    QTreeWidgetItem* project = parent ? add_item(parent, pom.name, QStringLiteral("maven_project"))
                                      : new QTreeWidgetItem(m_tree, { pom.name });
    if (!parent)
    {
        project->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("maven_project")));
    }
    project->setData(0, k_path_role, pom_path);

    QTreeWidgetItem* lifecycle = add_item(project, tr("Lifecycle"), QStringLiteral("folder"));
    for (const char* phase :
         { "clean", "validate", "compile", "test", "package", "verify", "install", "site", "deploy" })
    {
        QTreeWidgetItem* item = add_item(lifecycle, QString::fromLatin1(phase), QStringLiteral("maven_goal"));
        item->setData(0, k_run_role, QString::fromLatin1(phase));
        item->setData(0, k_dir_role, dir);
    }
    if (!pom.profiles.isEmpty())
    {
        QTreeWidgetItem* profiles = add_item(project, tr("Profiles"), QStringLiteral("maven_profiles"));
        for (const QString& id : pom.profiles)
        {
            QTreeWidgetItem* item = add_item(profiles, id, QString());
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, Qt::Unchecked);
        }
    }
    QTreeWidgetItem* plugins = add_item(project, tr("Plugins"), QStringLiteral("folder"));
    std::vector<std::pair<QString, QStringList>> list = default_maven_plugins();
    for (const QString& plugin : pom.plugins)
    {
        const QString short_name = QString(plugin)
                                       .remove(QStringLiteral("maven-"))
                                       .remove(QStringLiteral("-maven"))
                                       .remove(QStringLiteral("-plugin"));
        if (std::none_of(list.begin(), list.end(), [&](const auto& p) { return p.first == short_name; }))
        {
            list.push_back({ short_name, { QStringLiteral("help") } });
        }
    }
    for (const auto& [plugin, goals] : list)
    {
        QTreeWidgetItem* node = add_item(plugins, plugin, QStringLiteral("maven_plugin"));
        for (const QString& goal : goals)
        {
            QTreeWidgetItem* item =
                add_item(node, QStringLiteral("%1:%2").arg(plugin, goal), QStringLiteral("maven_goal"));
            item->setData(0, k_run_role, QStringLiteral("%1:%2").arg(plugin, goal));
            item->setData(0, k_dir_role, dir);
        }
    }
    if (!pom.dependencies.isEmpty())
    {
        QTreeWidgetItem* deps = add_item(project, tr("Dependencies"), QStringLiteral("folder"));
        for (const auto& [id, scope] : pom.dependencies)
        {
            QTreeWidgetItem* item = add_item(deps, id, QStringLiteral("library"));
            if (!scope.isEmpty() && scope != QLatin1String("compile"))
            {
                item->setText(0, QStringLiteral("%1 (%2)").arg(id, scope));
            }
        }
    }
    for (const QString& module : pom.modules)
    {
        const QString child = QDir(dir).filePath(module + QStringLiteral("/pom.xml"));
        if (QFileInfo::exists(child))
        {
            add_maven_project(child, project);
        }
    }
    project->setExpanded(true);
}

void c_build_tool_view::build_gradle_tree()
{
    const QDir dir(m_root);
    QString name = dir.dirName();
    QStringList includes;
    const QString settings = first_existing(dir, c_gradle_settings);
    if (!settings.isEmpty())
    {
        QFile file(settings);
        if (file.open(QIODevice::ReadOnly))
        {
            const QString text = QString::fromUtf8(file.readAll());
            static const QRegularExpression c_name(QStringLiteral("rootProject\\.name\\s*=\\s*[\"']([^\"']+)[\"']"));
            if (const QRegularExpressionMatch match = c_name.match(text); match.hasMatch())
            {
                name = match.captured(1);
            }
            static const QRegularExpression c_include(QStringLiteral("include\\s*\\(?([^\\n)]*)"));
            static const QRegularExpression c_quoted(QStringLiteral("[\"']:?([^\"']+)[\"']"));
            for (auto it = c_include.globalMatch(text); it.hasNext();)
            {
                for (auto q = c_quoted.globalMatch(it.next().captured(1)); q.hasNext();)
                {
                    includes << q.next().captured(1);
                }
            }
        }
    }
    auto* project = new QTreeWidgetItem(m_tree, { name });
    project->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("gradle")));
    project->setData(0, k_path_role, first_existing(dir, c_gradle_scripts + c_gradle_settings));
    m_tasks = add_item(project, tr("Tasks"), QStringLiteral("folder"));
    add_item(m_tasks, m_loaded ? tr("No tasks") : tr("Loading\u2026"), QString())->setDisabled(true);
    add_gradle_dependencies(first_existing(dir, c_gradle_scripts), project);
    for (const QString& include : includes)
    {
        const QDir sub(dir.filePath(QString(include).replace(QLatin1Char(':'), QLatin1Char('/'))));
        QTreeWidgetItem* module = add_item(project, include, QStringLiteral("gradle"));
        module->setData(0, k_path_role, first_existing(sub, c_gradle_scripts));
        add_gradle_dependencies(first_existing(sub, c_gradle_scripts), module);
    }
    project->setExpanded(true);
    m_tasks->setExpanded(true);

    if (!isVisible())
    {
        return;
    }
    if (m_process)
    {
        m_process->kill();
    }
    auto* process = new QProcess(this);
    m_process = process;
    process->setWorkingDirectory(m_root);
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::finished, this,
            [this, process](int code, QProcess::ExitStatus status)
            {
                process->deleteLater();
                if (process != m_process)
                {
                    return;
                }
                m_loaded = true;
                const QString output = QString::fromUtf8(process->readAll());
                apply_gradle_tasks(status == QProcess::NormalExit && code == 0 ? output : QString());
                if ((status != QProcess::NormalExit || code != 0) && m_tasks)
                {
                    qDeleteAll(m_tasks->takeChildren());
                    QString error = output.trimmed().section(QLatin1Char('\n'), -1).trimmed();
                    add_item(m_tasks, error.isEmpty() ? tr("Gradle could not be started") : error, QString())
                        ->setDisabled(true);
                }
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error)
            {
                if (error == QProcess::FailedToStart && process == m_process && m_tasks)
                {
                    qDeleteAll(m_tasks->takeChildren());
                    add_item(m_tasks, tr("%1 not found").arg(program()), QString())->setDisabled(true);
                    process->deleteLater();
                }
            });
    process->start(QStringLiteral("/bin/sh"),
                   { QStringLiteral("-c"), command_for({ QStringLiteral("tasks"), QStringLiteral("--all"),
                                                         QStringLiteral("--console=plain") }) });
}

void c_build_tool_view::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (m_tool == e_build_tool::gradle && !m_loaded && !m_process)
    {
        reload();
    }
}

void c_build_tool_view::add_gradle_dependencies(const QString& script, QTreeWidgetItem* parent)
{
    QFile file(script);
    if (script.isEmpty() || !file.open(QIODevice::ReadOnly))
    {
        return;
    }
    static const QRegularExpression c_dependency(
        QStringLiteral("^\\s*(\\w+)\\s*\\(?\\s*[\"']([^\"'\\s]+:[^\"'\\s]+)[\"']"),
        QRegularExpression::MultilineOption);
    QMap<QString, QStringList> by_configuration;
    for (auto it = c_dependency.globalMatch(QString::fromUtf8(file.readAll())); it.hasNext();)
    {
        const QRegularExpressionMatch match = it.next();
        if (match.captured(1) != QLatin1String("id") && match.captured(1) != QLatin1String("classpath"))
        {
            by_configuration[match.captured(1)] << match.captured(2);
        }
    }
    if (by_configuration.isEmpty())
    {
        return;
    }
    QTreeWidgetItem* deps = add_item(parent, tr("Dependencies"), QStringLiteral("folder"));
    for (auto it = by_configuration.constBegin(); it != by_configuration.constEnd(); ++it)
    {
        QTreeWidgetItem* configuration = add_item(deps, it.key(), QStringLiteral("folder"));
        for (const QString& dependency : it.value())
        {
            add_item(configuration, dependency, QStringLiteral("library"));
        }
    }
}

void c_build_tool_view::apply_gradle_tasks(const QString& output)
{
    if (!m_tasks)
    {
        return;
    }
    qDeleteAll(m_tasks->takeChildren());
    const QStringList lines = output.split(QLatin1Char('\n'));
    QTreeWidgetItem* group = nullptr;
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString line = lines[i].trimmed();
        if (i + 1 < lines.size() && lines[i + 1].startsWith(QLatin1String("---")) &&
            line.endsWith(QLatin1String(" tasks")))
        {
            const QString name = line.chopped(6).toLower();
            group = add_item(m_tasks, name, QStringLiteral("folder"));
            ++i;
            continue;
        }
        if (line.isEmpty())
        {
            continue;
        }
        if (!group || line.startsWith(QLatin1String("To see")) || line.startsWith(QLatin1String("BUILD ")) ||
            (line.contains(QLatin1Char(' ')) && !line.contains(QLatin1String(" - "))))
        {
            continue;
        }
        const QString task = line.section(QLatin1String(" - "), 0, 0).trimmed();
        QTreeWidgetItem* item = add_item(group, task, QStringLiteral("task"));
        item->setToolTip(0, line.section(QLatin1String(" - "), 1));
        item->setData(0, k_run_role, task);
        item->setData(0, k_dir_role, m_root);
    }
    if (m_tasks->childCount() == 0)
    {
        add_item(m_tasks, tr("No tasks"), QString())->setDisabled(true);
    }
    m_tasks->setExpanded(true);
}

void c_build_tool_view::execute_item(QTreeWidgetItem* item)
{
    const QString task = item->data(0, k_run_role).toString();
    if (task.isEmpty())
    {
        const QString path = item->data(0, k_path_role).toString();
        if (!path.isEmpty() && item->childCount() == 0)
        {
            emit file_requested(path);
        }
        return;
    }
    const QString dir = item->data(0, k_dir_role).toString();
    const QString project = QFileInfo(dir).fileName();
    emit run_requested(QStringLiteral("%1 [%2]").arg(project, task), command_for({ task }), dir);
}

void c_build_tool_view::execute_dialog()
{
    const bool gradle = m_tool == e_build_tool::gradle;
    bool ok = false;
    const QString text =
        QInputDialog::getText(this, gradle ? tr("Execute Gradle Task") : tr("Execute Maven Goal"),
                              gradle ? tr("Gradle tasks:") : tr("Maven goals:"), QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (!ok || text.isEmpty())
    {
        return;
    }
    QString tasks = text;
    for (const QString& prefix : { QStringLiteral("gradle "), QStringLiteral("mvn ") })
    {
        if (tasks.startsWith(prefix))
        {
            tasks = tasks.mid(prefix.size());
        }
    }
    emit run_requested(QStringLiteral("%1 [%2]").arg(QFileInfo(m_root).fileName(), tasks),
                       command_for(tasks.split(QLatin1Char(' '), Qt::SkipEmptyParts)), m_root);
}

void c_build_tool_view::install_actions(c_tool_window* window)
{
    const bool gradle = m_tool == e_build_tool::gradle;
    const auto add = [window](const QString& svg, e_icon icon, const QString& tip)
    {
        c_flat_button* button = window->add_action(icon, tip);
        if (!svg.isEmpty())
        {
            button->set_svg(svg);
        }
        return button;
    };
    const auto toggle = [add](const QString& svg, const QString& tip, const QString& key)
    {
        c_flat_button* button = add(svg, e_icon::none, tip);
        button->setCheckable(true);
        button->setChecked(store().value(key, false).toBool());
        QObject::connect(button, &QAbstractButton::toggled, button, [key](bool on) { store().setValue(key, on); });
        return button;
    };
    if (gradle)
    {
        connect(add(QString(), e_icon::refresh, tr("Sync All Gradle Projects")), &QAbstractButton::clicked, this,
                [this]()
                {
                    store().remove(QStringLiteral("gradle/detached/") +
                                   QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|')));
                    reload();
                });
        connect(
            add(QStringLiteral("download"), e_icon::none, tr("Download Sources")), &QAbstractButton::clicked, this,
            [this]()
            { emit run_requested(tr("Download Sources"), command_for({ QStringLiteral("dependencies") }), m_root); });
        c_flat_button* detach = add(QString(), e_icon::remove, tr("Unlink Gradle Project"));
        connect(detach, &QAbstractButton::clicked, this,
                [this]()
                {
                    store().setValue(QStringLiteral("gradle/detached/") +
                                         QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|')),
                                     true);
                    reload();
                });
        bind_view_state(m_tree,
                        [this, detach]()
                        {
                            bool project = false;
                            for (const QTreeWidgetItem* item : m_tree->selectedItems())
                            {
                                project = project || item->parent() == nullptr;
                            }
                            detach->setEnabled(project);
                        });
        connect(add(QStringLiteral("run_anything"), e_icon::none, tr("Execute Gradle Task")), &QAbstractButton::clicked,
                this, &c_build_tool_view::execute_dialog);
        toggle(QStringLiteral("offline_mode"), tr("Toggle Offline Mode"), QStringLiteral("gradle/offline"));
        connect(add(QStringLiteral("dependency_analyzer"), e_icon::none, tr("Analyze Dependencies")),
                &QAbstractButton::clicked, this, [this]()
                { emit run_requested(tr("Dependencies"), command_for({ QStringLiteral("dependencies") }), m_root); });
    }
    else
    {
        connect(add(QString(), e_icon::refresh, tr("Sync All Maven Projects")), &QAbstractButton::clicked, this,
                &c_build_tool_view::reload);
        connect(add(QStringLiteral("update_folders"), e_icon::none, tr("Generate Sources and Update Folders")),
                &QAbstractButton::clicked, this,
                [this]()
                {
                    emit run_requested(tr("Generate Sources"), command_for({ QStringLiteral("generate-sources") }),
                                       m_root);
                });
        connect(add(QStringLiteral("download"), e_icon::none, tr("Download Sources")), &QAbstractButton::clicked, this,
                [this]()
                {
                    emit run_requested(tr("Download Sources"), command_for({ QStringLiteral("dependency:sources") }),
                                       m_root);
                });
        connect(add(QString(), e_icon::plus, tr("Add Maven Projects")), &QAbstractButton::clicked, this,
                &c_build_tool_view::add_managed_file);
        c_flat_button* remove_managed = add(QString(), e_icon::remove, tr("Unlink Maven Projects"));
        connect(remove_managed, &QAbstractButton::clicked, this, &c_build_tool_view::remove_managed_files);
        bind_view_state(m_tree, [this, remove_managed]() { remove_managed->setEnabled(can_remove_managed_files()); });
        c_flat_button* run_build = add(QString(), e_icon::run, tr("Run Maven Build"));
        bind_view_state(m_tree,
                        [this, run_build]()
                        {
                            bool goals = false;
                            for (const QTreeWidgetItem* item : m_tree->selectedItems())
                            {
                                goals = goals || !item->data(0, k_run_role).toString().isEmpty();
                            }
                            run_build->setEnabled(goals);
                        });
        connect(run_build, &QAbstractButton::clicked, this,
                [this]()
                {
                    QTreeWidgetItem* item = m_tree->currentItem();
                    if (item && !item->data(0, k_run_role).toString().isEmpty())
                    {
                        execute_item(item);
                    }
                });
        connect(add(QStringLiteral("run_anything"), e_icon::none, tr("Execute Maven Goal")), &QAbstractButton::clicked,
                this, &c_build_tool_view::execute_dialog);
        toggle(QStringLiteral("offline_mode"), tr("Toggle Offline Mode"), QStringLiteral("maven/offline"));
        toggle(QStringLiteral("show_ignored"), tr("Toggle 'Skip Tests' Mode"), QStringLiteral("maven/skip_tests"));
        connect(
            add(QStringLiteral("dependency_analyzer"), e_icon::none, tr("Analyze Dependencies")),
            &QAbstractButton::clicked, this, [this]()
            { emit run_requested(tr("Dependencies"), command_for({ QStringLiteral("dependency:tree") }), m_root); });
    }
    connect(add(QString(), e_icon::expand_all, tr("Expand All")), &QAbstractButton::clicked, m_tree,
            &QTreeWidget::expandAll);
    connect(add(QString(), e_icon::collapse_all, tr("Collapse All")), &QAbstractButton::clicked, m_tree,
            &QTreeWidget::collapseAll);
}

} // namespace ts_ide
