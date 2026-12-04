/**
 * @file vcs/git_log_view.cpp
 * @brief Implementation of c_git_log_view.
 */
#include "vcs/git_log_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "vcs/git_service.h"
#include "views/console_view.h"
#include "widgets/diff_viewer.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QAbstractTableModel>
#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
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
#include <QTextBrowser>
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
 * @brief Returns the Java String.hashCode() of a text, which the reference uses as the colour id of a branch.
 * @param text Text.
 * @return Hash code.
 */
int java_string_hash(const QString& text)
{
    quint32 hash = 0;
    for (const QChar ch : text)
    {
        hash = hash * 31u + ch.unicode();
    }
    return int(qint32(hash));
}

/**
 * @brief Returns the colour id of a branch head like the reference GraphColorManagerImpl: the hash code of the first
 *        reference in the GitBranchLayoutComparator order (origin/master, remote branches, master, local branches,
 *        tags, the current branch, HEAD), or 0 when the head has no reference.
 * @param refs References of the head commit.
 * @return Colour id.
 */
int head_color_id(const QVector<log_ref_t>& refs)
{
    const bool has_head = std::any_of(refs.begin(), refs.end(),
                                      [](const log_ref_t& ref) { return ref.kind == e_log_ref_kind::head; });
    bool current_seen = false;
    int best_rank = 100;
    QString best_name;
    for (const log_ref_t& ref : refs)
    {
        int rank = 7;
        switch (ref.kind)
        {
        case e_log_ref_kind::remote:
            rank = ref.name == QLatin1String("origin/master") ? 0 : 1;
            break;
        case e_log_ref_kind::local:
            if (has_head && !current_seen)
            {
                // The branch after "HEAD -> " is the current branch.
                current_seen = true;
                rank = 5;
            }
            else
            {
                rank = ref.name == QLatin1String("master") ? 2 : 3;
            }
            break;
        case e_log_ref_kind::tag:
            rank = 4;
            break;
        case e_log_ref_kind::head:
            rank = 6;
            break;
        }
        if (rank < best_rank || (rank == best_rank && ref.name < best_name))
        {
            best_rank = rank;
            best_name = ref.name;
        }
    }
    return best_name.isEmpty() ? 0 : java_string_hash(best_name);
}

/**
 * @brief Returns the colour of a graph fragment like the reference DefaultColorGenerator.
 * @param color_id Fragment colour id.
 * @return Colour.
 */
QColor graph_color(int color_id)
{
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
 * @brief Groups the references of a commit like the reference VcsLogLabelPainter in compact mode.
 * @param refs References of a commit.
 * @return Labels in display order.
 */
QVector<label_group_t> label_groups(const QVector<log_ref_t>& refs)
{
    const palette_t& pal = get_palette();
    QVector<label_group_t> groups;
    QSet<QString> used_remotes;
    bool has_head = false;
    for (const log_ref_t& ref : refs)
    {
        has_head = has_head || ref.kind == e_log_ref_kind::head;
    }
    for (const log_ref_t& ref : refs)
    {
        if (ref.kind != e_log_ref_kind::local)
        {
            continue;
        }
        label_group_t group;
        QStringList remotes;
        for (const log_ref_t& remote : refs)
        {
            if (remote.kind == e_log_ref_kind::remote && remote.name.section(QLatin1Char('/'), 1) == ref.name)
            {
                remotes.append(remote.name.section(QLatin1Char('/'), 0, 0));
                used_remotes.insert(remote.name);
            }
        }
        const bool current = has_head && groups.isEmpty();
        group.text =
            remotes.isEmpty() ? ref.name : remotes.join(QStringLiteral(" & ")) + QStringLiteral(" & ") + ref.name;
        group.colors.append(current ? pal.log_head : pal.log_local);
        if (!remotes.isEmpty())
        {
            group.colors.append(pal.log_remote);
        }
        groups.append(group);
    }
    for (const log_ref_t& ref : refs)
    {
        if (ref.kind == e_log_ref_kind::remote && !used_remotes.contains(ref.name))
        {
            groups.append({ ref.name, { pal.log_remote } });
        }
    }
    for (const log_ref_t& ref : refs)
    {
        if (ref.kind == e_log_ref_kind::tag)
        {
            groups.append({ ref.name, { pal.log_tag } });
        }
        else if (ref.kind == e_log_ref_kind::head && refs.size() == 1)
        {
            groups.append({ ref.name, { pal.log_head } });
        }
    }
    return groups;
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
                return pretty_date(commit.time);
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
        m_lanes.clear();
        m_next_color = 1;
        m_current.clear();
        endResetModel();
    }

    /**
     * @brief Appends commits, computing their graph rows.
     * @param commits    New commits in log order.
     * @param graph      False to draw only the nodes (filtered results without connected parents).
     * @param head       Full hash of HEAD.
     */
    void append(std::vector<log_commit_t> commits, bool graph, const QString& head)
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
            if (graph)
            {
                layout_row(commit);
            }
            else
            {
                commit.node_lane = 0;
                commit.node_color = 1;
                commit.lane_count = 1;
            }
        }
        const int first = int(m_commits.size());
        beginInsertRows(QModelIndex(), first, first + int(commits.size()) - 1);
        for (log_commit_t& commit : commits)
        {
            m_commits.push_back(std::move(commit));
        }
        endInsertRows();
    }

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

    int hovered_row = -1;          ///< Row under the mouse (-1 = none).
    bool highlight_current = true; ///< Paints the current branch background.

private:
    /**
     * @brief One active lane of the graph.
     */
    struct lane_t
    {
        QString hash;  ///< Commit the lane leads to.
        int color = 0; ///< Colour id.
        int id = 0;    ///< Unique lane id.
    };

    /**
     * @brief Computes the graph row of a commit and advances the active lanes.
     * @param commit Commit (receives node lane, colour, lane count and edges).
     */
    void layout_row(log_commit_t& commit)
    {
        const std::vector<lane_t> before = m_lanes;
        int node = -1;
        for (int i = 0; i < int(m_lanes.size()); ++i)
        {
            if (m_lanes[i].hash == commit.hash)
            {
                node = i;
                break;
            }
        }
        if (node < 0)
        {
            node = int(m_lanes.size());
            // A new lane starts at a branch head: the reference colours its first-parent chain by the head's
            // reference name.
            const int head_color = head_color_id(commit.refs);
            m_lanes.push_back({ commit.hash, head_color != 0 ? head_color : m_next_color++, m_next_id++ });
        }
        commit.node_lane = node;
        commit.node_color = m_lanes[node].color;
        const int node_id = m_lanes[node].id;

        // Lanes that end in this commit and the lanes leading to its parents.
        std::vector<lane_t> after;
        for (int i = 0; i < int(m_lanes.size()); ++i)
        {
            if (i == node)
            {
                if (!commit.parents.isEmpty())
                {
                    after.push_back({ commit.parents.first(), m_lanes[i].color, m_lanes[i].id });
                }
                for (int p = 1; p < int(commit.parents.size()); ++p)
                {
                    const QString& parent = commit.parents[p];
                    bool exists = false;
                    for (const lane_t& lane : m_lanes)
                    {
                        exists = exists || (lane.hash == parent && lane.id != node_id);
                    }
                    for (const lane_t& lane : after)
                    {
                        exists = exists || lane.hash == parent;
                    }
                    if (!exists)
                    {
                        after.push_back({ parent, m_next_color++, m_next_id++ });
                    }
                }
            }
            else if (m_lanes[i].hash != commit.hash)
            {
                after.push_back(m_lanes[i]);
            }
        }

        const auto position = [](const std::vector<lane_t>& lanes, int id)
        {
            for (int i = 0; i < int(lanes.size()); ++i)
            {
                if (lanes[i].id == id)
                {
                    return i;
                }
            }
            return -1;
        };
        commit.edges.clear();
        for (int i = 0; i < int(before.size()); ++i)
        {
            if (before[i].hash == commit.hash)
            {
                commit.edges.push_back({ float(i), 0.f, float(node), 0.5f, before[i].color });
                continue;
            }
            const int target = position(after, before[i].id);
            if (target >= 0)
            {
                commit.edges.push_back({ float(i), 0.f, float(target), 1.f, before[i].color });
            }
        }
        for (const QString& parent : commit.parents)
        {
            for (int i = 0; i < int(after.size()); ++i)
            {
                if (after[i].hash == parent)
                {
                    commit.edges.push_back({ float(node), 0.5f, float(i), 1.f, after[i].color });
                    break;
                }
            }
        }
        commit.lane_count = std::max({ int(before.size()), int(after.size()), node + 1 });
        m_lanes = std::move(after);
    }

    std::vector<log_commit_t> m_commits; ///< Loaded commits.
    std::vector<lane_t> m_lanes;         ///< Active lanes after the last commit.
    int m_next_color = 1;                ///< Next fragment colour id.
    int m_next_id = 1;                   ///< Next lane id.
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
        else if (commit.current_branch && m_model->highlight_current)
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
        QFont font = option.font;
        if (commit.head)
        {
            font.setBold(true);
        }
        painter->setFont(font);
        const QFontMetrics metrics(font);
        const QColor text_color = pal.text;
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
        paint_graph(*painter, option.rect, commit, selected, background);
        const int text_left = option.rect.left() + commit.lane_count * k_lane_width + k_graph_text_gap;

        // Reference labels on the right of the subject.
        const QVector<label_group_t> groups = label_groups(commit.refs);
        const QFont label_font = option.font;
        const QFontMetrics label_metrics(label_font);
        const int icon_size = label_metrics.height();
        int labels_width = 0;
        for (const label_group_t& group : groups)
        {
            labels_width +=
                tag_icon_width(icon_size, int(group.colors.size())) + 1 + label_metrics.horizontalAdvance(group.text);
        }
        if (!groups.isEmpty())
        {
            labels_width += k_label_gap * (int(groups.size()) - 1) + 2 * k_label_padding;
        }
        const int available = option.rect.right() - text_left;
        labels_width = std::min(labels_width, std::max(0, available - available / 3));

        painter->setPen(selected ? pal.text : text_color);
        const QRect text_rect(text_left, option.rect.top(), std::max(0, available - labels_width - 4),
                              option.rect.height());
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft,
                          metrics.elidedText(commit.subject, Qt::ElideRight, text_rect.width()));

        if (!groups.isEmpty() && labels_width > 0)
        {
            painter->setFont(label_font);
            int x = option.rect.right() - labels_width + 1;
            const int label_top = option.rect.top() + (option.rect.height() - label_metrics.height()) / 2;
            if (!selected)
            {
                painter->fillRect(
                    QRect(x, label_top - 1, labels_width, label_metrics.height() + 3),
                    mix(background, pal.dark ? QColor(Qt::white) : QColor(Qt::black), k_label_background));
            }
            painter->setClipRect(QRect(x, option.rect.top(), labels_width, option.rect.height()));
            x += k_label_padding;
            const QColor icon_background =
                selected ? background
                         : mix(background, pal.dark ? QColor(Qt::white) : QColor(Qt::black), k_label_background);
            for (const label_group_t& group : groups)
            {
                const int width = tag_icon_width(icon_size, int(group.colors.size()));
                paint_tags(*painter, x, label_top, icon_size, icon_background, group.colors);
                x += width + 1;
                painter->setPen(selected ? pal.text : pal.log_reference_text);
                painter->drawText(
                    QRect(x, option.rect.top(), label_metrics.horizontalAdvance(group.text) + 1, option.rect.height()),
                    Qt::AlignVCenter | Qt::AlignLeft, group.text);
                x += label_metrics.horizontalAdvance(group.text) + k_label_gap;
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
     * @brief Paints the edges and the node of a row like the reference SimpleGraphCellPainter.
     * @param painter    Painter.
     * @param rect       Cell rectangle.
     * @param commit     Commit.
     * @param selected   Whether the row is selected.
     * @param background Row background (inner ring of the HEAD node).
     */
    static void paint_graph(QPainter& painter, const QRect& rect, const log_commit_t& commit, bool selected,
                            const QColor& background)
    {
        const qreal height = rect.height();
        const auto point = [&](float lane, float y)
        { return QPointF(rect.left() + lane * k_lane_width + k_lane_width / 2.0, rect.top() + y * height); };
        const qreal width = selected ? k_selected_width : k_line_width;
        for (const log_graph_edge_t& edge : commit.edges)
        {
            painter.setPen(QPen(graph_color(edge.color_id), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawLine(point(edge.from_lane, edge.from_y), point(edge.to_lane, edge.to_y));
        }
        const QPointF center = point(float(commit.node_lane), 0.5f);
        const QColor color = graph_color(commit.node_color);
        const qreal radius = k_circle_radius * height / 22.0 + (selected ? 1 : 0);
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
            return;
        }
        painter.drawEllipse(center, radius, radius);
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

    // Vertical branches toolbar (the reference BranchesVcsLogUi "Git.Log.Branches" toolbar).
    m_branches_bar = new c_action_toolbar(Qt::Vertical, log_page);
    m_branches_bar->set_button_gaps(2, 1);
    log_layout->addWidget(m_branches_bar);
    auto* bar_line = new QWidget(log_page);
    bar_line->setFixedWidth(1);
    bar_line->setAutoFillBackground(true);
    on_theme_changed(
        bar_line, [bar_line]()
        { bar_line->setStyleSheet(QStringLiteral("background: %1;").arg(get_palette().separator.name())); });
    log_layout->addWidget(bar_line);

    m_main_splitter = make_splitter(Qt::Horizontal, log_page);
    m_branches_panel = build_branches_panel();
    m_main_splitter->addWidget(m_branches_panel);

    auto* frame = make_splitter(Qt::Horizontal, m_main_splitter);
    frame->addWidget(build_log_panel());
    frame->addWidget(build_changes_panel());
    frame->setStretchFactor(0, 7);
    frame->setStretchFactor(1, 3);
    frame->setSizes({ 700, 300 });
    m_main_splitter->addWidget(frame);
    m_main_splitter->setStretchFactor(0, 3);
    m_main_splitter->setStretchFactor(1, 7);
    m_main_splitter->setSizes({ 250, 1000 });
    log_layout->addWidget(m_main_splitter, 1);
    m_stack->addWidget(log_page);

    m_console = new c_console_view(m_stack);
    m_stack->addWidget(m_console);

    connect(m_git, &c_git_service::console_output, this, [this](const QString& text)
            { m_console->append_text(text, text.startsWith(QLatin1String("$ ")) ? get_palette().link : QColor()); });
    connect(m_git, &c_git_service::state_changed, this, &c_git_log_view::reload);
}

QWidget* c_git_log_view::build_branches_panel()
{
    c_action_button* hide = m_branches_bar->add_action(QStringLiteral("chevron_left"), tr("Hide Branches"));
    m_branches_bar->add_separator();
    c_action_button* create = m_branches_bar->add_action(QStringLiteral("add"), tr("New Branch…"));
    c_action_button* update = m_branches_bar->add_action(QStringLiteral("update"), tr("Update Selected"));
    c_action_button* remove = m_branches_bar->add_action(QStringLiteral("remove"), tr("Delete Branch"));
    c_action_button* compare = m_branches_bar->add_action(QStringLiteral("diff"), tr("Compare with Current"));
    c_action_button* mine = m_branches_bar->add_action(QStringLiteral("user"), tr("Show My Branches"));
    mine->setCheckable(true);
    c_action_button* fetch = m_branches_bar->add_action(QStringLiteral("fetch"), tr("Fetch"));
    c_action_button* favorite = m_branches_bar->add_action(QStringLiteral("star"), tr("Mark/Unmark As Favorite"));
    c_action_button* locate =
        m_branches_bar->add_action(QStringLiteral("locate"), tr("Navigate Log to Selected Branch"));
    m_branches_bar->add_separator();
    m_branches_bar->add_action(QStringLiteral("settings"), tr("Branches Pane Settings"));
    c_action_button* expand = m_branches_bar->add_action(QStringLiteral("expand_all"), tr("Expand All"));
    c_action_button* collapse = m_branches_bar->add_action(QStringLiteral("collapse_all"), tr("Collapse All"));
    Q_UNUSED(favorite);
    Q_UNUSED(mine);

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
    layout->addWidget(m_branches, 1);

    // Collapsed stripe that shows the panel again (the reference ExpandStripeButton).
    m_branches_stripe = new c_action_button(QStringLiteral("chevron_right"), tr("Show Branches"), QString(), this);
    m_branches_stripe->hide();

    connect(hide, &QAbstractButton::clicked, this, [this]() { set_branches_visible(false); });
    connect(static_cast<QAbstractButton*>(m_branches_stripe), &QAbstractButton::clicked, this,
            [this]() { set_branches_visible(true); });
    connect(fetch, &QAbstractButton::clicked, m_git, &c_git_service::fetch);
    connect(update, &QAbstractButton::clicked, m_git, &c_git_service::pull);
    connect(expand, &QAbstractButton::clicked, m_branches, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_branches, &QTreeWidget::collapseAll);
    connect(create, &QAbstractButton::clicked, this,
            [this]()
            {
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Create New Branch"), tr("New branch name:"),
                                                           QLineEdit::Normal, QString(), &ok);
                if (ok && !name.trimmed().isEmpty())
                {
                    m_git->create_branch(name.trimmed());
                }
            });
    connect(remove, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_branches->currentItem();
                const QString branch = item ? item->data(0, k_branch_role).toString() : QString();
                if (!branch.isEmpty() && m_local_branches.contains(branch) && branch != m_git->current_branch())
                {
                    m_git->run({ QStringLiteral("branch"), QStringLiteral("-d"), branch },
                               [this](int, const QString&) { m_git->refresh(); });
                }
            });
    connect(compare, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_branches->currentItem();
                const QString branch = item ? item->data(0, k_branch_role).toString() : QString();
                if (branch.isEmpty())
                {
                    return;
                }
                m_git->run(
                    { QStringLiteral("diff"), QStringLiteral("HEAD...") + branch },
                    [this, branch](int, const QString& diff)
                    { show_unified_diff_dialog(this, tr("Compare %1 with Current").arg(branch), diff); }, false);
            });
    connect(locate, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_branches->currentItem();
                if (item && !item->data(0, k_branch_role).toString().isEmpty())
                {
                    go_to_ref(item->data(0, k_branch_role).toString());
                }
            });
    connect(m_branch_search, &QLineEdit::textChanged, this,
            [this](const QString& text)
            {
                for (QTreeWidgetItemIterator it(m_branches); *it; ++it)
                {
                    if ((*it)->childCount() == 0)
                    {
                        (*it)->setHidden(!text.isEmpty() && !(*it)->text(0).contains(text, Qt::CaseInsensitive));
                    }
                }
            });
    connect(m_branches, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                const QString branch = item->data(0, k_branch_role).toString();
                if (!branch.isEmpty())
                {
                    m_branch_filter = branch == QLatin1String("HEAD") ? QString() : branch;
                    update_filter_buttons();
                    reload_log();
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

    const auto make_filter = [&](const QString& text)
    {
        auto* button = new c_flat_button(e_icon::none, text, e_button_style::ghost, toolbar);
        button->set_chevron(true);
        button->set_padding(6);
        button->set_text_color(&palette_t::text);
        bar->addWidget(button);
        return button;
    };
    m_branch_filter_button = make_filter(tr("Branch"));
    m_user_filter_button = make_filter(tr("User"));
    m_date_filter_button = make_filter(tr("Date"));
    m_path_filter_button = make_filter(tr("Paths"));
    bar->addStretch(1);

    auto* corner = new c_action_toolbar(Qt::Horizontal, toolbar);
    corner->set_button_gaps(2, 1);
    c_action_button* refresh = corner->add_action(QStringLiteral("refresh"), tr("Refresh"), QStringLiteral("Ctrl+F5"));
    c_action_button* cherry_pick = corner->add_action(QStringLiteral("cherry_pick"), tr("Cherry-Pick"));
    c_action_button* options = corner->add_action(QStringLiteral("view_options"), tr("View Options"));
    c_action_button* go_to =
        corner->add_action(QStringLiteral("find"), tr("Go to Hash/Branch/Tag"), QStringLiteral("Ctrl+F"));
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
    m_table->viewport()->installEventFilter(this);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->verticalHeader()->setDefaultSectionSize(std::max(22, m_table->fontMetrics().height() + 8));
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // The reference header is invisible but keeps the columns resizable.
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

    // Text filter: applied after a short pause like the reference's text field.
    auto* text_timer = new QTimer(this);
    text_timer->setSingleShot(true);
    text_timer->setInterval(300);
    connect(text_timer, &QTimer::timeout, this, &c_git_log_view::reload_log);
    connect(m_filter, &QLineEdit::textChanged, text_timer, qOverload<>(&QTimer::start));
    connect(m_regex, &QAbstractButton::toggled, this, &c_git_log_view::reload_log);
    connect(m_match_case, &QAbstractButton::toggled, this, &c_git_log_view::reload_log);

    connect(m_branch_filter_button, &QAbstractButton::clicked, this,
            [this]()
            {
                QMenu menu(this);
                menu.addAction(tr("All"), this, [this]() { m_branch_filter.clear(); });
                menu.addAction(tr("HEAD (Current Branch)"), this,
                               [this]() { m_branch_filter = QStringLiteral("HEAD"); });
                menu.addSeparator();
                QMenu* local = menu.addMenu(tr("Local"));
                for (const QString& branch : m_local_branches)
                {
                    local->addAction(branch, this, [this, branch]() { m_branch_filter = branch; });
                }
                QMenu* remote = menu.addMenu(tr("Remote"));
                for (const QString& branch : m_remote_branches)
                {
                    remote->addAction(branch, this, [this, branch]() { m_branch_filter = branch; });
                }
                const QString before = m_branch_filter;
                menu.exec(m_branch_filter_button->mapToGlobal(QPoint(0, m_branch_filter_button->height())));
                if (before != m_branch_filter)
                {
                    update_filter_buttons();
                    reload_log();
                }
            });
    connect(m_user_filter_button, &QAbstractButton::clicked, this,
            [this]()
            {
                QMenu menu(this);
                menu.addAction(tr("All"), this, [this]() { m_user_filter.clear(); });
                menu.addSeparator();
                for (const QString& author : m_authors)
                {
                    menu.addAction(author, this, [this, author]() { m_user_filter = author; });
                }
                const QString before = m_user_filter;
                menu.exec(m_user_filter_button->mapToGlobal(QPoint(0, m_user_filter_button->height())));
                if (before != m_user_filter)
                {
                    update_filter_buttons();
                    reload_log();
                }
            });
    connect(m_date_filter_button, &QAbstractButton::clicked, this,
            [this]()
            {
                QMenu menu(this);
                menu.addAction(tr("All"), this, [this]() { m_date_filter = 0; });
                menu.addSeparator();
                menu.addAction(tr("Last 24 Hours"), this, [this]() { m_date_filter = 1; });
                menu.addAction(tr("Last 7 Days"), this, [this]() { m_date_filter = 7; });
                const int before = m_date_filter;
                menu.exec(m_date_filter_button->mapToGlobal(QPoint(0, m_date_filter_button->height())));
                if (before != m_date_filter)
                {
                    update_filter_buttons();
                    reload_log();
                }
            });
    connect(m_path_filter_button, &QAbstractButton::clicked, this,
            [this]()
            {
                QMenu menu(this);
                menu.addAction(tr("All"), this, [this]() { m_path_filter.clear(); });
                menu.addAction(tr("Select Folders…"), this,
                               [this]()
                               {
                                   const QString directory =
                                       QFileDialog::getExistingDirectory(this, tr("Select Folder"), m_git->root());
                                   if (!directory.isEmpty())
                                   {
                                       m_path_filter = QDir(m_git->root()).relativeFilePath(directory);
                                   }
                               });
                const QString before = m_path_filter;
                menu.exec(m_path_filter_button->mapToGlobal(QPoint(0, m_path_filter_button->height())));
                if (before != m_path_filter)
                {
                    update_filter_buttons();
                    reload_log();
                }
            });

    connect(refresh, &QAbstractButton::clicked, this, &c_git_log_view::reload);
    connect(cherry_pick, &QAbstractButton::clicked, this,
            [this]()
            {
                QStringList hashes;
                const QModelIndexList rows = m_table->selectionModel()->selectedRows();
                for (const QModelIndex& index : rows)
                {
                    hashes.prepend(m_model->commit(index.row()).hash);
                }
                if (!hashes.isEmpty())
                {
                    m_git->run(QStringList { QStringLiteral("cherry-pick") } + hashes,
                               [this](int, const QString&) { m_git->refresh(); });
                }
            });
    connect(go_to, &QAbstractButton::clicked, this,
            [this]()
            {
                bool ok = false;
                const QString text =
                    QInputDialog::getText(this, tr("Go to Hash/Branch/Tag"), tr("Enter hash or branch/tag name:"),
                                          QLineEdit::Normal, QString(), &ok);
                if (ok && !text.trimmed().isEmpty())
                {
                    go_to_ref(text.trimmed());
                }
            });
    connect(options, &QAbstractButton::clicked, this,
            [this, options]()
            {
                QMenu menu(this);
                menu.addSection(tr("Show Columns"));
                const auto column = [&](const QString& text, bool& visible, int index)
                {
                    QAction* action = menu.addAction(text);
                    action->setCheckable(true);
                    action->setChecked(visible);
                    connect(action, &QAction::toggled, this,
                            [this, &visible, index](bool on)
                            {
                                visible = on;
                                m_table->setColumnHidden(index, !on);
                            });
                };
                column(tr("Author"), m_show_author, e_author);
                column(tr("Date"), m_show_date, e_date);
                column(tr("Hash"), m_show_hash, e_hash);
                menu.addSection(tr("Highlight"));
                QAction* current = menu.addAction(tr("Current Branch"));
                current->setCheckable(true);
                current->setChecked(m_model->highlight_current);
                connect(current, &QAction::toggled, this,
                        [this](bool on)
                        {
                            m_model->highlight_current = on;
                            m_table->viewport()->update();
                        });
                menu.exec(options->mapToGlobal(QPoint(0, options->height())));
            });
    return panel;
}

QWidget* c_git_log_view::build_changes_panel()
{
    m_right_splitter = make_splitter(Qt::Vertical, this);

    auto* changes_panel = new QWidget(m_right_splitter);
    auto* layout = new QVBoxLayout(changes_panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* toolbar = new c_action_toolbar(Qt::Horizontal, changes_panel);
    toolbar->set_button_gaps(2, 1);
    toolbar->setFixedHeight(k_toolbar_height);
    toolbar->setContentsMargins(6, 0, 6, 0);
    c_action_button* diff = toolbar->add_action(QStringLiteral("diff"), tr("Show Diff"), QStringLiteral("Ctrl+D"));
    c_action_button* revert = toolbar->add_action(QStringLiteral("revert"), tr("Revert Selected Changes"));
    toolbar->add_separator();
    c_action_button* group = toolbar->add_action(QStringLiteral("view_options"), tr("View Options"));
    c_action_button* expand = toolbar->add_action(QStringLiteral("expand_all"), tr("Expand All"));
    c_action_button* collapse = toolbar->add_action(QStringLiteral("collapse_all"), tr("Collapse All"));
    layout->addWidget(toolbar);

    m_changes = new QTreeWidget(changes_panel);
    style_tree(m_changes);
    m_changes->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(m_changes, 1);
    m_right_splitter->addWidget(changes_panel);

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
                         update_selection_details();
                     });
    m_right_splitter->addWidget(m_details);
    m_right_splitter->setStretchFactor(0, 7);
    m_right_splitter->setStretchFactor(1, 3);
    m_right_splitter->setSizes({ 700, 300 });

    connect(m_changes, &QTreeWidget::itemDoubleClicked, this, &c_git_log_view::open_change_diff);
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
                    m_git->run({ QStringLiteral("checkout"), item->data(0, k_base_role).toString(),
                                 QStringLiteral("--"), item->data(0, k_old_role).toString() },
                               [this](int, const QString&) { m_git->refresh(); });
                }
            });
    connect(group, &QAbstractButton::clicked, this,
            [this, group]()
            {
                QMenu menu(this);
                menu.addSection(tr("Group By"));
                QAction* directory = menu.addAction(tr("Directory"));
                directory->setCheckable(true);
                directory->setChecked(m_group_by_directory);
                connect(directory, &QAction::toggled, this,
                        [this](bool on)
                        {
                            m_group_by_directory = on;
                            update_selection_details();
                        });
                menu.exec(group->mapToGlobal(QPoint(0, group->height())));
            });
    connect(expand, &QAbstractButton::clicked, m_changes, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_changes, &QTreeWidget::collapseAll);
    return m_right_splitter;
}

void c_git_log_view::set_branches_visible(bool visible)
{
    m_branches_panel->setVisible(visible);
    m_branches_bar->setVisible(visible);
    m_branches_stripe->setVisible(!visible);
    if (!visible)
    {
        static_cast<QHBoxLayout*>(m_branches_bar->parentWidget()->layout())->insertWidget(0, m_branches_stripe);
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
    if (watched == m_table->viewport())
    {
        if (event->type() == QEvent::MouseMove)
        {
            const int row = m_table->rowAt(static_cast<QMouseEvent*>(event)->position().toPoint().y());
            if (row != m_model->hovered_row)
            {
                m_model->hovered_row = row;
                m_table->viewport()->update();
            }
        }
        else if (event->type() == QEvent::Leave)
        {
            m_model->hovered_row = -1;
            m_table->viewport()->update();
        }
        else if (event->type() == QEvent::Resize)
        {
            m_empty->setGeometry(m_table->viewport()->rect());
        }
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
    reload_branches();
}

void c_git_log_view::update_filter_buttons()
{
    m_branch_filter_button->setText(m_branch_filter.isEmpty() ? tr("Branch") : tr("Branch: %1").arg(m_branch_filter));
    m_user_filter_button->setText(m_user_filter.isEmpty() ? tr("User") : tr("User: %1").arg(m_user_filter));
    m_date_filter_button->setText(m_date_filter == 0   ? tr("Date")
                                  : m_date_filter == 1 ? tr("Date: Last 24 hours")
                                                       : tr("Date: Last 7 days"));
    m_path_filter_button->setText(m_path_filter.isEmpty() ? tr("Paths") : tr("Paths: %1").arg(m_path_filter));
    for (c_flat_button* button :
         { m_branch_filter_button, m_user_filter_button, m_date_filter_button, m_path_filter_button })
    {
        button->updateGeometry();
    }
}

QStringList c_git_log_view::log_arguments() const
{
    QStringList args { QStringLiteral("log"), QStringLiteral("--date-order"), QStringLiteral("--decorate=full"),
                       QStringLiteral("--format=%H%x1f%P%x1f%an%x1f%ae%x1f%at%x1f%D%x1f%s%x1e") };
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
    if (!m_user_filter.isEmpty())
    {
        args << QStringLiteral("--author=") + QRegularExpression::escape(m_user_filter);
    }
    if (m_date_filter > 0)
    {
        args << QStringLiteral("--since=%1.days.ago").arg(m_date_filter);
    }
    if (!m_path_filter.isEmpty())
    {
        args << QStringLiteral("--parents");
    }
    args << (m_branch_filter.isEmpty() ? QStringLiteral("--all") : m_branch_filter);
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
    m_empty->hide();
    load_more();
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
        if (parts.size() < 7)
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
        commit.subject = parts.mid(6).join(QChar(0x1f));
        for (QString ref : parts[5].split(QStringLiteral(", "), Qt::SkipEmptyParts))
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
        if (!m_authors.contains(commit.author) && m_authors.size() < 50)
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
    const bool graph = text.isEmpty() && m_user_filter.isEmpty() && m_date_filter == 0;
    const bool first = m_model->rowCount() == 0;
    m_model->append(std::move(commits), graph, m_head_hash);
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
          QStringLiteral("--format=%(refname)%1f%(objectname)%1f%(upstream:short)%1f%(upstream:track)%1f%(HEAD)"),
          QStringLiteral("refs/heads"), QStringLiteral("refs/remotes"), QStringLiteral("refs/tags") },
        [self](int, const QString& output)
        {
            if (!self)
            {
                return;
            }
            c_git_log_view* view = self.data();
            QSet<QString> collapsed;
            for (QTreeWidgetItemIterator it(view->m_branches); *it; ++it)
            {
                if ((*it)->childCount() > 0 && !(*it)->isExpanded())
                {
                    collapsed.insert((*it)->text(0));
                }
            }
            view->m_branches->clear();
            view->m_local_branches.clear();
            view->m_remote_branches.clear();
            const QString current = view->m_git->current_branch();

            auto* head = new QTreeWidgetItem(view->m_branches);
            head->setText(0, tr("HEAD (Current Branch)"));
            head->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("current_branch_label")));
            head->setData(0, k_branch_role, QStringLiteral("HEAD"));
            auto* local = new QTreeWidgetItem(view->m_branches);
            local->setText(0, tr("Local"));
            local->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
            auto* remote = new QTreeWidgetItem(view->m_branches);
            remote->setText(0, tr("Remote"));
            remote->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
            QHash<QString, QTreeWidgetItem*> remotes;

            for (const QString& line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            {
                const QStringList parts = line.split(QChar(0x1f));
                if (parts.size() < 5)
                {
                    continue;
                }
                const QString& ref = parts[0];
                if (parts[4].trimmed() == QLatin1String("*"))
                {
                    view->m_head_hash = parts[1];
                }
                if (ref.startsWith(QLatin1String("refs/heads/")))
                {
                    const QString name = ref.mid(11);
                    view->m_local_branches.append(name);
                    auto* item = new QTreeWidgetItem(local);
                    item->setText(0, name);
                    item->setData(0, k_branch_role, name);
                    const bool favorite = name == QLatin1String("master") || name == QLatin1String("main");
                    item->setIcon(0, c_icon_painter::svg_icon(
                                         name == current ? (favorite ? QStringLiteral("current_branch_favorite_label")
                                                                     : QStringLiteral("current_branch_label"))
                                         : favorite      ? QStringLiteral("star")
                                                         : QStringLiteral("branch_label")));
                    // The tracking state ("[ahead 1, behind 2]") as the reference's incoming/outgoing counters.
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
                    view->m_remote_branches.append(name);
                    const QString remote_name = name.section(QLatin1Char('/'), 0, 0);
                    QTreeWidgetItem*& group = remotes[remote_name];
                    if (!group)
                    {
                        group = new QTreeWidgetItem(remote);
                        group->setText(0, remote_name);
                        group->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
                    }
                    auto* item = new QTreeWidgetItem(group);
                    item->setText(0, name.section(QLatin1Char('/'), 1));
                    item->setData(0, k_branch_role, name);
                    item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("branch_label")));
                }
            }
            remote->setHidden(remote->childCount() == 0);
            for (QTreeWidgetItemIterator it(view->m_branches); *it; ++it)
            {
                if ((*it)->childCount() > 0)
                {
                    (*it)->setExpanded(!collapsed.contains((*it)->text(0)));
                }
            }
            view->reload_log();
        },
        false);
}

void c_git_log_view::go_to_ref(const QString& text)
{
    int row = m_model->find(text);
    if (row < 0)
    {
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
    }
    if (row >= 0)
    {
        m_table->selectRow(row);
        m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
    }
}

void c_git_log_view::update_selection_details()
{
    if (!m_table || !m_changes || !m_details)
    {
        return;
    }
    const int generation = ++m_detail_generation;
    QModelIndexList rows = m_table->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const QModelIndex& a, const QModelIndex& b) { return a.row() < b.row(); });
    if (rows.isEmpty())
    {
        m_changes->clear();
        m_details->clear();
        return;
    }
    const log_commit_t& newest = m_model->commit(rows.first().row());
    const log_commit_t& oldest = m_model->commit(rows.last().row());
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
        m_details->setHtml(QStringLiteral("<p style='color:%1'>%2</p>")
                               .arg(get_palette().text_muted.name(), tr("%1 commits selected").arg(rows.size())));
        return;
    }
    m_git->run(
        { QStringLiteral("show"), QStringLiteral("-s"),
          QStringLiteral("--format=%H%x1f%an%x1f%ae%x1f%at%x1f%cn%x1f%ct%x1f%B"), hash },
        [self, generation, hash](int, const QString& output)
        {
            if (!self || generation != self->m_detail_generation)
            {
                return;
            }
            self->m_git->run(
                { QStringLiteral("branch"), QStringLiteral("-a"), QStringLiteral("--format=%(refname:short)"),
                  QStringLiteral("--contains"), hash },
                [self, generation, output](int, const QString& branches_output)
                {
                    if (!self || generation != self->m_detail_generation)
                    {
                        return;
                    }
                    const palette_t& pal = get_palette();
                    const QStringList parts = output.split(QChar(0x1f));
                    if (parts.size() < 7)
                    {
                        return;
                    }
                    const QString muted = pal.text_muted.name();
                    const QString message = parts.mid(6).join(QChar(0x1f)).trimmed();
                    const QDateTime author_time = QDateTime::fromSecsSinceEpoch(parts[3].toLongLong());
                    QString html = QStringLiteral("<div style='white-space:pre-wrap; margin-bottom:10px'>%1</div>")
                                       .arg(message.toHtmlEscaped());
                    html += QStringLiteral("<div style='color:%1; margin-bottom:10px'>%2 %3 &lt;%4&gt; on %5 at %6")
                                .arg(muted, parts[0].left(8), parts[1].toHtmlEscaped(), parts[2].toHtmlEscaped(),
                                     author_time.toString(QStringLiteral("dd.MM.yy")),
                                     author_time.toString(QStringLiteral("HH:mm")));
                    if (parts[4] != parts[1] || parts[5] != parts[3])
                    {
                        const QDateTime commit_time = QDateTime::fromSecsSinceEpoch(parts[5].toLongLong());
                        html += QStringLiteral("<br>committed by %1 on %2 at %3")
                                    .arg(parts[4].toHtmlEscaped(), commit_time.toString(QStringLiteral("dd.MM.yy")),
                                         commit_time.toString(QStringLiteral("HH:mm")));
                    }
                    html += QStringLiteral("</div>");

                    // References of the commit and the branches containing it (ReferencesPanel,
                    // ContainingBranchesPanel).
                    const int row = self->m_model->find(parts[0]);
                    if (row >= 0 && !self->m_model->commit(row).refs.isEmpty())
                    {
                        QStringList names;
                        for (const log_ref_t& ref : self->m_model->commit(row).refs)
                        {
                            if (ref.kind == e_log_ref_kind::head)
                            {
                                continue;
                            }
                            const QColor color = ref.kind == e_log_ref_kind::local    ? pal.log_local
                                                 : ref.kind == e_log_ref_kind::remote ? pal.log_remote
                                                                                      : pal.log_tag;
                            names << QStringLiteral("<span style='color:%1'>◆</span>&nbsp;%2")
                                         .arg(color.name(), ref.name.toHtmlEscaped());
                        }
                        html += QStringLiteral("<div style='margin-bottom:10px'>%1</div>")
                                    .arg(names.join(QStringLiteral("&nbsp;&nbsp;&nbsp;")));
                    }
                    QStringList branches;
                    for (const QString& branch : branches_output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                    {
                        if (!branch.endsWith(QLatin1String("/HEAD")) && !branch.startsWith(QLatin1Char('(')))
                        {
                            branches << branch.trimmed().toHtmlEscaped();
                        }
                    }
                    html += QStringLiteral("<div style='color:%1'>%2</div>")
                                .arg(muted, branches.size() == 1 ? QObject::tr("In 1 branch: %1").arg(branches.first())
                                                                 : QObject::tr("In %1 branches: %2")
                                                                       .arg(branches.size())
                                                                       .arg(branches.join(QStringLiteral(", "))));
                    self->m_details->setHtml(html);
                },
                false);
        },
        false);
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
}

void c_git_log_view::open_change_diff(QTreeWidgetItem* item)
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
    const auto show_right = [self, hash, base, path, status, left]()
    {
        const auto finish = [self, hash, base, path, left](const QString& right)
        {
            if (self)
            {
                show_text_diff_dialog(self, path, base.isEmpty() ? QString() : base.left(8), *left, hash.left(8),
                                      right);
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

} // namespace ts_ide
