/**
 * @file vcs/git_dialogs.cpp
 * @brief Implementation of the reference Git dialogs.
 */
#include "vcs/git_dialogs.h"
#include "core/theme.h"
#include "core/user_prefs.h"
#include "widgets/diff_viewer.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace ts_ide
{

namespace
{

constexpr int k_field_height = 30; ///< Height of a flat command row (combo box 28 plus the 1 px outline).

/**
 * @brief Runs git synchronously for the small queries that fill a dialog.
 * @param root Working directory.
 * @param args git arguments.
 * @param ok   Receives whether git exited with 0 (optional).
 * @return Standard output.
 */
QString git_query(const QString& root, const QStringList& args, bool* ok = nullptr)
{
    QProcess process;
    process.setWorkingDirectory(root);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(env);
    process.start(vcs::git_executable(), args);
    const bool finished = process.waitForFinished(10000);
    if (ok)
    {
        *ok = finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

/**
 * @brief Splits output into non-empty trimmed lines.
 * @param text Output.
 * @return Lines.
 */
QStringList output_lines(const QString& text)
{
    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (!line.trimmed().isEmpty())
        {
            lines << line.trimmed();
        }
    }
    return lines;
}

/**
 * @brief Returns the refs for the branch fields (local branches, then remote branches).
 * @param root    Repository root.
 * @param tags    True to append tags.
 * @param exclude Branch left out (the current one).
 * @return Ref names.
 */
QStringList branch_refs(const QString& root, bool tags, const QString& exclude = {})
{
    QStringList args { QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:short)"),
                       QStringLiteral("refs/heads"), QStringLiteral("refs/remotes") };
    if (tags)
    {
        args << QStringLiteral("refs/tags");
    }
    QStringList refs;
    for (const QString& ref : output_lines(git_query(root, args)))
    {
        if (ref != exclude && !ref.endsWith(QLatin1String("/HEAD")) && ref != QLatin1String("HEAD"))
        {
            refs << ref;
        }
    }
    return refs;
}

/**
 * @brief Command row frame: paints one outline around the joined segments and 1 px lines between them, like the
 *        reference CmdLabel and FlatComboBoxUI borders.
 */
class c_command_row : public QWidget
{
public:
    /**
     * @brief Creates the row.
     * @param parent Parent widget.
     */
    explicit c_command_row(QWidget* parent) : QWidget(parent)
    {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(1, 1, 1, 1);
        layout->setSpacing(1);
        setFixedHeight(k_field_height);
    }

protected:
    /** @brief Paints the outline and the segment separators. */
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const palette_t& pal = get_palette();
        painter.setPen(pal.field_border);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        const QLayout* row = layout();
        for (int i = 0; i + 1 < row->count(); ++i)
        {
            const QWidget* w = row->itemAt(i)->widget();
            if (w && w->isVisible())
            {
                painter.drawLine(w->geometry().right() + 1, 1, w->geometry().right() + 1, height() - 2);
            }
        }
    }
};

/**
 * @brief The reference CmdLabel: the git command in front of the fields.
 */
class c_cmd_label : public QLabel
{
public:
    /**
     * @brief Creates the label.
     * @param text   Command text.
     * @param parent Parent widget.
     */
    c_cmd_label(const QString& text, QWidget* parent) : QLabel(text, parent)
    {
        setContentsMargins(6, 0, 6, 0);
        setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    }
};

/**
 * @brief The reference OptionButton (TagButton): the flag with a remove button.
 */
class c_option_chip : public QWidget
{
public:
    /**
     * @brief Creates the chip.
     * @param flag     Flag text.
     * @param on_close Called when the remove button is clicked.
     * @param parent   Parent widget.
     */
    c_option_chip(const QString& flag, std::function<void()> on_close, QWidget* parent) : QWidget(parent)
    {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(8, 2, 4, 2);
        layout->setSpacing(4);
        auto* label = new QLabel(flag, this);
        on_theme_changed(label, [label]()
                         { label->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text.name())); });
        layout->addWidget(label);
        auto* close = new QToolButton(this);
        close->setText(QStringLiteral("×"));
        close->setAutoRaise(true);
        close->setToolTip(QObject::tr("Remove"));
        close->setFixedSize(16, 16);
        layout->addWidget(close);
        QObject::connect(close, &QToolButton::clicked, this, [on_close]() { on_close(); });
        setFixedHeight(24);
    }

protected:
    /** @brief Paints the rounded tag background. */
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const palette_t& pal = get_palette();
        painter.setPen(pal.button_border);
        painter.setBrush(pal.button_bg);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    }
};

/**
 * @brief Adds a "Git Root" / "Current Branch" pair of form rows (the reference common.git.root rows).
 * @param form   Form layout.
 * @param parent Parent widget.
 * @param root   Repository root.
 * @param branch Current branch.
 */
void add_root_rows(QFormLayout* form, QWidget* parent, const QString& root, const QString& branch)
{
    auto* root_field = new QComboBox(parent);
    root_field->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    root_field->setMinimumContentsLength(30);
    root_field->addItem(root);
    root_field->setEnabled(false);
    form->addRow(QObject::tr("Git &Root:"), root_field);
    form->addRow(QObject::tr("Current Branch:"), new QLabel(branch, parent));
}

/**
 * @brief Creates the standard DialogWrapper frame: insets 12/8, a center layout and OK + Cancel on the right.
 * @param dialog  Dialog.
 * @param ok_text OK text.
 * @param ok      Receives the OK button.
 * @return Center layout.
 */
QVBoxLayout* make_frame(QDialog* dialog, const QString& ok_text, QPushButton** ok)
{
    auto* root = new QVBoxLayout(dialog);
    root->setContentsMargins(12, 8, 12, 8);
    root->setSpacing(8);
    auto* center = new QVBoxLayout();
    center->setContentsMargins(0, 0, 0, 0);
    root->addLayout(center, 1);
    auto* south = new QHBoxLayout();
    south->addStretch(1);
    *ok = new QPushButton(ok_text, dialog);
    (*ok)->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Cancel"), dialog);
    south->addWidget(*ok);
    south->addWidget(cancel);
    root->addLayout(south);
    QObject::connect(*ok, &QPushButton::clicked, dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    return center;
}

} // namespace

c_git_options_dialog::c_git_options_dialog(const QString& title, const QString& ok_text, const QString& popup_title,
                                           std::vector<git_option_t> options, QWidget* parent)
    : QDialog(parent), m_options(std::move(options)), m_popup_title(popup_title)
{
    setWindowTitle(title);
    setMinimumSize(200, 60);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 8, 12, 8);
    root->setSpacing(8);
    m_center = new QVBoxLayout();
    m_center->setContentsMargins(0, 0, 0, 0);
    m_center->setSpacing(6);
    root->addLayout(m_center);
    m_chips = new QWidget(this);
    auto* chips = new QHBoxLayout(m_chips);
    chips->setContentsMargins(0, 0, 0, 0);
    chips->setSpacing(6);
    chips->addStretch(1);
    m_chips->hide();
    root->addStretch(1);
    auto* south = new QHBoxLayout();
    m_modify = new QPushButton(tr("&Modify options") + QStringLiteral(" ▾"), this);
    m_modify->setFlat(true);
    m_modify->setCursor(Qt::PointingHandCursor);
    m_modify->setAutoDefault(false);
    on_theme_changed(
        m_modify,
        [this]()
        {
            m_modify->setStyleSheet(
                QStringLiteral("QPushButton { border: none; color: %1; padding: 0; }").arg(get_palette().link.name()));
        });
    south->addWidget(m_modify);
    south->addStretch(1);
    m_ok = new QPushButton(ok_text, this);
    m_ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    south->addWidget(m_ok);
    south->addWidget(cancel);
    root->addLayout(south);
    connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_modify, &QPushButton::clicked, this, &c_git_options_dialog::show_options_popup);
}

QStringList c_git_options_dialog::selected_flags() const
{
    QStringList flags;
    for (const git_option_t& option : m_options)
    {
        if (m_selected.contains(option.id) && option.chip && !option.flag.isEmpty())
        {
            flags << option.flag;
        }
    }
    return flags;
}

bool c_git_options_dialog::is_option_enabled(const QString&) const
{
    return true;
}

void c_git_options_dialog::toggle_option(const QString& id)
{
    if (m_selected.contains(id))
    {
        m_selected.remove(id);
    }
    else
    {
        m_selected.insert(id);
    }
    rerender_chips();
    options_changed();
}

void c_git_options_dialog::rerender_chips()
{
    QLayout* layout = m_chips->layout();
    while (layout->count() > 1)
    {
        QLayoutItem* item = layout->takeAt(0);
        delete item->widget();
        delete item;
    }
    int index = 0;
    for (const git_option_t& option : m_options)
    {
        if (!m_selected.contains(option.id) || !option.chip)
        {
            continue;
        }
        const QString id = option.id;
        static_cast<QHBoxLayout*>(layout)->insertWidget(
            index++, new c_option_chip(option.flag, [this, id]() { toggle_option(id); }, m_chips));
    }
    m_chips->setVisible(index > 0);
    adjustSize();
}

void c_git_options_dialog::show_options_popup()
{
    QMenu menu(this);
    menu.addSection(m_popup_title);
    for (const git_option_t& option : m_options)
    {
        if (option.separator_above)
        {
            menu.addSeparator();
        }
        QAction* action = menu.addAction(option.description + QLatin1Char('\t') + option.flag);
        action->setCheckable(true);
        action->setChecked(m_selected.contains(option.id));
        action->setEnabled(m_selected.contains(option.id) || is_option_enabled(option.id));
        const QString id = option.id;
        connect(action, &QAction::triggered, this, [this, id]() { toggle_option(id); });
    }
    menu.exec(m_modify->mapToGlobal(QPoint(0, -menu.sizeHint().height())));
}

QHBoxLayout* c_git_options_dialog::add_command_row()
{
    auto* row = new c_command_row(this);
    m_center->addWidget(row);
    m_center->removeWidget(m_chips);
    m_center->insertWidget(m_center->indexOf(row) + 1, m_chips);
    return static_cast<QHBoxLayout*>(row->layout());
}

QWidget* c_git_options_dialog::make_cmd_label(const QString& text, int width)
{
    auto* label = new c_cmd_label(text, this);
    label->setMinimumWidth(width);
    return label;
}

QComboBox* c_git_options_dialog::make_flat_combo(const QString& placeholder, int min_width, bool editable)
{
    auto* combo = new QComboBox(this);
    combo->setEditable(editable);
    combo->setFrame(false);
    combo->setMinimumWidth(min_width);
    combo->setInsertPolicy(QComboBox::NoInsert);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    if (editable)
    {
        combo->lineEdit()->setPlaceholderText(placeholder);
        combo->lineEdit()->setFrame(false);
    }
    combo->setStyleSheet(QStringLiteral("QComboBox { border: none; background: transparent; }"));
    return combo;
}

c_git_pull_dialog::c_git_pull_dialog(const QString& root, const QString& branch, const QStringList& remotes,
                                     QWidget* parent)
    : c_git_options_dialog(
          branch.isEmpty() ? tr("Pull") : tr("Pull to %1").arg(branch), tr("Pull"), tr("Add Pull Options"),
          { { QStringLiteral("--rebase"), QStringLiteral("--rebase"),
              tr("Rebase the current branch on top of incoming changes") },
            { QStringLiteral("--ff-only"), QStringLiteral("--ff-only"), tr("Merge only if it can be fast-forwarded") },
            { QStringLiteral("--no-ff"), QStringLiteral("--no-ff"),
              tr("Create a merge commit even if it can be fast-forwarded") },
            { QStringLiteral("--squash"), QStringLiteral("--squash"),
              tr("Create a single commit for all pulled changes") },
            { QStringLiteral("--no-commit"), QStringLiteral("--no-commit"), tr("Merge, but do not commit the result") },
            { QStringLiteral("--no-verify"), QStringLiteral("--no-verify"),
              tr("Bypass the pre-merge and commit message hooks") } },
          parent),
      m_root(root), m_branch(branch)
{
    QHBoxLayout* row = add_command_row();
    row->addWidget(make_cmd_label(QStringLiteral("git pull"), 85));
    m_remote = make_flat_combo({}, 90, false);
    m_remote->addItems(remotes);
    const int origin = remotes.indexOf(QStringLiteral("origin"));
    m_remote->setCurrentIndex(origin >= 0 ? origin : 0);
    row->addWidget(m_remote);
    m_branches = make_flat_combo(tr("Specify branch"), 250);
    row->addWidget(m_branches, 1);
    connect(m_remote, &QComboBox::currentTextChanged, this, &c_git_pull_dialog::update_branches);
    connect(m_branches, &QComboBox::currentTextChanged, this,
            [this](const QString& text) { m_ok->setEnabled(!text.trimmed().isEmpty()); });
    update_branches();
    m_branches->setFocus();
}

void c_git_pull_dialog::update_branches()
{
    m_branches->clear();
    const QString prefix = m_remote->currentText() + QLatin1Char('/');
    QString upstream;
    const QString tracked = git_query(m_root, { QStringLiteral("rev-parse"), QStringLiteral("--abbrev-ref"),
                                                QStringLiteral("@{upstream}") })
                                .trimmed();
    for (const QString& ref : branch_refs(m_root, false))
    {
        if (ref.startsWith(prefix))
        {
            m_branches->addItem(ref);
            if (ref == tracked || (tracked.isEmpty() && ref == prefix + m_branch))
            {
                upstream = ref;
            }
        }
    }
    m_branches->setCurrentText(upstream);
    m_ok->setEnabled(!upstream.isEmpty());
}

bool c_git_pull_dialog::is_option_enabled(const QString& id) const
{
    static const QHash<QString, QStringList> incompatible = {
        { QStringLiteral("--rebase"),
          { QStringLiteral("--ff-only"), QStringLiteral("--no-ff"), QStringLiteral("--squash"),
            QStringLiteral("--no-commit") } },
        { QStringLiteral("--ff-only"),
          { QStringLiteral("--no-ff"), QStringLiteral("--squash"), QStringLiteral("--rebase") } },
        { QStringLiteral("--no-ff"),
          { QStringLiteral("--ff-only"), QStringLiteral("--squash"), QStringLiteral("--rebase") } },
        { QStringLiteral("--squash"),
          { QStringLiteral("--no-ff"), QStringLiteral("--ff-only"), QStringLiteral("--rebase") } },
        { QStringLiteral("--no-commit"), { QStringLiteral("--rebase") } },
    };
    for (const QString& selected : selected_options())
    {
        if (incompatible.value(selected).contains(id))
        {
            return false;
        }
    }
    return true;
}

QStringList c_git_pull_dialog::arguments() const
{
    QStringList args { QStringLiteral("pull") };
    args += selected_flags();
    if (!is_selected(QStringLiteral("--rebase")))
    {
        args << QStringLiteral("--no-rebase");
    }
    QString branch = m_branches->currentText().trimmed();
    const QString prefix = m_remote->currentText() + QLatin1Char('/');
    if (branch.startsWith(prefix))
    {
        branch = branch.mid(prefix.size());
    }
    args << m_remote->currentText() << branch;
    return args;
}

c_git_merge_dialog::c_git_merge_dialog(const QString& root, const QString& branch, QWidget* parent)
    : c_git_options_dialog(
          branch.isEmpty() ? tr("Merge Changes") : tr("Merge into %1").arg(branch), tr("Merge"),
          tr("Add Merge Options"),
          { { QStringLiteral("--no-ff"), QStringLiteral("--no-ff"),
              tr("Create a merge commit even if it can be fast-forwarded") },
            { QStringLiteral("--ff-only"), QStringLiteral("--ff-only"), tr("Merge only if it can be fast-forwarded") },
            { QStringLiteral("--squash"), QStringLiteral("--squash"),
              tr("Create a single commit for all merged changes") },
            { QStringLiteral("-m"), QStringLiteral("-m"), tr("Specify a message for the merge commit") },
            { QStringLiteral("--no-commit"), QStringLiteral("--no-commit"), tr("Do not commit the merge result") },
            { QStringLiteral("--no-verify"), QStringLiteral("--no-verify"),
              tr("Bypass the pre-merge and commit message hooks") },
            { QStringLiteral("--allow-unrelated-histories"), QStringLiteral("--allow-unrelated-histories"),
              tr("Allow merging histories that do not share a common ancestor.") } },
          parent)
{
    QHBoxLayout* row = add_command_row();
    row->addWidget(make_cmd_label(QStringLiteral("git merge"), 100));
    m_branch = make_flat_combo(tr("Specify branch"), 300);
    m_branch->addItems(branch_refs(root, false, branch));
    m_branch->setCurrentText({});
    row->addWidget(m_branch, 1);
    m_message_panel = new QWidget(this);
    auto* message_layout = new QVBoxLayout(m_message_panel);
    message_layout->setContentsMargins(0, 0, 0, 0);
    message_layout->addWidget(new QLabel(tr("Commit message:"), m_message_panel));
    m_message = new QPlainTextEdit(m_message_panel);
    m_message->setMinimumHeight(75);
    message_layout->addWidget(m_message, 1);
    m_message_panel->hide();
    m_center->addWidget(m_message_panel, 1);
    m_ok->setEnabled(false);
    connect(m_branch, &QComboBox::currentTextChanged, this,
            [this](const QString& text) { m_ok->setEnabled(!text.trimmed().isEmpty()); });
    m_branch->setFocus();
}

bool c_git_merge_dialog::is_option_enabled(const QString& id) const
{
    static const QHash<QString, QStringList> incompatible = {
        { QStringLiteral("--no-ff"), { QStringLiteral("--ff-only"), QStringLiteral("--squash") } },
        { QStringLiteral("--ff-only"),
          { QStringLiteral("--no-ff"), QStringLiteral("--squash"), QStringLiteral("-m") } },
        { QStringLiteral("--squash"),
          { QStringLiteral("--no-ff"), QStringLiteral("--ff-only"), QStringLiteral("-m") } },
        { QStringLiteral("-m"),
          { QStringLiteral("--ff-only"), QStringLiteral("--squash"), QStringLiteral("--no-commit") } },
        { QStringLiteral("--no-commit"), { QStringLiteral("-m") } },
    };
    for (const QString& selected : selected_options())
    {
        if (incompatible.value(selected).contains(id))
        {
            return false;
        }
    }
    return true;
}

void c_git_merge_dialog::options_changed()
{
    m_message_panel->setVisible(is_selected(QStringLiteral("-m")));
    adjustSize();
}

QStringList c_git_merge_dialog::arguments() const
{
    QStringList args { QStringLiteral("merge") };
    for (const QString& flag : selected_flags())
    {
        if (flag == QLatin1String("-m"))
        {
            args << flag << m_message->toPlainText().trimmed();
        }
        else
        {
            args << flag;
        }
    }
    if (!is_selected(QStringLiteral("-m")))
    {
        args << QStringLiteral("--no-edit");
    }
    args << m_branch->currentText().trimmed();
    return args;
}

c_git_rebase_dialog::c_git_rebase_dialog(const QString& root, const QString& branch, QWidget* parent)
    : c_git_options_dialog(
          tr("Rebase"), tr("Rebase"), tr("Add Rebase Options"),
          { { QStringLiteral("switch"), {}, tr("Select another branch to rebase"), false, false },
            { QStringLiteral("--onto"), QStringLiteral("--onto"), tr("Specify a new base for the rebased commits"),
              false, false },
            { QStringLiteral("--rebase-merges"), QStringLiteral("--rebase-merges"), tr("Recreate commits topology") },
            { QStringLiteral("--keep-empty"), QStringLiteral("--keep-empty"),
              tr("Do not remove empty commits during rebase") },
            { QStringLiteral("--root"), QStringLiteral("--root"), tr("Rebase all commits in the branch") },
            { QStringLiteral("--interactive"), QStringLiteral("--interactive"), tr("Edit commits before rebasing"),
              true },
            { QStringLiteral("--update-refs"), QStringLiteral("--update-refs"),
              tr("Auto-update branches pointing to rebased commits") },
            { QStringLiteral("--autosquash"), QStringLiteral("--autosquash"),
              tr("Auto-squash commits marked for fixup or squash") },
            { QStringLiteral("--no-autosquash"), QStringLiteral("--no-autosquash"),
              tr("Override the Git config setting to disable automatic squashing") } },
          parent)
{
    QHBoxLayout* row = add_command_row();
    row->addWidget(make_cmd_label(QStringLiteral("git rebase"), 85));
    m_onto_label = make_cmd_label(QStringLiteral("--onto"), 80);
    m_onto_label->hide();
    row->addWidget(m_onto_label);
    m_onto = make_flat_combo(tr("new base (branch or hash)"), 310);
    m_onto->hide();
    row->addWidget(m_onto);
    m_upstream = make_flat_combo(tr("branch or hash"), 370);
    row->addWidget(m_upstream, 1);
    m_branch = make_flat_combo(tr("source branch"), 220);
    m_branch->hide();
    row->addWidget(m_branch);
    m_top_row = row;
    m_bottom_row = add_command_row();
    m_bottom_row->parentWidget()->hide();
    const QStringList refs = branch_refs(root, true, branch);
    m_upstream->addItems(refs);
    m_onto->addItems(refs);
    m_branch->addItems(branch_refs(root, false));
    m_upstream->setCurrentText({});
    m_onto->setCurrentText({});
    m_branch->setCurrentText(branch);
    for (QComboBox* combo : { m_upstream, m_onto })
    {
        connect(combo, &QComboBox::currentTextChanged, this, &c_git_rebase_dialog::update_ok);
    }
    update_ok();
    m_upstream->setFocus();
}

bool c_git_rebase_dialog::is_option_enabled(const QString& id) const
{
    if (id == QLatin1String("--autosquash"))
    {
        return !is_selected(QStringLiteral("--no-autosquash"));
    }
    if (id == QLatin1String("--no-autosquash"))
    {
        return !is_selected(QStringLiteral("--autosquash"));
    }
    return true;
}

void c_git_rebase_dialog::options_changed()
{
    const bool onto = is_selected(QStringLiteral("--onto"));
    if (onto != m_onto->isVisible())
    {
        if (onto)
        {
            m_onto->setCurrentText(m_upstream->currentText());
            m_upstream->setCurrentText({});
        }
        else
        {
            m_upstream->setCurrentText(m_onto->currentText());
            m_onto->setCurrentText({});
        }
    }
    m_onto_label->setVisible(onto);
    m_onto->setVisible(onto);
    QHBoxLayout* target = onto ? m_bottom_row : m_top_row;
    target->addWidget(m_upstream, 1);
    target->addWidget(m_branch);
    m_bottom_row->parentWidget()->setVisible(onto);
    m_upstream->setMinimumWidth(onto ? 220 : 370);
    m_upstream->lineEdit()->setPlaceholderText(onto ? tr("old base (branch or hash)") : tr("branch or hash"));
    const bool root = is_selected(QStringLiteral("--root"));
    m_upstream->setEnabled(!root);
    m_branch->setVisible(is_selected(QStringLiteral("switch")));
    update_ok();
    adjustSize();
}

void c_git_rebase_dialog::update_ok()
{
    const bool upstream_ok = is_selected(QStringLiteral("--root")) || !m_upstream->currentText().trimmed().isEmpty();
    const bool onto_ok = !is_selected(QStringLiteral("--onto")) || !m_onto->currentText().trimmed().isEmpty();
    m_ok->setEnabled(upstream_ok && onto_ok);
}

QString c_git_rebase_dialog::upstream() const
{
    return m_upstream->currentText().trimmed();
}

QStringList c_git_rebase_dialog::arguments() const
{
    QStringList args { QStringLiteral("rebase") };
    for (const QString& flag : selected_flags())
    {
        if (flag != QLatin1String("--interactive"))
        {
            args << flag;
        }
    }
    if (is_selected(QStringLiteral("--onto")))
    {
        args << QStringLiteral("--onto") << m_onto->currentText().trimmed();
    }
    if (!is_selected(QStringLiteral("--root")))
    {
        args << upstream();
    }
    if (is_selected(QStringLiteral("switch")) && !m_branch->currentText().trimmed().isEmpty())
    {
        args << m_branch->currentText().trimmed();
    }
    return args;
}

c_git_tag_dialog::c_git_tag_dialog(const QString& root, const QString& branch, const QString& revision, QWidget* parent)
    : QDialog(parent), m_root(root)
{
    setWindowTitle(tr("Tag"));
    QVBoxLayout* center = make_frame(this, tr("Create Tag"), &m_ok);
    auto* form = new QFormLayout();
    add_root_rows(form, this, root, branch);
    m_name = new QLineEdit(this);
    form->addRow(tr("Tag &Name:"), m_name);
    m_force = new QCheckBox(tr("&Force"), this);
    form->addRow(QString(), m_force);
    auto* commit_row = new QHBoxLayout();
    m_commit = new QLineEdit(revision.isEmpty() ? QStringLiteral("HEAD") : revision, this);
    auto* validate = new QPushButton(tr("&Validate"), this);
    validate->setAutoDefault(false);
    commit_row->addWidget(m_commit, 1);
    commit_row->addWidget(validate);
    form->addRow(tr("&Commit:"), commit_row);
    m_message = new QPlainTextEdit(this);
    m_message->setMinimumHeight(100);
    form->addRow(tr("&Message:"), m_message);
    center->addLayout(form, 1);
    m_error = new QLabel(this);
    on_theme_changed(m_error, [this]()
                     { m_error->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().error.name())); });
    center->addWidget(m_error);
    m_existing = output_lines(git_query(root, { QStringLiteral("tag"), QStringLiteral("-l") }));
    connect(m_name, &QLineEdit::textChanged, this, &c_git_tag_dialog::validate);
    connect(m_force, &QCheckBox::toggled, this, &c_git_tag_dialog::validate);
    connect(m_commit, &QLineEdit::textChanged, this, &c_git_tag_dialog::validate);
    connect(validate, &QPushButton::clicked, this,
            [this]()
            {
                bool ok = false;
                const QString hash = git_query(m_root,
                                               { QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                                                 m_commit->text().trimmed() + QStringLiteral("^{commit}") },
                                               &ok)
                                         .trimmed();
                m_error->setText(ok ? QString() : tr("The commit or reference is invalid."));
                if (ok)
                {
                    m_commit->setToolTip(hash);
                }
            });
    resize(500, 360);
    c_git_tag_dialog::validate();
}

void c_git_tag_dialog::validate()
{
    const QString name = m_name->text().trimmed();
    QString error;
    if (name.isEmpty() || name.contains(QRegularExpression(QStringLiteral("\\s"))))
    {
        error = name.isEmpty() ? QString() : tr("Tag name must not contain whitespace.");
    }
    else if (m_existing.contains(name) && !m_force->isChecked())
    {
        error = tr("The tag with the same name exists.");
    }
    m_error->setText(error);
    m_ok->setEnabled(!name.isEmpty() && error.isEmpty() && !m_commit->text().trimmed().isEmpty());
}

QStringList c_git_tag_dialog::arguments() const
{
    QStringList args { QStringLiteral("tag") };
    if (m_force->isChecked())
    {
        args << QStringLiteral("-f");
    }
    if (!m_message->toPlainText().trimmed().isEmpty())
    {
        args << QStringLiteral("-a") << QStringLiteral("-m") << m_message->toPlainText();
    }
    args << m_name->text().trimmed() << m_commit->text().trimmed();
    return args;
}

c_git_reset_dialog::c_git_reset_dialog(const QString& root, const QString& branch, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Reset Head"));
    QPushButton* ok = nullptr;
    QVBoxLayout* center = make_frame(this, tr("Reset"), &ok);
    auto* form = new QFormLayout();
    add_root_rows(form, this, root, branch);
    m_type = new QComboBox(this);
    m_type->addItem(tr("Mixed"), QStringLiteral("--mixed"));
    m_type->addItem(tr("Soft"), QStringLiteral("--soft"));
    m_type->addItem(tr("Hard"), QStringLiteral("--hard"));
    m_type->setToolTip(tr("<html>The reset type (see also <code>git reset</code> man page):<ul><li><b>Mixed</b> "
                          "resets index but not working tree</li><li><b>Soft</b> leaves index and working tree, just "
                          "moves head pointer</li><li><b>Hard</b> resets index and working tree.<em>Changes in the "
                          "working tree will be lost</em></li></ul></html>"));
    form->addRow(tr("Reset &Type:"), m_type);
    auto* commit_row = new QHBoxLayout();
    m_commit = new QLineEdit(QStringLiteral("HEAD"), this);
    m_commit->setToolTip(tr("The commit that will become the current HEAD\n as result of reset operation."));
    auto* validate = new QPushButton(tr("&Validate"), this);
    validate->setAutoDefault(false);
    commit_row->addWidget(m_commit, 1);
    commit_row->addWidget(validate);
    form->addRow(tr("To &Commit:"), commit_row);
    center->addLayout(form);
    center->addStretch(1);
    connect(m_commit, &QLineEdit::textChanged, ok,
            [ok](const QString& text) { ok->setEnabled(!text.trimmed().isEmpty()); });
    connect(validate, &QPushButton::clicked, this,
            [this, root]()
            {
                bool valid = false;
                git_query(root,
                          { QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                            m_commit->text().trimmed() + QStringLiteral("^{commit}") },
                          &valid);
                if (!valid)
                {
                    QMessageBox::critical(this, tr("Reset Head"),
                                          tr("The specified commit expression did not pass validation."));
                }
            });
    resize(460, minimumSizeHint().height());
}

QStringList c_git_reset_dialog::arguments() const
{
    return { QStringLiteral("reset"), m_type->currentData().toString(), m_commit->text().trimmed() };
}

c_git_stash_dialog::c_git_stash_dialog(const QString& root, const QString& branch, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Stash"));
    QPushButton* ok = nullptr;
    QVBoxLayout* center = make_frame(this, tr("Create Stash"), &ok);
    auto* form = new QFormLayout();
    add_root_rows(form, this, root, branch);
    m_message = new QLineEdit(this);
    m_message->setToolTip(tr("Enter stash message here"));
    m_message->setMinimumWidth(400);
    form->addRow(tr("&Message:"), m_message);
    m_keep_index = new QCheckBox(tr("Keep &index"), this);
    m_keep_index->setToolTip(
        tr("If this checkbox is selected, all changes already added to the index are left intact"));
    form->addRow(QString(), m_keep_index);
    m_untracked = new QCheckBox(tr("Include &untracked"), this);
    m_untracked->setToolTip(tr("If this checkbox is selected, all untracked files are also stashed"));
    form->addRow(QString(), m_untracked);
    center->addLayout(form);
    m_message->setFocus();
}

QStringList c_git_stash_dialog::arguments() const
{
    QStringList args { QStringLiteral("stash"), QStringLiteral("push") };
    if (m_keep_index->isChecked())
    {
        args << QStringLiteral("--keep-index");
    }
    if (m_untracked->isChecked())
    {
        args << QStringLiteral("--include-untracked");
    }
    if (!m_message->text().trimmed().isEmpty())
    {
        args << QStringLiteral("-m") << m_message->text().trimmed();
    }
    return args;
}

c_git_unstash_dialog::c_git_unstash_dialog(const QString& root, const QString& branch, QWidget* parent)
    : QDialog(parent), m_root(root)
{
    setWindowTitle(tr("Unstash Changes"));
    QVBoxLayout* center = make_frame(this, tr("Apply Stash"), &m_ok);
    auto* grid = new QGridLayout();
    auto* root_label = new QLabel(tr("Git &Root:"), this);
    grid->addWidget(root_label, 0, 0);
    auto* root_field = new QComboBox(this);
    root_label->setBuddy(root_field);
    root_field->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    root_field->setMinimumContentsLength(30);
    root_field->addItem(root);
    root_field->setEnabled(false);
    grid->addWidget(root_field, 0, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Current Branch:"), this), 1, 0);
    grid->addWidget(new QLabel(branch, this), 1, 1, 1, 2);
    auto* stashes_label = new QLabel(tr("&Stashes:"), this);
    grid->addWidget(stashes_label, 2, 0, Qt::AlignTop);
    m_list = new QListWidget(this);
    stashes_label->setBuddy(m_list);
    m_list->setMinimumSize(400, 200);
    grid->addWidget(m_list, 2, 1);
    auto* side = new QVBoxLayout();
    m_view = new QPushButton(tr("&View"), this);
    m_view->setToolTip(tr("View selected stash"));
    m_drop = new QPushButton(tr("&Drop"), this);
    m_drop->setToolTip(tr("Delete selected stash"));
    m_clear = new QPushButton(tr("&Clear"), this);
    m_clear->setToolTip(tr("Delete all stashes in the repository"));
    for (QPushButton* b : { m_view, m_drop, m_clear })
    {
        b->setAutoDefault(false);
        side->addWidget(b);
    }
    side->addStretch(1);
    grid->addLayout(side, 2, 2);
    auto* checks = new QHBoxLayout();
    m_pop = new QCheckBox(tr("&Pop stash"), this);
    m_pop->setToolTip(tr("If selected the stash is dropped after it is applied"));
    m_reinstate = new QCheckBox(tr("Reinstate &index"), this);
    m_reinstate->setToolTip(tr("Attempt to reinstate index as well as working tree changes"));
    checks->addWidget(m_pop);
    checks->addWidget(m_reinstate);
    checks->addStretch(1);
    grid->addLayout(checks, 3, 1, 1, 2);
    auto* branch_label = new QLabel(tr("As new &branch:"), this);
    grid->addWidget(branch_label, 4, 0);
    m_branch = new QLineEdit(this);
    branch_label->setBuddy(m_branch);
    m_branch->setToolTip(tr("If non-empty name is entered, the stash is checked out as a new branch"));
    grid->addWidget(m_branch, 4, 1, 1, 2);
    center->addLayout(grid, 1);
    connect(m_list, &QListWidget::currentRowChanged, this, &c_git_unstash_dialog::update_state);
    connect(m_pop, &QCheckBox::toggled, this, &c_git_unstash_dialog::update_state);
    connect(m_branch, &QLineEdit::textChanged, this, &c_git_unstash_dialog::update_state);
    connect(m_view, &QPushButton::clicked, this,
            [this]()
            {
                const QString ref = m_list->currentItem()->data(Qt::UserRole).toString();
                show_unified_diff_dialog(
                    this, tr("Paths Affected by %1").arg(ref),
                    git_query(m_root, { QStringLiteral("stash"), QStringLiteral("show"), QStringLiteral("-p"), ref }));
            });
    connect(m_drop, &QPushButton::clicked, this,
            [this]()
            {
                const QString ref = m_list->currentItem()->data(Qt::UserRole).toString();
                const QString subject = m_list->currentItem()->data(Qt::UserRole + 1).toString();
                if (QMessageBox::question(this, tr("Remove Stash %1?").arg(ref),
                                          tr("<html>Do you want to remove %1?<br/>\"%2\"</html>").arg(ref, subject)) ==
                    QMessageBox::Yes)
                {
                    git_query(m_root, { QStringLiteral("stash"), QStringLiteral("drop"), ref });
                    reload();
                }
            });
    connect(m_clear, &QPushButton::clicked, this,
            [this]()
            {
                if (QMessageBox::warning(this, tr("Remove All Stashes?"),
                                         tr("Remove all stashes? This cannot be undone."),
                                         QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes)
                {
                    git_query(m_root, { QStringLiteral("stash"), QStringLiteral("clear") });
                    reload();
                }
            });
    reload();
}

void c_git_unstash_dialog::reload()
{
    m_list->clear();
    for (const QString& line : output_lines(git_query(
             m_root, { QStringLiteral("stash"), QStringLiteral("list"), QStringLiteral("--format=%gd%x1f%gs") })))
    {
        const QStringList parts = line.split(QChar(0x1f));
        auto* item = new QListWidgetItem(parts.value(0) + QStringLiteral(": ") + parts.value(1), m_list);
        item->setData(Qt::UserRole, parts.value(0));
        item->setData(Qt::UserRole + 1, parts.value(1));
    }
    if (m_list->count() > 0)
    {
        m_list->setCurrentRow(0);
    }
    update_state();
}

void c_git_unstash_dialog::update_state()
{
    const bool has = m_list->currentItem() != nullptr;
    const bool as_branch = !m_branch->text().trimmed().isEmpty();
    m_view->setEnabled(has);
    m_drop->setEnabled(has);
    m_clear->setEnabled(m_list->count() > 0);
    m_pop->setEnabled(!as_branch);
    m_reinstate->setEnabled(!as_branch);
    m_ok->setText(as_branch ? tr("Branch") : (m_pop->isChecked() ? tr("Pop Stash") : tr("Apply Stash")));
    m_ok->setEnabled(has);
}

QStringList c_git_unstash_dialog::arguments() const
{
    if (!m_list->currentItem())
    {
        return {};
    }
    const QString ref = m_list->currentItem()->data(Qt::UserRole).toString();
    if (!m_branch->text().trimmed().isEmpty())
    {
        return { QStringLiteral("stash"), QStringLiteral("branch"), m_branch->text().trimmed(), ref };
    }
    QStringList args { QStringLiteral("stash"), m_pop->isChecked() ? QStringLiteral("pop") : QStringLiteral("apply") };
    if (m_reinstate->isChecked())
    {
        args << QStringLiteral("--index");
    }
    args << ref;
    return args;
}

c_git_interactive_rebase_dialog::c_git_interactive_rebase_dialog(const QString& root,
                                                                 std::vector<git_rebase_row_t> rows, QWidget* parent)
    : QDialog(parent), m_root(root), m_rows(std::move(rows)), m_initial(m_rows)
{
    setWindowTitle(tr("Rebasing Commits"));
    QVBoxLayout* center = make_frame(this, tr("Start Rebasing"), &m_ok);
    auto* toolbar = new QHBoxLayout();
    toolbar->setSpacing(4);
    auto add_button = [&](const QString& text, const QString& tip, std::function<void()> slot, bool needs_selection)
    {
        auto* button = new QPushButton(text, this);
        button->setToolTip(tip);
        button->setAutoDefault(false);
        toolbar->addWidget(button);
        connect(button, &QPushButton::clicked, this, [slot]() { slot(); });
        if (needs_selection)
        {
            m_actions.push_back(button);
        }
        return button;
    };
    add_button(QStringLiteral("↑"), tr("Move Up"), [this]() { move_selected(-1); }, true);
    add_button(QStringLiteral("↓"), tr("Move Down"), [this]() { move_selected(1); }, true);
    add_button(tr("Pick"), tr("Pick"), [this]() { set_action(QStringLiteral("pick")); }, true);
    add_button(tr("Edit"), tr("Stop to Edit"), [this]() { set_action(QStringLiteral("edit")); }, true);
    auto* line = new QFrame(this);
    line->setFrameShape(QFrame::VLine);
    toolbar->addWidget(line);
    add_button(
        tr("Reword"), tr("Reword"),
        [this]()
        {
            const int index = selected_index();
            if (index < 0)
            {
                return;
            }
            git_rebase_row_t& row = m_rows[size_t(index)];
            const QString current = row.message.isEmpty()
                                        ? git_query(m_root, { QStringLiteral("log"), QStringLiteral("-1"),
                                                              QStringLiteral("--format=%B"), row.hash })
                                              .trimmed()
                                        : row.message;
            bool ok = false;
            const QString text =
                QInputDialog::getMultiLineText(this, tr("Git Commit Message"), QString(), current, &ok);
            if (ok && !text.trimmed().isEmpty())
            {
                row.message = text;
                row.action = QStringLiteral("reword");
                render();
            }
        },
        true);
    QPushButton* squash =
        add_button(tr("Squash"), tr("Squash"), [this]() { set_action(QStringLiteral("squash")); }, true);
    auto* squash_menu = new QMenu(squash);
    squash_menu->addAction(tr("Squash"), this, [this]() { set_action(QStringLiteral("squash")); });
    squash_menu->addAction(tr("Fixup"), this, [this]() { set_action(QStringLiteral("fixup")); });
    squash->setMenu(squash_menu);
    add_button(tr("Drop"), tr("Drop"), [this]() { set_action(QStringLiteral("drop")); }, true);
    toolbar->addStretch(1);
    m_reset = new QLabel(QStringLiteral("<a href=\"reset\">%1</a>").arg(tr("Reset")), this);
    m_reset->setContentsMargins(5, 0, 10, 0);
    m_reset->hide();
    toolbar->addWidget(m_reset);
    connect(m_reset, &QLabel::linkActivated, this,
            [this]()
            {
                m_rows = m_initial;
                render();
            });
    center->addLayout(toolbar);
    auto* split = new QHBoxLayout();
    m_table = new QTableWidget(this);
    m_table->setColumnCount(3);
    m_table->setHorizontalHeaderLabels({ tr("Action"), tr("Hash"), tr("Subject") });
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    split->addWidget(m_table, 1);
    m_details = new QTextBrowser(this);
    split->addWidget(m_details, 1);
    center->addLayout(split, 1);
    connect(m_table, &QTableWidget::itemSelectionChanged, this,
            [this]()
            {
                show_details();
                for (QPushButton* b : m_actions)
                {
                    b->setEnabled(selected_index() >= 0);
                }
            });
    resize(1000, 550);
    render();
    select_row(0);
}

int c_git_interactive_rebase_dialog::selected_index() const
{
    const QList<QTableWidgetSelectionRange> ranges = m_table->selectedRanges();
    return ranges.isEmpty() ? -1 : ranges.first().topRow();
}

void c_git_interactive_rebase_dialog::select_row(int row)
{
    if (row >= 0 && row < m_table->rowCount())
    {
        m_table->selectRow(row);
    }
}

void c_git_interactive_rebase_dialog::set_action(const QString& action)
{
    const int index = selected_index();
    if (index < 0)
    {
        return;
    }
    if ((action == QLatin1String("squash") || action == QLatin1String("fixup")) && index == 0)
    {
        return;
    }
    m_rows[size_t(index)].action = action;
    render();
    select_row(index);
}

void c_git_interactive_rebase_dialog::move_selected(int delta)
{
    const int index = selected_index();
    const int target = index + delta;
    if (index < 0 || target < 0 || target >= int(m_rows.size()))
    {
        return;
    }
    std::swap(m_rows[size_t(index)], m_rows[size_t(target)]);
    render();
    select_row(target);
}

void c_git_interactive_rebase_dialog::render()
{
    const int selected = selected_index();
    m_table->setRowCount(int(m_rows.size()));
    const palette_t& pal = get_palette();
    for (int i = 0; i < int(m_rows.size()); ++i)
    {
        const git_rebase_row_t& row = m_rows[size_t(i)];
        QString action = row.action;
        action[0] = action[0].toUpper();
        const QString subject = row.action == QLatin1String("reword") && !row.message.isEmpty()
                                    ? row.message.section(QLatin1Char('\n'), 0, 0)
                                    : row.subject;
        const QStringList cells { action, row.hash.left(8), subject };
        for (int c = 0; c < 3; ++c)
        {
            auto* item = new QTableWidgetItem(cells[c]);
            QFont font = item->font();
            font.setStrikeOut(row.action == QLatin1String("drop") && c == 2);
            item->setFont(font);
            if (row.action == QLatin1String("drop"))
            {
                item->setForeground(pal.text_disabled);
            }
            m_table->setItem(i, c, item);
        }
    }
    m_table->resizeColumnToContents(0);
    m_table->resizeColumnToContents(1);
    bool modified = false;
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
        modified = modified || m_rows[i].hash != m_initial[i].hash || m_rows[i].action != m_initial[i].action ||
                   m_rows[i].message != m_initial[i].message;
    }
    m_reset->setVisible(modified);
    select_row(selected);
}

void c_git_interactive_rebase_dialog::show_details()
{
    const int index = selected_index();
    if (index < 0)
    {
        m_details->clear();
        return;
    }
    const git_rebase_row_t& row = m_rows[size_t(index)];
    const QString text = git_query(m_root, { QStringLiteral("show"), QStringLiteral("--stat"),
                                             QStringLiteral("--format=%B%n%H%nby %an <%ae> on %ad"), row.hash });
    m_details->setPlainText(text);
}

void c_git_interactive_rebase_dialog::reject()
{
    if (m_reset->isVisible())
    {
        QMessageBox box(QMessageBox::Question, tr("Cancel Rebase"), tr("Discard changes and cancel rebase?"),
                        QMessageBox::NoButton, this);
        QPushButton* discard = box.addButton(tr("Discard"), QMessageBox::AcceptRole);
        box.addButton(tr("Continue Rebasing"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != discard)
        {
            return;
        }
    }
    QDialog::reject();
}

} // namespace ts_ide
