/**
 * @file vcs/git_log_view.cpp
 * @brief Implementation of c_git_log_view.
 */
#include "vcs/git_log_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "vcs/git_log_filters.h"
#include "vcs/git_service.h"
#include "views/console_view.h"
#include "widgets/diff_viewer.h"
#include "widgets/flat_button.h"
#include "widgets/list_popup.h"
#include "widgets/tool_window.h"

#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTemporaryFile>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTime>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace ts_ide
{

namespace
{

constexpr int k_page_size = 1000;               ///< Commits read per "git log" call.
constexpr int k_load_ahead = 200;               ///< Rows before the end that trigger loading the next page.
constexpr int k_lane_width = 16;                ///< The reference PaintParameters.WIDTH_NODE.
constexpr qreal k_circle_radius = 4;            ///< The reference PaintParameters.CIRCLE_RADIUS.
constexpr qreal k_line_width = 1.5;             ///< The reference PaintParameters.THICK_LINE.
constexpr qreal k_selected_width = 2.5;         ///< The reference PaintParameters.SELECT_THICK_LINE.
constexpr int k_graph_text_gap = 2;             ///< The reference PaintParameters.GRAPH_TEXT_GAP.
constexpr int k_label_padding = 4;              ///< The reference LabelPainter LEFT_PADDING and RIGHT_PADDING.
constexpr int k_label_gap = 6;                  ///< The reference LabelPainter COMPACT_MIDDLE_PADDING.
constexpr int k_cell_padding = 4;               ///< Horizontal text inset of the metadata columns.
constexpr qreal k_label_background = 0.08;      ///< The reference BranchPresentation background balance.
constexpr int k_toolbar_height = 38;            ///< Height of the log toolbar row (also the branches search row).
constexpr int k_hash_role = Qt::UserRole + 1;   ///< Changes tree: commit hash of the new revision.
constexpr int k_base_role = Qt::UserRole + 2;   ///< Changes tree: base revision.
constexpr int k_path_role = Qt::UserRole + 3;   ///< Changes tree: path in the new revision.
constexpr int k_old_role = Qt::UserRole + 4;    ///< Changes tree: path in the base revision.
constexpr int k_status_role = Qt::UserRole + 5; ///< Changes tree: status letter.
constexpr int k_hint_role = Qt::UserRole + 6;   ///< Changes and branches tree: grey text after the name.
constexpr int k_branch_role = Qt::UserRole + 7; ///< Branches tree: reference name used as branch filter.

/// Columns of the commit table in the reference order.
enum e_log_column
{
    e_subject,
    e_author,
    e_date,
    e_hash,
    e_column_count
};

/**
 * @brief Returns the best reference of a branch head in the reference GitBranchLayoutComparator order (origin/master,
 *        remote branches, master, local branches, tags, HEAD); its name gives the colour of the head fragment
 *        (GraphColorManagerImpl).
 * @param refs References of the head commit.
 * @param rank Receives the rank of the best reference (lower comes first).
 * @return Name of the best reference, or an empty string when the commit has no reference.
 */
QString best_head_ref(const QVector<log_ref_t>& refs, int& rank)
{
    int best_rank = 100;
    QString best_name;
    for (const log_ref_t& ref : refs)
    {
        // GitRefComparator.getType(): the current branch has no type of its own, so it ranks as MASTER or
        // LOCAL_BRANCH.
        int ref_rank = 7;
        switch (ref.kind)
        {
        case e_log_ref_kind::remote:
            ref_rank = ref.name == QLatin1String("origin/master") || ref.name == QLatin1String("origin/main") ? 0 : 1;
            break;
        case e_log_ref_kind::local:
            ref_rank = ref.name == QLatin1String("master") || ref.name == QLatin1String("main") ? 2 : 3;
            break;
        case e_log_ref_kind::tag:
            ref_rank = 4;
            break;
        case e_log_ref_kind::head:
            ref_rank = 6;
            break;
        }
        if (ref_rank < best_rank ||
            (ref_rank == best_rank && QString::compare(ref.name, best_name, Qt::CaseInsensitive) < 0))
        {
            best_rank = ref_rank;
            best_name = ref.name;
        }
    }
    rank = best_rank;
    return best_name;
}

/**
 * @brief Returns the colour of a graph fragment like the reference DefaultColorGenerator.
 * @param color_id Fragment colour id.
 * @return Colour.
 */
QColor graph_color(int color_id)
{
    if (color_id == 0)
    {
        return Qt::black; // The reference DefaultColorGenerator.putDefaultColor().
    }
    // Java int arithmetic: wraps on overflow (colour ids are string hash codes).
    const auto java_int = [color_id](qint64 factor, qint64 offset)
    { return int(qint32(quint32(qint64(color_id) * factor + offset))); };
    const auto range_fix = [](int n) { return std::abs(n % 100) + 70; };
    const QColor base(range_fix(java_int(200, 30)), range_fix(java_int(130, 50)), range_fix(java_int(90, 100)));
    const qreal hue = std::max<qreal>(0.0, base.hsvHueF());
    return QColor::fromHsvF(hue, get_palette().log_graph_saturation, get_palette().log_graph_brightness);
}

/**
 * @brief Mixes two colours.
 * @param a       First colour.
 * @param b       Second colour.
 * @param balance Weight of @p b (0 … 1).
 * @return Mixed colour.
 */
QColor mix(const QColor& a, const QColor& b, qreal balance)
{
    return QColor::fromRgbF(a.redF() * (1 - balance) + b.redF() * balance,
                            a.greenF() * (1 - balance) + b.greenF() * balance,
                            a.blueF() * (1 - balance) + b.blueF() * balance);
}

/**
 * @brief Formats a commit time like the reference DateFormatUtil.formatPrettyDateTime().
 * @param time Seconds since the epoch.
 * @return "Today 14:03", "Yesterday 09:12" or "04.12.26, 14:03".
 */
QString pretty_date(qint64 time)
{
    const QDateTime date = QDateTime::fromSecsSinceEpoch(time);
    const QDate today = QDate::currentDate();
    const QString clock = date.toString(QStringLiteral("HH:mm"));
    if (date.date() == today)
    {
        return QObject::tr("Today %1").arg(clock);
    }
    if (date.date() == today.addDays(-1))
    {
        return QObject::tr("Yesterday %1").arg(clock);
    }
    return date.toString(QStringLiteral("dd.MM.yy, HH:mm"));
}

/**
 * @brief Paints the reference tag shape (TagPainter.paintTag) of the new UI.
 * @param painter    Painter.
 * @param x          Left edge.
 * @param y          Top edge.
 * @param size       Icon size.
 * @param with_dot   Paints the hole of the tag.
 * @param background Fill colour.
 * @param color      Outline colour.
 */
void paint_tag(QPainter& painter, qreal x, qreal y, qreal size, bool with_dot, const QColor& background,
               const QColor& color)
{
    const qreal s = size / 16.0;
    const auto p = [&](qreal px, qreal py) { return QPointF(x + px * s, y + py * s); };
    QPainterPath path;
    path.moveTo(p(13.4495, 7.5001));
    path.lineTo(p(7.01028, 13.9394));
    path.cubicTo(p(6.81502, 14.1347), p(6.49843, 14.1347), p(6.30317, 13.9394));
    path.lineTo(p(2.06053, 9.69679));
    path.cubicTo(p(1.86527, 9.50152), p(1.86527, 9.18494), p(2.06053, 8.98968));
    path.lineTo(p(8.49978, 2.55035));
    path.cubicTo(p(8.61106, 2.43907), p(8.76824, 2.38667), p(8.92404, 2.40893));
    path.lineTo(p(12.6363, 2.93926));
    path.cubicTo(p(12.8563, 2.97069), p(13.0292, 3.14354), p(13.0606, 3.36352));
    path.lineTo(p(13.5909, 7.07584));
    path.cubicTo(p(13.6132, 7.23163), p(13.5608, 7.38882), p(13.4495, 7.5001));
    path.closeSubpath();
    painter.setPen(QPen(color, s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(background);
    painter.drawPath(path);
    if (with_dot)
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(p(10.5, 5.5), s, s);
    }
}

/**
 * @brief Returns the width of the stacked tag icon (the reference LabelIcon.getWidth()).
 * @param size  Icon height.
 * @param count Number of stacked tags.
 * @return Width in pixels.
 */
int tag_icon_width(int size, int count)
{
    const qreal scale = size / 6.25;
    return qRound((6.25 + 2.0 * (count - 1)) * scale);
}

/**
 * @brief Paints stacked tags like the reference LabelIcon.paintTagsForNewUi().
 * @param painter    Painter.
 * @param x          Left edge.
 * @param y          Top edge.
 * @param size       Icon height.
 * @param background Background colour.
 * @param colors     Tag colours (front first).
 */
void paint_tags(QPainter& painter, qreal x, qreal y, int size, const QColor& background, const QVector<QColor>& colors)
{
    const qreal scale = size / 6.25;
    const int count = int(colors.size());
    for (int i = 0; i < count; ++i)
    {
        paint_tag(painter, x + scale * 2 * i, y, size, i == count - 1, background, colors[count - 1 - i]);
        if (i != count - 1)
        {
            paint_tag(painter, x + scale * 2 * i + 2 * scale - 1.4, y, size, false, background, background);
        }
    }
}

/**
 * @brief One label of the subject column: stacked tag colours and a text.
 */
struct label_group_t
{
    QString text;           ///< Label text ("origin & master").
    QVector<QColor> colors; ///< Tag colours.
};

/**
 * @brief Returns the label colour of a reference (the reference GitRefManager colours).
 * @param kind Reference kind.
 * @return Colour.
 */
QColor ref_color(e_log_ref_kind kind)
{
    const palette_t& pal = get_palette();
    switch (kind)
    {
    case e_log_ref_kind::head:
        return pal.log_head;
    case e_log_ref_kind::local:
        return pal.log_local;
    case e_log_ref_kind::remote:
        return pal.log_remote;
    case e_log_ref_kind::tag:
        break;
    }
    return pal.log_tag;
}

/**
 * @brief Returns the tag colours of a group like the reference LabelPainter.getColors(): every colour once, twice
 *        when several references share it.
 * @param refs References of the group.
 * @return Colours.
 */
QVector<QColor> group_colors(const QVector<log_ref_t>& refs)
{
    QVector<QColor> order;
    QHash<QRgb, int> counts;
    for (const log_ref_t& ref : refs)
    {
        const QColor color = ref_color(ref.kind);
        if (counts[color.rgba()]++ == 0)
        {
            order.append(color);
        }
    }
    QVector<QColor> result;
    for (const QColor& color : order)
    {
        result.append(color);
        if (counts[color.rgba()] > 1)
        {
            result.append(color);
        }
    }
    return result;
}

/**
 * @brief Groups the references of a commit like the reference GitRefManager.groupForTable() and
 *        SimpleRefGroup.buildGroups().
 * @param refs           References of a commit.
 * @param compact        Compact References View.
 * @param show_tag_names Tag Names.
 * @param upstreams      Tracked remote branch of every local branch.
 * @return Labels in display order.
 */
QVector<label_group_t> label_groups(const QVector<log_ref_t>& refs, bool compact, bool show_tag_names,
                                    const QHash<QString, QString>& upstreams)
{
    if (refs.isEmpty())
    {
        return {};
    }
    QVector<log_ref_t> heads;
    QVector<log_ref_t> locals;
    QVector<log_ref_t> remotes;
    QVector<log_ref_t> tags;
    QString current;
    for (const log_ref_t& ref : refs)
    {
        switch (ref.kind)
        {
        case e_log_ref_kind::head:
            heads.append(ref);
            break;
        case e_log_ref_kind::local:
            if (!heads.isEmpty() && current.isEmpty())
            {
                current = ref.name; // The branch after "HEAD -> ".
            }
            locals.append(ref);
            break;
        case e_log_ref_kind::remote:
            remotes.append(ref);
            break;
        case e_log_ref_kind::tag:
            tags.append(ref);
            break;
        }
    }
    // Tracked pairs ("origin & master"), then the current branch when it is not tracked here.
    struct group_t
    {
        QString name;
        QVector<log_ref_t> refs;
    };
    QVector<group_t> groups;
    for (int i = 0; i < locals.size(); ++i)
    {
        const QString upstream = upstreams.value(locals[i].name);
        for (int j = 0; j < remotes.size(); ++j)
        {
            if (!upstream.isEmpty() && remotes[j].name == upstream)
            {
                groups.append({ upstream.section(QLatin1Char('/'), 0, 0) + QStringLiteral(" & ") + locals[i].name,
                                { locals[i], remotes[j] } });
                locals.removeAt(i--);
                remotes.removeAt(j);
                break;
            }
        }
    }
    for (int i = 0; i < locals.size(); ++i)
    {
        if (locals[i].name == current)
        {
            groups.prepend({ current, { locals[i] } });
            locals.removeAt(i);
            break;
        }
    }
    QVector<log_ref_t> rest = locals + remotes + tags;
    QVector<group_t> result;
    if (compact)
    {
        if (!groups.isEmpty())
        {
            group_t all { groups.first().name, {} };
            for (const group_t& group : groups)
            {
                all.refs += group.refs;
            }
            all.refs += rest;
            result.append(all);
        }
        else if (!rest.isEmpty())
        {
            const log_ref_t& first = rest.first();
            result.append({ first.kind != e_log_ref_kind::tag || show_tag_names ? first.name : QString(), rest });
        }
    }
    else
    {
        result = groups;
        for (const log_ref_t& ref : locals + remotes)
        {
            result.append({ ref.name, { ref } });
        }
        if (!tags.isEmpty())
        {
            result.append({ show_tag_names ? tags.first().name : QString(), tags });
        }
    }
    if (!heads.isEmpty())
    {
        if (result.isEmpty())
        {
            result.append({ QString(), heads });
        }
        else
        {
            result.first().refs = heads + result.first().refs;
        }
    }
    QVector<label_group_t> labels;
    for (const group_t& group : result)
    {
        labels.append({ group.name, group_colors(group.refs) });
    }
    return labels;
}

} // namespace

/**
 * @brief Table model of the loaded commits; the delegate paints every cell from the commit data.
 */
class c_log_table_model : public QAbstractTableModel
{
public:
    /**
     * @brief Creates an empty model.
     * @param parent QObject parent.
     */
    explicit c_log_table_model(QObject* parent) : QAbstractTableModel(parent) {}

    /**
     * @brief Returns the number of commits.
     * @param parent Unused parent index.
     * @return Row count.
     */
    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : int(m_commits.size());
    }

    /**
     * @brief Returns the number of columns.
     * @param parent Unused parent index.
     * @return Column count.
     */
    int columnCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : e_column_count;
    }

    /**
     * @brief Returns the display text and tooltip of a cell.
     * @param index Cell.
     * @param role  Data role.
     * @return Value.
     */
    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() >= int(m_commits.size()))
        {
            return {};
        }
        const log_commit_t& commit = m_commits[index.row()];
        if (role == Qt::DisplayRole)
        {
            switch (index.column())
            {
            case e_subject:
                return commit.subject;
            case e_author:
                return commit.author;
            case e_date:
                return pretty_date(commit_date ? commit.commit_time : commit.time);
            case e_hash:
                return commit.hash.left(8);
            default:
                break;
            }
        }
        if (role == Qt::ToolTipRole && index.column() == e_subject && !commit.refs.isEmpty())
        {
            QStringList names;
            for (const log_ref_t& ref : commit.refs)
            {
                names.append(ref.name);
            }
            return names.join(QStringLiteral(", "));
        }
        return {};
    }

    /**
     * @brief Removes every commit and resets the graph state.
     */
    void clear()
    {
        beginResetModel();
        m_commits.clear();
        m_recommended = 0;
        m_current.clear();
        endResetModel();
    }

    /**
     * @brief Appends commits and lays the whole graph out again.
     * @param commits      New commits in log order.
     * @param head         Full hash of HEAD.
     * @param full_parents Parents of every commit of the unfiltered history; when not empty the log is filtered and
     *                     commits connect through hidden ones with dashed edges (the reference FilteredController).
     */
    void append(std::vector<log_commit_t> commits, const QString& head, const QHash<QString, QStringList>& full_parents)
    {
        if (commits.empty())
        {
            return;
        }
        if (m_commits.empty() && !head.isEmpty())
        {
            m_current.insert(head);
        }
        for (log_commit_t& commit : commits)
        {
            commit.head = commit.hash == head;
            commit.current_branch = m_current.contains(commit.hash);
            if (commit.current_branch)
            {
                for (const QString& parent : commit.parents)
                {
                    m_current.insert(parent);
                }
            }
        }
        const int first = int(m_commits.size());
        beginInsertRows(QModelIndex(), first, first + int(commits.size()) - 1);
        for (log_commit_t& commit : commits)
        {
            m_commits.push_back(std::move(commit));
        }
        layout_graph(full_parents);
        endInsertRows();
    }

    /**
     * @brief Returns the reference getRecommendedWidth() of the graph.
     * @return Width in elements.
     */
    int recommended_width() const { return m_recommended; }

    /**
     * @brief Returns a commit.
     * @param row Row.
     * @return Commit.
     */
    const log_commit_t& commit(int row) const { return m_commits[row]; }

    /**
     * @brief Returns the row of a commit.
     * @param hash Full hash or prefix.
     * @return Row or -1.
     */
    int find(const QString& hash) const
    {
        for (int row = 0; row < int(m_commits.size()); ++row)
        {
            if (m_commits[row].hash.startsWith(hash))
            {
                return row;
            }
        }
        return -1;
    }

    /**
     * @brief Returns every loaded commit.
     * @return Commits.
     */
    const std::vector<log_commit_t>& commits() const { return m_commits; }

    int hovered_row = -1;                 ///< Row under the mouse (-1 = none).
    bool highlight_current = true;        ///< Highlight: Current Branch (the reference CurrentBranchHighlighter).
    bool highlight_merges = true;         ///< Highlight: Merge Commits (MergeCommitsHighlighter).
    bool highlight_mine = true;           ///< Highlight: My Commits (VcsLogCommitsHighlighter).
    bool current_branch_filtered = false; ///< The branch filter shows only the current branch (no highlight).
    bool several_authors = false;         ///< The log has more than one author (VcsLogData.isSingleUser()).
    bool filtered_by_me = false;          ///< The user filter is "me".
    bool author_visible = true;           ///< The Author column is shown.
    bool compact_refs = true;             ///< Compact References View.
    bool tag_names = false;               ///< Tag Names.
    bool labels_left = false;             ///< References on the Left.
    bool commit_date = false;             ///< Commit Timestamp.
    QString me_name;                      ///< user.name.
    QString me_email;                     ///< user.email.
    bool long_edges = false;              ///< Long Edges.
    QHash<QString, QString> upstreams;    ///< Tracked remote branch of every local branch.

private:
    /**
     * @brief Lays the graph of every loaded commit out (GraphLayoutBuilder and PrintElementGeneratorImpl).
     * @param full_parents Unfiltered parents (empty for an unfiltered log).
     */
    void layout_graph(const QHash<QString, QStringList>& full_parents)
    {
        QHash<QString, int> rows;
        rows.reserve(int(m_commits.size()));
        for (int row = 0; row < int(m_commits.size()); ++row)
        {
            rows.insert(m_commits[row].hash, row);
        }
        std::vector<log_graph_input_t> input(m_commits.size());
        for (int row = 0; row < int(m_commits.size()); ++row)
        {
            const log_commit_t& commit = m_commits[row];
            log_graph_input_t& in = input[row];
            in.head_ref = best_head_ref(commit.refs, in.head_rank);
            in.has_refs = !commit.refs.isEmpty();
            if (full_parents.isEmpty())
            {
                for (const QString& parent : commit.parents)
                {
                    in.parents.push_back({ rows.value(parent, -1), false });
                }
                continue;
            }
            // Filtered log: walk the full history through hidden commits to the nearest visible ancestors.
            QSet<QString> seen;
            QSet<int> targets;
            std::vector<std::pair<QString, bool>> stack;
            for (const QString& parent : full_parents.value(commit.hash, commit.parents))
            {
                stack.emplace_back(parent, false);
            }
            int budget = 2000;
            while (!stack.empty() && budget-- > 0)
            {
                const auto [hash, hidden] = stack.back();
                stack.pop_back();
                if (seen.contains(hash))
                {
                    continue;
                }
                seen.insert(hash);
                const int target = rows.value(hash, -1);
                if (target >= 0)
                {
                    if (!targets.contains(target))
                    {
                        targets.insert(target);
                        in.parents.push_back({ target, hidden });
                    }
                    continue;
                }
                for (const QString& parent : full_parents.value(hash))
                {
                    stack.emplace_back(parent, true);
                }
            }
        }
        std::vector<log_graph_row_t> graph;
        build_log_graph(input, long_edges, graph, m_recommended);
        for (int row = 0; row < int(m_commits.size()); ++row)
        {
            log_commit_t& commit = m_commits[row];
            commit.elements = std::move(graph[row].elements);
            commit.node_lane = graph[row].node_position;
            commit.node_color = graph[row].node_color;
            commit.max_index = graph[row].max_index;
        }
    }

    std::vector<log_commit_t> m_commits; ///< Loaded commits.
    int m_recommended = 0;               ///< Recommended graph width in elements.
    QSet<QString> m_current;             ///< Hashes reachable from HEAD that have not been reached yet.
};

namespace
{

/**
 * @brief Paints the commit table rows like the reference GraphCommitCellRenderer and VcsLogGraphTable.
 */
class c_log_delegate : public QStyledItemDelegate
{
public:
    /**
     * @brief Creates the delegate.
     * @param model Commit model.
     * @param view  Table.
     */
    c_log_delegate(c_log_table_model* model, QTableView* view) : QStyledItemDelegate(view), m_model(model), m_view(view)
    {
    }

    /**
     * @brief Paints one cell.
     * @param painter Painter.
     * @param option  Style options.
     * @param index   Cell.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        const log_commit_t& commit = m_model->commit(index.row());
        const bool selected = option.state & QStyle::State_Selected;
        const bool focused = m_view->hasFocus();
        QColor background = pal.island_bg;
        if (selected)
        {
            background = focused ? pal.selection : pal.selection_idle;
        }
        else if (commit.current_branch && m_model->highlight_current && !m_model->current_branch_filtered)
        {
            background = pal.log_current_branch_bg;
        }
        painter->save();
        painter->fillRect(option.rect, background);
        if (!selected && index.row() == m_model->hovered_row)
        {
            // The reference getHoveredBackgroundColor: opaque values replace, others mix by their alpha.
            const QColor hover = pal.log_hover;
            QColor fill = hover;
            if (hover.alpha() < 255)
            {
                const qreal a = hover.alphaF();
                fill = QColor::fromRgbF(hover.redF() * (1 - a) + background.redF() * a,
                                        hover.greenF() * (1 - a) + background.greenF() * a,
                                        hover.blueF() * (1 - a) + background.blueF() * a);
            }
            painter->fillRect(option.rect, fill);
        }
        // VcsLogHighlighters: merge commits grey, my commits bold (only the Author column while it is visible).
        QColor text_color = pal.text;
        if (!selected && m_model->highlight_merges && commit.parents.size() >= 2)
        {
            text_color = pal.log_reference_text;
        }
        QFont font = option.font;
        const bool mine = m_model->highlight_mine && m_model->several_authors && !m_model->filtered_by_me &&
                          ((!m_model->me_email.isEmpty() && commit.email == m_model->me_email) ||
                           (m_model->me_email.isEmpty() && commit.author == m_model->me_name));
        if (mine && (!m_model->author_visible || index.column() == e_author))
        {
            font.setBold(true);
        }
        painter->setFont(font);
        const QFontMetrics metrics(font);
        QRect rect = option.rect;
        if (index.column() != e_subject)
        {
            rect.adjust(k_cell_padding, 0, -k_cell_padding, 0);
            painter->setPen(text_color);
            painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                              metrics.elidedText(index.data().toString(), Qt::ElideRight, rect.width()));
            painter->restore();
            return;
        }

        painter->setRenderHint(QPainter::Antialiasing);
        paint_graph(*painter, option.rect, commit, background);
        const int text_left = option.rect.left() + graph_width(commit, option.rect.height());
        const int available = option.rect.right() - text_left;

        // References (the reference LabelPainter): compact labels share one grey band, others get rounded pills.
        const bool compact = m_model->compact_refs;
        const QVector<label_group_t> groups =
            label_groups(commit.refs, compact, m_model->tag_names, m_model->upstreams);
        const QFontMetrics label_metrics(option.font);
        const int icon_size = label_metrics.height();
        const int middle = compact ? k_label_gap : 12;
        int labels_width = 0;
        for (const label_group_t& group : groups)
        {
            labels_width += tag_icon_width(icon_size, int(group.colors.size())) +
                            (group.text.isEmpty() ? 0 : 1 + label_metrics.horizontalAdvance(group.text));
        }
        if (!groups.isEmpty())
        {
            labels_width += middle * (int(groups.size()) - 1) + 2 * k_label_padding;
        }
        labels_width = std::min(labels_width, std::max(0, available - available / 3));

        const int labels_x = m_model->labels_left ? text_left : option.rect.right() - labels_width + 1;
        const int subject_x = m_model->labels_left ? text_left + labels_width : text_left;
        painter->setPen(text_color);
        const QRect text_rect(subject_x, option.rect.top(), std::max(0, available - labels_width - 4),
                              option.rect.height());
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft,
                          metrics.elidedText(commit.subject, Qt::ElideRight, text_rect.width()));

        if (!groups.isEmpty() && labels_width > 0)
        {
            painter->setFont(option.font);
            const QColor grey = mix(background, pal.dark ? QColor(Qt::white) : QColor(Qt::black), k_label_background);
            const int label_top = option.rect.top() + (option.rect.height() - label_metrics.height()) / 2;
            int x = labels_x;
            if (!selected && compact)
            {
                painter->fillRect(QRect(x, label_top - 1, labels_width, label_metrics.height() + 3), grey);
            }
            painter->setClipRect(QRect(x, option.rect.top(), labels_width, option.rect.height()));
            x += k_label_padding;
            const QColor icon_background = selected ? background : grey;
            for (const label_group_t& group : groups)
            {
                const int width = tag_icon_width(icon_size, int(group.colors.size()));
                const int text_width = group.text.isEmpty() ? 0 : label_metrics.horizontalAdvance(group.text);
                if (!selected && !compact)
                {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(grey);
                    painter->drawRoundedRect(QRectF(x - middle / 3.0, label_top - 1,
                                                    width + text_width + 2 * middle / 3.0, label_metrics.height() + 3),
                                             3, 3);
                }
                paint_tags(*painter, x, label_top, icon_size, icon_background, group.colors);
                x += width;
                if (!group.text.isEmpty())
                {
                    x += 1;
                    painter->setPen(selected ? pal.text : pal.log_reference_text);
                    painter->drawText(QRect(x, option.rect.top(), text_width + 1, option.rect.height()),
                                      Qt::AlignVCenter | Qt::AlignLeft, group.text);
                    x += text_width;
                }
                x += middle;
            }
        }
        painter->restore();
    }

    /**
     * @brief Returns the row size (the reference row height follows the font).
     * @param option Style options.
     * @param index  Cell.
     * @return Size hint.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        Q_UNUSED(index);
        return { 100, std::max(22, QFontMetrics(option.font).height() + 8) };
    }

private:
    /**
     * @brief Returns the graph metrics of the reference SimpleGraphCellPainter.MyPainter for a row height.
     * @param height Row height.
     * @return Element width.
     */
    static qreal element_width(int height)
    {
        // PaintUtil.alignToInt(FLOOR, ODD) of the scaled WIDTH_NODE.
        int width = int(std::floor(k_lane_width * height / 22.0));
        if (width % 2 == 0)
        {
            --width;
        }
        return width;
    }

    /**
     * @brief Returns the width of the graph area of a row (the reference GraphCommitCellUtil.getGraphWidth()).
     * @param commit Commit.
     * @param height Row height.
     * @return Width in pixels.
     */
    int graph_width(const log_commit_t& commit, int height) const
    {
        const qreal max_index = std::max<qreal>(commit.max_index + 1, std::min(6, m_model->recommended_width()));
        return int(max_index * element_width(height)) + int(k_graph_text_gap * height / 22.0);
    }

    /**
     * @brief Paints a line, dashed like the reference paintLine() for edges through hidden commits, with an arrow.
     * @param painter Painter.
     * @param from    Start.
     * @param to      End.
     * @param arrow   Arrow tip (invalid = none).
     * @param dashed  Dashed line style.
     * @param height  Row height.
     * @param width   Line thickness.
     */
    static void paint_line(QPainter& painter, const QPointF& from, const QPointF& to, const QPointF* arrow, bool dashed,
                           int height, qreal width)
    {
        QPen pen = painter.pen();
        pen.setWidthF(width);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        if (dashed && !arrow)
        {
            const qreal length = from.x() == to.x() ? height : std::hypot(from.x() - to.x(), from.y() - to.y());
            const int count = std::max(1, int(std::floor(length / height)));
            const qreal space = height / 2.0 - 2;
            const qreal dash = length / count - space;
            pen.setDashPattern({ dash / width, space / width });
            pen.setDashOffset(dash / 2 / width);
        }
        painter.setPen(pen);
        painter.drawLine(from, to);
        if (arrow)
        {
            // The reference rotate(): two strokes of 0.3 row heights at arccos(sqrt(0.7)) around the edge direction.
            const qreal cos = std::sqrt(0.7);
            const qreal sin = std::sqrt(0.3);
            const qreal dx = from.x() - arrow->x();
            const qreal dy = from.y() - arrow->y();
            const qreal d = std::hypot(dx, dy);
            if (d <= 0)
            {
                return;
            }
            const qreal sx = 0.3 * height * dx / d;
            const qreal sy = 0.3 * height * dy / d;
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);
            painter.drawLine(*arrow, QPointF(sx * cos - sy * sin + arrow->x(), sx * sin + sy * cos + arrow->y()));
            painter.drawLine(*arrow, QPointF(sx * cos + sy * sin + arrow->x(), -sx * sin + sy * cos + arrow->y()));
        }
    }

    /**
     * @brief Paints the print elements of a row like the reference SimpleGraphCellPainter.
     * @param painter    Painter.
     * @param rect       Cell rectangle.
     * @param commit     Commit.
     * @param background Row background (inner ring of the HEAD node).
     */
    static void paint_graph(QPainter& painter, const QRect& rect, const log_commit_t& commit, const QColor& background)
    {
        const int height = rect.height();
        const qreal width = element_width(height);
        const qreal center_x = std::floor(k_lane_width * height / 22.0 / 2);
        const qreal row_center = rect.top() + height / 2.0;
        const qreal line = k_line_width * height / 22.0;
        const qreal radius = k_circle_radius * height / 22.0;
        painter.save();
        painter.setClipRect(rect);
        for (const log_print_element_t& element : commit.elements)
        {
            if (element.node)
            {
                continue;
            }
            painter.setPen(graph_color(element.color_id));
            const qreal x1 = rect.left() + width * element.position + center_x;
            if (element.position == element.other_position)
            {
                const qreal gap = element.terminal ? radius / 2 + 1 : 0;
                const qreal y2 = element.down ? rect.top() + height - gap : rect.top() + gap;
                const QPointF tip(x1, y2);
                paint_line(painter, QPointF(x1, row_center), tip, element.arrow ? &tip : nullptr, element.dashed,
                           height, line);
            }
            else
            {
                const qreal x2 = rect.left() + width * element.other_position + center_x;
                const qreal y2 = element.down ? row_center + height : row_center - height;
                const QPointF middle((x1 + x2) / 2, (row_center + y2) / 2);
                paint_line(painter, QPointF(x1, row_center), QPointF(x2, y2), element.arrow ? &middle : nullptr,
                           element.dashed, height, line);
            }
        }
        const QPointF center(rect.left() + width * commit.node_lane + center_x, row_center);
        const QColor color = graph_color(commit.node_color);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        if (commit.head)
        {
            // The reference HeadNodePainter: a larger circle with a ring cut out.
            painter.drawEllipse(center, radius + 1.5, radius + 1.5);
            painter.setBrush(background);
            painter.drawEllipse(center, radius, radius);
            painter.setBrush(color);
            painter.drawEllipse(center, radius - 1.5, radius - 1.5);
        }
        else
        {
            painter.drawEllipse(center, radius, radius);
        }
        painter.restore();
    }

    c_log_table_model* m_model; ///< Commit model.
    QTableView* m_view;         ///< Table.
};

/**
 * @brief Paints tree rows with a grey hint after the name (file counts, tracking state).
 */
class c_hint_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the item and its hint.
     * @param painter Painter.
     * @param option  Style options.
     * @param index   Item.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem item_option(option);
        initStyleOption(&item_option, index);
        const QString hint = index.data(k_hint_role).toString();
        QStyledItemDelegate::paint(painter, option, index);
        if (hint.isEmpty())
        {
            return;
        }
        const QFontMetrics metrics(item_option.font);
        const int icon = item_option.icon.isNull() ? 0 : item_option.decorationSize.width() + 6;
        const int x = item_option.rect.left() + icon + metrics.horizontalAdvance(item_option.text) + 12;
        painter->save();
        painter->setPen(get_palette().text_muted);
        painter->drawText(QRect(x, item_option.rect.top(), item_option.rect.right() - x, item_option.rect.height()),
                          Qt::AlignVCenter | Qt::AlignLeft, hint);
        painter->restore();
    }
};

/**
 * @brief Returns the 1 px splitter used between the panels of the log (the reference OnePixelSplitter).
 * @param orientation Splitter orientation.
 * @param parent      Owning widget.
 * @return Splitter.
 */
QSplitter* make_splitter(Qt::Orientation orientation, QWidget* parent)
{
    auto* splitter = new QSplitter(orientation, parent);
    splitter->setHandleWidth(1);
    splitter->setChildrenCollapsible(false);
    on_theme_changed(
        splitter,
        [splitter]()
        {
            splitter->setStyleSheet(
                QStringLiteral("QSplitter::handle { background: %1; }").arg(get_palette().separator.name()));
        });
    return splitter;
}

/**
 * @brief Applies the island background and the tree look of the reference to a tree.
 * @param tree Tree.
 */
void style_tree(QTreeWidget* tree)
{
    tree->setHeaderHidden(true);
    tree->setFrameShape(QFrame::NoFrame);
    tree->setUniformRowHeights(true);
    tree->setItemDelegate(new c_hint_delegate(tree));
    on_theme_changed(tree,
                     [tree]()
                     {
                         tree->setStyleSheet(
                             QStringLiteral("QTreeWidget { background: %1; }").arg(get_palette().island_bg.name()));
                     });
}

/**
 * @brief Returns the status colour of a changed file.
 * @param status Status letter of "git diff --name-status".
 * @return Palette field.
 */
QColor palette_t::* status_color(QChar status)
{
    switch (status.unicode())
    {
    case 'A':
        return &palette_t::vcs_added;
    case 'D':
        return &palette_t::vcs_deleted;
    case 'U':
        return &palette_t::vcs_merged;
    default:
        return &palette_t::vcs_modified;
    }
}

/**
 * @brief Returns the plural "N files" text of the reference changes tree.
 * @param count Number of files.
 * @return Text.
 */
QString files_text(int count)
{
    return count == 1 ? QObject::tr("1 file") : QObject::tr("%1 files").arg(count);
}

} // namespace

c_git_log_view::c_git_log_view(c_git_service* git, QWidget* parent) : QWidget(parent), m_git(git)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack);

    auto* log_page = new QWidget(m_stack);
    auto* log_layout = new QHBoxLayout(log_page);
    log_layout->setContentsMargins(0, 0, 0, 0);
    log_layout->setSpacing(0);

    // Vertical branches toolbar (the reference BranchesVcsLogUi "Git.Log.Branches" toolbar) and the collapsed
    // "Branches" stripe (ExpandStripeButton) that replaces it while the panel is hidden.
    m_branches_bar = new c_action_toolbar(Qt::Vertical, log_page);
    m_branches_bar->set_button_gaps(2, 1);
    log_layout->addWidget(m_branches_bar, 0, Qt::AlignTop);
    auto* stripe = new c_flat_button(e_icon::chevron_right, tr("Branches"), e_button_style::ghost, log_page);
    stripe->setToolTip(tr("Branches"));
    m_branches_stripe = stripe;
    m_branches_stripe->hide();
    log_layout->addWidget(m_branches_stripe, 0, Qt::AlignTop);
    m_branches_line = new QWidget(log_page);
    m_branches_line->setFixedWidth(1);
    m_branches_line->setAutoFillBackground(true);
    on_theme_changed(m_branches_line,
                     [this]()
                     {
                         QPalette palette = m_branches_line->palette();
                         palette.setColor(QPalette::Window, get_palette().separator);
                         m_branches_line->setPalette(palette);
                     });
    log_layout->addWidget(m_branches_line);

    // BranchesVcsLogUi: OnePixelSplitter(0.3) of the branches tree and the MainFrame; MainFrame: the changes browser
    // splitter (0.7) of the table and the details splitter, wrapped by the FrameDiffPreview splitter (0.7).
    m_main_splitter = make_splitter(Qt::Horizontal, log_page);
    m_branches_panel = build_branches_panel();
    m_main_splitter->addWidget(m_branches_panel);
    m_preview_splitter = make_splitter(Qt::Horizontal, m_main_splitter);
    m_frame = make_splitter(Qt::Horizontal, m_preview_splitter);
    m_frame->addWidget(build_log_panel());
    m_frame->addWidget(build_changes_panel());
    m_frame->setStretchFactor(0, 7);
    m_frame->setStretchFactor(1, 3);
    m_frame->setSizes({ 700, 300 });
    m_preview_splitter->addWidget(m_frame);
    m_preview = new c_diff_viewer(m_preview_splitter);
    m_preview_splitter->addWidget(m_preview);
    m_preview_splitter->setSizes({ 700, 300 });
    m_preview->hide();
    m_main_splitter->addWidget(m_preview_splitter);
    m_main_splitter->setStretchFactor(0, 3);
    m_main_splitter->setStretchFactor(1, 7);
    m_main_splitter->setSizes({ 300, 700 });
    log_layout->addWidget(m_main_splitter, 1);
    m_stack->addWidget(log_page);
    m_stack->addWidget(build_console_page());

    connect(stripe, &QAbstractButton::clicked, this, [this]() { set_branches_visible(true); });
    connect(m_git, &c_git_service::state_changed, this, &c_git_log_view::reload);
}

QWidget* c_git_log_view::build_console_page()
{
    // VcsConsoleTabServiceImpl: the console with ConsoleView.createConsoleActions() in a vertical toolbar on the
    // left (soft wraps, scroll to the end, clear all).
    auto* page = new QWidget(m_stack);
    auto* row = new QHBoxLayout(page);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto* toolbar = new c_action_toolbar(Qt::Vertical, page);
    toolbar->set_button_gaps(2, 1);
    c_action_button* wrap = toolbar->add_action(QStringLiteral("soft_wrap"), tr("Soft-Wrap"));
    wrap->setCheckable(true);
    c_action_button* scroll = toolbar->add_action(QStringLiteral("scroll_down"), tr("Scroll to the End"));
    scroll->setCheckable(true);
    scroll->setChecked(true);
    c_action_button* clear = toolbar->add_action(QStringLiteral("delete"), tr("Clear All"));
    row->addWidget(toolbar, 0, Qt::AlignTop);
    auto* border = new QWidget(page);
    border->setFixedWidth(1);
    border->setAutoFillBackground(true);
    on_theme_changed(border,
                     [border]()
                     {
                         QPalette palette = border->palette();
                         palette.setColor(QPalette::Window, get_palette().separator);
                         border->setPalette(palette);
                     });
    row->addWidget(border);
    m_console = new c_console_view(page);
    m_console->setLineWrapMode(QPlainTextEdit::NoWrap);
    row->addWidget(m_console, 1);

    connect(wrap, &QAbstractButton::toggled, m_console,
            [this](bool on) { m_console->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap); });
    connect(scroll, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_console_scroll = on;
                if (on)
                {
                    m_console->verticalScrollBar()->setValue(m_console->verticalScrollBar()->maximum());
                }
            });
    connect(clear, &QAbstractButton::clicked, m_console, &QPlainTextEdit::clear);
    // GitVcsConsoleWriter: "HH:mm:ss.SSS: [root] git …" in the system output colour, then the output.
    connect(m_git, &c_git_service::console_output, this,
            [this](const QString& text)
            {
                QScrollBar* bar = m_console->verticalScrollBar();
                const int value = bar->value();
                if (text.startsWith(QLatin1String("$ git ")))
                {
                    m_console->append_text(QStringLiteral("%1: [%2] %3")
                                               .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz")),
                                                    QDir(m_git->root()).dirName(), text.mid(2)),
                                           get_palette().text_muted);
                }
                else
                {
                    m_console->append_text(text);
                }
                bar->setValue(m_console_scroll ? bar->maximum() : value);
            });
    return page;
}

QWidget* c_git_log_view::build_branches_panel()
{
    // BranchesVcsLogUi toolbar: Hide, separator, BranchesDashboardTreeComponent.createActionGroup().
    c_action_button* hide = m_branches_bar->add_action(QStringLiteral("chevron_left"), tr("Hide Git Branches"));
    m_branches_bar->add_separator();
    c_action_button* create = m_branches_bar->add_action(QStringLiteral("add"), tr("New Branch…"));
    c_action_button* update = m_branches_bar->add_action(QStringLiteral("update"), tr("Update Selected"));
    c_action_button* remove = m_branches_bar->add_action(QStringLiteral("remove"), tr("Delete Branch"));
    c_action_button* compare = m_branches_bar->add_action(QStringLiteral("diff"), tr("Compare with Current"));
    m_mine_button = m_branches_bar->add_action(QStringLiteral("user"), tr("Show My Branches"));
    m_mine_button->setCheckable(true);
    c_action_button* fetch = m_branches_bar->add_action(QStringLiteral("fetch"), tr("Fetch"));
    c_action_button* favorite = m_branches_bar->add_action(QStringLiteral("star"), tr("Mark/Unmark As Favorite"));
    c_action_button* locate =
        m_branches_bar->add_action(QStringLiteral("locate"), tr("Navigate Log to Selected Branch Head"));
    m_branches_bar->add_separator();
    c_action_button* settings = m_branches_bar->add_action(QStringLiteral("settings"), tr("Branches Pane Settings"));
    c_action_button* expand = m_branches_bar->add_action(QStringLiteral("expand_all"), tr("Expand All"));
    c_action_button* collapse = m_branches_bar->add_action(QStringLiteral("collapse_all"), tr("Collapse All"));

    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Inline search field with the height of the log toolbar (SearchLook.Inline).
    auto* search_row = new QWidget(panel);
    search_row->setFixedHeight(k_toolbar_height);
    auto* search_layout = new QHBoxLayout(search_row);
    search_layout->setContentsMargins(6, 0, 6, 0);
    m_branch_search = new QLineEdit(search_row);
    m_branch_search->setPlaceholderText(tr("Search"));
    m_branch_search->setClearButtonEnabled(true);
    m_branch_search->addAction(c_icon_painter::svg_icon(QStringLiteral("search")), QLineEdit::LeadingPosition);
    on_theme_changed(m_branch_search,
                     [this]()
                     {
                         m_branch_search->setStyleSheet(
                             QStringLiteral("QLineEdit { background: transparent; border: none; color: %1; }")
                                 .arg(get_palette().text.name()));
                     });
    search_layout->addWidget(m_branch_search);
    layout->addWidget(search_row);

    m_branches = new QTreeWidget(panel);
    style_tree(m_branches);
    m_branches->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(m_branches, 1);

    connect(hide, &QAbstractButton::clicked, this, [this]() { set_branches_visible(false); });
    connect(fetch, &QAbstractButton::clicked, m_git, &c_git_service::fetch);
    connect(update, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString branch = selected_branch();
                if (branch.isEmpty() || branch == m_git->current_branch() || !m_local_branches.contains(branch))
                {
                    m_git->pull();
                    return;
                }
                // Fast-forwards a branch that is not checked out to its upstream (GitBranchesUpdater).
                run_and_refresh(
                    { QStringLiteral("fetch"), QStringLiteral("."), branch + QStringLiteral("@{upstream}:") + branch });
            });
    connect(expand, &QAbstractButton::clicked, m_branches, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_branches, &QTreeWidget::collapseAll);
    connect(create, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString from = selected_branch();
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Create New Branch"), tr("New branch name:"),
                                                           QLineEdit::Normal, QString(), &ok);
                if (ok && !name.trimmed().isEmpty())
                {
                    QStringList args { QStringLiteral("checkout"), QStringLiteral("-b"), name.trimmed() };
                    if (!from.isEmpty() && from != QLatin1String("HEAD"))
                    {
                        args << from;
                    }
                    run_and_refresh(args);
                }
            });
    connect(remove, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString branch = selected_branch();
                if (m_local_branches.contains(branch) && branch != m_git->current_branch())
                {
                    run_and_refresh({ QStringLiteral("branch"), QStringLiteral("-d"), branch });
                }
                else if (m_remote_branches.contains(branch))
                {
                    run_and_refresh({ QStringLiteral("push"), branch.section(QLatin1Char('/'), 0, 0),
                                      QStringLiteral("--delete"), branch.section(QLatin1Char('/'), 1) });
                }
                else if (m_tags.contains(branch))
                {
                    run_and_refresh({ QStringLiteral("tag"), QStringLiteral("-d"), branch });
                }
            });
    connect(compare, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString branch = selected_branch();
                if (branch.isEmpty())
                {
                    return;
                }
                m_git->run(
                    { QStringLiteral("diff"), QStringLiteral("HEAD...") + branch },
                    [this, branch](int, const QString& diff)
                    { show_unified_diff_dialog(this, tr("Compare %1 with Current").arg(branch), diff); }, false);
            });
    connect(m_mine_button, &QAbstractButton::toggled, this,
            [this](bool on)
            {
                m_show_my_branches = on;
                fill_branches();
            });
    connect(favorite, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString branch = selected_branch();
                if (branch.isEmpty() || branch == QLatin1String("HEAD") || m_tags.contains(branch))
                {
                    return;
                }
                const bool is_default = branch == QLatin1String("master") || branch == QLatin1String("main") ||
                                        branch == QLatin1String("origin/master") ||
                                        branch == QLatin1String("origin/main");
                const bool favored = m_favorites.contains(branch) || (is_default && !m_not_favorites.contains(branch));
                m_favorites.removeAll(branch);
                m_not_favorites.removeAll(branch);
                if (favored && is_default)
                {
                    m_not_favorites.append(branch);
                }
                else if (!favored)
                {
                    m_favorites.append(branch);
                }
                save_settings();
                fill_branches();
            });
    connect(locate, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString branch = selected_branch();
                if (!branch.isEmpty())
                {
                    go_to_ref(branch);
                }
            });
    connect(settings, &QAbstractButton::clicked, this,
            [this, settings]()
            {
                // Git.Log.Branches.Settings: "On Single Click" options, then the grouping options.
                const auto toggle = [this](const QString& text, bool& value, bool refill)
                {
                    list_popup_item_t item;
                    item.text = text;
                    item.checked = value;
                    item.on_triggered = [this, &value, refill]()
                    {
                        value = !value;
                        save_settings();
                        if (refill)
                        {
                            fill_branches();
                        }
                    };
                    return item;
                };
                std::vector<list_popup_item_t> items;
                items.push_back(list_popup_item_t::make_separator(tr("On Single Click")));
                items.push_back(toggle(tr("Update Branch Filter"), m_filter_on_selection, false));
                items.push_back(toggle(tr("Navigate Log to Branch Head"), m_navigate_on_selection, false));
                items.push_back(list_popup_item_t::make_separator());
                items.push_back(toggle(tr("Group by Directory"), m_branches_by_directory, true));
                list_popup_item_t repository;
                repository.text = tr("Group by Repository");
                repository.enabled = false;
                items.push_back(repository);
                items.push_back(toggle(tr("Show Tags"), m_show_tags, true));
                auto* popup = new c_list_popup(tr("Branches Pane Settings"), std::move(items), true, this);
                popup->show_at(settings->mapToGlobal(QPoint(settings->width(), 0)));
            });
    connect(m_branch_search, &QLineEdit::textChanged, this, [this]() { fill_branches(); });
    connect(m_branches, &QWidget::customContextMenuRequested, this, &c_git_log_view::show_branch_menu);
    connect(m_branches, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem* item)
            {
                const QString branch = item->data(0, k_branch_role).toString();
                if (branch.isEmpty())
                {
                    return;
                }
                if (m_filter_on_selection)
                {
                    set_filter_values(0, branch == QLatin1String("HEAD") ? QStringList() : QStringList { branch });
                }
                if (m_navigate_on_selection)
                {
                    go_to_ref(branch);
                }
            });
    connect(m_branches, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                // BranchesDashboardTreeController: a double click filters the log by the branch.
                const QString branch = item->data(0, k_branch_role).toString();
                if (!branch.isEmpty())
                {
                    set_filter_values(0, QStringList { branch });
                }
            });
    return panel;
}

QWidget* c_git_log_view::build_log_panel()
{
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Filter toolbar: text field, filter popups and the right corner actions (VcsLogClassicFilterUi, MainFrame).
    auto* toolbar = new QWidget(panel);
    toolbar->setFixedHeight(k_toolbar_height);
    auto* bar = new QHBoxLayout(toolbar);
    bar->setContentsMargins(8, 0, 6, 0);
    bar->setSpacing(2);

    m_filter = new QLineEdit(toolbar);
    m_filter->setPlaceholderText(tr("Text or hash"));
    m_filter->setToolTip(tr("Filter by Commit Message or Hashes"));
    m_filter->setClearButtonEnabled(true);
    m_filter->addAction(c_icon_painter::svg_icon(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_filter->setFixedWidth(260);
    m_filter->setTextMargins(0, 0, 44, 0);
    auto* inline_bar = new QWidget(m_filter);
    auto* inline_layout = new QHBoxLayout(inline_bar);
    inline_layout->setContentsMargins(0, 0, 0, 0);
    inline_layout->setSpacing(0);
    m_regex = new c_action_button(QStringLiteral("regex"), tr("Regex"), QString(), inline_bar);
    m_match_case = new c_action_button(QStringLiteral("match_case"), tr("Match Case"), QString(), inline_bar);
    for (c_action_button* toggle : { m_regex, m_match_case })
    {
        toggle->setCheckable(true);
        toggle->setFixedSize(20, 20);
        inline_layout->addWidget(toggle);
    }
    m_filter->installEventFilter(this);
    bar->addWidget(m_filter);
    bar->addSpacing(6);

    const QString labels[4] = { tr("Branch"), tr("User"), tr("Date"), tr("Paths") };
    for (int kind = 0; kind < 4; ++kind)
    {
        auto* button = new c_flat_button(e_icon::none, labels[kind], e_button_style::ghost, toolbar);
        button->set_chevron(true);
        button->set_padding(6);
        button->set_text_color(&palette_t::text);
        bar->addWidget(button);
        m_filter_buttons[kind] = button;
        // FilterComponent: the clear button shown while a value is set.
        auto* clear = new c_action_button(QStringLiteral("close_small"), tr("Clear"), QString(), toolbar);
        clear->setFixedSize(16, 16);
        clear->hide();
        bar->addWidget(clear);
        m_filter_clear[kind] = clear;
        connect(button, &QAbstractButton::clicked, this, [this, kind]() { show_filter_popup(kind); });
        connect(clear, &QAbstractButton::clicked, this,
                [this, kind]()
                {
                    if (kind == 2)
                    {
                        m_date_after = QDate();
                        m_date_before = QDate();
                        update_filter_buttons();
                        reload_log();
                        return;
                    }
                    set_filter_values(kind, {});
                });
    }
    bar->addStretch(1);

    // Vcs.Log.Toolbar.RightCorner: Refresh, Vcs.Log.Toolbar (Cherry-Pick), View Options, Go To Hash/Branch/Tag.
    auto* corner = new c_action_toolbar(Qt::Horizontal, toolbar);
    corner->set_button_gaps(2, 1);
    c_action_button* refresh = corner->add_action(QStringLiteral("refresh"), tr("Refresh"), QStringLiteral("Ctrl+F5"));
    c_action_button* cherry_pick = corner->add_action(QStringLiteral("cherry_pick"), tr("Cherry-Pick"));
    c_action_button* options = corner->add_action(QStringLiteral("view_options"), tr("View Options"));
    options->set_dropdown(true);
    c_action_button* go_to =
        corner->add_action(QStringLiteral("find"), tr("Go To Hash/Branch/Tag"), QStringLiteral("Ctrl+F"));
    bar->addWidget(corner);
    layout->addWidget(toolbar);

    m_model = new c_log_table_model(this);
    m_table = new QTableView(panel);
    m_table->setModel(m_model);
    m_table->setItemDelegate(new c_log_delegate(m_model, m_table));
    m_table->setShowGrid(false);
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->setMouseTracking(true);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->viewport()->installEventFilter(this);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->verticalHeader()->setDefaultSectionSize(std::max(22, m_table->fontMetrics().height() + 8));
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // The reference header is invisible; the column borders stay draggable inside the rows (eventFilter()).
    m_table->horizontalHeader()->setFixedHeight(0);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(e_subject, QHeaderView::Stretch);
    m_table->setColumnWidth(e_author, 140);
    m_table->setColumnWidth(e_date, 130);
    m_table->setColumnWidth(e_hash, 80);
    m_table->setColumnHidden(e_hash, !m_show_hash);
    on_theme_changed(
        m_table,
        [this]()
        {
            m_table->setStyleSheet(
                QStringLiteral("QTableView { background: %1; border: none; }").arg(get_palette().island_bg.name()));
        });
    layout->addWidget(m_table, 1);

    m_empty = new QLabel(tr("No commits matching filters"), m_table->viewport());
    m_empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(m_empty, [this]()
                     { m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    m_empty->hide();

    connect(m_table->verticalScrollBar(), &QScrollBar::valueChanged, this,
            [this](int value)
            {
                if (value + k_load_ahead * 22 >= m_table->verticalScrollBar()->maximum())
                {
                    load_more();
                }
            });
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &c_git_log_view::update_selection_details);
    connect(m_table, &QWidget::customContextMenuRequested, this, &c_git_log_view::show_commit_menu);

    // Text filter: applied after a short pause like the reference text field.
    auto* text_timer = new QTimer(this);
    text_timer->setSingleShot(true);
    text_timer->setInterval(300);
    connect(text_timer, &QTimer::timeout, this, &c_git_log_view::reload_log);
    connect(m_filter, &QLineEdit::textChanged, text_timer, qOverload<>(&QTimer::start));
    connect(m_regex, &QAbstractButton::toggled, this, &c_git_log_view::reload_log);
    connect(m_match_case, &QAbstractButton::toggled, this, &c_git_log_view::reload_log);

    connect(refresh, &QAbstractButton::clicked, this, &c_git_log_view::reload);
    connect(cherry_pick, &QAbstractButton::clicked, this,
            [this]()
            {
                QStringList hashes;
                for (const int row : selected_rows())
                {
                    hashes.prepend(m_model->commit(row).hash);
                }
                if (!hashes.isEmpty())
                {
                    run_and_refresh(QStringList { QStringLiteral("cherry-pick") } + hashes);
                }
            });
    connect(go_to, &QAbstractButton::clicked, this,
            [this]()
            {
                bool ok = false;
                const QString text =
                    QInputDialog::getText(this, tr("Go To Hash/Branch/Tag"), tr("Enter hash or branch/tag name:"),
                                          QLineEdit::Normal, QString(), &ok);
                if (ok && !text.trimmed().isEmpty())
                {
                    go_to_ref(text.trimmed());
                }
            });
    connect(options, &QAbstractButton::clicked, this, &c_git_log_view::show_view_options);
    return panel;
}

QWidget* c_git_log_view::build_changes_panel()
{
    m_right_splitter = make_splitter(Qt::Vertical, this);

    m_changes_panel = new QWidget(m_right_splitter);
    auto* layout = new QVBoxLayout(m_changes_panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    // Vcs.Log.ChangesBrowser.Toolbar: Show Diff, Vcs.RepositoryChangesBrowserToolbar (Revert Selected Changes, Show
    // History for Revision), then View Options and the tree expander.
    auto* toolbar = new c_action_toolbar(Qt::Horizontal, m_changes_panel);
    toolbar->set_button_gaps(2, 1);
    toolbar->setFixedHeight(k_toolbar_height);
    toolbar->setContentsMargins(6, 0, 6, 0);
    c_action_button* diff = toolbar->add_action(QStringLiteral("diff"), tr("Show Diff"), QStringLiteral("Ctrl+D"));
    c_action_button* revert = toolbar->add_action(QStringLiteral("revert"), tr("Revert Selected Changes"));
    c_action_button* history = toolbar->add_action(QStringLiteral("history"), tr("Show History for Revision"));
    toolbar->add_separator();
    c_action_button* group = toolbar->add_action(QStringLiteral("view_options"), tr("View Options"));
    group->set_dropdown(true);
    c_action_button* expand = toolbar->add_action(QStringLiteral("expand_all"), tr("Expand All"));
    c_action_button* collapse = toolbar->add_action(QStringLiteral("collapse_all"), tr("Collapse All"));
    layout->addWidget(toolbar);

    m_changes = new QTreeWidget(m_changes_panel);
    style_tree(m_changes);
    m_changes->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(m_changes, 1);
    m_right_splitter->addWidget(m_changes_panel);

    m_details = new QTextBrowser(m_right_splitter);
    m_details->setFrameShape(QFrame::NoFrame);
    m_details->setOpenLinks(false);
    m_details->document()->setDocumentMargin(0);
    on_theme_changed(m_details,
                     [this]()
                     {
                         m_details->setStyleSheet(
                             QStringLiteral("QTextBrowser { background: %1; color: %2; padding: 10px 14px; }")
                                 .arg(get_palette().island_bg.name(), get_palette().text.name()));
                         render_details();
                     });
    m_right_splitter->addWidget(m_details);
    m_right_splitter->setStretchFactor(0, 7);
    m_right_splitter->setStretchFactor(1, 3);
    m_right_splitter->setSizes({ 700, 300 });

    connect(m_details, &QTextBrowser::anchorClicked, this,
            [this](const QUrl& url)
            {
                if (url.toString() == QLatin1String("branches:all"))
                {
                    m_details_all_branches = !m_details_all_branches;
                    render_details();
                }
                else if (url.scheme() == QLatin1String("commit"))
                {
                    go_to_ref(url.path());
                }
            });
    connect(m_changes, &QTreeWidget::itemDoubleClicked, this, &c_git_log_view::open_change_diff);
    connect(m_changes, &QTreeWidget::currentItemChanged, this, &c_git_log_view::update_diff_preview);
    connect(diff, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_changes->currentItem())
                {
                    open_change_diff(m_changes->currentItem());
                }
            });
    connect(revert, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_changes->currentItem();
                if (item && !item->data(0, k_path_role).toString().isEmpty())
                {
                    // Applies the reverse of the selected change to the working tree.
                    m_git->run(
                        { QStringLiteral("diff"), item->data(0, k_base_role).toString(),
                          item->data(0, k_hash_role).toString(), QStringLiteral("--"),
                          item->data(0, k_path_role).toString() },
                        [this](int, const QString& patch)
                        {
                            QTemporaryFile file;
                            if (!file.open())
                            {
                                return;
                            }
                            file.write(patch.toUtf8());
                            file.close();
                            file.setAutoRemove(false);
                            const QString name = file.fileName();
                            m_git->run({ QStringLiteral("apply"), QStringLiteral("-R"), name },
                                       [this, name](int, const QString&)
                                       {
                                           QFile::remove(name);
                                           m_git->refresh();
                                       });
                        },
                        false);
                }
            });
    connect(history, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_changes->currentItem();
                const QString path = item ? item->data(0, k_path_role).toString() : QString();
                if (!path.isEmpty())
                {
                    set_filter_values(3, QStringList { path });
                }
            });
    connect(group, &QAbstractButton::clicked, this,
            [this, group]()
            {
                // Vcs.Log.ChangesBrowser.PresentationSettings: Group By, then the layout configuration.
                const auto toggle = [this](const QString& text, bool& value, std::function<void()> apply)
                {
                    list_popup_item_t item;
                    item.text = text;
                    item.checked = value;
                    item.on_triggered = [this, &value, apply]()
                    {
                        value = !value;
                        save_settings();
                        apply();
                    };
                    return item;
                };
                std::vector<list_popup_item_t> items;
                items.push_back(list_popup_item_t::make_separator(tr("Group By")));
                items.push_back(
                    toggle(tr("Directory"), m_group_by_directory, [this]() { update_selection_details(); }));
                items.push_back(list_popup_item_t::make_separator(tr("Layout")));
                items.push_back(toggle(tr("Show Details"), m_show_details, [this]() { update_layout(); }));
                items.push_back(toggle(tr("Show Diff Preview"), m_diff_preview, [this]() { update_layout(); }));
                list_popup_item_t location;
                location.text = tr("Diff Preview Location");
                location.enabled = m_diff_preview;
                location.children = [this]()
                {
                    std::vector<list_popup_item_t> sides;
                    for (const bool right : { false, true })
                    {
                        list_popup_item_t side;
                        side.text = right ? tr("Right") : tr("Bottom");
                        side.checked = m_diff_preview_right == right;
                        side.on_triggered = [this, right]()
                        {
                            m_diff_preview_right = right;
                            save_settings();
                            update_layout();
                        };
                        sides.push_back(side);
                    }
                    return sides;
                };
                items.push_back(location);
                auto* popup = new c_list_popup(QString(), std::move(items), true, this);
                popup->show_at(group->mapToGlobal(QPoint(0, group->height())));
            });
    connect(expand, &QAbstractButton::clicked, m_changes, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_changes, &QTreeWidget::collapseAll);
    return m_right_splitter;
}

void c_git_log_view::load_settings()
{
    QFile file(m_git->root() + QStringLiteral("/.tside/vcs_log.json"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    const auto flag = [&json](const char* key, bool& value)
    {
        const QJsonValue item = json.value(QLatin1String(key));
        if (item.isBool())
        {
            value = item.toBool();
        }
    };
    flag("show_hash", m_show_hash);
    flag("show_author", m_show_author);
    flag("show_date", m_show_date);
    flag("compact_references", m_compact_refs);
    flag("tag_names", m_tag_names);
    flag("long_edges", m_long_edges);
    flag("commit_timestamp", m_commit_date);
    flag("labels_left", m_labels_left);
    flag("highlight_my_commits", m_highlight_mine);
    flag("highlight_merge_commits", m_highlight_merges);
    flag("highlight_current_branch", m_highlight_current);
    flag("show_details", m_show_details);
    flag("show_diff_preview", m_diff_preview);
    flag("diff_preview_right", m_diff_preview_right);
    flag("group_by_directory", m_group_by_directory);
    flag("show_branches", m_branches_visible);
    flag("branches_group_by_directory", m_branches_by_directory);
    flag("branches_show_tags", m_show_tags);
    flag("branches_filter_on_selection", m_filter_on_selection);
    flag("branches_navigate_on_selection", m_navigate_on_selection);
    const auto list = [&json](const char* key)
    {
        QStringList values;
        for (const QJsonValue& value : json.value(QLatin1String(key)).toArray())
        {
            values.append(value.toString());
        }
        return values;
    };
    m_favorites = list("favorite_branches");
    m_not_favorites = list("not_favorite_branches");
    const char* recent_keys[4] = { "recent_branch_filters", "recent_user_filters", "", "recent_path_filters" };
    for (int kind = 0; kind < 4; ++kind)
    {
        m_recent[kind].clear();
        for (const QJsonValue& group : json.value(QLatin1String(recent_keys[kind])).toArray())
        {
            QStringList values;
            for (const QJsonValue& value : group.toArray())
            {
                values.append(value.toString());
            }
            m_recent[kind].append(values);
        }
    }
}

void c_git_log_view::save_settings() const
{
    if (m_git->root().isEmpty())
    {
        return;
    }
    QJsonObject json;
    json.insert(QStringLiteral("show_hash"), m_show_hash);
    json.insert(QStringLiteral("show_author"), m_show_author);
    json.insert(QStringLiteral("show_date"), m_show_date);
    json.insert(QStringLiteral("compact_references"), m_compact_refs);
    json.insert(QStringLiteral("tag_names"), m_tag_names);
    json.insert(QStringLiteral("long_edges"), m_long_edges);
    json.insert(QStringLiteral("commit_timestamp"), m_commit_date);
    json.insert(QStringLiteral("labels_left"), m_labels_left);
    json.insert(QStringLiteral("highlight_my_commits"), m_highlight_mine);
    json.insert(QStringLiteral("highlight_merge_commits"), m_highlight_merges);
    json.insert(QStringLiteral("highlight_current_branch"), m_highlight_current);
    json.insert(QStringLiteral("show_details"), m_show_details);
    json.insert(QStringLiteral("show_diff_preview"), m_diff_preview);
    json.insert(QStringLiteral("diff_preview_right"), m_diff_preview_right);
    json.insert(QStringLiteral("group_by_directory"), m_group_by_directory);
    json.insert(QStringLiteral("show_branches"), m_branches_visible);
    json.insert(QStringLiteral("branches_group_by_directory"), m_branches_by_directory);
    json.insert(QStringLiteral("branches_show_tags"), m_show_tags);
    json.insert(QStringLiteral("branches_filter_on_selection"), m_filter_on_selection);
    json.insert(QStringLiteral("branches_navigate_on_selection"), m_navigate_on_selection);
    json.insert(QStringLiteral("favorite_branches"), QJsonArray::fromStringList(m_favorites));
    json.insert(QStringLiteral("not_favorite_branches"), QJsonArray::fromStringList(m_not_favorites));
    const char* recent_keys[4] = { "recent_branch_filters", "recent_user_filters", "", "recent_path_filters" };
    for (int kind = 0; kind < 4; ++kind)
    {
        if (kind == 2)
        {
            continue;
        }
        QJsonArray groups;
        for (const QStringList& values : m_recent[kind])
        {
            groups.append(QJsonArray::fromStringList(values));
        }
        json.insert(QLatin1String(recent_keys[kind]), groups);
    }
    QDir().mkpath(m_git->root() + QStringLiteral("/.tside"));
    QFile file(m_git->root() + QStringLiteral("/.tside/vcs_log.json"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(QJsonDocument(json).toJson());
    }
}

void c_git_log_view::set_branches_visible(bool visible)
{
    m_branches_visible = visible;
    m_branches_panel->setVisible(visible);
    m_branches_bar->setVisible(visible);
    m_branches_stripe->setVisible(!visible);
    save_settings();
}

void c_git_log_view::update_layout()
{
    m_details->setVisible(m_show_details);
    m_preview_splitter->setOrientation(m_diff_preview_right ? Qt::Horizontal : Qt::Vertical);
    m_preview->setVisible(m_diff_preview);
    m_table->setColumnHidden(e_author, !m_show_author);
    m_table->setColumnHidden(e_date, !m_show_date);
    m_table->setColumnHidden(e_hash, !m_show_hash);
    m_model->compact_refs = m_compact_refs;
    m_model->tag_names = m_tag_names;
    m_model->labels_left = m_labels_left;
    m_model->commit_date = m_commit_date;
    m_model->highlight_current = m_highlight_current;
    m_model->highlight_merges = m_highlight_merges;
    m_model->highlight_mine = m_highlight_mine;
    m_model->author_visible = m_show_author;
    m_table->viewport()->update();
    if (m_diff_preview)
    {
        update_diff_preview();
    }
}

bool c_git_log_view::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_filter && event->type() == QEvent::Resize)
    {
        QWidget* inline_bar = m_regex->parentWidget();
        inline_bar->adjustSize();
        const int clear = m_filter->text().isEmpty() ? 0 : 20;
        inline_bar->move(m_filter->width() - inline_bar->width() - 4 - clear,
                         (m_filter->height() - inline_bar->height()) / 2);
    }
    if (watched != m_table->viewport())
    {
        return QWidget::eventFilter(watched, event);
    }
    // Column borders of the invisible header (the reference InvisibleResizableHeader): a 3 px zone left of each
    // visible column after the subject resizes the column before it.
    const auto border_column = [this](int x)
    {
        for (int column = e_author; column < e_column_count; ++column)
        {
            if (m_table->isColumnHidden(column))
            {
                continue;
            }
            if (std::abs(m_table->columnViewportPosition(column) - x) <= 3)
            {
                return column;
            }
        }
        return -1;
    };
    switch (event->type())
    {
    case QEvent::MouseMove:
    {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const QPoint pos = mouse->position().toPoint();
        if (m_resize_column >= 0)
        {
            m_table->setColumnWidth(m_resize_column, std::max(30, m_resize_start_width - (pos.x() - m_resize_start_x)));
            return true;
        }
        m_table->viewport()->setCursor(border_column(pos.x()) >= 0 ? Qt::SplitHCursor : Qt::ArrowCursor);
        const int row = m_table->rowAt(pos.y());
        if (row != m_model->hovered_row)
        {
            m_model->hovered_row = row;
            m_table->viewport()->update();
        }
        break;
    }
    case QEvent::MouseButtonPress:
    {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const int column = mouse->button() == Qt::LeftButton ? border_column(mouse->position().toPoint().x()) : -1;
        if (column >= 0)
        {
            // Dragging the left border of a metadata column changes its width (the subject column stretches).
            m_resize_column = column;
            m_resize_start_x = mouse->position().toPoint().x();
            m_resize_start_width = m_table->columnWidth(column);
            return true;
        }
        break;
    }
    case QEvent::MouseButtonRelease:
        if (m_resize_column >= 0)
        {
            m_resize_column = -1;
            return true;
        }
        break;
    case QEvent::Leave:
        m_model->hovered_row = -1;
        m_table->viewport()->update();
        break;
    case QEvent::Resize:
        m_empty->setGeometry(m_table->viewport()->rect());
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void c_git_log_view::show_page(int page)
{
    m_stack->setCurrentIndex(page);
}

void c_git_log_view::reload()
{
    if (!m_git->is_repository())
    {
        ++m_generation;
        m_model->clear();
        m_branches->clear();
        m_changes->clear();
        m_details->clear();
        return;
    }
    if (property("settings_root").toString() != m_git->root())
    {
        setProperty("settings_root", m_git->root());
        load_settings();
        m_branches_panel->setVisible(m_branches_visible);
        m_branches_bar->setVisible(m_branches_visible);
        m_branches_stripe->setVisible(!m_branches_visible);
        update_layout();
    }
    QPointer<c_git_log_view> self(this);
    m_git->run(
        { QStringLiteral("config"), QStringLiteral("user.name") },
        [self](int, const QString& output)
        {
            if (self)
            {
                self->m_me_name = output.trimmed();
                self->m_model->me_name = self->m_me_name;
            }
        },
        false);
    m_git->run(
        { QStringLiteral("config"), QStringLiteral("user.email") },
        [self](int, const QString& output)
        {
            if (self)
            {
                self->m_me_email = output.trimmed();
                self->m_model->me_email = self->m_me_email;
                self->m_table->viewport()->update();
            }
        },
        false);
    reload_branches();
}

void c_git_log_view::update_filter_buttons()
{
    // FilterComponent: "Name: value"; several values are joined (VcsLogUtil displayableText with 40 characters).
    const auto values_text = [this](QStringList values)
    {
        for (QString& value : values)
        {
            value = value == QLatin1String("*") ? tr("me") : value;
        }
        QString text = values.join(QStringLiteral(", "));
        if (text.size() > 40)
        {
            text = text.left(39) + QChar(0x2026);
        }
        return text;
    };
    const QString labels[4] = { tr("Branch"), tr("User"), tr("Date"), tr("Paths") };
    QString values[4] = { values_text(m_branch_filter), values_text(m_user_filter), QString(),
                          values_text(m_path_filter) };
    if (m_date_after.isValid())
    {
        values[2] = tr("Since %1").arg(m_date_after.toString(QStringLiteral("dd.MM.yy")));
    }
    else if (m_date_before.isValid())
    {
        values[2] = tr("Until %1").arg(m_date_before.toString(QStringLiteral("dd.MM.yy")));
    }
    for (int kind = 0; kind < 4; ++kind)
    {
        m_filter_buttons[kind]->setText(
            values[kind].isEmpty() ? labels[kind] : QStringLiteral("%1: %2").arg(labels[kind], values[kind]));
        m_filter_buttons[kind]->set_chevron(values[kind].isEmpty());
        m_filter_buttons[kind]->updateGeometry();
        m_filter_clear[kind]->setVisible(!values[kind].isEmpty());
    }
}

void c_git_log_view::set_filter_values(int kind, const QStringList& values)
{
    QStringList& filter = kind == 0 ? m_branch_filter : kind == 1 ? m_user_filter : m_path_filter;
    if (filter == values)
    {
        return;
    }
    filter = values;
    if (!values.isEmpty())
    {
        // MultipleValueFilterPopupComponent.rememberValuesInSettings(): the five most recent groups.
        m_recent[kind].removeAll(values);
        m_recent[kind].prepend(values);
        while (m_recent[kind].size() > 5)
        {
            m_recent[kind].removeLast();
        }
        save_settings();
    }
    update_filter_buttons();
    reload_log();
}

void c_git_log_view::show_filter_popup(int kind)
{
    c_flat_button* button = m_filter_buttons[kind];
    std::vector<list_popup_item_t> items;
    const auto action = [](const QString& text, std::function<void()> run)
    {
        list_popup_item_t item;
        item.text = text;
        item.on_triggered = std::move(run);
        return item;
    };
    const auto values_item = [this, kind, action](const QStringList& values, const QString& text = QString())
    {
        QStringList shown = values;
        for (QString& value : shown)
        {
            value = value == QLatin1String("*") ? tr("me") : value;
        }
        return action(text.isEmpty() ? shown.join(QStringLiteral(", ")) : text,
                      [this, kind, values]() { set_filter_values(kind, values); });
    };
    const auto recent = [this, kind, &items, &values_item]()
    {
        if (m_recent[kind].isEmpty())
        {
            return;
        }
        items.push_back(list_popup_item_t::make_separator(tr("Recent")));
        for (const QStringList& values : m_recent[kind])
        {
            items.push_back(values_item(values));
        }
        items.push_back(list_popup_item_t::make_separator());
    };
    switch (kind)
    {
    case 0:
    {
        // BranchFilterPopupComponent: Select…, HEAD, Recent, favorites, then Local / Remote / Tags.
        items.push_back(
            action(tr("Select…"),
                   [this, button]()
                   {
                       QStringList values = m_branch_filter;
                       if (edit_filter_values(button, values, m_local_branches + m_remote_branches + m_tags))
                       {
                           set_filter_values(0, values);
                       }
                   }));
        items.push_back(values_item({ QStringLiteral("HEAD") }));
        if (!m_recent[0].isEmpty())
        {
            list_popup_item_t recent_group;
            recent_group.text = tr("Recent");
            recent_group.children = [this, values_item]()
            {
                std::vector<list_popup_item_t> rows;
                for (const QStringList& values : m_recent[0])
                {
                    rows.push_back(values_item(values));
                }
                return rows;
            };
            items.push_back(recent_group);
        }
        QStringList favorites;
        for (const QString& branch : m_local_branches + m_remote_branches)
        {
            const bool is_default = branch == QLatin1String("master") || branch == QLatin1String("main") ||
                                    branch == QLatin1String("origin/master") || branch == QLatin1String("origin/main");
            if (m_favorites.contains(branch) || (is_default && !m_not_favorites.contains(branch)))
            {
                favorites.append(branch);
            }
        }
        if (favorites.size() > 1)
        {
            items.push_back(values_item(favorites, tr("Favorites")));
        }
        for (const QString& branch : favorites)
        {
            items.push_back(values_item({ branch }));
        }
        items.push_back(list_popup_item_t::make_separator());
        const auto group = [values_item](const QString& text, const QStringList& names)
        {
            list_popup_item_t item;
            item.text = text;
            item.children = [values_item, names]()
            {
                std::vector<list_popup_item_t> rows;
                for (const QString& name : names)
                {
                    rows.push_back(values_item({ name }));
                }
                return rows;
            };
            return item;
        };
        if (!m_local_branches.isEmpty())
        {
            items.push_back(group(tr("Local"), m_local_branches));
        }
        QMap<QString, QStringList> remotes;
        for (const QString& branch : m_remote_branches)
        {
            remotes[branch.section(QLatin1Char('/'), 0, 0)].append(branch);
        }
        for (auto it = remotes.cbegin(); it != remotes.cend(); ++it)
        {
            items.push_back(group(it.key(), it.value()));
        }
        if (!m_tags.isEmpty())
        {
            items.push_back(group(tr("Tags"), m_tags));
        }
        break;
    }
    case 1:
    {
        // UserFilterPopupComponent: Select…, me, Recent, then the speed search list of all users.
        items.push_back(action(tr("Select…"),
                               [this, button]()
                               {
                                   QStringList values = m_user_filter;
                                   if (edit_filter_values(button, values, QStringList { tr("me") } + m_authors))
                                   {
                                       values.replaceInStrings(QRegularExpression(QStringLiteral("^me$")),
                                                               QStringLiteral("*"));
                                       set_filter_values(1, values);
                                   }
                               }));
        if (!m_me_name.isEmpty())
        {
            items.push_back(values_item({ QStringLiteral("*") }));
        }
        recent();
        QStringList authors = m_authors;
        authors.sort(Qt::CaseInsensitive);
        for (const QString& author : authors)
        {
            items.push_back(values_item({ author }));
        }
        break;
    }
    case 2:
    {
        // DateFilterPopupComponent: Select…, Last 24 hours, Last 7 days.
        items.push_back(action(tr("Select…"),
                               [this]()
                               {
                                   if (select_period(this, m_date_after, m_date_before))
                                   {
                                       update_filter_buttons();
                                       reload_log();
                                   }
                               }));
        for (const int days : { 1, 7 })
        {
            items.push_back(action(days == 1 ? tr("Last 24 hours") : tr("Last 7 days"),
                                   [this, days]()
                                   {
                                       m_date_after = QDate::currentDate().addDays(-days);
                                       m_date_before = QDate();
                                       update_filter_buttons();
                                       reload_log();
                                   }));
        }
        break;
    }
    default:
    {
        // StructureFilterPopupComponent: Select… (EditPathsAction), Select in Tree…, Recent.
        items.push_back(action(tr("Select…"),
                               [this, button]()
                               {
                                   QStringList values = m_path_filter;
                                   if (edit_filter_values(button, values, {}))
                                   {
                                       set_filter_values(3, values);
                                   }
                               }));
        items.push_back(action(tr("Select in Tree…"),
                               [this]()
                               {
                                   QStringList values = m_path_filter;
                                   if (select_folders(this, m_git->root(), values))
                                   {
                                       set_filter_values(3, values);
                                   }
                               }));
        recent();
        break;
    }
    }
    while (!items.empty() && items.back().separator)
    {
        items.pop_back();
    }
    auto* popup = new c_list_popup(QString(), std::move(items), false, this);
    popup->show_at(button->mapToGlobal(QPoint(0, button->height())));
}

void c_git_log_view::show_view_options()
{
    // Vcs.Log.PresentationSettings: "Show" options and columns, then the "Highlight" options.
    const auto toggle = [this](const QString& text, bool& value)
    {
        list_popup_item_t item;
        item.text = text;
        item.checked = value;
        item.on_triggered = [this, &value]()
        {
            const bool relayout = &value == &m_long_edges;
            value = !value;
            save_settings();
            update_layout();
            if (relayout)
            {
                m_model->long_edges = m_long_edges;
                reload_log();
            }
        };
        return item;
    };
    std::vector<list_popup_item_t> items;
    items.push_back(list_popup_item_t::make_separator(tr("Show")));
    items.push_back(toggle(tr("Compact References View"), m_compact_refs));
    items.push_back(toggle(tr("Tag Names"), m_tag_names));
    items.push_back(toggle(tr("Long Edges"), m_long_edges));
    items.push_back(toggle(tr("Commit Timestamp"), m_commit_date));
    items.push_back(toggle(tr("References on the Left"), m_labels_left));
    list_popup_item_t columns;
    columns.text = tr("Columns");
    columns.children = [this, toggle]()
    {
        std::vector<list_popup_item_t> rows;
        rows.push_back(toggle(tr("Author"), m_show_author));
        rows.push_back(toggle(tr("Date"), m_show_date));
        rows.push_back(toggle(tr("Hash"), m_show_hash));
        return rows;
    };
    items.push_back(columns);
    items.push_back(list_popup_item_t::make_separator(tr("Highlight")));
    items.push_back(toggle(tr("My Commits"), m_highlight_mine));
    items.push_back(toggle(tr("Merge Commits"), m_highlight_merges));
    items.push_back(toggle(tr("Current Branch"), m_highlight_current));
    auto* popup = new c_list_popup(QString(), std::move(items), true, this);
    QWidget* anchor = qobject_cast<QWidget*>(sender());
    popup->show_at(anchor ? anchor->mapToGlobal(QPoint(0, anchor->height())) : QCursor::pos());
}

bool c_git_log_view::is_filtered() const
{
    return !m_filter->text().trimmed().isEmpty() || !m_user_filter.isEmpty() || m_date_after.isValid() ||
           m_date_before.isValid();
}

QStringList c_git_log_view::log_arguments() const
{
    QStringList args { QStringLiteral("log"), QStringLiteral("--date-order"), QStringLiteral("--decorate=full"),
                       QStringLiteral("--format=%H%x1f%P%x1f%an%x1f%ae%x1f%at%x1f%ct%x1f%D%x1f%s%x1e") };
    const QString text = m_filter->text().trimmed();
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]{4,40}$"));
    if (!text.isEmpty() && !hex.match(text).hasMatch())
    {
        args << QStringLiteral("--grep=") + text;
        args << (m_regex->isChecked() ? QStringLiteral("--extended-regexp") : QStringLiteral("--fixed-strings"));
        if (!m_match_case->isChecked())
        {
            args << QStringLiteral("--regexp-ignore-case");
        }
    }
    for (const QString& user : m_user_filter)
    {
        if (user == QLatin1String("*"))
        {
            args << QStringLiteral("--author=") +
                        QRegularExpression::escape(m_me_email.isEmpty() ? m_me_name : m_me_email);
        }
        else
        {
            args << QStringLiteral("--author=") + QRegularExpression::escape(user);
        }
    }
    if (m_date_after.isValid())
    {
        args << QStringLiteral("--since=") + m_date_after.toString(Qt::ISODate);
    }
    if (m_date_before.isValid())
    {
        args << QStringLiteral("--until=") + m_date_before.addDays(1).toString(Qt::ISODate);
    }
    if (!m_path_filter.isEmpty())
    {
        args << QStringLiteral("--parents");
    }
    if (m_branch_filter.isEmpty())
    {
        args << QStringLiteral("--all");
    }
    else
    {
        args << m_branch_filter;
    }
    if (!m_path_filter.isEmpty())
    {
        args << QStringLiteral("--") << m_path_filter;
    }
    return args;
}

void c_git_log_view::reload_log()
{
    ++m_generation;
    m_loaded = 0;
    m_loading = false;
    m_complete = false;
    m_model->clear();
    m_model->long_edges = m_long_edges;
    m_model->current_branch_filtered =
        m_branch_filter.size() == 1 &&
        (m_branch_filter.first() == QLatin1String("HEAD") || m_branch_filter.first() == m_git->current_branch());
    m_model->filtered_by_me = m_user_filter == QStringList { QStringLiteral("*") };
    m_empty->hide();
    m_full_parents.clear();
    if (!is_filtered())
    {
        load_more();
        return;
    }
    // FilteredController: the parents of the whole history connect the visible commits through hidden ones.
    QStringList args { QStringLiteral("rev-list"), QStringLiteral("--parents") };
    if (m_branch_filter.isEmpty())
    {
        args << QStringLiteral("--all");
    }
    else
    {
        args << m_branch_filter;
    }
    const int generation = m_generation;
    QPointer<c_git_log_view> self(this);
    m_git->run(
        args,
        [self, generation](int, const QString& output)
        {
            if (!self || generation != self->m_generation)
            {
                return;
            }
            for (const QString& line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            {
                QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                const QString hash = parts.takeFirst();
                self->m_full_parents.insert(hash, parts);
            }
            self->load_more();
        },
        false);
}

void c_git_log_view::load_more()
{
    if (m_loading || m_complete || !m_git->is_repository())
    {
        return;
    }
    m_loading = true;
    QStringList args = log_arguments();
    args.insert(1, QStringLiteral("--max-count=%1").arg(k_page_size));
    args.insert(1, QStringLiteral("--skip=%1").arg(m_loaded));
    const int generation = m_generation;
    QPointer<c_git_log_view> self(this);
    m_git->run(
        args,
        [self, generation](int code, const QString& output)
        {
            if (!self || generation != self->m_generation)
            {
                return;
            }
            self->m_loading = false;
            if (code != 0)
            {
                self->m_complete = true;
                self->m_empty->setVisible(self->m_model->rowCount() == 0);
                return;
            }
            self->append_commits(output);
        },
        false);
}

void c_git_log_view::append_commits(const QString& output)
{
    std::vector<log_commit_t> commits;
    int read = 0;
    const QString text = m_filter->text().trimmed();
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]{4,40}$"));
    const bool hash_filter = !text.isEmpty() && hex.match(text).hasMatch();
    for (const QString& record : output.split(QChar(0x1e), Qt::SkipEmptyParts))
    {
        const QStringList parts = record.trimmed().split(QChar(0x1f));
        if (parts.size() < 8)
        {
            continue;
        }
        ++read;
        log_commit_t commit;
        commit.hash = parts[0];
        commit.parents = parts[1].split(QLatin1Char(' '), Qt::SkipEmptyParts);
        commit.author = parts[2];
        commit.email = parts[3];
        commit.time = parts[4].toLongLong();
        commit.commit_time = parts[5].toLongLong();
        commit.subject = parts.mid(7).join(QChar(0x1f));
        for (QString ref : parts[6].split(QStringLiteral(", "), Qt::SkipEmptyParts))
        {
            if (ref.startsWith(QLatin1String("HEAD -> ")))
            {
                commit.refs.append({ QStringLiteral("HEAD"), e_log_ref_kind::head });
                ref = ref.mid(8);
            }
            if (ref == QLatin1String("HEAD"))
            {
                commit.refs.append({ ref, e_log_ref_kind::head });
            }
            else if (ref.startsWith(QLatin1String("refs/heads/")))
            {
                commit.refs.append({ ref.mid(11), e_log_ref_kind::local });
            }
            else if (ref.startsWith(QLatin1String("refs/remotes/")) && !ref.endsWith(QLatin1String("/HEAD")))
            {
                commit.refs.append({ ref.mid(13), e_log_ref_kind::remote });
            }
            else if (ref.startsWith(QLatin1String("tag: refs/tags/")))
            {
                commit.refs.append({ ref.mid(15), e_log_ref_kind::tag });
            }
        }
        if (!m_authors.contains(commit.author))
        {
            m_authors.append(commit.author);
        }
        if (hash_filter && !commit.hash.startsWith(text, Qt::CaseInsensitive) &&
            !commit.subject.contains(text, Qt::CaseInsensitive))
        {
            continue;
        }
        commits.push_back(std::move(commit));
    }
    m_loaded += read;
    m_complete = read < k_page_size;
    m_model->several_authors = m_authors.size() > 1;
    const bool first = m_model->rowCount() == 0;
    m_model->append(std::move(commits), m_head_hash, m_full_parents);
    m_empty->setVisible(m_complete && m_model->rowCount() == 0);
    if (first && m_model->rowCount() > 0)
    {
        m_table->selectRow(0);
    }
    // A hash filter scans the history on the client; keep reading until the view is filled.
    if (hash_filter && !m_complete && m_model->rowCount() < 100)
    {
        load_more();
    }
}

void c_git_log_view::reload_branches()
{
    QPointer<c_git_log_view> self(this);
    m_git->run(
        { QStringLiteral("for-each-ref"),
          QStringLiteral("--format=%(refname)%1f%(objectname)%1f%(upstream:short)%1f%(upstream:track)%1f%(HEAD)%1f%("
                         "authoremail)%1f%(*objectname)"),
          QStringLiteral("refs/heads"), QStringLiteral("refs/remotes"), QStringLiteral("refs/tags") },
        [self](int, const QString& output)
        {
            if (!self)
            {
                return;
            }
            self->m_refs_output = output;
            self->fill_branches();
            self->reload_log();
        },
        false);
}

void c_git_log_view::fill_branches()
{
    QSet<QString> collapsed;
    for (QTreeWidgetItemIterator it(m_branches); *it; ++it)
    {
        if ((*it)->childCount() > 0 && !(*it)->isExpanded())
        {
            collapsed.insert((*it)->data(0, Qt::UserRole + 20).toString());
        }
    }
    const QString selected = selected_branch();
    m_branches->clear();
    m_local_branches.clear();
    m_remote_branches.clear();
    m_tags.clear();
    m_my_branches.clear();
    m_model->upstreams.clear();
    const QString current = m_git->current_branch();
    const QString search = m_branch_search->text().trimmed();
    const QString my_email = QLatin1Char('<') + m_me_email + QLatin1Char('>');

    // BranchesTreeComponent: HEAD (Current Branch), Local, Remote with one node per remote, Tags.
    auto* head = new QTreeWidgetItem(m_branches);
    head->setText(0, tr("HEAD (Current Branch)"));
    head->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("current_branch_label")));
    head->setData(0, k_branch_role, QStringLiteral("HEAD"));
    auto* local = new QTreeWidgetItem(m_branches);
    local->setText(0, tr("Local"));
    local->setData(0, Qt::UserRole + 20, QStringLiteral("local"));
    auto* remote = new QTreeWidgetItem(m_branches);
    remote->setText(0, tr("Remote"));
    remote->setData(0, Qt::UserRole + 20, QStringLiteral("remote"));
    auto* tags = new QTreeWidgetItem(m_branches);
    tags->setText(0, tr("Tags"));
    tags->setData(0, Qt::UserRole + 20, QStringLiteral("tags"));
    QHash<QString, QTreeWidgetItem*> folders;

    // Group by Directory: "feature/a" sits in a "feature" folder.
    const auto parent_for = [&](QTreeWidgetItem* group, const QString& key, const QString& path) -> QTreeWidgetItem*
    {
        if (!m_branches_by_directory || !path.contains(QLatin1Char('/')))
        {
            return group;
        }
        QTreeWidgetItem* parent = group;
        QString folder_key = key;
        const QStringList parts = path.split(QLatin1Char('/'));
        for (int i = 0; i + 1 < parts.size(); ++i)
        {
            folder_key += QLatin1Char('/') + parts[i];
            QTreeWidgetItem*& folder = folders[folder_key];
            if (!folder)
            {
                folder = new QTreeWidgetItem(parent);
                folder->setText(0, parts[i]);
                folder->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
                folder->setData(0, Qt::UserRole + 20, folder_key);
            }
            parent = folder;
        }
        return parent;
    };
    const auto is_favorite = [this](const QString& name)
    {
        const bool is_default = name == QLatin1String("master") || name == QLatin1String("main") ||
                                name == QLatin1String("origin/master") || name == QLatin1String("origin/main");
        return m_favorites.contains(name) || (is_default && !m_not_favorites.contains(name));
    };
    const auto matches = [&search](const QString& name)
    { return search.isEmpty() || name.contains(search, Qt::CaseInsensitive); };

    for (const QString& line : m_refs_output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QStringList parts = line.split(QChar(0x1f));
        if (parts.size() < 7)
        {
            continue;
        }
        const QString& ref = parts[0];
        if (parts[4].trimmed() == QLatin1String("*"))
        {
            m_head_hash = parts[1];
        }
        const bool mine = !m_me_email.isEmpty() && parts[5] == my_email;
        if (ref.startsWith(QLatin1String("refs/heads/")))
        {
            const QString name = ref.mid(11);
            m_local_branches.append(name);
            if (!parts[2].isEmpty())
            {
                m_model->upstreams.insert(name, parts[2]);
            }
            if (mine)
            {
                m_my_branches.insert(name);
            }
            if (!matches(name) || (m_show_my_branches && !mine))
            {
                continue;
            }
            auto* item = new QTreeWidgetItem(parent_for(local, QStringLiteral("local"), name));
            item->setText(0, m_branches_by_directory ? name.section(QLatin1Char('/'), -1) : name);
            item->setData(0, k_branch_role, name);
            const bool favorite = is_favorite(name);
            item->setIcon(0, c_icon_painter::svg_icon(name == current
                                                          ? (favorite ? QStringLiteral("current_branch_favorite_label")
                                                                      : QStringLiteral("current_branch_label"))
                                                      : favorite ? QStringLiteral("star")
                                                                 : QStringLiteral("branch_label")));
            // The tracking state ("[ahead 1, behind 2]") as the reference incoming / outgoing counters.
            static const QRegularExpression ahead(QStringLiteral("ahead (\\d+)"));
            static const QRegularExpression behind(QStringLiteral("behind (\\d+)"));
            QStringList hint;
            const QRegularExpressionMatch behind_match = behind.match(parts[3]);
            const QRegularExpressionMatch ahead_match = ahead.match(parts[3]);
            if (behind_match.hasMatch())
            {
                hint << QStringLiteral("↙%1").arg(behind_match.captured(1));
            }
            if (ahead_match.hasMatch())
            {
                hint << QStringLiteral("↗%1").arg(ahead_match.captured(1));
            }
            if (!hint.isEmpty())
            {
                item->setData(0, k_hint_role, hint.join(QLatin1Char(' ')));
            }
            if (!parts[2].isEmpty())
            {
                item->setToolTip(0, tr("%1 → %2").arg(name, parts[2]));
            }
        }
        else if (ref.startsWith(QLatin1String("refs/remotes/")) && !ref.endsWith(QLatin1String("/HEAD")))
        {
            const QString name = ref.mid(13);
            m_remote_branches.append(name);
            if (mine)
            {
                m_my_branches.insert(name);
            }
            if (!matches(name) || (m_show_my_branches && !mine))
            {
                continue;
            }
            const QString remote_name = name.section(QLatin1Char('/'), 0, 0);
            QTreeWidgetItem*& group = folders[QStringLiteral("remote:") + remote_name];
            if (!group)
            {
                group = new QTreeWidgetItem(remote);
                group->setText(0, remote_name);
                group->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
                group->setData(0, Qt::UserRole + 20, QStringLiteral("remote:") + remote_name);
            }
            const QString branch = name.section(QLatin1Char('/'), 1);
            auto* item = new QTreeWidgetItem(parent_for(group, QStringLiteral("remote:") + remote_name, branch));
            item->setText(0, m_branches_by_directory ? branch.section(QLatin1Char('/'), -1) : branch);
            item->setData(0, k_branch_role, name);
            item->setIcon(0, c_icon_painter::svg_icon(is_favorite(name) ? QStringLiteral("star")
                                                                        : QStringLiteral("branch_label")));
        }
        else if (ref.startsWith(QLatin1String("refs/tags/")))
        {
            const QString name = ref.mid(10);
            m_tags.append(name);
            if (!m_show_tags || !matches(name) || m_show_my_branches)
            {
                continue;
            }
            auto* item = new QTreeWidgetItem(tags);
            item->setText(0, name);
            item->setData(0, k_branch_role, name);
            item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("tag")));
        }
    }
    local->setHidden(local->childCount() == 0);
    remote->setHidden(remote->childCount() == 0);
    tags->setHidden(tags->childCount() == 0);
    head->setHidden(!matches(head->text(0)) && !search.isEmpty());
    for (QTreeWidgetItemIterator it(m_branches); *it; ++it)
    {
        if ((*it)->childCount() > 0)
        {
            (*it)->setExpanded(!search.isEmpty() || !collapsed.contains((*it)->data(0, Qt::UserRole + 20).toString()));
        }
        if (!selected.isEmpty() && (*it)->data(0, k_branch_role).toString() == selected)
        {
            m_branches->setCurrentItem(*it);
        }
    }
}

QString c_git_log_view::selected_branch() const
{
    QTreeWidgetItem* item = m_branches ? m_branches->currentItem() : nullptr;
    return item ? item->data(0, k_branch_role).toString() : QString();
}

void c_git_log_view::run_and_refresh(const QStringList& args)
{
    QPointer<c_git_log_view> self(this);
    m_git->run(args,
               [self](int code, const QString& output)
               {
                   if (!self)
                   {
                       return;
                   }
                   if (code != 0 && !output.trimmed().isEmpty())
                   {
                       emit self->m_git->notification(output.trimmed(), true);
                   }
                   self->m_git->refresh();
               });
}

void c_git_log_view::show_branch_menu(const QPoint& pos)
{
    QTreeWidgetItem* item = m_branches->itemAt(pos);
    if (!item)
    {
        return;
    }
    m_branches->setCurrentItem(item);
    const QString name = item->data(0, k_branch_role).toString();
    if (name.isEmpty() || name == QLatin1String("HEAD"))
    {
        return;
    }
    const QString current = m_git->current_branch();
    const bool is_local = m_local_branches.contains(name);
    const bool is_remote = m_remote_branches.contains(name);
    const bool is_tag = m_tags.contains(name);
    const bool is_current = is_local && name == current;
    QMenu menu(this);
    // GitBranchPopupActions.LocalBranchActions / RemoteBranchActions / TagActions.
    if (!is_current)
    {
        menu.addAction(tr("Checkout"), this,
                       [this, name, is_remote]()
                       {
                           if (is_remote)
                           {
                               run_and_refresh({ QStringLiteral("checkout"), QStringLiteral("--track"), name });
                           }
                           else
                           {
                               run_and_refresh({ QStringLiteral("checkout"), name });
                           }
                       });
    }
    menu.addAction(
        is_current ? tr("New Branch from Current…") : tr("New Branch from '%1'…").arg(name), this,
        [this, name]()
        {
            bool ok = false;
            const QString branch = QInputDialog::getText(this, tr("Create New Branch"), tr("New branch name:"),
                                                         QLineEdit::Normal, QString(), &ok);
            if (ok && !branch.trimmed().isEmpty())
            {
                run_and_refresh({ QStringLiteral("checkout"), QStringLiteral("-b"), branch.trimmed(), name });
            }
        });
    if (!is_current && !is_tag)
    {
        menu.addAction(tr("Checkout and Rebase onto '%1'").arg(current), this,
                       [this, name, current]() { run_and_refresh({ QStringLiteral("rebase"), current, name }); });
    }
    if (!is_current)
    {
        menu.addSeparator();
        menu.addAction(
            tr("Compare with '%1'").arg(current), this,
            [this, name]()
            {
                m_git->run(
                    { QStringLiteral("diff"), QStringLiteral("HEAD...") + name }, [this, name](int, const QString& diff)
                    { show_unified_diff_dialog(this, tr("Compare %1 with Current").arg(name), diff); }, false);
            });
        menu.addAction(tr("Show Diff with Working Tree"), this,
                       [this, name]()
                       {
                           m_git->run(
                               { QStringLiteral("diff"), name }, [this, name](int, const QString& diff)
                               { show_unified_diff_dialog(this, tr("Diff with %1").arg(name), diff); }, false);
                       });
        menu.addSeparator();
        menu.addAction(tr("Rebase '%1' onto '%2'").arg(current, name), this,
                       [this, name]() { run_and_refresh({ QStringLiteral("rebase"), name }); });
        menu.addAction(tr("Merge '%1' into '%2'").arg(name, current), this,
                       [this, name]() { run_and_refresh({ QStringLiteral("merge"), name }); });
    }
    if (is_remote)
    {
        menu.addSeparator();
        const QString remote = name.section(QLatin1Char('/'), 0, 0);
        const QString branch = name.section(QLatin1Char('/'), 1);
        menu.addAction(tr("Pull into '%1' Using Rebase").arg(current), this, [this, remote, branch]()
                       { run_and_refresh({ QStringLiteral("pull"), QStringLiteral("--rebase"), remote, branch }); });
        menu.addAction(tr("Pull into '%1' Using Merge").arg(current), this, [this, remote, branch]()
                       { run_and_refresh({ QStringLiteral("pull"), QStringLiteral("--no-rebase"), remote, branch }); });
    }
    if (is_local)
    {
        menu.addSeparator();
        menu.addAction(tr("Update"), this,
                       [this, name, is_current]()
                       {
                           if (is_current)
                           {
                               m_git->pull();
                           }
                           else
                           {
                               run_and_refresh({ QStringLiteral("fetch"), QStringLiteral("."),
                                                 name + QStringLiteral("@{upstream}:") + name });
                           }
                       });
        menu.addAction(tr("Push…"), this,
                       [this, name]()
                       {
                           run_and_refresh({ QStringLiteral("push"), QStringLiteral("--set-upstream"),
                                             QStringLiteral("origin"), name });
                       });
        menu.addSeparator();
        menu.addAction(
            tr("Rename…"), this,
            [this, name]()
            {
                bool ok = false;
                const QString branch = QInputDialog::getText(this, tr("Rename Branch %1").arg(name),
                                                             tr("New branch name:"), QLineEdit::Normal, name, &ok);
                if (ok && !branch.trimmed().isEmpty() && branch.trimmed() != name)
                {
                    run_and_refresh({ QStringLiteral("branch"), QStringLiteral("-m"), name, branch.trimmed() });
                }
            });
    }
    if (is_tag)
    {
        menu.addSeparator();
        menu.addAction(tr("Push Tag"), this,
                       [this, name]() { run_and_refresh({ QStringLiteral("push"), QStringLiteral("origin"), name }); });
    }
    if (!is_current)
    {
        if (!is_tag)
        {
            menu.addSeparator();
        }
        menu.addAction(tr("Delete"), this,
                       [this, name, is_local, is_remote]()
                       {
                           if (is_local)
                           {
                               run_and_refresh({ QStringLiteral("branch"), QStringLiteral("-d"), name });
                           }
                           else if (is_remote)
                           {
                               run_and_refresh({ QStringLiteral("push"), name.section(QLatin1Char('/'), 0, 0),
                                                 QStringLiteral("--delete"), name.section(QLatin1Char('/'), 1) });
                           }
                           else
                           {
                               run_and_refresh({ QStringLiteral("tag"), QStringLiteral("-d"), name });
                           }
                       });
    }
    menu.exec(m_branches->viewport()->mapToGlobal(pos));
}

QList<int> c_git_log_view::selected_rows() const
{
    QList<int> rows;
    for (const QModelIndex& index : m_table->selectionModel()->selectedRows())
    {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

void c_git_log_view::show_commit_menu(const QPoint& pos)
{
    const int clicked = m_table->rowAt(pos.y());
    if (clicked < 0)
    {
        return;
    }
    if (!m_table->selectionModel()->isRowSelected(clicked, QModelIndex()))
    {
        m_table->selectRow(clicked);
    }
    const QList<int> rows = selected_rows();
    const log_commit_t commit = m_model->commit(rows.first());
    const bool single = rows.size() == 1;
    const bool is_head = commit.hash == m_head_hash;
    QStringList hashes;
    for (const int row : rows)
    {
        hashes.append(m_model->commit(row).hash);
    }
    QMenu menu(this);
    // Vcs.Log.ContextMenu with Git.Log.ContextMenu inserted before Go to Child Commit.
    QAction* copy = menu.addAction(tr("Copy Revision Number"), this,
                                   [hashes]() { QApplication::clipboard()->setText(hashes.join(QLatin1Char(' '))); });
    copy->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+Shift+C")));
    menu.addAction(tr("Create Patch…"), this,
                   [this, hashes]()
                   {
                       const QString file = QFileDialog::getSaveFileName(
                           this, tr("Create Patch"), m_git->root() + QStringLiteral("/changes.patch"));
                       if (file.isEmpty())
                       {
                           return;
                       }
                       QStringList args { QStringLiteral("format-patch"), QStringLiteral("--stdout") };
                       if (hashes.size() == 1)
                       {
                           args << QStringLiteral("-1") << hashes.first();
                       }
                       else
                       {
                           args << hashes.last() + QStringLiteral("^..") + hashes.first();
                       }
                       m_git->run(
                           args,
                           [file](int, const QString& patch)
                           {
                               QFile out(file);
                               if (out.open(QIODevice::WriteOnly))
                               {
                                   out.write(patch.toUtf8());
                               }
                           },
                           false);
                   });
    menu.addAction(c_icon_painter::svg_icon(QStringLiteral("cherry_pick")), tr("Cherry-Pick"), this,
                   [this, hashes]()
                   {
                       QStringList ordered = hashes;
                       std::reverse(ordered.begin(), ordered.end());
                       run_and_refresh(QStringList { QStringLiteral("cherry-pick") } + ordered);
                   });
    menu.addSeparator();
    QAction* checkout = menu.addAction(tr("Checkout Revision"), this, [this, commit]()
                                       { run_and_refresh({ QStringLiteral("checkout"), commit.hash }); });
    checkout->setEnabled(single);
    QAction* compare = menu.addAction(tr("Compare Versions"), this,
                                      [this, hashes]()
                                      {
                                          m_git->run(
                                              { QStringLiteral("diff"), hashes.last(), hashes.first() },
                                              [this](int, const QString& diff)
                                              { show_unified_diff_dialog(this, tr("Compare Versions"), diff); }, false);
                                      });
    compare->setEnabled(rows.size() == 2);
    QAction* local = menu.addAction(
        tr("Compare with Local"), this,
        [this, commit]()
        {
            m_git->run(
                { QStringLiteral("diff"), commit.hash }, [this, commit](int, const QString& diff)
                { show_unified_diff_dialog(this, tr("Compare %1 with Local").arg(commit.hash.left(8)), diff); }, false);
        });
    local->setEnabled(single);
    menu.addSeparator();
    QAction* reset = menu.addAction(
        tr("Reset Current Branch to Here…"), this,
        [this, commit]()
        {
            bool ok = false;
            const QStringList modes { tr("Soft"), tr("Mixed"), tr("Hard"), tr("Keep") };
            const QString mode = QInputDialog::getItem(
                this, tr("Git Reset"), tr("Reset %1 to %2").arg(m_git->current_branch(), commit.hash.left(8)), modes, 1,
                false, &ok);
            if (ok)
            {
                run_and_refresh({ QStringLiteral("reset"), QStringLiteral("--") + mode.toLower(), commit.hash });
            }
        });
    reset->setEnabled(single);
    menu.addAction(
        tr("Revert Commit"), this, [this, hashes]()
        { run_and_refresh(QStringList { QStringLiteral("revert"), QStringLiteral("--no-edit") } + hashes); });
    QAction* undo = menu.addAction(
        tr("Undo Commit…"), this,
        [this]() { run_and_refresh({ QStringLiteral("reset"), QStringLiteral("--soft"), QStringLiteral("HEAD~1") }); });
    undo->setEnabled(single && is_head);
    menu.addSeparator();
    QAction* reword = menu.addAction(
        tr("Edit Commit Message…"), this,
        [this, commit]()
        {
            m_git->run(
                { QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%B"), commit.hash },
                [this](int, const QString& message)
                {
                    bool ok = false;
                    const QString text = QInputDialog::getMultiLineText(this, tr("Edit Commit Message"), QString(),
                                                                        message.trimmed(), &ok);
                    if (ok && !text.trimmed().isEmpty())
                    {
                        run_and_refresh({ QStringLiteral("commit"), QStringLiteral("--amend"), QStringLiteral("--only"),
                                          QStringLiteral("-m"), text });
                    }
                },
                false);
        });
    reword->setShortcut(QKeySequence(Qt::Key_F2));
    reword->setEnabled(single && is_head);
    for (const QString& text : { tr("Fixup…"), tr("Squash Into…"), tr("Drop Commits"), tr("Squash Commits…"),
                                 tr("Interactively Rebase from Here…") })
    {
        // These rewrite history through an interactive rebase, which needs the reference's rebase editor.
        menu.addAction(text)->setEnabled(false);
    }
    QAction* push =
        menu.addAction(tr("Push All up to Here…"), this,
                       [this, commit]()
                       {
                           run_and_refresh({ QStringLiteral("push"), QStringLiteral("origin"),
                                             commit.hash + QStringLiteral(":refs/heads/") + m_git->current_branch() });
                       });
    push->setEnabled(single && commit.current_branch);
    menu.addSeparator();
    // Git.BranchOperationGroup: one submenu per branch pointing at the commit.
    for (const log_ref_t& ref : commit.refs)
    {
        if (ref.kind == e_log_ref_kind::local || ref.kind == e_log_ref_kind::remote)
        {
            QMenu* branch = menu.addMenu(tr("Branch '%1'").arg(ref.name));
            branch->addAction(tr("Checkout"), this,
                              [this, ref]() { run_and_refresh({ QStringLiteral("checkout"), ref.name }); });
            branch->addAction(tr("Merge into Current"), this,
                              [this, ref]() { run_and_refresh({ QStringLiteral("merge"), ref.name }); });
            branch->addAction(tr("Rebase Current onto Selected"), this,
                              [this, ref]() { run_and_refresh({ QStringLiteral("rebase"), ref.name }); });
        }
    }
    QAction* new_branch = menu.addAction(
        tr("New Branch…"), this,
        [this, commit]()
        {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Create New Branch"), tr("New branch name:"),
                                                       QLineEdit::Normal, QString(), &ok);
            if (ok && !name.trimmed().isEmpty())
            {
                run_and_refresh({ QStringLiteral("checkout"), QStringLiteral("-b"), name.trimmed(), commit.hash });
            }
        });
    new_branch->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+N")));
    new_branch->setEnabled(single);
    QAction* new_tag = menu.addAction(tr("New Tag…"), this,
                                      [this, commit]()
                                      {
                                          bool ok = false;
                                          const QString name =
                                              QInputDialog::getText(this, tr("Create New Tag"), tr("New tag name:"),
                                                                    QLineEdit::Normal, QString(), &ok);
                                          if (ok && !name.trimmed().isEmpty())
                                          {
                                              run_and_refresh({ QStringLiteral("tag"), name.trimmed(), commit.hash });
                                          }
                                      });
    new_tag->setEnabled(single);
    menu.addSeparator();
    QAction* child = menu.addAction(tr("Go to Child Commit"), this,
                                    [this, commit]()
                                    {
                                        const int row = m_model->find(commit.hash);
                                        for (int i = row - 1; i >= 0; --i)
                                        {
                                            if (m_model->commit(i).parents.contains(commit.hash))
                                            {
                                                go_to_ref(m_model->commit(i).hash);
                                                return;
                                            }
                                        }
                                    });
    child->setShortcut(QKeySequence(Qt::Key_Left));
    child->setEnabled(single);
    QAction* parent = menu.addAction(tr("Go to Parent Commit"), this,
                                     [this, commit]()
                                     {
                                         if (!commit.parents.isEmpty())
                                         {
                                             go_to_ref(commit.parents.first());
                                         }
                                     });
    parent->setShortcut(QKeySequence(Qt::Key_Right));
    parent->setEnabled(single && !commit.parents.isEmpty());
    menu.exec(m_table->viewport()->mapToGlobal(pos));
}

bool c_git_log_view::go_to_ref(const QString& text)
{
    int row = m_model->find(text);
    for (int i = 0; i < m_model->rowCount() && row < 0; ++i)
    {
        for (const log_ref_t& ref : m_model->commit(i).refs)
        {
            if (ref.name == text)
            {
                row = i;
                break;
            }
        }
    }
    if (row < 0)
    {
        return false;
    }
    m_table->selectRow(row);
    m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
    return true;
}

void c_git_log_view::update_selection_details()
{
    if (!m_table || !m_changes || !m_details)
    {
        return;
    }
    const int generation = ++m_detail_generation;
    const QList<int> rows = selected_rows();
    if (rows.isEmpty())
    {
        m_changes->clear();
        m_details_hash.clear();
        m_details_raw.clear();
        render_details();
        return;
    }
    const log_commit_t& newest = m_model->commit(rows.first());
    const log_commit_t& oldest = m_model->commit(rows.last());
    const QString base = oldest.parents.isEmpty() ? QString() : oldest.parents.first();
    QStringList args { QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-M"),
                       QStringLiteral("--name-status"), QStringLiteral("--no-commit-id") };
    if (base.isEmpty())
    {
        args << QStringLiteral("--root") << newest.hash;
    }
    else
    {
        args << base << newest.hash;
    }
    QPointer<c_git_log_view> self(this);
    const QString hash = newest.hash;
    m_git->run(
        args,
        [self, generation, hash, base](int, const QString& output)
        {
            if (!self || generation != self->m_detail_generation)
            {
                return;
            }
            self->m_changes->setProperty("hash", hash);
            self->m_changes->setProperty("base", base);
            self->show_changes(output);
        },
        false);

    if (rows.size() > 1)
    {
        m_details_hash = QStringLiteral("*%1").arg(rows.size());
        m_details_raw.clear();
        render_details();
        return;
    }
    if (hash == m_details_hash)
    {
        return;
    }
    m_details_hash = hash;
    m_details_raw.clear();
    m_details_branches.clear();
    m_details_all_branches = false;
    m_git->run(
        { QStringLiteral("show"), QStringLiteral("-s"),
          QStringLiteral("--format=%H%x1f%an%x1f%ae%x1f%at%x1f%cn%x1f%ct%x1f%B"), hash },
        [self, generation, hash](int, const QString& output)
        {
            if (!self || self->m_details_hash != hash)
            {
                return;
            }
            self->m_details_raw = output;
            self->render_details();
            self->m_git->run(
                { QStringLiteral("branch"), QStringLiteral("-a"), QStringLiteral("--format=%(refname:short)"),
                  QStringLiteral("--contains"), hash },
                [self, hash](int, const QString& branches_output)
                {
                    if (!self || self->m_details_hash != hash)
                    {
                        return;
                    }
                    for (const QString& branch : branches_output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                    {
                        if (!branch.endsWith(QLatin1String("/HEAD")) && !branch.startsWith(QLatin1Char('(')) &&
                            branch.trimmed() != QLatin1String("origin"))
                        {
                            self->m_details_branches.append(branch.trimmed());
                        }
                    }
                    self->setProperty("branches_loaded", true);
                    self->render_details();
                },
                false);
        },
        false);
    setProperty("branches_loaded", false);
    Q_UNUSED(generation);
}

void c_git_log_view::render_details()
{
    if (!m_details)
    {
        return;
    }
    const palette_t& pal = get_palette();
    if (m_details_hash.startsWith(QLatin1Char('*')))
    {
        m_details->setHtml(QStringLiteral("<p style='color:%1'>%2</p>")
                               .arg(pal.text_muted.name(), tr("%1 commits selected").arg(m_details_hash.mid(1))));
        return;
    }
    const QStringList parts = m_details_raw.split(QChar(0x1f));
    if (parts.size() < 7)
    {
        m_details->clear();
        return;
    }
    const QString muted = pal.text_muted.name();
    // CommitDetailsPanel: message, hash and author, references, containing branches.
    const QString message = parts.mid(6).join(QChar(0x1f)).trimmed();
    const QStringList lines = message.split(QLatin1Char('\n'));
    QString html = QStringLiteral("<div style='margin-bottom:10px'><b>%1</b>").arg(lines.first().toHtmlEscaped());
    if (lines.size() > 1)
    {
        html += QStringLiteral("<span style='white-space:pre-wrap'>%1</span>")
                    .arg(QStringList(lines.mid(1))
                             .join(QLatin1Char('\n'))
                             .toHtmlEscaped()
                             .replace(QLatin1String("\n"), QLatin1String("<br>")));
    }
    html += QStringLiteral("</div>");
    const QDateTime author_time = QDateTime::fromSecsSinceEpoch(parts[3].toLongLong());
    html +=
        QStringLiteral("<div style='color:%1; margin-bottom:10px'><a href='commit:%2' style='color:%3; "
                       "text-decoration:none'>%4</a> %5 &lt;%6&gt; on %7 at %8")
            .arg(muted, parts[0], pal.link.name(), parts[0].left(8), parts[1].toHtmlEscaped(), parts[2].toHtmlEscaped(),
                 author_time.toString(QStringLiteral("dd.MM.yy")), author_time.toString(QStringLiteral("HH:mm")));
    if (parts[4] != parts[1] || parts[5] != parts[3])
    {
        const QDateTime commit_time = QDateTime::fromSecsSinceEpoch(parts[5].toLongLong());
        html += QStringLiteral("<br>committed by %1 on %2 at %3")
                    .arg(parts[4].toHtmlEscaped(), commit_time.toString(QStringLiteral("dd.MM.yy")),
                         commit_time.toString(QStringLiteral("HH:mm")));
    }
    html += QStringLiteral("</div>");

    // ReferencesPanel: branches, then tags, each with its tag icon.
    const int row = m_model->find(parts[0]);
    if (row >= 0)
    {
        const int size = m_details->fontMetrics().height();
        const qreal dpr = m_details->devicePixelRatioF();
        QString branches;
        QString tags;
        for (const log_ref_t& ref : m_model->commit(row).refs)
        {
            if (ref.kind == e_log_ref_kind::head)
            {
                continue;
            }
            const QColor color = ref_color(ref.kind);
            const QString key = QStringLiteral("tag-icon:%1").arg(color.name());
            QImage image(QSize(tag_icon_width(size, 1), size) * dpr, QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(dpr);
            image.fill(Qt::transparent);
            {
                QPainter painter(&image);
                painter.setRenderHint(QPainter::Antialiasing);
                paint_tags(painter, 0, 0, size, pal.island_bg, { color });
            }
            m_details->document()->addResource(QTextDocument::ImageResource, QUrl(key), image);
            QString& target = ref.kind == e_log_ref_kind::tag ? tags : branches;
            target += QStringLiteral("<img src='%1' style='vertical-align:middle'>&nbsp;%2&nbsp;&nbsp;&nbsp;")
                          .arg(key, ref.name.toHtmlEscaped());
        }
        for (const QString& line : { branches, tags })
        {
            if (!line.isEmpty())
            {
                html += QStringLiteral("<div style='margin-bottom:10px'>%1</div>").arg(line);
            }
        }
    }
    // ContainingBranchesPanel: "In N branches: a, b, … Show all".
    if (!property("branches_loaded").toBool())
    {
        html += QStringLiteral("<div style='color:%1'>%2</div>").arg(muted, tr("In branches: loading…"));
    }
    else if (m_details_branches.isEmpty())
    {
        html += QStringLiteral("<div style='color:%1'>%2</div>").arg(muted, tr("Not in any branch"));
    }
    else
    {
        const int count = int(m_details_branches.size());
        const QString heading = count == 1 ? tr("In %1 branch:").arg(count) : tr("In %1 branches:").arg(count);
        QStringList shown = m_details_branches;
        const int limit = 6;
        QString link;
        if (count > limit)
        {
            if (!m_details_all_branches)
            {
                shown = shown.mid(0, limit);
            }
            link = QStringLiteral(" <a href='branches:all' style='color:%1; text-decoration:none'>%2</a>")
                       .arg(pal.link.name(), m_details_all_branches ? tr("Hide") : tr("Show all"));
        }
        for (QString& branch : shown)
        {
            branch = branch.toHtmlEscaped();
        }
        html += QStringLiteral("<div style='color:%1'>%2 %3%4</div>")
                    .arg(muted, heading, shown.join(QStringLiteral(", ")), link);
    }
    m_details->setHtml(html);
}

void c_git_log_view::show_changes(const QString& output)
{
    m_changes->clear();
    const QString hash = m_changes->property("hash").toString();
    const QString base = m_changes->property("base").toString();
    QHash<QString, QTreeWidgetItem*> directories;
    for (const QString& line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QStringList parts = line.split(QLatin1Char('\t'));
        if (parts.size() < 2 || parts[0].isEmpty())
        {
            continue;
        }
        const QChar status = parts[0].at(0);
        const QString old_path = parts[1];
        const QString path = parts.size() > 2 ? parts[2] : parts[1];
        const QString dir = path.contains(QLatin1Char('/')) ? path.section(QLatin1Char('/'), 0, -2) : QString();
        const QString name = path.section(QLatin1Char('/'), -1);
        QTreeWidgetItem* parent = nullptr;
        if (m_group_by_directory && !dir.isEmpty())
        {
            QTreeWidgetItem*& node = directories[dir];
            if (!node)
            {
                node = new QTreeWidgetItem(m_changes);
                node->setText(0, QDir::toNativeSeparators(dir));
                node->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
            }
            parent = node;
        }
        auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_changes);
        item->setText(0, name);
        item->setIcon(0, c_icon_painter::file_icon(name));
        item->setData(0, k_hash_role, hash);
        item->setData(0, k_base_role, base);
        item->setData(0, k_path_role, path);
        item->setData(0, k_old_role, old_path);
        item->setData(0, k_status_role, QString(status));
        if (!m_group_by_directory && !dir.isEmpty())
        {
            item->setData(0, k_hint_role, QDir::toNativeSeparators(dir));
        }
        if (status == QLatin1Char('R'))
        {
            item->setToolTip(0, tr("Moved from %1").arg(old_path));
        }
        set_themed_foreground(item, 0, status_color(status));
    }
    for (QTreeWidgetItem* node : std::as_const(directories))
    {
        node->setData(0, k_hint_role, files_text(node->childCount()));
    }
    m_changes->sortItems(0, Qt::AscendingOrder);
    m_changes->expandAll();
    // The diff preview shows the first change like the reference VcsLogChangeProcessor.
    for (QTreeWidgetItemIterator it(m_changes); *it; ++it)
    {
        if (!(*it)->data(0, k_path_role).toString().isEmpty())
        {
            m_changes->setCurrentItem(*it);
            break;
        }
    }
}

void c_git_log_view::load_change_texts(
    QTreeWidgetItem* item,
    std::function<void(const QString&, const QString&, const QString&, const QString&, const QString&)> handler)
{
    const QString path = item->data(0, k_path_role).toString();
    if (path.isEmpty())
    {
        return;
    }
    const QString hash = item->data(0, k_hash_role).toString();
    const QString base = item->data(0, k_base_role).toString();
    const QString old_path = item->data(0, k_old_role).toString();
    const QChar status = item->data(0, k_status_role).toString().at(0);
    auto left = std::make_shared<QString>();
    QPointer<c_git_log_view> self(this);
    const auto show_right = [self, hash, base, path, status, left, handler]()
    {
        const auto finish = [self, hash, base, path, left, handler](const QString& right)
        {
            if (self)
            {
                handler(path, base.isEmpty() ? QString() : base.left(8), *left, hash.left(8), right);
            }
        };
        if (status == QLatin1Char('D') || !self)
        {
            finish(QString());
            return;
        }
        self->m_git->run(
            { QStringLiteral("show"), hash + QLatin1Char(':') + path },
            [finish](int code, const QString& out) { finish(code == 0 ? out : QString()); }, false);
    };
    if (base.isEmpty() || status == QLatin1Char('A'))
    {
        show_right();
        return;
    }
    m_git->run(
        { QStringLiteral("show"), base + QLatin1Char(':') + old_path },
        [left, show_right](int code, const QString& out)
        {
            *left = code == 0 ? out : QString();
            show_right();
        },
        false);
}

void c_git_log_view::open_change_diff(QTreeWidgetItem* item)
{
    QPointer<c_git_log_view> self(this);
    load_change_texts(item,
                      [self](const QString& title, const QString& left_title, const QString& left,
                             const QString& right_title, const QString& right)
                      {
                          if (self)
                          {
                              show_text_diff_dialog(self, title, left_title, left, right_title, right);
                          }
                      });
}

void c_git_log_view::update_diff_preview()
{
    if (!m_diff_preview || !m_preview)
    {
        return;
    }
    QTreeWidgetItem* item = m_changes->currentItem();
    if (!item || item->data(0, k_path_role).toString().isEmpty())
    {
        m_preview->set_texts(QString(), QString(), QString(), QString());
        return;
    }
    QPointer<c_git_log_view> self(this);
    const QString path = item->data(0, k_path_role).toString();
    load_change_texts(item,
                      [self, path](const QString&, const QString& left_title, const QString& left,
                                   const QString& right_title, const QString& right)
                      {
                          QTreeWidgetItem* current = self ? self->m_changes->currentItem() : nullptr;
                          if (current && current->data(0, k_path_role).toString() == path)
                          {
                              self->m_preview->set_texts(left_title, left, right_title, right);
                          }
                      });
}

} // namespace ts_ide
