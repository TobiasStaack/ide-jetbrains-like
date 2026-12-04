/**
 * @file vcs/git_log_filters.cpp
 * @brief Implementation of the Log filter value choosers.
 */
#include "vcs/git_log_filters.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCompleter>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QGridLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QStringListModel>
#include <QTextBlock>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Text area of the multi-line popup: Ctrl+Enter confirms, Escape cancels.
 */
class c_values_edit : public QPlainTextEdit
{
public:
    using QPlainTextEdit::QPlainTextEdit;

    QDialog* dialog = nullptr; ///< Popup to close.

protected:
    /**
     * @brief Confirms on Ctrl+Enter.
     * @param event Key event.
     */
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            (event->modifiers() & Qt::ControlModifier))
        {
            dialog->accept();
            return;
        }
        QPlainTextEdit::keyPressEvent(event);
    }
};

/**
 * @brief Adds the sub-directories of a directory item (lazily on expansion).
 * @param item Directory item.
 * @param root Repository root.
 */
void add_folder_children(QTreeWidgetItem* item, const QString& root)
{
    if (item->data(0, Qt::UserRole + 1).toBool())
    {
        return;
    }
    item->setData(0, Qt::UserRole + 1, true);
    qDeleteAll(item->takeChildren());
    const QString relative = item->data(0, Qt::UserRole).toString();
    const QDir dir(relative.isEmpty() ? root : root + QLatin1Char('/') + relative);
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase))
    {
        if (name == QLatin1String(".git"))
        {
            continue;
        }
        auto* child = new QTreeWidgetItem(item);
        child->setText(0, name);
        child->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
        child->setData(0, Qt::UserRole, relative.isEmpty() ? name : relative + QLatin1Char('/') + name);
        child->setFlags(child->flags() | Qt::ItemIsUserCheckable);
        child->setCheckState(0, Qt::Unchecked);
        if (!QDir(dir.filePath(name)).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty())
        {
            new QTreeWidgetItem(child); // Placeholder that makes the item expandable.
        }
    }
}

} // namespace

bool edit_filter_values(QWidget* anchor, QStringList& values, const QStringList& completions)
{
    QDialog popup(anchor, Qt::Popup | Qt::FramelessWindowHint);
    auto* layout = new QVBoxLayout(&popup);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    auto* edit = new c_values_edit(&popup);
    edit->dialog = &popup;
    edit->setPlainText(values.join(QLatin1Char('\n')));
    edit->setFrameShape(QFrame::NoFrame);
    edit->setMinimumSize(300, 100);
    auto* completer = new QCompleter(completions, edit);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setWidget(edit);
    QObject::connect(edit, &QPlainTextEdit::textChanged, edit,
                     [edit, completer]()
                     {
                         const QString line = edit->textCursor().block().text();
                         const QString prefix = line.section(QLatin1Char('|'), -1).trimmed();
                         if (prefix.isEmpty())
                         {
                             completer->popup()->hide();
                             return;
                         }
                         completer->setCompletionPrefix(prefix);
                         QRect rect = edit->cursorRect();
                         rect.setWidth(240);
                         completer->complete(rect);
                     });
    QObject::connect(completer, qOverload<const QString&>(&QCompleter::activated), edit,
                     [edit](const QString& text)
                     {
                         QTextCursor cursor = edit->textCursor();
                         cursor.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
                         QString line = cursor.selectedText();
                         const int bar = line.lastIndexOf(QLatin1Char('|'));
                         line = (bar >= 0 ? line.left(bar + 1) : QString()) + text;
                         cursor.insertText(line);
                     });
    layout->addWidget(edit, 1);
    // The reference advertisement: "Select one or more values separated with new lines or |, use Ctrl+Enter to
    // finish".
    auto* ad = new QLabel(QObject::tr("Select one or more values separated with new lines or |, use Ctrl+Enter to "
                                      "finish"),
                          &popup);
    layout->addWidget(ad);
    // JBUI.CurrentTheme.Advertiser: Popup.Advertiser colours, a top line and the new UI insets (6, 20).
    const palette_t& pal = get_palette();
    popup.setStyleSheet(QStringLiteral("QDialog { background: %1; border: 1px solid %2; } QPlainTextEdit { background: "
                                       "%1; color: %3; } QLabel { color: %4; background: %5; padding: 6px 20px; "
                                       "border-top: 1px solid %6; }")
                            .arg(pal.menu_bg.name(), pal.menu_border.name(), pal.text.name(), pal.advertiser_fg.name(),
                                 pal.advertiser_bg.name(), pal.advertiser_border.name()));
    popup.move(anchor->mapToGlobal(QPoint(0, anchor->height() + 2)));
    edit->setFocus();
    // A click outside closes the popup and applies the values like the reference (setCancelOnClickOutside(false)
    // with the closing callback applying the text).
    popup.exec();
    QStringList result;
    static const QRegularExpression separators(QStringLiteral("[\\n|]"));
    for (const QString& value : edit->toPlainText().split(separators, Qt::SkipEmptyParts))
    {
        if (!value.trimmed().isEmpty() && !result.contains(value.trimmed()))
        {
            result.append(value.trimmed());
        }
    }
    if (result == values)
    {
        return false;
    }
    values = result;
    return true;
}

bool select_period(QWidget* parent, QDate& after, QDate& before)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Select Period"));
    auto* layout = new QGridLayout(&dialog);
    auto* after_check = new QCheckBox(QObject::tr("After:"), &dialog);
    auto* after_edit = new QDateEdit(after.isValid() ? after : QDate::currentDate().addDays(-7), &dialog);
    auto* before_check = new QCheckBox(QObject::tr("Before:"), &dialog);
    auto* before_edit = new QDateEdit(before.isValid() ? before : QDate::currentDate(), &dialog);
    for (QDateEdit* edit : { after_edit, before_edit })
    {
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(QStringLiteral("dd.MM.yy"));
    }
    after_check->setChecked(after.isValid());
    before_check->setChecked(before.isValid());
    after_edit->setEnabled(after.isValid());
    before_edit->setEnabled(before.isValid());
    QObject::connect(after_check, &QCheckBox::toggled, after_edit, &QWidget::setEnabled);
    QObject::connect(before_check, &QCheckBox::toggled, before_edit, &QWidget::setEnabled);
    layout->addWidget(after_check, 0, 0);
    layout->addWidget(after_edit, 0, 1);
    layout->addWidget(before_check, 1, 0);
    layout->addWidget(before_edit, 1, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons, 2, 0, 1, 2);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }
    after = after_check->isChecked() ? after_edit->date() : QDate();
    before = before_check->isChecked() ? before_edit->date() : QDate();
    return true;
}

bool select_folders(QWidget* parent, const QString& root, QStringList& paths)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Select Paths to Filter by"));
    dialog.resize(420, 480);
    auto* layout = new QVBoxLayout(&dialog);
    auto* tree = new QTreeWidget(&dialog);
    tree->setHeaderHidden(true);
    auto* top = new QTreeWidgetItem(tree);
    top->setText(0, QDir(root).dirName());
    top->setIcon(0, c_icon_painter::make_icon(e_icon::project_root));
    top->setData(0, Qt::UserRole, QString());
    top->setFlags(top->flags() | Qt::ItemIsUserCheckable);
    top->setCheckState(0, Qt::Unchecked);
    add_folder_children(top, root);
    top->setExpanded(true);
    QObject::connect(tree, &QTreeWidget::itemExpanded, tree,
                     [root](QTreeWidgetItem* item) { add_folder_children(item, root); });
    // Expand and check the current selection.
    for (const QString& path : paths)
    {
        QTreeWidgetItem* item = top;
        for (const QString& part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts))
        {
            add_folder_children(item, root);
            item->setExpanded(true);
            QTreeWidgetItem* next = nullptr;
            for (int i = 0; i < item->childCount() && !next; ++i)
            {
                if (item->child(i)->text(0) == part)
                {
                    next = item->child(i);
                }
            }
            if (!next)
            {
                break;
            }
            item = next;
        }
        item->setCheckState(0, Qt::Checked);
    }
    layout->addWidget(tree, 1);
    auto* selected = new QLabel(&dialog);
    const auto update_label = [tree, selected]()
    {
        int count = 0;
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
        {
            count += (*it)->checkState(0) == Qt::Checked ? 1 : 0;
        }
        selected->setText(QObject::tr("Selected: %1").arg(count));
    };
    update_label();
    QObject::connect(tree, &QTreeWidget::itemChanged, selected, update_label);
    layout->addWidget(selected);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }
    QStringList result;
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
    {
        if ((*it)->checkState(0) == Qt::Checked)
        {
            result.append((*it)->data(0, Qt::UserRole).toString());
        }
    }
    if (result.contains(QString()))
    {
        result.clear(); // The root selects everything.
    }
    paths = result;
    return true;
}

} // namespace ts_ide
