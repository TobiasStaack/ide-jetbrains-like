/**
 * @file dotnet/dotnet_views.cpp
 * @brief Implementation of the NuGet and Unit Tests tool windows.
 */
#include "dotnet/dotnet_views.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "run/run_service.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QRegularExpression>
#include <QSplitter>
#include <QStackedWidget>
#include <QTime>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>

namespace ts_ide
{

namespace
{

/// Item role: package id (NuGet list) or fully qualified test name (Unit Tests).
constexpr int k_id_role = Qt::UserRole + 1;
/// Item role: source file of a test.
constexpr int k_file_role = Qt::UserRole + 2;
/// Item role: 1-based line of a test.
constexpr int k_line_role = Qt::UserRole + 3;
/// Item role: e_test_state of a node.
constexpr int k_state_role = Qt::UserRole + 4;
/// Item role: true for test (leaf) nodes.
constexpr int k_leaf_role = Qt::UserRole + 5;
/// Item role: project file of a project node.
constexpr int k_project_role = Qt::UserRole + 6;

/** @brief Icon of a test state. */
QIcon state_icon(e_test_state state)
{
    switch (state)
    {
    case e_test_state::passed:
        return c_icon_painter::svg_icon(QStringLiteral("dn_test_passed"));
    case e_test_state::failed:
        return c_icon_painter::svg_icon(QStringLiteral("dn_test_failed"));
    case e_test_state::ignored:
        return c_icon_painter::svg_icon(QStringLiteral("dn_test_ignored"));
    case e_test_state::running:
        return c_icon_painter::make_icon(e_icon::refresh, &palette_t::accent);
    case e_test_state::unknown:
        break;
    }
    return c_icon_painter::svg_icon(QStringLiteral("dn_test_not_run"));
}

/** @brief Muted label used for hints in the tool windows. */
QLabel* muted_label(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    on_theme_changed(label,
                     [label]()
                     {
                         QPalette p = label->palette();
                         p.setColor(QPalette::WindowText, get_palette().text_muted);
                         label->setPalette(p);
                     });
    return label;
}

/** @brief Removes the parameter list of a test name ("A.B.C(x: 1)" → "A.B.C"). */
QString strip_parameters(const QString& name)
{
    const int paren = name.indexOf(QLatin1Char('('));
    return paren < 0 ? name : name.left(paren);
}

} // namespace

// --- NuGet ---------------------------------------------------------------------------------------------------

c_nuget_view::c_nuget_view(c_tool_window* window) : QWidget(window)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_pages = new QStackedWidget(this);
    v->addWidget(m_pages);
    // Tabs of the reference NuGet tool window.
    window->add_tab(tr("Packages"));
    window->add_tab(tr("Sources"));
    window->add_tab(tr("Log"));
    connect(window, &c_tool_window::tab_changed, this,
            [this](int index)
            {
                m_pages->setCurrentIndex(index);
                if (index == 1)
                {
                    load_sources();
                }
            });
    c_flat_button* refresh = window->add_action(e_icon::refresh, tr("Reload"));
    connect(refresh, &QAbstractButton::clicked, this,
            [this]()
            {
                set_solution(m_solution);
                check_updates();
            });

    // Packages: search row, package list on the left, details on the right.
    auto* packages = new QWidget(m_pages);
    auto* pv = new QVBoxLayout(packages);
    pv->setContentsMargins(8, 6, 8, 6);
    auto* row = new QHBoxLayout();
    m_search = new QLineEdit(packages);
    m_search->setPlaceholderText(tr("Search"));
    m_search->setClearButtonEnabled(true);
    m_scope = new QComboBox(packages);
    m_prerelease = new QCheckBox(tr("Prerelease"), packages);
    row->addWidget(m_search, 1);
    row->addWidget(m_scope);
    row->addWidget(m_prerelease);
    pv->addLayout(row);
    m_sdk_hint = muted_label(tr(".NET SDK is not found: searching, updating and installing packages need the "
                                "\"dotnet\" command. Installed packages are read from the project files."),
                             packages);
    pv->addWidget(m_sdk_hint);
    auto* split = new QSplitter(Qt::Horizontal, packages);
    m_list = new QTreeWidget(split);
    m_list->setHeaderHidden(true);
    m_list->setColumnCount(2);
    m_list->setRootIsDecorated(true);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_list->setFrameShape(QFrame::NoFrame);
    m_details = new QWidget(split);
    auto* dv = new QVBoxLayout(m_details);
    dv->setContentsMargins(12, 0, 0, 0);
    m_title = new QLabel(m_details);
    QFont big = m_title->font();
    big.setPointSizeF(big.pointSizeF() * 1.25);
    big.setWeight(QFont::DemiBold);
    m_title->setFont(big);
    dv->addWidget(m_title);
    m_description = muted_label(QString(), m_details);
    dv->addWidget(m_description);
    auto* version_row = new QHBoxLayout();
    version_row->addWidget(new QLabel(tr("Version:"), m_details));
    m_version = new QComboBox(m_details);
    m_version->setEditable(true);
    m_version->setMinimumWidth(140);
    version_row->addWidget(m_version);
    version_row->addStretch();
    auto* install = new c_flat_button(e_icon::plus, {}, e_button_style::ghost, m_details);
    install->setToolTip(tr("Install to Selected Project"));
    auto* upgrade = new c_flat_button(e_icon::update, {}, e_button_style::ghost, m_details);
    upgrade->setToolTip(tr("Upgrade in Selected Project"));
    auto* remove = new c_flat_button(e_icon::minus, {}, e_button_style::ghost, m_details);
    remove->setToolTip(tr("Remove from Selected Project"));
    for (c_flat_button* button : { install, upgrade, remove })
    {
        button->setFixedSize(26, 26);
        version_row->addWidget(button);
    }
    dv->addLayout(version_row);
    m_targets = new QTreeWidget(m_details);
    m_targets->setHeaderLabels({ tr("Project"), tr("Installed") });
    m_targets->setRootIsDecorated(false);
    m_targets->setFrameShape(QFrame::NoFrame);
    m_targets->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    dv->addWidget(m_targets, 1);
    split->addWidget(m_list);
    split->addWidget(m_details);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    pv->addWidget(split, 1);
    m_pages->addWidget(packages);

    m_sources = new QListWidget(m_pages);
    m_sources->setFrameShape(QFrame::NoFrame);
    m_pages->addWidget(m_sources);
    m_log = new QPlainTextEdit(m_pages);
    m_log->setReadOnly(true);
    m_log->setFrameShape(QFrame::NoFrame);
    m_pages->addWidget(m_log);

    connect(m_search, &QLineEdit::returnPressed, this, &c_nuget_view::search);
    connect(m_search, &QLineEdit::textChanged, this,
            [this](const QString& text)
            {
                if (text.isEmpty())
                {
                    m_found.clear();
                }
                rebuild_list();
            });
    connect(m_scope, &QComboBox::currentIndexChanged, this, &c_nuget_view::rebuild_list);
    connect(m_list, &QTreeWidget::currentItemChanged, this, &c_nuget_view::show_details);
    const auto modify = [this](const QString& verb)
    {
        QTreeWidgetItem* package = m_list->currentItem();
        QTreeWidgetItem* target = m_targets->currentItem();
        if (!package || !target || package->data(0, k_id_role).toString().isEmpty())
        {
            return;
        }
        const QString id = package->data(0, k_id_role).toString();
        const QString project = target->data(0, k_project_role).toString();
        QStringList arguments;
        if (verb == QLatin1String("remove"))
        {
            arguments = { QStringLiteral("remove"), project, QStringLiteral("package"), id };
        }
        else
        {
            arguments = { QStringLiteral("add"), project, QStringLiteral("package"), id };
            const QString version = m_version->currentText().trimmed();
            if (!version.isEmpty())
            {
                arguments << QStringLiteral("--version") << version;
            }
        }
        run(arguments,
            [this](int code, const QString&)
            {
                if (code == 0)
                {
                    emit projects_changed();
                }
            });
    };
    connect(install, &QAbstractButton::clicked, this, [modify]() { modify(QStringLiteral("add")); });
    connect(upgrade, &QAbstractButton::clicked, this, [modify]() { modify(QStringLiteral("add")); });
    connect(remove, &QAbstractButton::clicked, this, [modify]() { modify(QStringLiteral("remove")); });
}

void c_nuget_view::set_solution(const dotnet_solution_t& solution)
{
    m_solution = solution;
    m_installed.clear();
    QHash<QString, size_t> index;
    for (const dotnet_project_t& project : m_solution.projects)
    {
        for (const dotnet_package_t& package : project.packages)
        {
            const QString key = package.id.toLower();
            if (!index.contains(key))
            {
                index.insert(key, m_installed.size());
                m_installed.push_back({ package.id, package.version, {}, {}, {} });
            }
            m_installed[index.value(key)].projects << project.path;
        }
    }
    std::sort(m_installed.begin(), m_installed.end(),
              [](const nuget_row_t& a, const nuget_row_t& b) { return a.id.compare(b.id, Qt::CaseInsensitive) < 0; });
    const QSignalBlocker block(m_scope);
    m_scope->clear();
    m_scope->addItem(c_icon_painter::svg_icon(QStringLiteral("dn_solution")), tr("Solution"), QString());
    for (const dotnet_project_t& project : m_solution.projects)
    {
        m_scope->addItem(c_icon_painter::svg_icon(QStringLiteral("ft_csharp")), project.name, project.path);
    }
    const bool sdk = !dotnet_executable().isEmpty();
    m_sdk_hint->setVisible(!sdk);
    m_prerelease->setEnabled(sdk);
    m_search->setPlaceholderText(sdk ? tr("Search") : tr("Filter installed packages"));
    rebuild_list();
}

void c_nuget_view::rebuild_list()
{
    const QString current = m_list->currentItem() ? m_list->currentItem()->data(0, k_id_role).toString() : QString();
    m_list->clear();
    const QString scope = m_scope->currentData().toString();
    const QString filter = m_search->text().trimmed();
    const QIcon icon = c_icon_painter::svg_icon(QStringLiteral("dn_nuget"));
    QFont bold = m_list->font();
    bold.setWeight(QFont::DemiBold);
    const auto add_group = [&](const QString& title, const std::vector<nuget_row_t>& rows, bool installed)
    {
        auto* group = new QTreeWidgetItem(m_list, { title });
        group->setFont(0, bold);
        group->setFlags(Qt::ItemIsEnabled);
        int count = 0;
        for (const nuget_row_t& row : rows)
        {
            if (installed && !scope.isEmpty() && !row.projects.contains(scope))
            {
                continue;
            }
            if (installed && !filter.isEmpty() && !row.id.contains(filter, Qt::CaseInsensitive))
            {
                continue;
            }
            const QString latest = m_updates.value(row.id.toLower());
            auto* item = new QTreeWidgetItem(group, { row.id, latest.isEmpty() || !installed
                                                                  ? row.version
                                                                  : row.version + QStringLiteral(" → ") + latest });
            item->setIcon(0, icon);
            item->setData(0, k_id_role, row.id);
            if (!latest.isEmpty() && installed)
            {
                item->setForeground(1, get_palette().link);
            }
            if (row.id == current)
            {
                m_list->setCurrentItem(item);
            }
            ++count;
        }
        group->setText(1, QString::number(count));
        group->setExpanded(true);
        if (count == 0 && !installed)
        {
            delete group;
        }
    };
    add_group(tr("Installed"), m_installed, true);
    add_group(tr("Search Results"), m_found, false);
    show_details();
}

void c_nuget_view::show_details()
{
    QTreeWidgetItem* item = m_list->currentItem();
    const QString id = item ? item->data(0, k_id_role).toString() : QString();
    m_details->setEnabled(!id.isEmpty());
    m_targets->clear();
    m_version->clear();
    if (id.isEmpty())
    {
        m_title->setText(tr("No package selected"));
        m_description->clear();
        return;
    }
    m_title->setText(id);
    const nuget_row_t* row = nullptr;
    for (const std::vector<nuget_row_t>* rows : { &m_installed, &m_found })
    {
        for (const nuget_row_t& r : *rows)
        {
            if (r.id.compare(id, Qt::CaseInsensitive) == 0 && !row)
            {
                row = &r;
            }
        }
    }
    const QString latest = m_updates.value(id.toLower());
    QString description = row ? row->description : QString();
    if (!latest.isEmpty())
    {
        description +=
            (description.isEmpty() ? QString() : QStringLiteral("\n")) + tr("Update available: %1").arg(latest);
    }
    m_description->setText(description);
    if (!latest.isEmpty())
    {
        m_version->addItem(latest);
    }
    if (row && !row->version.isEmpty() && row->version != latest)
    {
        m_version->addItem(row->version);
    }
    for (const dotnet_project_t& project : m_solution.projects)
    {
        QString installed;
        for (const dotnet_package_t& package : project.packages)
        {
            if (package.id.compare(id, Qt::CaseInsensitive) == 0)
            {
                installed = package.version.isEmpty() ? tr("(central)") : package.version;
            }
        }
        auto* target = new QTreeWidgetItem(m_targets, { project.name, installed });
        target->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("ft_csharp")));
        target->setData(0, k_project_role, project.path);
    }
    if (m_targets->topLevelItemCount() > 0)
    {
        m_targets->setCurrentItem(m_targets->topLevelItem(0));
    }
}

void c_nuget_view::search()
{
    const QString term = m_search->text().trimmed();
    if (term.isEmpty() || dotnet_executable().isEmpty())
    {
        rebuild_list();
        return;
    }
    QStringList arguments = { QStringLiteral("package"),  QStringLiteral("search"), term,
                              QStringLiteral("--format"), QStringLiteral("json"),   QStringLiteral("--take"),
                              QStringLiteral("30") };
    if (m_prerelease->isChecked())
    {
        arguments << QStringLiteral("--prerelease");
    }
    run(arguments,
        [this](int code, const QString& output)
        {
            m_found.clear();
            if (code == 0)
            {
                const QJsonArray sources =
                    QJsonDocument::fromJson(output.toUtf8()).object().value(QStringLiteral("searchResult")).toArray();
                for (const QJsonValue& source : sources)
                {
                    for (const QJsonValue& value : source.toObject().value(QStringLiteral("packages")).toArray())
                    {
                        const QJsonObject p = value.toObject();
                        nuget_row_t row;
                        row.id = p.value(QStringLiteral("id")).toString();
                        row.version = p.value(QStringLiteral("latestVersion")).toString();
                        const qint64 downloads = p.value(QStringLiteral("totalDownloads")).toVariant().toLongLong();
                        row.description = tr("%L1 downloads").arg(downloads);
                        m_found.push_back(row);
                    }
                }
            }
            rebuild_list();
        });
}

void c_nuget_view::check_updates()
{
    if (!m_solution.valid() || dotnet_executable().isEmpty())
    {
        return;
    }
    run({ QStringLiteral("list"), m_solution.path, QStringLiteral("package"), QStringLiteral("--outdated"),
          QStringLiteral("--format"), QStringLiteral("json") },
        [this](int code, const QString& output)
        {
            if (code != 0)
            {
                return;
            }
            m_updates.clear();
            const QJsonArray projects =
                QJsonDocument::fromJson(output.toUtf8()).object().value(QStringLiteral("projects")).toArray();
            for (const QJsonValue& project : projects)
            {
                for (const QJsonValue& framework : project.toObject().value(QStringLiteral("frameworks")).toArray())
                {
                    for (const QJsonValue& package :
                         framework.toObject().value(QStringLiteral("topLevelPackages")).toArray())
                    {
                        const QJsonObject p = package.toObject();
                        m_updates.insert(p.value(QStringLiteral("id")).toString().toLower(),
                                         p.value(QStringLiteral("latestVersion")).toString());
                    }
                }
            }
            rebuild_list();
        });
}

void c_nuget_view::run(const QStringList& arguments, std::function<void(int, const QString&)> done)
{
    const QString dotnet = dotnet_executable();
    if (dotnet.isEmpty())
    {
        log(tr(".NET SDK is not found: dotnet %1").arg(arguments.join(QLatin1Char(' '))));
        return;
    }
    log(QStringLiteral("> dotnet ") + arguments.join(QLatin1Char(' ')));
    auto* process = new QProcess(this);
    process->setWorkingDirectory(QFileInfo(m_solution.path).absolutePath());
    connect(process, &QProcess::finished, this,
            [this, process, done](int code)
            {
                const QString output = QString::fromUtf8(process->readAllStandardOutput());
                const QString errors = QString::fromUtf8(process->readAllStandardError()).trimmed();
                log(errors.isEmpty() ? tr("Finished with exit code %1").arg(code)
                                     : errors + QLatin1Char('\n') + tr("Finished with exit code %1").arg(code));
                process->deleteLater();
                done(code, output);
            });
    process->start(dotnet, arguments);
}

void c_nuget_view::log(const QString& text)
{
    m_log->appendPlainText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss  ")) + text);
}

void c_nuget_view::load_sources()
{
    m_sources->clear();
    const auto add = [this](const QString& name, const QString& url, bool enabled)
    {
        auto* item = new QListWidgetItem(c_icon_painter::svg_icon(QStringLiteral("dn_nuget")),
                                         name + QStringLiteral("   ") + url, m_sources);
        if (!enabled)
        {
            item->setForeground(get_palette().text_disabled);
        }
    };
    // The user configuration lists the feeds without the SDK; the SDK adds nuget.org when nothing is configured.
    QFile file(QDir::homePath() + QStringLiteral("/.nuget/NuGet/NuGet.Config"));
    if (file.open(QIODevice::ReadOnly))
    {
        QXmlStreamReader xml(&file);
        bool in_sources = false;
        while (!xml.atEnd())
        {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("packageSources"))
            {
                in_sources = true;
            }
            else if (xml.isEndElement() && xml.name() == QLatin1String("packageSources"))
            {
                in_sources = false;
            }
            else if (in_sources && xml.isStartElement() && xml.name() == QLatin1String("add"))
            {
                add(xml.attributes().value(QStringLiteral("key")).toString(),
                    xml.attributes().value(QStringLiteral("value")).toString(), true);
            }
        }
    }
    if (m_sources->count() == 0)
    {
        add(QStringLiteral("nuget.org"), QStringLiteral("https://api.nuget.org/v3/index.json"), true);
    }
}

// --- Unit Tests ----------------------------------------------------------------------------------------------

c_unit_tests_view::c_unit_tests_view(c_tool_window* window, c_run_service* runner) : QWidget(window), m_runner(runner)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_summary = muted_label(QString(), this);
    m_summary->setContentsMargins(10, 4, 10, 4);
    v->addWidget(m_summary);
    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setColumnCount(2);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setFrameShape(QFrame::NoFrame);
    v->addWidget(m_tree, 1);

    // Session toolbar of the reference Unit Tests tool window (left column of the session tab).
    c_flat_button* run_all = window->add_left_action(e_icon::run, tr("Run All Tests from Solution"));
    c_flat_button* run_selected = window->add_left_action(e_icon::rerun, tr("Run Selected Tests"));
    c_flat_button* stop = window->add_left_action(e_icon::stop, tr("Stop Execution"));
    c_flat_button* refresh = window->add_action(e_icon::refresh, tr("Refresh Unit Tests"));
    c_flat_button* expand = window->add_action(e_icon::expand_all, tr("Expand All"));
    c_flat_button* collapse = window->add_action(e_icon::collapse_all, tr("Collapse All"));
    connect(run_all, &QAbstractButton::clicked, this, [this]() { run({}); });
    connect(run_selected, &QAbstractButton::clicked, this, [this]() { run(m_tree->selectedItems()); });
    connect(stop, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_session)
                {
                    m_session->stop();
                }
            });
    connect(refresh, &QAbstractButton::clicked, this, &c_unit_tests_view::discover);
    connect(expand, &QAbstractButton::clicked, m_tree, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_tree, &QTreeWidget::collapseAll);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                const QString file = item->data(0, k_file_role).toString();
                if (!file.isEmpty())
                {
                    emit open_requested(file, item->data(0, k_line_role).toInt());
                }
            });
}

void c_unit_tests_view::set_solution(const dotnet_solution_t& solution)
{
    m_solution = solution;
    discover();
}

void c_unit_tests_view::discover()
{
    for (const QPointer<QProcess>& process : m_discovery)
    {
        if (process)
        {
            process->kill();
            process->deleteLater();
        }
    }
    m_discovery.clear();
    m_tree->clear();
    m_tests.clear();
    const QString dotnet = dotnet_executable();
    QFont bold = m_tree->font();
    bold.setWeight(QFont::DemiBold);
    for (const dotnet_project_t& project : m_solution.projects)
    {
        if (!project.test)
        {
            continue;
        }
        auto* node = new QTreeWidgetItem(m_tree, { project.name });
        node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("ft_csharp")));
        node->setData(0, k_project_role, project.path);
        node->setFont(0, bold);
        // The sources give the tree and the locations at once; "dotnet test --list-tests" then adds the
        // data-driven and generated tests that only the test adapter knows.
        scan_sources(node, project);
        node->setExpanded(true);
        if (dotnet.isEmpty())
        {
            continue;
        }
        auto* process = new QProcess(this);
        process->setWorkingDirectory(project.directory);
        process->setProcessChannelMode(QProcess::MergedChannels);
        connect(process, &QProcess::finished, this,
                [this, process, node]()
                {
                    bool listing = false;
                    const QStringList lines = QString::fromUtf8(process->readAll()).split(QLatin1Char('\n'));
                    for (const QString& raw : lines)
                    {
                        const QString line = raw.trimmed();
                        if (line.startsWith(QLatin1String("The following Tests are available")))
                        {
                            listing = true;
                        }
                        else if (listing && !line.isEmpty() && raw.startsWith(QLatin1Char(' ')))
                        {
                            if (!m_tests.contains(line) && !m_tests.contains(strip_parameters(line)))
                            {
                                add_test(node, line, QString(), 0);
                            }
                        }
                    }
                    process->deleteLater();
                    update_summary();
                });
        process->start(dotnet, { QStringLiteral("test"), project.path, QStringLiteral("--list-tests"),
                                 QStringLiteral("--nologo") });
        m_discovery << process;
    }
    if (m_tree->topLevelItemCount() == 0)
    {
        m_summary->setText(m_solution.valid() ? tr("No test projects found in the solution")
                                              : tr("Open a .NET solution to see its unit tests"));
        return;
    }
    update_summary();
}

void c_unit_tests_view::add_test(QTreeWidgetItem* project, const QString& name, const QString& path, int line)
{
    const QString plain = strip_parameters(name);
    QStringList parts = plain.split(QLatin1Char('.'));
    const QString method = parts.takeLast() + name.mid(plain.size());
    const QString cls = parts.isEmpty() ? tr("<global>") : parts.takeLast();
    const QString ns = parts.join(QLatin1Char('.'));
    const auto child = [](QTreeWidgetItem* parent, const QString& text, const QIcon& icon)
    {
        for (int i = 0; i < parent->childCount(); ++i)
        {
            if (parent->child(i)->text(0) == text && !parent->child(i)->data(0, k_leaf_role).toBool())
            {
                return parent->child(i);
            }
        }
        auto* item = new QTreeWidgetItem(parent, { text });
        item->setIcon(0, icon);
        return item;
    };
    QTreeWidgetItem* parent = project;
    if (!ns.isEmpty())
    {
        parent = child(parent, ns, c_icon_painter::make_icon(e_icon::symbol_package));
        parent->setData(0, k_id_role, ns);
    }
    parent = child(parent, cls, c_icon_painter::make_icon(e_icon::symbol_class));
    parent->setData(0, k_id_role, ns.isEmpty() ? cls : ns + QLatin1Char('.') + cls);
    if (!path.isEmpty() && parent->data(0, k_file_role).toString().isEmpty())
    {
        parent->setData(0, k_file_role, path);
        parent->setData(0, k_line_role, line);
    }
    auto* test = new QTreeWidgetItem(parent, { method });
    test->setData(0, k_id_role, name);
    test->setData(0, k_leaf_role, true);
    test->setData(0, k_file_role, path);
    test->setData(0, k_line_role, line);
    test->setIcon(0, state_icon(e_test_state::unknown));
    m_tests.insert(name, test);
    parent->setExpanded(true);
    if (parent->parent() && parent->parent() != project)
    {
        parent->parent()->setExpanded(true);
    }
}

void c_unit_tests_view::scan_sources(QTreeWidgetItem* project, const dotnet_project_t& model)
{
    static const QRegularExpression ns_re(QStringLiteral(R"(^\s*namespace\s+([\w.]+))"));
    static const QRegularExpression class_re(QStringLiteral(R"(\b(?:class|record)\s+(\w+))"));
    static const QRegularExpression attr_re(
        QStringLiteral(R"(\[\s*(Fact|Theory|Test|TestCase|TestCaseSource|TestMethod|DataTestMethod)\b)"));
    static const QRegularExpression method_re(QStringLiteral(R"(\b(?:public|internal)\b[^=;(]*\b(\w+)\s*\()"));
    QDirIterator it(model.directory, { QStringLiteral("*.cs") }, QDir::Files, QDirIterator::Subdirectories);
    QStringList files;
    while (it.hasNext())
    {
        const QString file = it.next();
        if (!file.contains(QLatin1String("/bin/")) && !file.contains(QLatin1String("/obj/")))
        {
            files << file;
        }
    }
    files.sort();
    for (const QString& file : files)
    {
        QFile source(file);
        if (!source.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            continue;
        }
        const QStringList lines = QString::fromUtf8(source.readAll()).split(QLatin1Char('\n'));
        QString ns;
        QString cls;
        bool pending = false;
        for (int i = 0; i < lines.size(); ++i)
        {
            const QString& line = lines[i];
            if (const QRegularExpressionMatch m = ns_re.match(line); m.hasMatch())
            {
                ns = m.captured(1);
            }
            if (const QRegularExpressionMatch m = class_re.match(line); m.hasMatch() && !pending)
            {
                cls = m.captured(1);
            }
            if (attr_re.match(line).hasMatch())
            {
                pending = true;
            }
            if (pending)
            {
                if (const QRegularExpressionMatch m = method_re.match(line); m.hasMatch())
                {
                    const QString name =
                        (ns.isEmpty() ? QString() : ns + QLatin1Char('.')) + cls + QLatin1Char('.') + m.captured(1);
                    if (!m_tests.contains(name))
                    {
                        add_test(project, name, file, i + 1);
                    }
                    pending = false;
                }
            }
        }
    }
}

void c_unit_tests_view::run(const QList<QTreeWidgetItem*>& items)
{
    if (m_tests.isEmpty())
    {
        return;
    }
    const QString dotnet = dotnet_executable();
    if (dotnet.isEmpty())
    {
        emit notification(tr(".NET SDK is not found. Install the .NET SDK and make sure \"dotnet\" is on the PATH "
                             "to run unit tests."),
                          true);
        return;
    }
    // Selected nodes become a "FullyQualifiedName~" filter; projects without selection are skipped.
    QHash<QString, QStringList> filters; // Project file → filter terms.
    QList<QTreeWidgetItem*> affected;
    for (QTreeWidgetItem* item : items.isEmpty() ? QList<QTreeWidgetItem*>() : items)
    {
        QTreeWidgetItem* project = item;
        while (project->parent())
        {
            project = project->parent();
        }
        const QString file = project->data(0, k_project_role).toString();
        if (item == project)
        {
            filters[file].clear();
            filters[file] << QString();
        }
        else if (!filters.value(file).contains(QString()))
        {
            filters[file] << strip_parameters(item->data(0, k_id_role).toString());
        }
        affected << item;
    }
    if (items.isEmpty())
    {
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        {
            filters[m_tree->topLevelItem(i)->data(0, k_project_role).toString()] << QString();
            affected << m_tree->topLevelItem(i);
        }
    }
    QList<process_step_t> steps;
    for (auto it = filters.constBegin(); it != filters.constEnd(); ++it)
    {
        process_step_t step;
        step.program = dotnet;
        step.arguments = { QStringLiteral("test"), it.key(), QStringLiteral("--nologo"), QStringLiteral("--logger"),
                           QStringLiteral("console;verbosity=normal") };
        if (!it.value().contains(QString()))
        {
            QStringList terms;
            for (const QString& term : it.value())
            {
                terms << QStringLiteral("FullyQualifiedName~") + term;
            }
            step.arguments << QStringLiteral("--filter") << terms.join(QLatin1Char('|'));
        }
        step.directory = QFileInfo(it.key()).absolutePath();
        steps << step;
    }
    for (QTreeWidgetItem* item : affected)
    {
        std::function<void(QTreeWidgetItem*)> mark = [&](QTreeWidgetItem* node)
        {
            if (node->data(0, k_leaf_role).toBool())
            {
                set_state(node, e_test_state::running);
            }
            for (int i = 0; i < node->childCount(); ++i)
            {
                mark(node->child(i));
            }
        };
        mark(item);
    }
    update_summary();
    m_pending.clear();
    m_session = m_runner->execute_steps(tr("Unit Tests"), steps, QFileInfo(m_solution.path).absolutePath());
    if (!m_session)
    {
        return;
    }
    connect(m_session, &c_run_session::output, this, [this](const QString& text, bool) { parse_output(text); });
    connect(m_session, &c_run_session::finished, this,
            [this]()
            {
                parse_output(QStringLiteral("\n"));
                // Tests the run did not report (filtered out or crashed host) fall back to "not run".
                for (QTreeWidgetItem* test : std::as_const(m_tests))
                {
                    if (static_cast<e_test_state>(test->data(0, k_state_role).toInt()) == e_test_state::running)
                    {
                        set_state(test, e_test_state::unknown);
                    }
                }
                update_summary();
            });
}

void c_unit_tests_view::run_project(const QString& project_file)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
    {
        if (m_tree->topLevelItem(i)->data(0, k_project_role).toString() == project_file)
        {
            run({ m_tree->topLevelItem(i) });
            return;
        }
    }
}

void c_unit_tests_view::parse_output(const QString& text)
{
    static const QRegularExpression result_re(
        QStringLiteral(R"(^\s*(Passed|Failed|Skipped)\s+(\S.*?)(?:\s+\[([^\]]+)\])?\s*$)"));
    m_pending += text;
    const int last = m_pending.lastIndexOf(QLatin1Char('\n'));
    if (last < 0)
    {
        return;
    }
    const QStringList lines = m_pending.left(last).split(QLatin1Char('\n'));
    m_pending = m_pending.mid(last + 1);
    for (const QString& line : lines)
    {
        const QRegularExpressionMatch m = result_re.match(line);
        if (!m.hasMatch())
        {
            continue;
        }
        QTreeWidgetItem* test = m_tests.value(m.captured(2));
        if (!test)
        {
            test = m_tests.value(strip_parameters(m.captured(2)));
        }
        if (!test)
        {
            continue;
        }
        const QString kind = m.captured(1);
        set_state(test,
                  kind == QLatin1String("Passed")   ? e_test_state::passed
                  : kind == QLatin1String("Failed") ? e_test_state::failed
                                                    : e_test_state::ignored,
                  m.captured(3));
    }
    update_summary();
}

void c_unit_tests_view::set_state(QTreeWidgetItem* item, e_test_state state, const QString& time)
{
    item->setData(0, k_state_role, static_cast<int>(state));
    item->setIcon(0, state_icon(state));
    item->setText(1, time);
}

void c_unit_tests_view::update_summary()
{
    int counts[5] = {};
    // Group nodes take the "worst" state of their children, like the reference session tree.
    std::function<e_test_state(QTreeWidgetItem*)> fold = [&](QTreeWidgetItem* node) -> e_test_state
    {
        if (node->data(0, k_leaf_role).toBool())
        {
            const auto state = static_cast<e_test_state>(node->data(0, k_state_role).toInt());
            ++counts[static_cast<int>(state)];
            return state;
        }
        bool any = false;
        bool failed = false;
        bool running = false;
        bool unknown = false;
        bool all_ignored = true;
        for (int i = 0; i < node->childCount(); ++i)
        {
            const e_test_state s = fold(node->child(i));
            any = true;
            failed = failed || s == e_test_state::failed;
            running = running || s == e_test_state::running;
            unknown = unknown || s == e_test_state::unknown;
            all_ignored = all_ignored && s == e_test_state::ignored;
        }
        const e_test_state state = !any          ? e_test_state::unknown
                                   : running     ? e_test_state::running
                                   : failed      ? e_test_state::failed
                                   : unknown     ? e_test_state::unknown
                                   : all_ignored ? e_test_state::ignored
                                                 : e_test_state::passed;
        if (node->parent())
        {
            node->setIcon(0, state_icon(state));
        }
        node->setText(1, QString::number(node->childCount() == 0 ? 0 : [&]() {
            int leaves = 0;
            std::function<void(QTreeWidgetItem*)> count = [&](QTreeWidgetItem* n)
            {
                leaves += n->data(0, k_leaf_role).toBool() ? 1 : 0;
                for (int i = 0; i < n->childCount(); ++i)
                {
                    count(n->child(i));
                }
            };
            count(node);
            return leaves;
        }()));
        return state;
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
    {
        fold(m_tree->topLevelItem(i));
    }
    const int total = static_cast<int>(m_tests.size());
    QStringList parts = { tr("%n test(s)", nullptr, total) };
    if (counts[static_cast<int>(e_test_state::failed)])
    {
        parts << tr("%1 failed").arg(counts[static_cast<int>(e_test_state::failed)]);
    }
    if (counts[static_cast<int>(e_test_state::passed)])
    {
        parts << tr("%1 passed").arg(counts[static_cast<int>(e_test_state::passed)]);
    }
    if (counts[static_cast<int>(e_test_state::ignored)])
    {
        parts << tr("%1 ignored").arg(counts[static_cast<int>(e_test_state::ignored)]);
    }
    if (counts[static_cast<int>(e_test_state::running)])
    {
        parts << tr("%1 running").arg(counts[static_cast<int>(e_test_state::running)]);
    }
    if (dotnet_executable().isEmpty())
    {
        parts << tr("found in sources; install the .NET SDK to run them");
    }
    m_summary->setText(parts.join(QStringLiteral(" · ")));
}

} // namespace ts_ide
