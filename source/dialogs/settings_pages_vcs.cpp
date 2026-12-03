/**
 * @file dialogs/settings_pages_vcs.cpp
 * @brief Settings › Version Control: group page, Commit, Confirmation, Directory Mappings and Git.
 */
#include "settings_pages_binder.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_ui.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "core/user_prefs.h"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide::settings_pages
{

namespace
{

/** @brief Vertical page with JetBrains margins. */
QVBoxLayout* page_layout(QWidget* page)
{
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    return v;
}

/** @brief Row indented like a dependent option. */
QWidget* indented(QWidget* child, int indent = settings_ui::k_checkbox_indent)
{
    auto* w = new QWidget(child->parentWidget());
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(indent, 0, 0, 0);
    h->addWidget(child);
    h->addStretch(1);
    return w;
}

/** @brief Label + widgets on one line. */
QWidget* line(QWidget* parent, const QString& label, std::initializer_list<QWidget*> widgets, bool stretch = true)
{
    auto* w = new QWidget(parent);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    if (!label.isEmpty())
    {
        h->addWidget(new QLabel(label, w));
    }
    for (QWidget* child : widgets)
    {
        child->setParent(w);
        h->addWidget(child);
    }
    if (stretch)
    {
        h->addStretch(1);
    }
    return w;
}

QString git_version(const QString& git)
{
    QProcess p;
    p.start(git, { QStringLiteral("--version") });
    if (!p.waitForFinished(3000) || p.exitCode() != 0)
    {
        return {};
    }
    return QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
}

settings_page_options_t options_for(const binder_ptr& binder, bool project_level, QStringList keywords = {})
{
    settings_page_options_t o;
    o.project_level = project_level;
    o.keywords = std::move(keywords);
    bind_options(o, binder);
    return o;
}

QWidget* make_git_page(const binder_ptr& b)
{
    const palette_t& pal = get_palette();
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);

    // Path to Git executable.
    QLineEdit* path = nullptr;
    QWidget* browse = settings_ui::browse_field(&path, QObject::tr("Git Executable"), false, page);
    b->text(path, QStringLiteral("vcs/git_path"));
    const QString detected = vcs::detected_git();
    path->setPlaceholderText(detected.isEmpty() ? QObject::tr("git")
                                                : QObject::tr("Auto-detected: %1").arg(QDir::toNativeSeparators(detected)));
    auto* test = new QPushButton(QObject::tr("Test"), page);
    auto* row = new QWidget(page);
    auto* rh = new QHBoxLayout(row);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(8);
    rh->addWidget(new QLabel(QObject::tr("Path to Git executable:"), row));
    rh->addWidget(browse, 1);
    rh->addWidget(test);
    v->addWidget(row);
    auto* version = settings_ui::comment_label(QString(), page, 0);
    version->hide();
    v->addWidget(version);
    QObject::connect(test, &QPushButton::clicked, page,
                     [path, version]()
                     {
                         const QString git = path->text().trimmed().isEmpty() ? QStringLiteral("git") : path->text().trimmed();
                         const QString out = git_version(git);
                         version->setText(out.isEmpty() ? QObject::tr("✗ Errors while executing git --version")
                                                        : QObject::tr("✓ %1").arg(out));
                         version->show();
                     });
    v->addWidget(indented(b->check(new QCheckBox(QObject::tr("Set this path only for the current project"), page),
                                   QStringLiteral("vcs/git_path_project"), false)));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Automatically exclude ignored directories from the analysis"), page),
                          QStringLiteral("vcs/exclude_ignored"), false));

    // Commit.
    v->addWidget(settings_ui::titled_separator(QObject::tr("Commit"), page));
    QCheckBox* staging = nullptr;
    v->addWidget(settings_ui::checkbox_with_comment(
        QObject::tr("Enable staging area"),
        QObject::tr("This will disable changelists support. Only for non-modal commit interface."), &staging, page));
    b->check(staging, QStringLiteral("vcs/staging_area"), false);
    v->addWidget(b->check(new QCheckBox(QObject::tr("Warn if CRLF line separators are about to be committed"), page),
                          QStringLiteral("vcs/warn_crlf"), true));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Warn when committing in detached HEAD or during rebase"), page),
                          QStringLiteral("vcs/warn_detached"), true));
    auto* large = b->check(new QCheckBox(QObject::tr("Warn when committing files larger than"), page),
                           QStringLiteral("vcs/warn_large"), true);
    auto* large_mb = b->number(new QSpinBox(page), QStringLiteral("vcs/warn_large_mb"), 50);
    large_mb->setRange(1, 10000);
    v->addWidget(line(page, QString(), { large, large_mb, new QLabel(QObject::tr("MB")) }));
    QObject::connect(large, &QCheckBox::toggled, large_mb, &QWidget::setEnabled);
    large_mb->setEnabled(large->isChecked());
    v->addWidget(b->check(new QCheckBox(QObject::tr("Warn when committing files with names that might cause issues on other systems"), page),
                          QStringLiteral("vcs/warn_names"), true));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Add the 'cherry-picked from <hash>' suffix when picking commits pushed to protected branches"), page),
                          QStringLiteral("vcs/cherry_suffix"), true));
    auto* gpg = new QPushButton(QObject::tr("Configure GPG Key..."), page);
    gpg->setEnabled(false);
    auto* gpg_note = new QLabel(QObject::tr("Commits signing with GPG key is not configured"));
    gpg_note->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    v->addWidget(line(page, QString(), { gpg, gpg_note }));

    // Push.
    v->addWidget(settings_ui::titled_separator(QObject::tr("Push"), page));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Auto-update if push of the current branch was rejected"), page),
                          QStringLiteral("vcs/auto_update_rejected"), false));
    auto* show_push = b->check(new QCheckBox(QObject::tr("Show Push dialog for Commit and Push"), page),
                               QStringLiteral("vcs/show_push_dialog"), true);
    v->addWidget(show_push);
    auto* only_protected = b->check(new QCheckBox(QObject::tr("Show Push dialog only when committing to protected branches"), page),
                                    QStringLiteral("vcs/push_dialog_protected_only"), false);
    v->addWidget(indented(only_protected));
    QObject::connect(show_push, &QCheckBox::toggled, only_protected, &QWidget::setEnabled);
    only_protected->setEnabled(show_push->isChecked());
    QLineEdit* protected_branches = nullptr;
    QWidget* protected_field = settings_ui::expandable_field(&protected_branches, QObject::tr("Protected Branches"), page);
    b->text(protected_branches, QStringLiteral("vcs/protected_branches"), QStringLiteral("master;main"));
    auto* prow = new QWidget(page);
    auto* ph = new QHBoxLayout(prow);
    ph->setContentsMargins(0, 0, 0, 0);
    ph->addWidget(new QLabel(QObject::tr("Protected branches:"), prow));
    ph->addWidget(protected_field, 1);
    v->addWidget(prow);
    QCheckBox* github_rules = nullptr;
    QWidget* gh = settings_ui::checkbox_with_comment(QObject::tr("Load branch protection rules from GitHub"),
                                                     QObject::tr("GitHub rules are added to the local rules and synced on every fetch"),
                                                     &github_rules, page);
    b->check(github_rules, QStringLiteral("vcs/github_rules"), true);
    gh->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
    v->addWidget(gh);

    // Update.
    v->addWidget(settings_ui::titled_separator(QObject::tr("Update"), page));
    auto* merge = new QRadioButton(QObject::tr("Merge"), page);
    auto* rebase = new QRadioButton(QObject::tr("Rebase"), page);
    b->radios({ merge, rebase }, QStringLiteral("vcs/update_method"), 0);
    v->addWidget(line(page, QObject::tr("Update method:"), { merge, rebase }));
    auto* stash = new QRadioButton(QObject::tr("Stash"), page);
    auto* shelve = new QRadioButton(QObject::tr("Shelve"), page);
    b->radios({ stash, shelve }, QStringLiteral("vcs/clean_tree"), 1);
    v->addWidget(line(page, QObject::tr("Clean working tree using:"), { stash, shelve }));
    auto* filter = new QComboBox(page);
    filter->addItems({ QObject::tr("All"), QObject::tr("Current project root") });
    b->combo(filter, QStringLiteral("vcs/update_filter"), QObject::tr("All"));
    v->addWidget(line(page, QObject::tr("Filter \"Update Project\" information by paths:"), { filter }));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Fetch remote changes automatically"), page),
                          QStringLiteral("vcs/auto_fetch"), false));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Check remote for incoming changes"), page),
                          QStringLiteral("vcs/check_incoming"), true));

    v->addSpacing(6);
    v->addWidget(b->check(new QCheckBox(QObject::tr("Execute Branch Operations on All Roots"), page),
                          QStringLiteral("vcs/all_roots"), false));
    auto* tags = new QComboBox(page);
    tags->addItems({ QObject::tr("Auto  Follow git config"), QObject::tr("All"), QObject::tr("None") });
    b->combo(tags, QStringLiteral("vcs/fetch_tags"), tags->itemText(0));
    v->addWidget(line(page, QObject::tr("Fetch tags:"), { tags }));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Use credential helper"), page),
                          QStringLiteral("vcs/credential_helper"), false));

    // Stash.
    v->addWidget(settings_ui::titled_separator(QObject::tr("Stash"), page));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Combine stashes and shelves in one tab"), page),
                          QStringLiteral("vcs/combine_stash"), false));
    auto* with_local = new QRadioButton(QObject::tr("With the local version of a file"), page);
    auto* with_parent = new QRadioButton(QObject::tr("With the parent commit"), page);
    b->radios({ with_local, with_parent }, QStringLiteral("vcs/stash_diff"), 0);
    v->addWidget(new QLabel(QObject::tr("When \"Show Diff\" is called, compare stashed changes:"), page));
    v->addWidget(indented(with_local));
    v->addWidget(indented(with_parent));
    v->addStretch(1);
    return page;
}

QWidget* make_commit_page(const binder_ptr& b)
{
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);
    v->addWidget(b->check(new QCheckBox(QObject::tr("Clear initial commit message"), page),
                          QStringLiteral("commit/clear_message"), false));

    // Commit message inspections: bordered list + severity.
    v->addWidget(new QLabel(QObject::tr("Commit message inspections:"), page));
    auto* inspections = new QWidget(page);
    auto* ih = new QHBoxLayout(inspections);
    ih->setContentsMargins(0, 0, 0, 0);
    auto* list = new QListWidget(inspections);
    list->setFixedHeight(80);
    const struct
    {
        const char* text;
        const char* key;
    } rules[] = { { "Blank line between subject and body", "commit/insp_blank_line" },
                  { "Limit body line", "commit/insp_body_line" },
                  { "Limit subject line", "commit/insp_subject_line" } };
    for (const auto& r : rules)
    {
        auto* item = new QListWidgetItem(QObject::tr(r.text), list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        const QString key = QString::fromLatin1(r.key);
        item->setCheckState(c_settings_binder::store().value(key, false).toBool() ? Qt::Checked : Qt::Unchecked);
        b->on_apply([item, key](QSettings& s) { s.setValue(key, item->checkState() == Qt::Checked); },
                    [item]() { return QString::number(item->checkState()); },
                    [item, key]()
                    {
                        item->setCheckState(c_settings_binder::store().value(key, false).toBool() ? Qt::Checked
                                                                                                  : Qt::Unchecked);
                    });
    }
    ih->addWidget(list, 1);
    auto* severity_box = new QWidget(inspections);
    auto* sv = new QVBoxLayout(severity_box);
    sv->setContentsMargins(8, 0, 0, 0);
    auto* severity = new QComboBox(severity_box);
    severity->addItems({ QObject::tr("Warning"), QObject::tr("Weak Warning"), QObject::tr("Error") });
    b->combo(severity, QStringLiteral("commit/insp_severity"), QObject::tr("Warning"));
    sv->addWidget(line(severity_box, QObject::tr("Severity:"), { severity }));
    sv->addStretch(1);
    ih->addWidget(severity_box);
    v->addWidget(inspections);
    auto sync_severity = [list, severity]()
    {
        bool any = false;
        for (int i = 0; i < list->count(); ++i)
        {
            any |= list->item(i)->checkState() == Qt::Checked;
        }
        severity->setEnabled(any);
    };
    QObject::connect(list, &QListWidget::itemChanged, page, sync_severity);
    sync_severity();

    v->addWidget(settings_ui::titled_separator(QObject::tr("Commit Checks"), page));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Reformat code"), page), QStringLiteral("commit/reformat"), false));
    auto* rearrange = new QCheckBox(QObject::tr("Rearrange code"), page);
    rearrange->setEnabled(false);
    v->addWidget(rearrange);
    auto* optimize = new QCheckBox(QObject::tr("Optimize imports"), page);
    optimize->setEnabled(false);
    v->addWidget(optimize);
    auto* cleanup = new QCheckBox(QObject::tr("Cleanup"), page);
    cleanup->setEnabled(false);
    v->addWidget(cleanup);

    v->addWidget(settings_ui::titled_separator(QObject::tr("Advanced Commit Checks"), page));
    auto* analyze = new QCheckBox(QObject::tr("Analyze code"), page);
    analyze->setEnabled(false);
    v->addWidget(analyze);
    v->addWidget(b->check(new QCheckBox(QObject::tr("Check TODO"), page), QStringLiteral("commit/check_todo"), true));
    auto* run_config = new QCheckBox(QObject::tr("Run Configuration"), page);
    run_config->setEnabled(false);
    v->addWidget(run_config);
    v->addStretch(1);
    return page;
}

QWidget* make_confirmation_page(const binder_ptr& b)
{
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);
    v->addWidget(settings_ui::titled_separator(QObject::tr("Files Created"), page));
    auto* ask = new QRadioButton(QObject::tr("Ask"), page);
    auto* add = new QRadioButton(QObject::tr("Add silently"), page);
    auto* skip = new QRadioButton(QObject::tr("Do not add"), page);
    b->radios({ ask, add, skip }, QStringLiteral("vcs/confirm_add"), 0);
    v->addWidget(line(page, QObject::tr("When files are created:"), { ask, add, skip }));
    v->addWidget(settings_ui::titled_separator(QObject::tr("Files Deleted"), page));
    auto* ask_d = new QRadioButton(QObject::tr("Ask"), page);
    auto* rm = new QRadioButton(QObject::tr("Remove silently"), page);
    auto* keep = new QRadioButton(QObject::tr("Do not remove"), page);
    b->radios({ ask_d, rm, keep }, QStringLiteral("vcs/confirm_delete"), 0);
    v->addWidget(line(page, QObject::tr("When files are deleted:"), { ask_d, rm, keep }));
    v->addWidget(settings_ui::titled_separator(QObject::tr("Display Options"), page));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Show options before update"), page),
                          QStringLiteral("vcs/show_update_options"), false));
    v->addStretch(1);
    return page;
}

QWidget* make_mappings_page(const QString& project_root)
{
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);
    auto* tree = new QTreeWidget(page);
    tree->setColumnCount(2);
    tree->setHeaderLabels({ QObject::tr("Directory"), QObject::tr("VCS") });
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->setRootIsDecorated(false);
    if (!project_root.isEmpty() && QDir(project_root).exists(QStringLiteral(".git")))
    {
        new QTreeWidgetItem(tree, { QObject::tr("<Project>"), QStringLiteral("Git") });
    }
    v->addWidget(tree, 1);
    if (tree->topLevelItemCount() == 0)
    {
        v->addWidget(settings_ui::comment_label(QObject::tr("No VCS roots are registered for this project."), page));
    }
    return page;
}

} // namespace

void register_vcs_pages(c_settings_dialog* dialog, const QString& project_root)
{
    const QString vc = QObject::tr("Version Control");
    settings_page_options_t group;
    group.project_level = true;
    group.description = QObject::tr("Configure the settings related to version control used in your project");
    dialog->register_page(vc, nullptr, group);

    auto commit_binder = std::make_shared<c_settings_binder>();
    dialog->register_page(vc + QStringLiteral("|") + QObject::tr("Commit"), make_commit_page(commit_binder),
                          options_for(commit_binder, true, { QObject::tr("todo"), QObject::tr("reformat") }));
    auto confirm_binder = std::make_shared<c_settings_binder>();
    dialog->register_page(vc + QStringLiteral("|") + QObject::tr("Confirmation"), make_confirmation_page(confirm_binder),
                          options_for(confirm_binder, true));
    settings_page_options_t mappings;
    mappings.project_level = true;
    dialog->register_page(vc + QStringLiteral("|") + QObject::tr("Directory Mappings"), make_mappings_page(project_root),
                          mappings);
    auto git_binder = std::make_shared<c_settings_binder>();
    dialog->register_page(vc + QStringLiteral("|") + QStringLiteral("Git"), make_git_page(git_binder),
                          options_for(git_binder, true, { QStringLiteral("git"), QObject::tr("push"), QObject::tr("rebase") }));
}

} // namespace ts_ide::settings_pages
