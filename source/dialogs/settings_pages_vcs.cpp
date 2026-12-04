/**
 * @file dialogs/settings_pages_vcs.cpp
 * @brief Settings › Version Control and all its child pages (as in the reference 2026.3).
 */
#include "core/icon_painter.h"
#include "core/theme.h"
#include "core/user_prefs.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_ui.h"
#include "settings_pages_builder.h"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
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
#include <tuple>

namespace ts_ide::settings_pages
{

namespace
{

/** @brief Vertical page with reference margins. */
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
    auto* page = new QWidget();
    QVBoxLayout* v = page_layout(page);

    // Path to Git executable.
    QLineEdit* path = nullptr;
    QWidget* browse = settings_ui::browse_field(&path, QObject::tr("Git Executable"), false, page);
    b->text(path, QStringLiteral("vcs/git_path"));
    const QString detected = vcs::detected_git();
    path->setPlaceholderText(detected.isEmpty()
                                 ? QObject::tr("git")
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
                         const QString git =
                             path->text().trimmed().isEmpty() ? QStringLiteral("git") : path->text().trimmed();
                         const QString out = git_version(git);
                         version->setText(out.isEmpty() ? QObject::tr("✗ Errors while executing git --version")
                                                        : QObject::tr("✓ %1").arg(out));
                         version->show();
                     });
    v->addWidget(indented(b->check(new QCheckBox(QObject::tr("Set this path only for the current project"), page),
                                   QStringLiteral("vcs/git_path_project"), false)));
    v->addWidget(
        b->check(new QCheckBox(QObject::tr("Automatically exclude ignored directories from the analysis"), page),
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
    v->addWidget(b->check(
        new QCheckBox(QObject::tr("Warn when committing files with names that might cause issues on other systems"),
                      page),
        QStringLiteral("vcs/warn_names"), true));
    v->addWidget(b->check(
        new QCheckBox(
            QObject::tr("Add the 'cherry-picked from <hash>' suffix when picking commits pushed to protected branches"),
            page),
        QStringLiteral("vcs/cherry_suffix"), true));
    auto* gpg = new QPushButton(QObject::tr("Configure GPG Key..."), page);
    gpg->setEnabled(false);
    auto* gpg_note = new QLabel(QObject::tr("Commits signing with GPG key is not configured"));
    on_theme_changed(gpg_note,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         gpg_note->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    v->addWidget(line(page, QString(), { gpg, gpg_note }));

    // Push.
    v->addWidget(settings_ui::titled_separator(QObject::tr("Push"), page));
    v->addWidget(b->check(new QCheckBox(QObject::tr("Auto-update if push of the current branch was rejected"), page),
                          QStringLiteral("vcs/auto_update_rejected"), false));
    auto* show_push = b->check(new QCheckBox(QObject::tr("Show Push dialog for Commit and Push"), page),
                               QStringLiteral("vcs/show_push_dialog"), true);
    v->addWidget(show_push);
    auto* only_protected =
        b->check(new QCheckBox(QObject::tr("Show Push dialog only when committing to protected branches"), page),
                 QStringLiteral("vcs/push_dialog_protected_only"), false);
    v->addWidget(indented(only_protected));
    QObject::connect(show_push, &QCheckBox::toggled, only_protected, &QWidget::setEnabled);
    only_protected->setEnabled(show_push->isChecked());
    QLineEdit* protected_branches = nullptr;
    QWidget* protected_field =
        settings_ui::expandable_field(&protected_branches, QObject::tr("Protected Branches"), page);
    b->text(protected_branches, QStringLiteral("vcs/protected_branches"), QStringLiteral("master;main"));
    auto* prow = new QWidget(page);
    auto* ph = new QHBoxLayout(prow);
    ph->setContentsMargins(0, 0, 0, 0);
    ph->addWidget(new QLabel(QObject::tr("Protected branches:"), prow));
    ph->addWidget(protected_field, 1);
    v->addWidget(prow);
    QCheckBox* github_rules = nullptr;
    QWidget* gh = settings_ui::checkbox_with_comment(
        QObject::tr("Load branch protection rules from GitHub"),
        QObject::tr("GitHub rules are added to the local rules and synced on every fetch"), &github_rules, page);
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
    filter->addItem(QObject::tr("All")); // TODO: other items were not captured.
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
    tags->addItem(QObject::tr("Auto  Follow git config")); // TODO: other items were not captured.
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
    v->addSpacing(12);
    v->addWidget(b->check(new QCheckBox(QObject::tr("Activate virtualenv for hooks"), page),
                          QStringLiteral("vcs/virtualenv_hooks"), true));
    v->addStretch(1);
    return page;
}

QWidget* make_commit_page(const binder_ptr& b)
{
    c_page_builder p(b);
    QVBoxLayout* v = p.layout();
    p.check(QObject::tr("Clear initial commit message"), QStringLiteral("commit/clear_message"), false);
    v->addSpacing(8);

    // Commit message inspections: bordered list with check boxes on the right + severity.
    p.text(QObject::tr("Commit message inspections:"));
    auto* inspections = new QWidget(p.page());
    auto* ih = new QHBoxLayout(inspections);
    ih->setContentsMargins(0, 0, 0, 0);
    auto* list = new QListWidget(inspections);
    list->setFixedSize(740, 118);
    list->setLayoutDirection(Qt::LeftToRight);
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
    ih->addWidget(list);
    auto* severity = new QComboBox(inspections);
    // TODO: only the captured value "Warning" is known; the other severities were not captured.
    severity->addItem(QObject::tr("Warning"));
    b->combo(severity, QStringLiteral("commit/insp_severity"), QObject::tr("Warning"));
    auto* severity_label = new QLabel(QObject::tr("Severity:"), inspections);
    auto* sv = new QVBoxLayout();
    auto* sh = new QHBoxLayout();
    sh->addWidget(severity_label);
    sh->addWidget(severity);
    sv->addLayout(sh);
    sv->addStretch(1);
    ih->addLayout(sv);
    ih->addStretch(1);
    v->addWidget(inspections);
    auto sync_severity = [list, severity, severity_label]()
    {
        bool any = false;
        for (int i = 0; i < list->count(); ++i)
        {
            any |= list->item(i)->checkState() == Qt::Checked;
        }
        severity->setEnabled(any);
        severity_label->setEnabled(any);
    };
    QObject::connect(list, &QListWidget::itemChanged, p.page(), sync_severity);
    sync_severity();

    p.section(QObject::tr("Commit Checks"));
    p.check(QObject::tr("Reformat code"), QStringLiteral("commit/reformat"), false, 1);
    p.check(QObject::tr("Rearrange code"), QStringLiteral("commit/rearrange"), false, 1);
    p.check(QObject::tr("Optimize imports"), QStringLiteral("commit/optimize_imports"), false, 1);
    p.check(QObject::tr("Cleanup"), QStringLiteral("commit/cleanup"), false, 1, {},
            { p.link(QObject::tr("Choose profile")) });
    p.check(QObject::tr("Apply Ruff fixes"), QStringLiteral("commit/ruff"), false, 1);
    p.check(QObject::tr("Update copyright"), QStringLiteral("commit/copyright"), false, 1);
    p.check(QObject::tr("Run rustfmt"), QStringLiteral("commit/rustfmt"), false, 1);

    p.section(QObject::tr("Advanced Commit Checks"));
    p.check(QObject::tr("Analyze code"), QStringLiteral("commit/analyze"), false, 1, {},
            { p.link(QObject::tr("Choose profile")) });
    p.check(QObject::tr("Check TODO"), QStringLiteral("commit/check_todo"), true, 1, {},
            { p.link(QObject::tr("Configure")) });
    p.check(QObject::tr("Run Configuration"), QStringLiteral("commit/run_configuration"), false, 1, {},
            { p.link(QObject::tr("Choose configuration")) });
    auto* sep = new QFrame(p.page());
    sep->setFrameShape(QFrame::HLine);
    on_theme_changed(sep,
                     [=]() { sep->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().separator.name())); });
    auto* sep_row = new QWidget(p.page());
    auto* sep_h = new QHBoxLayout(sep_row);
    sep_h->setContentsMargins(c_page_builder::k_step, 4, 0, 4);
    sep_h->addWidget(sep);
    v->addWidget(sep_row);
    p.check(QObject::tr("Run advanced checks after a commit is done"), QStringLiteral("commit/checks_after_commit"),
            true, 1, QObject::tr("Failed checks will not prevent a commit"));
    return p.finish();
}

QWidget* make_confirmation_page(const binder_ptr& b)
{
    c_page_builder p(b);
    // TODO: the combo items besides the captured value "Ask" were not captured.
    p.section(QObject::tr("Confirmation"));
    QComboBox* created = new QComboBox(p.page());
    created->addItem(QObject::tr("Ask"));
    b->combo(created, QStringLiteral("vcs/confirm_add"), QObject::tr("Ask"));
    auto* outside = b->check(new QCheckBox(QObject::tr("Apply to files created outside TS IDE"), p.page()),
                             QStringLiteral("vcs/confirm_add_outside"), false);
    outside->setEnabled(false);
    p.line(QObject::tr("When files are created:"), { created, outside }, 1);
    p.combo(QObject::tr("When files are deleted:"), { QObject::tr("Ask") }, QStringLiteral("vcs/confirm_delete"), 1);
    auto* update =
        b->check(new QCheckBox(QObject::tr("Update"), p.page()), QStringLiteral("vcs/show_update_options"), true);
    p.line(QObject::tr("Show options before:"), { update }, 1);
    p.check(QObject::tr("Ask to unlock files set to read-only if you attempt to edit them"),
            QStringLiteral("vcs/ask_unlock_readonly"), true, 1, QObject::tr("Applicable to Perforce"));
    p.check(QObject::tr("Ask for confirmation to drop commits"), QStringLiteral("vcs/confirm_drop_commits"), true, 1,
            QObject::tr("Applicable to Git"));

    p.section(QObject::tr("Changes"));
    p.check_number(QObject::tr("Check for conflicts with the server every"), QStringLiteral("vcs/check_conflicts"),
                   false, QStringLiteral("vcs/check_conflicts_minutes"), 60, QObject::tr("minutes"), 1);
    p.check_number(QObject::tr("Highlight files changed in the last"), QStringLiteral("vcs/highlight_recent"), false,
                   QStringLiteral("vcs/highlight_recent_days"), 31, QObject::tr("days"), 1,
                   QObject::tr("Modified files will be highlighted in the external stack trace and while debugging."));
    p.check(QObject::tr("Highlight directories that contain modified files in the Project tree"),
            QStringLiteral("vcs/highlight_dirs"), false, 1);

    p.layout()->addSpacing(10);
    p.combo(QObject::tr("When patch is created:"), { QObject::tr("Ask") }, QStringLiteral("vcs/patch_created"));
    p.check(
        QObject::tr("Restore workspace when switching branches"), QStringLiteral("vcs/restore_workspace"), true, 0,
        QObject::tr("A workspace is a set of opened files, the current run configuration and breakpoints associated "
                    "with a branch."));
    p.check_number(QObject::tr("Limit history to"), QStringLiteral("vcs/limit_history"), true,
                   QStringLiteral("vcs/limit_history_rows"), 1000, QObject::tr("rows"));

    p.section(QObject::tr("Gutter"));
    QCheckBox* gutter =
        p.check(QObject::tr("Highlight modified lines in the gutter"), QStringLiteral("vcs/gutter"), true, 1);
    QCheckBox* stripe = p.check(QObject::tr("Highlight modified lines in error stripe on the scrollbar"),
                                QStringLiteral("vcs/gutter_stripe"), true, 2);
    QCheckBox* ws = p.check(QObject::tr("Highlight lines with whitespace-only modifications with a different color"),
                            QStringLiteral("vcs/gutter_whitespace"), true, 2);
    const auto sync = [gutter, stripe, ws]()
    {
        stripe->setEnabled(gutter->isChecked());
        ws->setEnabled(gutter->isChecked());
    };
    sync();
    QObject::connect(gutter, &QCheckBox::toggled, p.page(), sync);
    return p.finish();
}

QWidget* make_changelists_page(const binder_ptr& b)
{
    c_page_builder p(b);
    p.check(QObject::tr("Create changelists automatically"), QStringLiteral("vcs/changelists_auto"), false);
    p.check(QObject::tr("Allow putting changes within one file into different changelists"),
            QStringLiteral("vcs/changelists_partial"), true);
    p.section(QObject::tr("Inactive Changelist"));
    QCheckBox* highlight = p.check(QObject::tr("Highlight files from inactive changelists"),
                                   QStringLiteral("vcs/inactive_highlight"), false, 1);
    QCheckBox* dialog = p.check(QObject::tr("Show dialog on attempt to edit file from inactive changelist"),
                                QStringLiteral("vcs/inactive_dialog"), false, 1);
    // TODO: other items of this combo were not captured.
    p.combo(QObject::tr("When an empty changelist becomes inactive:"), { QObject::tr("Show options") },
            QStringLiteral("vcs/empty_changelist_inactive"), 1);
    QWidget* conflicts = p.section(QObject::tr("Conflicts"));
    QCheckBox* conflict_box = p.check(QObject::tr("Highlight files with changelist conflicts"),
                                      QStringLiteral("vcs/changelist_conflicts"), true, 1);
    QLabel* ignored = p.text(QObject::tr("Files with ignored conflicts:"), 1);
    QTreeWidget* list = p.table({}, QObject::tr("No ignored files"), {}, 1);
    auto* clear = new QPushButton(QObject::tr("Clear"), p.page());
    clear->setEnabled(false);
    p.line(QString(), { clear }, 1, false)->layout()->setAlignment(Qt::AlignRight);
    const auto sync = [highlight, dialog, conflicts, conflict_box, ignored, list]()
    {
        dialog->setEnabled(highlight->isChecked());
        for (QWidget* w : { conflicts, static_cast<QWidget*>(conflict_box), static_cast<QWidget*>(ignored),
                            static_cast<QWidget*>(list) })
        {
            w->setEnabled(highlight->isChecked());
        }
    };
    sync();
    QObject::connect(highlight, &QCheckBox::toggled, p.page(), sync);
    return p.page();
}

QWidget* make_mappings_page(const binder_ptr& b, const QString& project_root)
{
    c_page_builder p(b);
    QTreeWidget* tree = p.table({ QObject::tr("Directory"), QObject::tr("VCS") }, {},
                                { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✎") });
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setStretchLastSection(false);
    if (!project_root.isEmpty() && QDir(project_root).exists(QStringLiteral(".git")))
    {
        new QTreeWidgetItem(tree, { QDir::toNativeSeparators(project_root), QStringLiteral("Git") });
    }
    p.comment(
        QObject::tr("<Project> - Content roots of all modules, all immediate descendants of project base directory, "
                    "and .idea directory contents"));
    p.check(QObject::tr("Enable automatic mapping detection"), QStringLiteral("vcs/auto_mapping"), true);
    return p.page();
}

QWidget* make_file_status_colors_page(const binder_ptr& b)
{
    c_page_builder p(b);
    // Names and colours as shown in the reference dark theme; "*" marks a customised colour.
    const struct
    {
        const char* name;
        const char* color;
        bool customized;
    } statuses[] = {
        { "Added", "#62b543", true },
        { "Added in not active changelist", "#62b543", true },
        { "Changelist conflict", "#d5756c", true },
        { "Deleted", "#6f737a", true },
        { "Deleted from file system", "#6f737a", true },
        { "Have changed descendants", "#548af7", true },
        { "Have immediate changed children", "#548af7", true },
        { "Hijacked", "", false },
        { "Ignored", "#d5a56c", true },
        { "Merged", "#c77dbb", true },
        { "Merged with conflicts", "#e55757", true },
        { "Merged with property conflicts", "#e55757", true },
        { "Merged with text and property conflicts", "#e55757", true },
        { "Modified", "#548af7", true },
        { "Modified in not active changelist", "#548af7", true },
        { "Obsolete", "", false },
        { "Suppressed", "", false },
        { "Switched", "", false },
        { "Unknown", "#e55757", true },
        { "Up to date", "", false },
    };
    auto* list = new QListWidget(p.page());
    list->setFixedWidth(252);
    for (const auto& s : statuses)
    {
        auto* item = new QListWidgetItem(
            QString(s.customized ? QStringLiteral("* ") : QStringLiteral("   ")) + QObject::tr(s.name), list);
        if (*s.color)
        {
            item->setForeground(QColor(QString::fromLatin1(s.color)));
        }
    }
    auto* row = new QWidget(p.page());
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(list);
    h->addStretch(1);
    p.layout()->addWidget(row, 1);
    p.comment(QObject::tr("* Customized"));
    return p.page();
}

QWidget* make_issue_navigation_page(const binder_ptr& b)
{
    c_page_builder p(b);
    p.text(QObject::tr(
        "TS IDE will search for the specified patterns in check-in comments and link them to issues in your "
        "issue tracker"));
    p.table({ QObject::tr("Issue"), QObject::tr("Link") }, QObject::tr("No patterns configured"),
            { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✎") });
    return p.page();
}

QWidget* make_log_page(const binder_ptr& b)
{
    c_page_builder p(b);
    const auto columns = [&p](const QString& prefix)
    {
        p.section(QObject::tr("Visible Columns"))->setContentsMargins(c_page_builder::k_step, 0, 0, 0);
        p.check(QObject::tr("Author"), prefix + QStringLiteral("author"), true, 2);
        p.check(QObject::tr("Hash"), prefix + QStringLiteral("hash"), false, 2);
        p.check(QObject::tr("Date"), prefix + QStringLiteral("date"), true, 2);
        p.check(QObject::tr("GPG Signature"), prefix + QStringLiteral("gpg"), false, 2);
        p.check(QObject::tr("GitHub Commit Checks"), prefix + QStringLiteral("checks"), true, 2);
    };
    const auto preview = [&p, &b](const QString& key, bool fallback, int location)
    {
        QCheckBox* box = p.check(QObject::tr("Show the diff preview panel"), key, fallback, 1);
        std::vector<QRadioButton*> radios =
            p.radios(QObject::tr("Location:"), { QObject::tr("Bottom"), QObject::tr("Right") },
                     key + QStringLiteral("_location"), location, 2);
        QWidget* row = radios.front()->parentWidget();
        const auto sync = [box, row]() { row->setEnabled(box->isChecked()); };
        sync();
        QObject::connect(box, &QCheckBox::toggled, row, sync);
        Q_UNUSED(b);
    };
    p.section(QObject::tr("View Options"));
    p.check(QObject::tr("Show only the first reference for a commit in the table"), QStringLiteral("log/first_ref"),
            true, 1);
    p.check(QObject::tr("Show tag names in the table"), QStringLiteral("log/tag_names"), false, 1);
    p.check(QObject::tr("Show the time when the change was committed rather than authored"),
            QStringLiteral("log/commit_time"), false, 1);
    p.check(QObject::tr("Show references on the left of commit message"), QStringLiteral("log/refs_left"), false, 1);
    p.check(QObject::tr("Display changes to each merged commit separately"), QStringLiteral("log/merge_separately"),
            false, 1);
    p.check_number(QObject::tr("Show the issue preview on hover over an issue id in"),
                   QStringLiteral("log/issue_preview"), true, QStringLiteral("log/issue_preview_ms"), 500,
                   QObject::tr("ms"), 1);
    preview(QStringLiteral("log/diff_preview"), false, 0);
    columns(QStringLiteral("log/column_"));
    p.section(QObject::tr("Indexing"));
    p.check(QObject::tr("Enable indexing for project"), QStringLiteral("log/indexing"), true, 1,
            QObject::tr("To improve working with history of changes across IDE"));
    p.section(QObject::tr("File History"));
    p.check(QObject::tr("Display details panel"), QStringLiteral("log/history_details"), false, 1);
    p.check(QObject::tr("Show file names"), QStringLiteral("log/history_file_names"), false, 1);
    preview(QStringLiteral("log/history_diff_preview"), true, 1);
    columns(QStringLiteral("log/history_column_"));
    return p.finish();
}

QWidget* make_shelf_page(const binder_ptr& b, const QString& project_root)
{
    c_page_builder p(b);
    p.check(QObject::tr("Remove successfully applied files from the shelf"), QStringLiteral("shelf/remove_applied"),
            false);
    p.check(QObject::tr("Shelve base revisions of files under distributed version control systems"),
            QStringLiteral("shelf/base_revisions"), true, 0,
            QObject::tr("The base content of files larger than 500K will not be stored"));
    p.button(QObject::tr("Change Shelves Location..."), 0,
             QObject::tr("Current location is %1")
                 .arg(QDir::toNativeSeparators(QDir(project_root).filePath(QStringLiteral(".tside/shelf")))));
    return p.finish();
}

QWidget* make_accounts_page(const binder_ptr& b, const std::function<void(c_page_builder&)>& options)
{
    c_page_builder p(b);
    QTreeWidget* accounts = p.table({}, QObject::tr("No accounts added"),
                                    { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✓") });
    auto* add = new QLabel(accounts->viewport());
    on_theme_changed(add,
                     [=]()
                     {
                         add->setText(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>"
                                                     " <span style=\"color:%3;\">(Alt+Insert)</span>")
                                          .arg(get_palette().link.name(), QObject::tr("Add account..."),
                                               get_palette().text_muted.name()));
                     });
    add->setAlignment(Qt::AlignCenter);
    add->adjustSize();
    auto* relay_parent = accounts->viewport();
    const auto place = [add, relay_parent]()
    { add->move((relay_parent->width() - add->width()) / 2, relay_parent->height() / 2 + 12); };
    place();
    struct c_relay : QObject
    {
        std::function<void()> fn;
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::Resize)
            {
                fn();
            }
            return false;
        }
    };
    auto* relay = new c_relay();
    relay->setParent(relay_parent);
    relay->fn = place;
    relay_parent->installEventFilter(relay);
    options(p);
    return p.page();
}

QWidget* make_perforce_page(const binder_ptr& b)
{
    c_page_builder p(b);
    p.check(QObject::tr("Perforce is online"), QStringLiteral("p4/online"), true);
    p.check(QObject::tr("Switch to offline mode automatically if Perforce is unavailable"),
            QStringLiteral("p4/auto_offline"), false);
    p.section(QObject::tr("Config Settings"));
    // TODO: charset items besides the captured value "none" were not captured.
    p.combo(QObject::tr("Charset:"), { QObject::tr("none") }, QStringLiteral("p4/charset"), 1);
    std::vector<QRadioButton*> conn = { new QRadioButton(QObject::tr("Use environment values"), p.page()),
                                        new QRadioButton(QObject::tr("Use connection parameters:"), p.page()) };
    b->radios(conn, QStringLiteral("p4/connection"), 0);
    p.line(QString(), { conn[0] }, 1);
    p.comment(QObject::tr("P4PORT,P4CLIENT,P4USER,P4PASSWD,P4CONFIG,P4IGNORE environment value(s) are not set"), 2);
    p.line(QString(), { conn[1] }, 1);
    QLineEdit* port = p.field(QObject::tr("Server (Port):"), QStringLiteral("p4/port"), {}, 2);
    port->setPlaceholderText(QStringLiteral("<perforce_server>:1666"));
    QLineEdit* user = p.field(QObject::tr("User:"), QStringLiteral("p4/user"), {}, 2);
    QLineEdit* client = p.field(QObject::tr("Workspace (Client):"), QStringLiteral("p4/client"), {}, 2);
    const auto sync_conn = [conn, port, user, client]()
    {
        for (QLineEdit* e : { port, user, client })
        {
            e->parentWidget()->setEnabled(conn[1]->isChecked());
        }
    };
    sync_conn();
    QObject::connect(conn[1], &QRadioButton::toggled, p.page(), sync_conn);
    p.section(QObject::tr("Ignore Settings"));
    std::vector<QRadioButton*> ignore = { new QRadioButton(QObject::tr("Use P4IGNORE environment variable"), p.page()),
                                          new QRadioButton(QObject::tr("Use ignore settings:"), p.page()) };
    b->radios(ignore, QStringLiteral("p4/ignore_mode"), 0);
    p.line(QString(), { ignore[0] }, 1);
    p.comment(QObject::tr("P4IGNORE environment variable is not set"), 2);
    p.line(QString(), { ignore[1] }, 1);
    QLineEdit* ignore_edit = nullptr;
    QWidget* ignore_field =
        settings_ui::browse_field(&ignore_edit, QObject::tr("Path to ignore file"), false, p.page());
    b->text(ignore_edit, QStringLiteral("p4/ignore_file"));
    ignore_edit->setPlaceholderText(QStringLiteral(".p4ignore"));
    QWidget* ignore_row = p.line(QObject::tr("Path to ignore file:"), { ignore_field }, 2, false);
    const auto sync_ignore = [ignore, ignore_row]() { ignore_row->setEnabled(ignore[1]->isChecked()); };
    sync_ignore();
    QObject::connect(ignore[1], &QRadioButton::toggled, p.page(), sync_ignore);
    p.layout()->addSpacing(10);
    QCheckBox* dump = p.check(QObject::tr("Dump Perforce Commands"), QStringLiteral("p4/dump"), false);
    QLabel* log = p.comment(QObject::tr("Log File:  '%1'")
                                .arg(QDir::toNativeSeparators(QDir::home().filePath(QStringLiteral("p4output.log")))),
                            1);
    log->setEnabled(dump->isChecked());
    QObject::connect(dump, &QCheckBox::toggled, log, &QWidget::setEnabled);
    auto* test = new QPushButton(QObject::tr("Test Connection"), p.page());
    QCheckBox* login = b->check(new QCheckBox(QObject::tr("Use login authentication"), p.page()),
                                QStringLiteral("p4/login_auth"), true);
    QWidget* login_row = p.line(QString(), { login }, 0);
    static_cast<QHBoxLayout*>(login_row->layout())->addWidget(test);
    for (const auto& [label, key, fallback] :
         { std::tuple { QObject::tr("Path to P4 executable:"), QStringLiteral("p4/p4"), QStringLiteral("p4") },
           std::tuple { QObject::tr("Path to P4VC executable:"), QStringLiteral("p4/p4vc"), QStringLiteral("p4vc") } })
    {
        QLineEdit* edit = nullptr;
        QWidget* field = settings_ui::browse_field(&edit, label, false, p.page());
        b->text(edit, key, fallback);
        p.line(label, { field }, 0, false);
    }
    p.check(QObject::tr("Show branching history (for \"File History\" action, \"Compare With...\" list)"),
            QStringLiteral("p4/branch_history"), true);
    p.check(QObject::tr("Show integrated changelists in committed changes"), QStringLiteral("p4/integrated"), true);
    p.number(QObject::tr("Server timeout"), QStringLiteral("p4/timeout"), 20, QObject::tr("seconds"));
    p.check(QObject::tr("Enable Perforce Jobs support"), QStringLiteral("p4/jobs"), false);
    p.check(QObject::tr("Find ignored files using P4 executable"), QStringLiteral("p4/ignored_via_p4"), true);
    p.check(QObject::tr("Always sync local changelists with Perforce"), QStringLiteral("p4/sync_changelists"), true);
    return p.finish();
}

} // namespace

void register_vcs_pages(c_settings_dialog* dialog, const QString& project_root)
{
    const QString vc = QObject::tr("Version Control");
    const QString sep = QStringLiteral("|");
    settings_page_options_t group;
    group.project_level = true;
    group.description = QObject::tr("Configure the settings related to version control used in your project");
    dialog->register_page(vc, nullptr, group);

    const auto add = [&](const QString& title, const std::function<QWidget*(const binder_ptr&)>& make,
                         bool project_level, QStringList keywords = {})
    {
        auto binder = std::make_shared<c_settings_binder>();
        dialog->register_page(vc + sep + title, make(binder), options_for(binder, project_level, std::move(keywords)));
    };
    add(QObject::tr("Changelists"), [](const binder_ptr& b) { return make_changelists_page(b); }, true);
    add(QObject::tr("Commit"), [](const binder_ptr& b) { return make_commit_page(b); }, true,
        { QObject::tr("todo"), QObject::tr("reformat") });
    add(QObject::tr("Confirmation"), [](const binder_ptr& b) { return make_confirmation_page(b); }, true);
    add(
        QObject::tr("Directory Mappings"),
        [project_root](const binder_ptr& b) { return make_mappings_page(b, project_root); }, true);
    add(QObject::tr("File Status Colors"), [](const binder_ptr& b) { return make_file_status_colors_page(b); }, false);
    add(QObject::tr("Issue Navigation"), [](const binder_ptr& b) { return make_issue_navigation_page(b); }, true);
    add(QObject::tr("Log"), [](const binder_ptr& b) { return make_log_page(b); }, true);
    add(QObject::tr("Shelf"), [project_root](const binder_ptr& b) { return make_shelf_page(b, project_root); }, true);
    add(QStringLiteral("Git"), [](const binder_ptr& b) { return make_git_page(b); }, true,
        { QStringLiteral("git"), QObject::tr("push"), QObject::tr("rebase") });
    add(
        QStringLiteral("GitHub"),
        [](const binder_ptr& b)
        {
            return make_accounts_page(b,
                                      [](c_page_builder& p)
                                      {
                                          p.check(QObject::tr("Clone git repositories using ssh"),
                                                  QStringLiteral("github/clone_ssh"), false);
                                          p.check(QObject::tr("Automatically mark opened files as viewed"),
                                                  QStringLiteral("github/mark_viewed"), false);
                                          p.check(QObject::tr("Enable unread markers on Pull Requests in the list"),
                                                  QStringLiteral("github/unread_markers"), true);
                                          p.number(QObject::tr("Connection timeout:"), QStringLiteral("github/timeout"),
                                                   5, QObject::tr("seconds"))
                                              ->setFixedWidth(42);
                                      });
        },
        true);
    add(
        QStringLiteral("GitLab"),
        [](const binder_ptr& b)
        {
            return make_accounts_page(
                b,
                [](c_page_builder& p)
                {
                    p.check(QObject::tr("Automatically mark opened files as viewed"),
                            QStringLiteral("gitlab/mark_viewed"), false);
                    p.check(QObject::tr("Clone using SSH"), QStringLiteral("gitlab/clone_ssh"), false);
                    // TODO: content of the collapsed section was not captured.
                    p.section(QStringLiteral("›  ") + QObject::tr("Custom Server OAuth Applications"));
                });
        },
        true);
    add(QStringLiteral("Perforce"), [](const binder_ptr& b) { return make_perforce_page(b); }, true);
}

} // namespace ts_ide::settings_pages
