/**
 * @file analysis/inspect_code.cpp
 * @brief Implementation of the C/C++ Inspect Code dialog, clang-tidy runner and results view.
 */
#include "analysis/inspect_code.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "dialogs/reformat_dialogs.h"
#include "widgets/flat_button.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSplitter>
#include <QThread>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Settings key of the checks used without a .clang-tidy file.
const char* const k_checks_key = "editor_stored/inspections/clang_tidy_checks";

/// Checks used without a .clang-tidy file: the reference's bundled default set, minus the noisiest groups.
const char* const k_default_checks =
    "-*,bugprone-*,-bugprone-easily-swappable-parameters,-bugprone-narrowing-conversions,cert-*,-cert-err58-cpp,"
    "clang-analyzer-*,cppcoreguidelines-slicing,cppcoreguidelines-pro-type-member-init,"
    "cppcoreguidelines-narrowing-conversions,google-default-arguments,google-explicit-constructor,"
    "misc-misplaced-const,misc-redundant-expression,misc-static-assert,misc-unconventional-assign-operator,"
    "misc-uniqueptr-reset-release,misc-unused-alias-decls,misc-unused-using-decls,modernize-loop-convert,"
    "modernize-make-unique,modernize-make-shared,modernize-redundant-void-arg,modernize-use-bool-literals,"
    "modernize-use-emplace,modernize-use-equals-default,modernize-use-nullptr,modernize-use-override,"
    "performance-*,readability-avoid-const-params-in-decls,readability-const-return-type,"
    "readability-container-size-empty,readability-delete-null-pointer,readability-misplaced-array-index,"
    "readability-redundant-*,readability-simplify-*,readability-static-definition-in-anonymous-namespace,"
    "readability-uniqueptr-delete-release";

/**
 * @brief Returns whether a .clang-tidy file applies to a file inside the project.
 * @param file File.
 * @param root Project root.
 * @return True if one exists between the file's directory and the root.
 */
bool has_clang_tidy_config(const QString& file, const QString& root)
{
    QDir dir = QFileInfo(file).absoluteDir();
    const QString stop = QDir(root).absolutePath();
    while (true)
    {
        if (dir.exists(QStringLiteral(".clang-tidy")))
        {
            return true;
        }
        if (dir.absolutePath() == stop || !dir.cdUp())
        {
            return false;
        }
    }
}

} // namespace

QList<inspection_problem_t> parse_clang_tidy_output(const QString& output, const QString& directory)
{
    static const QRegularExpression re(
        QStringLiteral(R"(^(.+?):(\d+):(\d+): (error|warning|note): (.*?)(?: \[([\w.,\-]+)\])?$)"));
    QList<inspection_problem_t> problems;
    for (const QString& line : output.split(QLatin1Char('\n')))
    {
        const QRegularExpressionMatch m = re.match(line.trimmed());
        if (!m.hasMatch() || m.captured(4) == QLatin1String("note"))
        {
            continue;
        }
        inspection_problem_t p;
        p.file = QDir::cleanPath(QDir(directory).absoluteFilePath(m.captured(1)));
        p.line = m.captured(2).toInt();
        p.column = m.captured(3).toInt();
        p.severity = m.captured(4);
        p.message = m.captured(5);
        p.check = m.captured(6).section(QLatin1Char(','), 0, 0);
        if (p.check.isEmpty())
        {
            p.check = p.severity == QLatin1String("error") ? QStringLiteral("clang-diagnostic-error")
                                                           : QStringLiteral("clang-diagnostic-warning");
        }
        problems << p;
    }
    return problems;
}

QString find_compile_database(const QString& root, const QString& build_dir)
{
    QStringList candidates;
    if (!build_dir.isEmpty())
    {
        candidates << build_dir;
    }
    candidates << root;
    const QDir dir(root);
    for (const QString& sub :
         dir.entryList({ QStringLiteral("build*"), QStringLiteral("cmake-build-*"), QStringLiteral("out") },
                       QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time))
    {
        candidates << dir.filePath(sub);
    }
    for (const QString& c : candidates)
    {
        if (QFileInfo::exists(QDir(c).filePath(QStringLiteral("compile_commands.json"))))
        {
            return c;
        }
    }
    return {};
}

QStringList compile_database_files(const QString& database_dir)
{
    QFile file(QDir(database_dir).filePath(QStringLiteral("compile_commands.json")));
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    QStringList files;
    for (const QJsonValue& value : QJsonDocument::fromJson(file.readAll()).array())
    {
        const QJsonObject entry = value.toObject();
        const QString path = QDir::cleanPath(QDir(entry.value(QStringLiteral("directory")).toString())
                                                 .absoluteFilePath(entry.value(QStringLiteral("file")).toString()));
        if (!files.contains(path))
        {
            files << path;
        }
    }
    return files;
}

QString clang_tidy_default_checks()
{
    const QString stored = QSettings().value(QLatin1String(k_checks_key)).toString();
    return stored.isEmpty() ? QString::fromLatin1(k_default_checks) : stored;
}

void set_clang_tidy_default_checks(const QString& checks)
{
    QSettings().setValue(QLatin1String(k_checks_key), checks);
}

// ---------------------------------------------------------------------------------------------------------------
// c_clang_tidy_runner
// ---------------------------------------------------------------------------------------------------------------

c_clang_tidy_runner::c_clang_tidy_runner(QObject* parent) : QObject(parent) {}

c_clang_tidy_runner::~c_clang_tidy_runner()
{
    m_queue.clear();
    for (QProcess* p : m_processes)
    {
        p->disconnect(this);
        p->kill();
        p->waitForFinished(500);
    }
}

void c_clang_tidy_runner::start(const QStringList& files, const QString& database_dir, const QString& root)
{
    cancel();
    m_cancelled = false;
    m_queue = files;
    m_total = static_cast<int>(files.size());
    m_done = 0;
    m_problems.clear();
    m_database = database_dir;
    m_root = root;
    m_checks = clang_tidy_default_checks();
    m_prefer_config =
        QSettings().value(QStringLiteral("editor_stored/inspections/clang_tidy_prefer_config"), true).toBool();
    if (files.isEmpty())
    {
        emit finished({}, false);
        return;
    }
    pump();
}

void c_clang_tidy_runner::cancel()
{
    m_cancelled = true;
    m_queue.clear();
    for (QProcess* p : m_processes)
    {
        p->kill();
    }
}

void c_clang_tidy_runner::pump()
{
    const int limit = std::max(1, QThread::idealThreadCount() - 1);
    while (m_running < limit && !m_queue.isEmpty())
    {
        const QString file = m_queue.takeFirst();
        auto* process = new QProcess(this);
        process->setWorkingDirectory(m_database.isEmpty() ? m_root : m_database);
        QStringList args = { QStringLiteral("--quiet") };
        if (!m_database.isEmpty())
        {
            args << QStringLiteral("-p") << m_database;
        }
        // A project .clang-tidy file wins over the IDE settings unless "Prefer .clang-tidy files" is off.
        if (!m_prefer_config || !has_clang_tidy_config(file, m_root))
        {
            args << QStringLiteral("--checks=") + m_checks;
        }
        args << file;
        if (m_database.isEmpty())
        {
            args << QStringLiteral("--");
        }
        ++m_running;
        m_processes << process;
        connect(process, &QProcess::finished, this,
                [this, process, file](int, QProcess::ExitStatus)
                {
                    const QString out = QString::fromLocal8Bit(process->readAllStandardOutput());
                    m_processes.removeOne(process);
                    process->deleteLater();
                    --m_running;
                    ++m_done;
                    for (const inspection_problem_t& p :
                         parse_clang_tidy_output(out, m_database.isEmpty() ? m_root : m_database))
                    {
                        // Headers are reported once per translation unit that includes them.
                        bool duplicate = false;
                        for (const inspection_problem_t& e : m_problems)
                        {
                            if (e.file == p.file && e.line == p.line && e.column == p.column && e.check == p.check)
                            {
                                duplicate = true;
                                break;
                            }
                        }
                        if (!duplicate)
                        {
                            m_problems << p;
                        }
                    }
                    emit progress(m_done, m_total, file);
                    if (m_running == 0 && m_queue.isEmpty())
                    {
                        emit finished(m_problems, m_cancelled);
                    }
                    else
                    {
                        pump();
                    }
                });
        connect(process, &QProcess::errorOccurred, this,
                [process](QProcess::ProcessError error)
                {
                    if (error == QProcess::FailedToStart)
                    {
                        emit process->finished(-1, QProcess::CrashExit);
                    }
                });
        process->start(QStringLiteral("clang-tidy"), args);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// c_inspect_code_dialog
// ---------------------------------------------------------------------------------------------------------------

c_inspect_code_dialog::c_inspect_code_dialog(const QString& current_file, bool has_vcs, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Specify Inspection Scope"));
    auto* root = new QVBoxLayout(this);
    // DialogWrapper insets as in the other reference dialogs.
    root->setContentsMargins(12, 8, 12, 8);
    root->setSpacing(8);

    auto* scope_group = new c_titled_group(tr("Inspection scope"), false, this);
    m_project = new QRadioButton(tr("&Whole project"), scope_group);
    m_uncommitted = new QRadioButton(tr("&Uncommitted files"), scope_group);
    m_file = new QRadioButton(tr("&File '%1'").arg(QFileInfo(current_file).fileName()), scope_group);
    m_uncommitted->setEnabled(has_vcs);
    m_file->setEnabled(!current_file.isEmpty());
    m_file->setVisible(!current_file.isEmpty());
    auto* group = new QButtonGroup(this);
    for (QRadioButton* b : { m_project, m_uncommitted, m_file })
    {
        group->addButton(b);
    }
    scope_group->content()->addWidget(m_project, 0, 0, Qt::AlignLeft);
    scope_group->content()->addWidget(m_uncommitted, 1, 0, Qt::AlignLeft);
    scope_group->content()->addWidget(m_file, 2, 0, Qt::AlignLeft);
    m_tests = new QCheckBox(tr("Include &test sources"), scope_group);
    m_tests->setChecked(true);
    scope_group->content()->addWidget(m_tests, 3, 0, Qt::AlignLeft);
    root->addWidget(scope_group);

    auto* profile_group = new c_titled_group(tr("Inspection profile"), false, this);
    auto* profile = new QLabel(tr("Project Default  ·  Clang-Tidy"), profile_group);
    profile->setToolTip(tr("Checks come from .clang-tidy files, otherwise from Settings › Editor › Inspections"));
    profile_group->content()->addWidget(profile, 0, 0, Qt::AlignLeft);
    root->addWidget(profile_group);
    root->addStretch(1);

    QSettings settings;
    const int last = settings.value(QStringLiteral("inspections/last_scope"), current_file.isEmpty() ? 0 : 2).toInt();
    (last == 1 && has_vcs                   ? m_uncommitted
     : last == 2 && !current_file.isEmpty() ? m_file
                                            : m_project)
        ->setChecked(true);

    auto* south = new QHBoxLayout();
    south->addStretch(1);
    auto* analyze = new QPushButton(tr("Analyze"), this);
    analyze->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    south->addWidget(analyze);
    south->addWidget(cancel);
    root->addLayout(south);
    connect(analyze, &QPushButton::clicked, this,
            [this]()
            {
                QSettings().setValue(QStringLiteral("inspections/last_scope"), static_cast<int>(scope()));
                accept();
            });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    setMinimumWidth(420);
}

e_inspection_scope c_inspect_code_dialog::scope() const
{
    return m_file->isChecked()          ? e_inspection_scope::file
           : m_uncommitted->isChecked() ? e_inspection_scope::uncommitted
                                        : e_inspection_scope::project;
}

bool c_inspect_code_dialog::include_tests() const
{
    return m_tests->isChecked();
}

// ---------------------------------------------------------------------------------------------------------------
// c_inspection_results_view
// ---------------------------------------------------------------------------------------------------------------

c_inspection_results_view::c_inspection_results_view(QWidget* parent) : QWidget(parent)
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* bar = new QHBoxLayout();
    bar->setContentsMargins(6, 2, 6, 2);
    bar->setSpacing(2);
    auto* rerun = new c_flat_button(e_icon::rerun, QString(), e_button_style::ghost, this);
    rerun->setToolTip(tr("Rerun Inspection"));
    auto* expand = new c_flat_button(e_icon::expand_all, QString(), e_button_style::ghost, this);
    expand->setToolTip(tr("Expand All"));
    auto* collapse = new c_flat_button(e_icon::collapse_all, QString(), e_button_style::ghost, this);
    collapse->setToolTip(tr("Collapse All"));
    bar->addWidget(rerun);
    bar->addWidget(expand);
    bar->addWidget(collapse);
    m_title = new QLabel(this);
    m_title->setContentsMargins(8, 0, 0, 0);
    bar->addWidget(m_title, 1);
    column->addLayout(bar);

    auto* split = new QSplitter(Qt::Horizontal, this);
    m_tree = new QTreeWidget(split);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setUniformRowHeights(true);
    m_tree->setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 8px; }"));
    m_details = new QLabel(split);
    m_details->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_details->setWordWrap(true);
    m_details->setTextFormat(Qt::RichText);
    m_details->setOpenExternalLinks(false);
    m_details->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_details->setContentsMargins(12, 8, 12, 8);
    split->addWidget(m_tree);
    split->addWidget(m_details);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    column->addWidget(split, 1);

    connect(rerun, &QAbstractButton::clicked, this, &c_inspection_results_view::rerun_requested);
    connect(expand, &QAbstractButton::clicked, m_tree, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_tree, &QTreeWidget::collapseAll);
    connect(m_tree, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                const QString file = item->data(0, Qt::UserRole).toString();
                if (!file.isEmpty())
                {
                    emit location_activated(file, item->data(0, Qt::UserRole + 1).toInt(),
                                            item->data(0, Qt::UserRole + 2).toInt());
                }
            });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item) { emit m_tree->itemActivated(item, 0); });
    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                // Description pane: the check name, its documentation link and the selected message.
                QString check;
                for (QTreeWidgetItem* i = item; i; i = i->parent())
                {
                    if (!i->data(0, Qt::UserRole + 4).toString().isEmpty())
                    {
                        check = i->data(0, Qt::UserRole + 4).toString();
                        break;
                    }
                }
                if (check.isEmpty())
                {
                    m_details->clear();
                    return;
                }
                QString html = QStringLiteral("<b>%1</b>").arg(check.toHtmlEscaped());
                if (!check.startsWith(QLatin1String("clang-diagnostic")))
                {
                    html += QStringLiteral("<p>") +
                            tr("Reported by Clang-Tidy. See the clang-tidy documentation of <i>%1</i>.")
                                .arg(check.toHtmlEscaped()) +
                            QStringLiteral("</p>");
                }
                const QString message = item ? item->data(0, Qt::UserRole + 3).toString() : QString();
                if (!message.isEmpty())
                {
                    html += QStringLiteral("<p>%1</p>").arg(message.toHtmlEscaped());
                }
                m_details->setText(html);
            });
}

void c_inspection_results_view::begin(const QString& scope_name, int total)
{
    m_scope = scope_name;
    m_tree->clear();
    m_details->clear();
    set_progress(0, total);
}

void c_inspection_results_view::set_progress(int done, int total)
{
    m_title->setText(tr("Inspection Results of %1: inspecting %2 of %3 files…").arg(m_scope).arg(done).arg(total));
}

void c_inspection_results_view::set_results(const QList<inspection_problem_t>& problems, const QString& root)
{
    m_tree->clear();
    const QDir base(root);
    // Inspection group > check > file > problem, as in the reference results tree.
    QMap<QString, QMap<QString, QList<const inspection_problem_t*>>> by_check;
    for (const inspection_problem_t& p : problems)
    {
        by_check[p.check][p.file] << &p;
    }
    auto count_text = [](int errors, int warnings)
    {
        QStringList parts;
        if (errors > 0)
        {
            parts << tr("%n error(s)", nullptr, errors);
        }
        if (warnings > 0)
        {
            parts << tr("%n warning(s)", nullptr, warnings);
        }
        return parts.join(QStringLiteral(" "));
    };
    int all_errors = 0;
    int all_warnings = 0;
    auto* group = new QTreeWidgetItem(m_tree, { QStringLiteral("C/C++") });
    group->setIcon(0, c_icon_painter::make_icon(e_icon::folder, &palette_t::icon));
    for (auto check = by_check.begin(); check != by_check.end(); ++check)
    {
        int errors = 0;
        int warnings = 0;
        auto* check_item = new QTreeWidgetItem(group);
        check_item->setData(0, Qt::UserRole + 4, check.key());
        for (auto file = check.value().begin(); file != check.value().end(); ++file)
        {
            const QString relative = base.relativeFilePath(file.key());
            auto* file_item =
                new QTreeWidgetItem(check_item, { relative.startsWith(QLatin1String("..")) ? file.key() : relative });
            file_item->setIcon(0, c_icon_painter::make_icon(e_icon::file_cpp, &palette_t::icon));
            for (const inspection_problem_t* p : file.value())
            {
                const bool error = p->severity == QLatin1String("error");
                errors += error;
                warnings += !error;
                auto* item = new QTreeWidgetItem(file_item, { QStringLiteral("%1  :%2").arg(p->message).arg(p->line) });
                item->setIcon(0, c_icon_painter::make_icon(error ? e_icon::error : e_icon::warning,
                                                           error ? &palette_t::error : &palette_t::warning));
                item->setData(0, Qt::UserRole, p->file);
                item->setData(0, Qt::UserRole + 1, p->line);
                item->setData(0, Qt::UserRole + 2, p->column);
                item->setData(0, Qt::UserRole + 3, p->message);
                item->setToolTip(0, p->file);
            }
            file_item->setText(0, file_item->text(0) + QStringLiteral("  ") +
                                      tr("%n problem(s)", nullptr, static_cast<int>(file.value().size())));
        }
        check_item->setText(0, check.key() + QStringLiteral("  ") + count_text(errors, warnings));
        check_item->setIcon(0, c_icon_painter::make_icon(errors ? e_icon::error : e_icon::warning,
                                                         errors ? &palette_t::error : &palette_t::warning));
        all_errors += errors;
        all_warnings += warnings;
    }
    group->setText(0, QStringLiteral("C/C++  ") + count_text(all_errors, all_warnings));
    group->setExpanded(true);
    for (int i = 0; i < group->childCount(); ++i)
    {
        group->child(i)->setExpanded(group->childCount() <= 8);
    }
    if (problems.isEmpty())
    {
        delete group;
        m_title->setText(tr("Inspection Results of %1: no suspicious code found").arg(m_scope));
    }
    else
    {
        m_title->setText(tr("Inspection Results of %1: %2").arg(m_scope, count_text(all_errors, all_warnings)));
    }
}

} // namespace ts_ide
