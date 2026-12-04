/**
 * @file editor/local_history.cpp
 * @brief Implementation of c_local_history.
 */
#include "editor/local_history.h"
#include "core/theme.h"
#include "widgets/diff_viewer.h"

#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QListWidget>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// The reference keeps local history for 5 working days; revisions older than this are pruned.
constexpr int c_keep_days = 5;

/**
 * @brief Root directory of the store.
 * @return Directory path.
 */
QString store_root()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/ts-ide/local_history");
}

/**
 * @brief Returns the label file of the store.
 * @return Path.
 */
QString labels_file()
{
    return store_root() + QStringLiteral("/labels.tsv");
}

/**
 * @brief Formats a revision time like the reference list ("Today 13:05", "Yesterday 09:12" or a date).
 * @param time Time.
 * @return Text.
 */
QString format_time(const QDateTime& time)
{
    const QDate today = QDate::currentDate();
    const QString clock = time.toString(QStringLiteral("HH:mm"));
    if (time.date() == today)
    {
        return QObject::tr("Today %1").arg(clock);
    }
    if (time.date() == today.addDays(-1))
    {
        return QObject::tr("Yesterday %1").arg(clock);
    }
    return time.toString(QStringLiteral("dd.MM.yy HH:mm"));
}

} // namespace

QString c_local_history::directory(const QString& path)
{
    const QByteArray hash =
        QCryptographicHash::hash(QFileInfo(path).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex();
    return store_root() + QLatin1Char('/') + QString::fromLatin1(hash.left(20));
}

bool c_local_history::record(const QString& path, const QString& text, const QString& action)
{
    if (path.isEmpty())
    {
        return false;
    }
    const QString dir_path = directory(path);
    QDir dir(dir_path);
    if (!dir.exists() && !QDir().mkpath(dir_path))
    {
        return false;
    }
    // Revision files are named "<msecs>_<action>.txt"; the newest name sorts last.
    QStringList names = dir.entryList({ QStringLiteral("*.txt") }, QDir::Files, QDir::Name);
    const qint64 cutoff = QDateTime::currentDateTime().addDays(-c_keep_days).toMSecsSinceEpoch();
    for (const QString& name : names)
    {
        if (name.section(QLatin1Char('_'), 0, 0).toLongLong() < cutoff)
        {
            dir.remove(name);
        }
    }
    names = dir.entryList({ QStringLiteral("*.txt") }, QDir::Files, QDir::Name);
    if (!names.isEmpty())
    {
        QFile last(dir.filePath(names.last()));
        if (last.open(QIODevice::ReadOnly) && QString::fromUtf8(last.readAll()) == text)
        {
            return false;
        }
    }
    QFile meta(dir.filePath(QStringLiteral("path")));
    if (!meta.exists() && meta.open(QIODevice::WriteOnly))
    {
        meta.write(QFileInfo(path).absoluteFilePath().toUtf8());
    }
    QSaveFile file(dir.filePath(
        QStringLiteral("%1_%2.txt").arg(QDateTime::currentMSecsSinceEpoch(), 13, 10, QLatin1Char('0')).arg(action)));
    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }
    file.write(text.toUtf8());
    return file.commit();
}

void c_local_history::put_label(const QString& root, const QString& label)
{
    QDir().mkpath(store_root());
    QFile file(labels_file());
    if (file.open(QIODevice::Append))
    {
        QString clean = label;
        clean.replace(QLatin1Char('\t'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' '));
        file.write(QStringLiteral("%1\t%2\t%3\n")
                       .arg(QDateTime::currentMSecsSinceEpoch())
                       .arg(QDir(root).absolutePath(), clean)
                       .toUtf8());
    }
}

QList<local_revision_t> c_local_history::revisions(const QString& path, const QString& root)
{
    QList<local_revision_t> list;
    const QDir dir(directory(path));
    for (const QString& name : dir.entryList({ QStringLiteral("*.txt") }, QDir::Files, QDir::Name))
    {
        local_revision_t revision;
        revision.time = QDateTime::fromMSecsSinceEpoch(name.section(QLatin1Char('_'), 0, 0).toLongLong());
        revision.label = name.section(QLatin1Char('_'), 1).chopped(4);
        revision.file = dir.filePath(name);
        list << revision;
    }
    QFile labels(labels_file());
    const QString project = root.isEmpty() ? QString() : QDir(root).absolutePath();
    if (!project.isEmpty() && labels.open(QIODevice::ReadOnly))
    {
        for (const QString& line : QString::fromUtf8(labels.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        {
            const QStringList parts = line.split(QLatin1Char('\t'));
            if (parts.size() >= 3 && parts.at(1) == project)
            {
                local_revision_t label;
                label.time = QDateTime::fromMSecsSinceEpoch(parts.at(0).toLongLong());
                label.label = parts.at(2);
                label.is_label = true;
                list << label;
            }
        }
    }
    std::sort(list.begin(), list.end(),
              [](const local_revision_t& a, const local_revision_t& b) { return a.time > b.time; });
    return list;
}

QString c_local_history::content(const local_revision_t& revision)
{
    QFile file(revision.file);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

void c_local_history::show_dialog(QWidget* parent, const QString& path, const QString& root, const QString& current,
                                  int first_line, int last_line, std::function<void(const QString&)> on_revert)
{
    auto* dialog = new QDialog(parent);
    dialog->setObjectName(QStringLiteral("local_history_dialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(first_line > 0
                               ? QObject::tr("Local History for Selection of %1").arg(QFileInfo(path).fileName())
                               : QObject::tr("Local History for %1").arg(QFileInfo(path).fileName()));
    dialog->resize(1300, 800);
    auto* layout = new QVBoxLayout(dialog);
    auto* splitter = new QSplitter(dialog);
    auto* list = new QListWidget(splitter);
    auto* viewer = new c_diff_viewer(splitter);
    splitter->addWidget(list);
    splitter->addWidget(viewer);
    splitter->setSizes({ 300, 1000 });
    layout->addWidget(splitter, 1);

    const auto slice = [first_line, last_line](const QString& text)
    {
        if (first_line <= 0)
        {
            return text;
        }
        return text.split(QLatin1Char('\n')).mid(first_line - 1, last_line - first_line + 1).join(QLatin1Char('\n'));
    };

    const QList<local_revision_t> entries = revisions(path, root);
    for (const local_revision_t& entry : entries)
    {
        auto* item = new QListWidgetItem(list);
        if (entry.is_label)
        {
            item->setText(QStringLiteral("%1   %2").arg(format_time(entry.time), entry.label));
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
            item->setSizeHint(QSize(0, QFontMetrics(font).height() + 6));
            item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
        }
        else
        {
            item->setText(QStringLiteral("%1   %2").arg(format_time(entry.time), entry.label));
        }
    }
    if (entries.isEmpty())
    {
        list->addItem(QObject::tr("No local history"));
    }

    auto* buttons = new QDialogButtonBox(dialog);
    QPushButton* revert = buttons->addButton(QObject::tr("Revert"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Close);
    revert->setEnabled(false);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);

    QObject::connect(list, &QListWidget::currentRowChanged, viewer,
                     [=](int row)
                     {
                         const bool valid = row >= 0 && row < entries.size() && !entries.at(row).is_label;
                         revert->setEnabled(valid);
                         if (!valid)
                         {
                             return;
                         }
                         viewer->set_texts(format_time(entries.at(row).time), slice(content(entries.at(row))),
                                           QObject::tr("Current"), slice(current));
                         viewer->go_to_difference(true);
                     });
    QObject::connect(revert, &QPushButton::clicked, dialog,
                     [=]()
                     {
                         const int row = list->currentRow();
                         if (row >= 0 && row < entries.size() && on_revert)
                         {
                             on_revert(content(entries.at(row)));
                         }
                         dialog->close();
                     });
    // Preselect the newest revision that differs from the current text, so the dialog opens on a change.
    int first = -1;
    for (int i = 0; i < entries.size(); ++i)
    {
        if (entries.at(i).is_label)
        {
            continue;
        }
        first = first < 0 ? i : first;
        if (content(entries.at(i)) != current)
        {
            first = i;
            break;
        }
    }
    list->setCurrentRow(first);
    on_theme_changed(
        dialog, [dialog]()
        { dialog->setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(get_palette().window_bg.name())); });
    dialog->show();
}

} // namespace ts_ide
