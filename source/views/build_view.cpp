/**
 * @file views/build_view.cpp
 * @brief Implementation of c_build_view.
 */
#include "views/build_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "run/run_service.h"
#include "views/console_view.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPainter>
#include <QRegularExpression>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_file_role = Qt::UserRole;        ///< Absolute file of a message or file node.
constexpr int k_line_role = Qt::UserRole + 1;    ///< 1-based line of a message node.
constexpr int k_column_role = Qt::UserRole + 2;  ///< 1-based column of a message node.
constexpr int k_detail_role = Qt::UserRole + 3;  ///< Console text shown when the node is selected.
constexpr int k_hint_role = Qt::UserRole + 4;    ///< Grey text after the node name.
constexpr int k_right_role = Qt::UserRole + 5;   ///< Grey right-aligned text (duration).
constexpr int k_message_role = Qt::UserRole + 6; ///< True for error / warning nodes.
constexpr int k_warning_role = Qt::UserRole + 7; ///< True for warning nodes.
constexpr int k_step_role = Qt::UserRole + 8;    ///< True for successful target and step nodes.

/**
 * @brief Formats a duration like the reference StringUtil.formatDuration ("2 sec, 236 ms").
 * @param ms Duration in milliseconds.
 * @return Text.
 */
QString format_duration(qint64 ms)
{
    if (ms < 1000)
    {
        return QStringLiteral("%1 ms").arg(ms);
    }
    const qint64 minutes = ms / 60000;
    const qint64 seconds = (ms / 1000) % 60;
    const qint64 rest = ms % 1000;
    QStringList parts;
    if (minutes > 0)
    {
        parts << QStringLiteral("%1 min").arg(minutes);
    }
    if (seconds > 0)
    {
        parts << QStringLiteral("%1 sec").arg(seconds);
    }
    if (rest > 0 && minutes == 0)
    {
        parts << QStringLiteral("%1 ms").arg(rest);
    }
    return parts.join(QStringLiteral(", "));
}

/**
 * @brief Paints "<name><grey hint>" plus a grey right-aligned duration, like the reference build tree renderer.
 */
class c_build_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the item.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Model index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        opt.text.clear();
        const QIcon icon = opt.icon;
        opt.icon = QIcon();
        const QWidget* widget = opt.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
        painter->save();
        const palette_t& pal = get_palette();
        QRect rect = opt.rect.adjusted(2, 0, -8, 0);
        if (!icon.isNull())
        {
            icon.paint(painter, QRect(rect.left(), rect.top() + (rect.height() - 16) / 2, 16, 16));
            rect.setLeft(rect.left() + 22);
        }
        const QString right = index.data(k_right_role).toString();
        if (!right.isEmpty())
        {
            const int width = opt.fontMetrics.horizontalAdvance(right);
            painter->setPen(
                row_text_color(pal.text_muted, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
            painter->drawText(rect, Qt::AlignVCenter | Qt::AlignRight, right);
            rect.setRight(rect.right() - width - 12);
        }
        const QString name = index.data(Qt::DisplayRole).toString();
        painter->setPen(
            row_text_color(pal.text, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
        const QString shown = opt.fontMetrics.elidedText(name, Qt::ElideRight, rect.width());
        painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft, shown);
        rect.setLeft(rect.left() + opt.fontMetrics.horizontalAdvance(shown) + 6);
        const QString hint = index.data(k_hint_role).toString();
        if (!hint.isEmpty() && rect.width() > 0)
        {
            painter->setPen(
                row_text_color(pal.text_muted, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
            painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                              opt.fontMetrics.elidedText(hint, Qt::ElideRight, rect.width()));
        }
        painter->restore();
    }
};

} // namespace

bool parse_build_diagnostic(const QString& line, build_message_t& message)
{
    // gcc / clang: "file:line:col: error: text" (column optional), MSVC: "file(line[,col]): error C1234: text".
    static const QRegularExpression gcc(
        QStringLiteral(R"(^(.+?):(\d+):(?:(\d+):)?\s*(fatal error|error|warning)\s*:\s*(.*)$)"));
    static const QRegularExpression msvc(
        QStringLiteral(R"(^\s*(.+?)\((\d+)(?:,(\d+))?\)\s*:\s*(fatal error|error|warning)\s+([A-Z]+\d+)\s*:\s*(.*)$)"));
    // Linker and driver messages without a source location.
    static const QRegularExpression tool(QStringLiteral(
        R"(^(?:\S*(?:ld|ld\.lld|ld\.gold|collect2|clang|gcc|g\+\+|c\+\+|cc|LINK)(?:\.exe)?):\s*(fatal error|error|warning)\s*:?\s*(.*)$)"));
    static const QRegularExpression undefined(
        QStringLiteral(R"(^(.+?):(?:\(.*\)|\d+):\s*(undefined reference to .*)$)"));
    if (const QRegularExpressionMatch m = msvc.match(line); m.hasMatch())
    {
        message.file = m.captured(1).trimmed();
        message.line = m.captured(2).toInt();
        message.column = m.captured(3).toInt();
        message.error = m.captured(4) != QLatin1String("warning");
        message.text = m.captured(5) + QStringLiteral(": ") + m.captured(6);
        message.detail = line;
        return true;
    }
    if (const QRegularExpressionMatch m = gcc.match(line); m.hasMatch())
    {
        message.file = m.captured(1);
        message.line = m.captured(2).toInt();
        message.column = m.captured(3).toInt();
        message.error = m.captured(4) != QLatin1String("warning");
        message.text = m.captured(5);
        message.detail = line;
        return true;
    }
    if (const QRegularExpressionMatch m = undefined.match(line); m.hasMatch())
    {
        message = build_message_t();
        message.text = m.captured(2);
        message.detail = line;
        return true;
    }
    if (const QRegularExpressionMatch m = tool.match(line); m.hasMatch())
    {
        message = build_message_t();
        message.error = m.captured(1) != QLatin1String("warning");
        message.text = m.captured(2);
        message.detail = line;
        return true;
    }
    return false;
}

c_build_view::c_build_view(bool sync, QWidget* parent) : QWidget(parent), m_sync(sync)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_stack = new QStackedWidget(this);
    layout->addWidget(m_stack);

    // The reference empty state of the Build tool window content.
    m_empty = new QLabel(sync ? tr("Nothing to show") : tr("Nothing to show"), m_stack);
    m_empty->setAlignment(Qt::AlignCenter);
    m_stack->addWidget(m_empty);

    m_splitter = new QSplitter(Qt::Horizontal, m_stack);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(1);
    m_tree = new QTreeWidget(m_splitter);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setUniformRowHeights(true);
    m_tree->setItemDelegate(new c_build_delegate(m_tree));
    m_console = new c_console_view(m_splitter);
    m_console->setFrameShape(QFrame::NoFrame);
    m_splitter->addWidget(m_tree);
    m_splitter->addWidget(m_console);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 2);
    m_splitter->setSizes({ 340, 680 });
    m_stack->addWidget(m_splitter);

    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { show_node(item); });
    connect(m_tree, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                const QString file = item->data(0, k_file_role).toString();
                if (!file.isEmpty())
                {
                    emit location_activated(file, std::max(1, item->data(0, k_line_role).toInt()),
                                            std::max(1, item->data(0, k_column_role).toInt()));
                }
            });
    connect(m_console, &c_console_view::location_activated, this, &c_build_view::location_activated);
    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                         m_splitter->setStyleSheet(
                             QStringLiteral("QSplitter::handle { background: %1; }").arg(pal.separator.name()));
                         m_console->setFont(editor_font());
                         update_root();
                     });
}

void c_build_view::set_base_directory(const QString& directory)
{
    m_base = directory;
    m_console->set_base_directory(directory);
}

void c_build_view::attach(c_run_session* session)
{
    if (m_session)
    {
        disconnect(m_session, nullptr, this, nullptr);
    }
    m_session = session;
    start(session->title());
    connect(session, &c_run_session::output, this, &c_build_view::append_output);
    connect(session, &c_run_session::finished, this,
            [this](int code, qint64 elapsed)
            {
                m_elapsed = elapsed;
                finish(code == 0);
            });
    connect(session, &c_run_session::started, this,
            [this, session]()
            {
                // A rerun of the same session starts over.
                if (!m_running)
                {
                    start(session->title());
                }
            });
}

void c_build_view::start(const QString& title)
{
    clear();
    m_title = title;
    m_started = QDateTime::currentDateTime();
    m_running = true;
    m_success = false;
    m_root = new QTreeWidgetItem(m_tree);
    update_root();
    m_tree->setCurrentItem(m_root);
    m_stack->setCurrentWidget(m_splitter);
    emit running_changed();
}

void c_build_view::append_output(const QString& text, bool error)
{
    if (!m_root)
    {
        start(m_sync ? tr("Sync") : tr("Build"));
    }
    m_output += text;
    if (m_tree->currentItem() == m_root)
    {
        m_console->append_text(text, error ? get_palette().error : QColor());
    }
    m_partial += text;
    qsizetype newline = 0;
    while ((newline = m_partial.indexOf(QLatin1Char('\n'))) >= 0)
    {
        QString line = m_partial.left(newline);
        if (line.endsWith(QLatin1Char('\r')))
        {
            line.chop(1);
        }
        m_partial.remove(0, newline + 1);
        handle_line(line);
    }
}

void c_build_view::finish(bool success)
{
    if (!m_partial.isEmpty())
    {
        handle_line(m_partial);
        m_partial.clear();
    }
    if (m_elapsed == 0)
    {
        m_elapsed = m_started.msecsTo(QDateTime::currentDateTime());
    }
    m_running = false;
    m_success = success && m_errors == 0;
    const QString tail = m_sync ? QString() : (m_success ? tr("\nBuild finished\n") : tr("\nBuild failed\n"));
    if (!tail.isEmpty())
    {
        m_output += tail;
        if (m_tree->currentItem() == m_root)
        {
            m_console->append_text(tail);
        }
    }
    update_root();
    // The reference selects the first error after a failed build.
    if (!m_success)
    {
        m_tree->expandAll();
    }
    emit running_changed();
}

void c_build_view::clear()
{
    m_tree->clear();
    m_console->clear();
    m_root = nullptr;
    m_last_message = nullptr;
    m_files.clear();
    m_targets.clear();
    m_output.clear();
    m_partial.clear();
    m_build_dir.clear();
    m_errors = 0;
    m_warnings = 0;
    m_elapsed = 0;
    m_running = false;
    m_stack->setCurrentWidget(m_empty);
}

void c_build_view::expand_all()
{
    m_tree->expandAll();
}

void c_build_view::collapse_all()
{
    m_tree->collapseAll();
    if (m_root)
    {
        m_root->setExpanded(true);
    }
}

void c_build_view::select_adjacent(int step)
{
    std::vector<QTreeWidgetItem*> messages;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->data(0, k_message_role).toBool() && !(*it)->isHidden())
        {
            messages.push_back(*it);
        }
    }
    if (messages.empty())
    {
        return;
    }
    const auto current = std::find(messages.begin(), messages.end(), m_tree->currentItem());
    int index = current == messages.end() ? (step > 0 ? 0 : static_cast<int>(messages.size()) - 1)
                                          : static_cast<int>(current - messages.begin()) + step;
    index = (index + static_cast<int>(messages.size())) % static_cast<int>(messages.size());
    m_tree->setCurrentItem(messages[static_cast<size_t>(index)]);
    emit m_tree->itemActivated(messages[static_cast<size_t>(index)], 0);
}

void c_build_view::set_show_warnings(bool show)
{
    m_show_warnings = show;
    apply_filters();
}

void c_build_view::set_show_successful(bool show)
{
    m_show_successful = show;
    apply_filters();
}

void c_build_view::apply_filters()
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->data(0, k_warning_role).toBool())
        {
            (*it)->setHidden(!m_show_warnings);
        }
        else if ((*it)->data(0, k_step_role).toBool())
        {
            (*it)->setHidden(!m_show_successful);
        }
    }
    // File nodes that only hold warnings disappear with them.
    for (QTreeWidgetItem* file : std::as_const(m_files))
    {
        bool visible = false;
        for (int i = 0; i < file->childCount(); ++i)
        {
            visible = visible || !file->child(i)->isHidden();
        }
        file->setHidden(!visible);
    }
}

QString c_build_view::summary() const
{
    return m_root ? m_root->text(0) : QString();
}

QIcon c_build_view::status_icon() const
{
    return m_root ? m_root->icon(0) : QIcon();
}

void c_build_view::handle_line(const QString& line)
{
    // The build directory resolves relative paths of make / ninja output.
    static const QRegularExpression build_dir(QStringLiteral(R"((?:--build|-B)\s+(\S+))"));
    static const QRegularExpression make_dir(QStringLiteral(R"(make(?:\[\d+\])?: Entering directory '(.+)')"));
    if (const QRegularExpressionMatch m = build_dir.match(line); m.hasMatch() && m_build_dir.isEmpty())
    {
        m_build_dir = QDir(m_base).absoluteFilePath(m.captured(1));
    }
    else if (const QRegularExpressionMatch d = make_dir.match(line); d.hasMatch())
    {
        m_build_dir = d.captured(1);
    }

    build_message_t message;
    if (parse_build_diagnostic(line, message))
    {
        add_message(message);
        return;
    }
    // Notes, source excerpts and caret lines belong to the previous diagnostic.
    static const QRegularExpression note(QStringLiteral(R"(^(.+?):(\d+):(?:(\d+):)?\s*note:)"));
    if (m_last_message &&
        (note.match(line).hasMatch() || line.startsWith(QLatin1Char(' ')) || line.startsWith(QLatin1Char('\t'))))
    {
        m_last_message->setData(0, k_detail_role,
                                m_last_message->data(0, k_detail_role).toString() + QLatin1Char('\n') + line);
        return;
    }
    m_last_message = nullptr;

    // Compile and link steps of make and ninja, grouped by target ("CMakeFiles/<target>.dir/...").
    static const QRegularExpression step(
        QStringLiteral(R"(^\[\s*(\d+)(?:%|/\d+)\]\s+((?:Building|Linking|Generating|Automatic|Running)\b.*)$)"));
    static const QRegularExpression target_dir(QStringLiteral(R"(CMakeFiles/([^/\s]+)\.dir/)"));
    static const QRegularExpression linking(
        QStringLiteral(R"(^Linking \S+ (?:executable|(?:static |shared )?library) (\S+))"));
    static const QRegularExpression built(QStringLiteral(R"(^\[\s*\d+%\]\s+Built target (\S+))"));
    if (const QRegularExpressionMatch m = step.match(line); m.hasMatch())
    {
        const QString text = m.captured(2);
        QString target;
        if (const QRegularExpressionMatch t = target_dir.match(text); t.hasMatch())
        {
            target = t.captured(1);
        }
        else if (const QRegularExpressionMatch l = linking.match(text); l.hasMatch())
        {
            target = QFileInfo(l.captured(1)).completeBaseName();
            if (target.startsWith(QLatin1String("lib")) && text.contains(QLatin1String("library")))
            {
                target = target.mid(3);
            }
        }
        QTreeWidgetItem* parent = target.isEmpty() ? m_root : target_node(target);
        auto* item = new QTreeWidgetItem(parent);
        QString shown = text;
        // "Building CXX object CMakeFiles/app.dir/src/main.cpp.o" reads as "Building CXX object src/main.cpp.o".
        shown.replace(target_dir, QString());
        item->setText(0, shown);
        item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("success")));
        item->setData(0, k_detail_role, line);
        item->setData(0, k_step_role, true);
        item->setHidden(!m_show_successful);
        return;
    }
    if (const QRegularExpressionMatch m = built.match(line); m.hasMatch())
    {
        QTreeWidgetItem* target = target_node(m.captured(1));
        target->setData(0, k_hint_role, tr("built"));
    }
}

void c_build_view::add_message(const build_message_t& message)
{
    if (!m_root)
    {
        return;
    }
    QTreeWidgetItem* parent = m_root;
    const QString path = message.file.isEmpty() ? QString() : resolve(message.file);
    if (!path.isEmpty())
    {
        parent = m_files.value(path);
        if (!parent)
        {
            parent = new QTreeWidgetItem(m_root);
            parent->setText(0, QFileInfo(path).fileName());
            parent->setIcon(0, c_icon_painter::file_icon(QFileInfo(path).fileName()));
            const QString dir = QDir(m_base).relativeFilePath(QFileInfo(path).absolutePath());
            parent->setData(0, k_hint_role, dir.startsWith(QLatin1String("..")) ? QFileInfo(path).absolutePath() : dir);
            parent->setData(0, k_file_role, path);
            parent->setExpanded(true);
            m_files.insert(path, parent);
        }
    }
    auto* item = new QTreeWidgetItem(parent);
    item->setText(0, message.text);
    item->setIcon(0, c_icon_painter::svg_icon(message.error ? QStringLiteral("error") : QStringLiteral("warning")));
    item->setData(0, k_hint_role, message.line > 0 ? QStringLiteral(":%1").arg(message.line) : QString());
    item->setData(0, k_file_role, path);
    item->setData(0, k_line_role, message.line);
    item->setData(0, k_column_role, message.column);
    item->setData(0, k_detail_role, message.detail);
    item->setData(0, k_message_role, true);
    item->setData(0, k_warning_role, !message.error);
    item->setToolTip(0, message.detail);
    item->setHidden(!message.error && !m_show_warnings);
    m_last_message = item;
    (message.error ? m_errors : m_warnings)++;
    if (parent != m_root)
    {
        const int count = parent->childCount();
        parent->setData(0, k_right_role, count == 1 ? tr("1 problem") : tr("%1 problems").arg(count));
    }
    update_root();
}

QTreeWidgetItem* c_build_view::target_node(const QString& name)
{
    QTreeWidgetItem* node = m_targets.value(name);
    if (!node)
    {
        node = new QTreeWidgetItem(m_root);
        node->setText(0, name);
        node->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("build")));
        node->setData(0, k_hint_role, tr("target"));
        node->setData(0, k_step_role, true);
        node->setHidden(!m_show_successful);
        m_targets.insert(name, node);
        m_root->setExpanded(true);
    }
    return node;
}

void c_build_view::update_root()
{
    if (!m_root)
    {
        return;
    }
    const QString time = QLocale().toString(m_started, QLocale::ShortFormat);
    QString text;
    QString icon;
    if (m_running)
    {
        text = tr("%1: running…").arg(m_title);
        icon = QStringLiteral("rerun");
        m_root->setData(0, k_right_role, QString());
    }
    else
    {
        // The reference build.event.message.0.at.1 / build.event.message.with texts.
        text = m_success ? tr("%1: finished At %2").arg(m_title, time) : tr("%1: failed At %2").arg(m_title, time);
        QStringList counts;
        if (m_errors > 0)
        {
            counts << (m_errors == 1 ? tr("1 error") : tr("%1 errors").arg(m_errors));
        }
        if (m_warnings > 0)
        {
            counts << (m_warnings == 1 ? tr("1 warning") : tr("%1 warnings").arg(m_warnings));
        }
        if (!counts.isEmpty())
        {
            text = tr("%1 with %2").arg(text, counts.join(tr(" and ")));
        }
        icon = m_success ? (m_warnings > 0 ? QStringLiteral("warning") : QStringLiteral("success"))
                         : QStringLiteral("error");
        m_root->setData(0, k_right_role, format_duration(m_elapsed));
    }
    m_root->setText(0, text);
    m_root->setIcon(0, c_icon_painter::svg_icon(icon));
    m_root->setExpanded(true);
}

void c_build_view::show_node(QTreeWidgetItem* item)
{
    m_console->clear();
    if (!item)
    {
        return;
    }
    if (item == m_root)
    {
        m_console->append_text(m_output);
        return;
    }
    QString text = item->data(0, k_detail_role).toString();
    if (text.isEmpty())
    {
        // File and target nodes show the output of their children.
        QStringList parts;
        for (int i = 0; i < item->childCount(); ++i)
        {
            parts << item->child(i)->data(0, k_detail_role).toString();
        }
        text = parts.join(QLatin1Char('\n'));
    }
    m_console->append_text(text + QLatin1Char('\n'));
}

QString c_build_view::resolve(const QString& path) const
{
    if (QFileInfo(path).isAbsolute())
    {
        return QDir::cleanPath(path);
    }
    for (const QString& base : { m_build_dir, m_base })
    {
        if (!base.isEmpty() && QFileInfo::exists(QDir(base).absoluteFilePath(path)))
        {
            return QDir::cleanPath(QDir(base).absoluteFilePath(path));
        }
    }
    return QDir::cleanPath(QDir(m_base).absoluteFilePath(path));
}

c_build_history::c_build_history(bool sync, QWidget* parent) : QWidget(parent), m_sync(sync)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(1);
    m_list = new QListWidget(m_splitter);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setIconSize(QSize(16, 16));
    m_pages = new QStackedWidget(m_splitter);
    m_splitter->addWidget(m_list);
    m_splitter->addWidget(m_pages);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({ 260, 1000 });
    layout->addWidget(m_splitter);
    m_list->hide();
    connect(m_list, &QListWidget::currentRowChanged, this,
            [this](int row)
            {
                if (row >= 0 && row < m_runs.size())
                {
                    m_pages->setCurrentWidget(m_runs[row]);
                    emit state_changed();
                }
            });
    on_theme_changed(
        this,
        [this]()
        {
            m_splitter->setStyleSheet(
                QStringLiteral("QSplitter::handle { background: %1; }").arg(get_palette().separator.name()));
        });
    clear();
}

void c_build_history::set_base_directory(const QString& directory)
{
    m_base = directory;
    for (c_build_view* view : std::as_const(m_runs))
    {
        view->set_base_directory(directory);
    }
}

c_build_view* c_build_history::new_run()
{
    // The reference replaces the finished, unpinned content; running and pinned runs stay.
    for (int i = static_cast<int>(m_runs.size()) - 1; i >= 0; --i)
    {
        c_build_view* view = m_runs[i];
        if (!view->is_running() && !m_pinned.contains(view))
        {
            m_runs.removeAt(i);
            view->deleteLater();
        }
    }
    auto* view = new c_build_view(m_sync, m_pages);
    view->set_base_directory(m_base);
    view->set_show_warnings(m_warnings);
    view->set_show_successful(m_successful);
    m_pages->addWidget(view);
    m_runs << view;
    connect(view, &c_build_view::location_activated, this, &c_build_history::location_activated);
    connect(view, &c_build_view::running_changed, this,
            [this]()
            {
                update_list();
                emit state_changed();
            });
    update_list();
    m_list->setCurrentRow(static_cast<int>(m_runs.size()) - 1);
    m_pages->setCurrentWidget(view);
    emit state_changed();
    return view;
}

c_build_view* c_build_history::current() const
{
    return static_cast<c_build_view*>(m_pages->currentWidget());
}

void c_build_history::set_pinned(bool pinned)
{
    c_build_view* view = current();
    m_pinned.removeAll(view);
    if (pinned)
    {
        m_pinned << view;
    }
    update_list();
    emit state_changed();
}

bool c_build_history::is_pinned() const
{
    return m_pinned.contains(current());
}

void c_build_history::clear()
{
    for (c_build_view* view : std::as_const(m_runs))
    {
        view->deleteLater();
    }
    m_runs.clear();
    m_pinned.clear();
    // One empty view shows the empty state.
    auto* view = new c_build_view(m_sync, m_pages);
    view->set_base_directory(m_base);
    m_pages->addWidget(view);
    m_runs << view;
    connect(view, &c_build_view::location_activated, this, &c_build_history::location_activated);
    connect(view, &c_build_view::running_changed, this, &c_build_history::state_changed);
    m_pages->setCurrentWidget(view);
    update_list();
}

void c_build_history::set_filters(bool warnings, bool successful)
{
    m_warnings = warnings;
    m_successful = successful;
    for (c_build_view* view : std::as_const(m_runs))
    {
        view->set_show_warnings(warnings);
        view->set_show_successful(successful);
    }
}

void c_build_history::update_list()
{
    // Drop the placeholder view of the empty state once a real run exists.
    if (m_runs.size() > 1 && m_runs.first()->summary().isEmpty() && !m_runs.first()->is_running())
    {
        m_runs.takeFirst()->deleteLater();
    }
    const QSignalBlocker blocker(m_list);
    const int row = static_cast<int>(m_runs.indexOf(current()));
    m_list->clear();
    for (c_build_view* view : std::as_const(m_runs))
    {
        auto* item = new QListWidgetItem(view->status_icon(), view->summary(), m_list);
        if (m_pinned.contains(view))
        {
            item->setIcon(c_icon_painter::svg_icon(QStringLiteral("pin")));
        }
        item->setToolTip(view->summary());
    }
    m_list->setCurrentRow(std::max(row, 0));
    m_list->setVisible(m_runs.size() > 1);
}

} // namespace ts_ide
