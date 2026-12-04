/**
 * @file vcs/git_log_graph.cpp
 * @brief Implementation of the commit graph layout of the Log tab.
 */
#include "vcs/git_log_graph.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <numeric>
#include <unordered_set>

namespace ts_ide
{

namespace
{

constexpr int k_sample_size = 20000; ///< The reference SAMPLE_SIZE of calculateRecommendedWidth().

/**
 * @brief One edge of the linear graph.
 */
struct edge_t
{
    int up = 0;          ///< Row of the child.
    int down = -1;       ///< Row of the parent (-1: not loaded, the reference DOTTED_ARROW_DOWN special edge).
    bool dashed = false; ///< Connection through hidden commits.
};

/**
 * @brief One element of a row before positions are known: the node of the row or an edge.
 */
struct element_t
{
    bool node = false; ///< True for the node of the row.
    int id = 0;        ///< Row of the node or index of the edge.
};

/// Arrow types of the reference EdgePrintElement.Type (none, down, up).
enum class e_arrow
{
    none,
    down,
    up
};

/**
 * @brief Lays out one graph; mirrors the reference classes named in the header.
 */
class c_graph_builder
{
public:
    /**
     * @brief Creates the builder (the reference PrintElementGeneratorImpl constructor with showLongEdges).
     * @param input      Per-row input.
     * @param long_edges Shows long edges.
     */
    c_graph_builder(const std::vector<log_graph_input_t>& input, bool long_edges)
        : m_input(input), m_count(int(input.size())), m_long_edge_size(long_edges ? 1000 : 30),
          m_visible_part_size(long_edges ? 250 : 1), m_edge_with_arrow_size(long_edges ? 30 : INT_MAX)
    {
        m_adjacent.resize(m_count);
        for (int row = 0; row < m_count; ++row)
        {
            for (const log_graph_parent_t& parent : input[row].parents)
            {
                if (parent.row >= 0 && parent.row <= row)
                {
                    continue; // Parents always come after their children in the log order.
                }
                const int id = int(m_edges.size());
                m_edges.push_back({ row, parent.row, parent.dashed || parent.row < 0 });
                m_adjacent[row].push_back(id);
                if (parent.row >= 0)
                {
                    m_adjacent[parent.row].push_back(id);
                }
            }
        }
    }

    /**
     * @brief Runs the layout.
     * @param rows        Receives the rows.
     * @param recommended Receives the recommended width.
     */
    void build(std::vector<log_graph_row_t>& rows, int& recommended)
    {
        build_layout();
        collect_row_elements();
        rows.assign(m_count, {});
        for (int row = 0; row < m_count; ++row)
        {
            build_row(row, rows[row]);
        }
        recommended = recommended_width();
    }

private:
    /** @brief Assigns layout indices like the reference GraphLayoutBuilder (DFS from the sorted heads). */
    void build_layout()
    {
        m_layout.assign(m_count, 0);
        std::vector<char> has_child(m_count, 0);
        for (const edge_t& edge : m_edges)
        {
            if (edge.down >= 0)
            {
                has_child[edge.down] = 1;
            }
        }
        // Heads: commits without loaded children plus every branch head, sorted by the branch layout order.
        std::vector<int> heads;
        for (int row = 0; row < m_count; ++row)
        {
            if (!has_child[row] || m_input[row].has_refs)
            {
                heads.push_back(row);
            }
        }
        std::stable_sort(heads.begin(), heads.end(),
                         [this](int a, int b)
                         {
                             const log_graph_input_t& x = m_input[a];
                             const log_graph_input_t& y = m_input[b];
                             if (x.has_refs != y.has_refs)
                             {
                                 return x.has_refs;
                             }
                             if (x.has_refs && x.head_rank != y.head_rank)
                             {
                                 return x.head_rank < y.head_rank;
                             }
                             if (x.has_refs && x.head_ref != y.head_ref)
                             {
                                 return x.head_ref < y.head_ref;
                             }
                             return a < b;
                         });
        int current = 1;
        std::vector<int> stack;
        for (const int head : heads)
        {
            if (m_layout[head] != 0)
            {
                continue;
            }
            m_head_rows.push_back(head);
            m_head_layouts.push_back(current);
            stack.assign(1, head);
            while (!stack.empty())
            {
                const int node = stack.back();
                const bool first_visit = m_layout[node] == 0;
                if (first_visit)
                {
                    m_layout[node] = current;
                }
                int next = -1;
                for (const int id : m_adjacent[node])
                {
                    const edge_t& edge = m_edges[id];
                    if (edge.up == node && edge.down >= 0 && m_layout[edge.down] == 0)
                    {
                        next = edge.down;
                        break;
                    }
                }
                if (next < 0)
                {
                    if (first_visit)
                    {
                        ++current;
                    }
                    stack.pop_back();
                }
                else
                {
                    stack.push_back(next);
                }
            }
        }
    }

    /**
     * @brief Returns the colour of a node like the reference GraphColorGetterByHead and GraphColorManagerImpl.
     * @param row Row of the node.
     * @return Colour id.
     */
    int node_color(int row) const
    {
        const int layout = m_layout[row];
        const auto it = std::upper_bound(m_head_layouts.begin(), m_head_layouts.end(), layout);
        const int order = std::max(0, int(it - m_head_layouts.begin()) - 1);
        const int head = m_head_rows.empty() ? row : m_head_rows[order];
        if (m_layout[head] != layout)
        {
            return layout;
        }
        return m_input[head].head_ref.isEmpty() ? 0 : java_string_hash(m_input[head].head_ref);
    }

    /**
     * @brief Returns the colour of an edge (the reference PrintElementPresentationManagerImpl.getColorId()).
     * @param edge Edge.
     * @return Colour id.
     */
    int edge_color(const edge_t& edge) const
    {
        if (edge.down < 0)
        {
            return node_color(edge.up);
        }
        return m_layout[edge.up] >= m_layout[edge.down] ? node_color(edge.up) : node_color(edge.down);
    }

    /**
     * @brief Returns whether an edge is drawn in a row (the reference isEdgeVisibleInRow()).
     * @param edge Edge.
     * @param row  Row.
     * @return True if visible.
     */
    bool visible_in_row(const edge_t& edge, int row) const
    {
        if (edge.down < 0)
        {
            return false;
        }
        return edge.down - edge.up < m_long_edge_size ||
               std::min(row - edge.up, edge.down - row) <= m_visible_part_size;
    }

    /**
     * @brief Returns the arrow of an edge in a row (the reference getArrowType()).
     * @param edge Edge.
     * @param row  Row.
     * @return Arrow type.
     */
    e_arrow arrow_type(const edge_t& edge, int row) const
    {
        if (edge.down < 0)
        {
            return edge.up == row - 1 ? e_arrow::down : e_arrow::none;
        }
        if (edge.down - edge.up >= m_long_edge_size)
        {
            if (row - edge.up == m_visible_part_size)
            {
                return e_arrow::down;
            }
            if (edge.down - row == m_visible_part_size)
            {
                return e_arrow::up;
            }
        }
        if (edge.down - edge.up >= m_edge_with_arrow_size)
        {
            if (row - edge.up == 1)
            {
                return e_arrow::down;
            }
            if (edge.down - row == 1)
            {
                return e_arrow::up;
            }
        }
        return e_arrow::none;
    }

    /**
     * @brief Compares an edge with a node (the reference GraphElementComparatorByLayoutIndex.compare2()).
     * @param id   Edge.
     * @param node Row of the node.
     * @return Comparison result.
     */
    int compare_edge_node(int id, int node) const
    {
        const edge_t& edge = m_edges[id];
        if (edge.down < 0)
        {
            return m_layout[edge.up] - m_layout[node];
        }
        const int max_layout = std::max(m_layout[edge.up], m_layout[edge.down]);
        return max_layout != m_layout[node] ? max_layout - m_layout[node] : edge.up - node;
    }

    /**
     * @brief Compares two row elements (the reference GraphElementComparatorByLayoutIndex.compare()).
     * @param a First element.
     * @param b Second element.
     * @return Comparison result.
     */
    int compare(const element_t& a, const element_t& b) const
    {
        if (!a.node && !b.node)
        {
            const edge_t& e1 = m_edges[a.id];
            const edge_t& e2 = m_edges[b.id];
            if (e1.down < 0)
            {
                return -compare_edge_node(b.id, e1.up);
            }
            if (e2.down < 0)
            {
                return compare_edge_node(a.id, e2.up);
            }
            if (e1.up == e2.up)
            {
                return e1.down < e2.down ? -compare_edge_node(b.id, e1.down) : compare_edge_node(a.id, e2.down);
            }
            return e1.up < e2.up ? compare_edge_node(a.id, e2.up) : -compare_edge_node(b.id, e1.up);
        }
        if (!a.node && b.node)
        {
            return compare_edge_node(a.id, b.id);
        }
        if (a.node && !b.node)
        {
            return -compare_edge_node(b.id, a.id);
        }
        return 0;
    }

    /** @brief Collects and sorts the visible elements of every row (the reference getSortedVisibleElementsInRow()). */
    void collect_row_elements()
    {
        m_rows.assign(m_count, {});
        for (int row = 0; row < m_count; ++row)
        {
            m_rows[row].push_back({ true, row });
        }
        for (int id = 0; id < int(m_edges.size()); ++id)
        {
            const edge_t& edge = m_edges[id];
            if (edge.down < 0)
            {
                if (edge.up + 1 < m_count)
                {
                    m_rows[edge.up + 1].push_back({ false, id });
                }
                continue;
            }
            const int length = edge.down - edge.up;
            if (length < m_long_edge_size)
            {
                for (int row = edge.up + 1; row < edge.down; ++row)
                {
                    m_rows[row].push_back({ false, id });
                }
            }
            else
            {
                for (int row = edge.up + 1; row < edge.down; ++row)
                {
                    if (std::min(row - edge.up, edge.down - row) <= m_visible_part_size)
                    {
                        m_rows[row].push_back({ false, id });
                    }
                    else if (row < edge.down - m_visible_part_size)
                    {
                        row = edge.down - m_visible_part_size - 1; // Skip the hidden middle part.
                    }
                }
            }
        }
        for (std::vector<element_t>& elements : m_rows)
        {
            std::stable_sort(elements.begin(), elements.end(),
                             [this](const element_t& a, const element_t& b) { return compare(a, b) < 0; });
        }
    }

    /**
     * @brief Returns the position an edge continues at in another row (the reference createEndPositionFunction()).
     * @param id  Edge.
     * @param row Other row.
     * @param up  True when looking at the row above.
     * @return Position or -1.
     */
    int end_position(int id, int row, bool up) const
    {
        if (row < 0 || row >= m_count)
        {
            return -1;
        }
        const std::vector<element_t>& elements = m_rows[row];
        for (int i = 0; i < int(elements.size()); ++i)
        {
            if (!elements[i].node && elements[i].id == id)
            {
                return i;
            }
        }
        const int node = up ? m_edges[id].up : m_edges[id].down;
        if (node == row)
        {
            for (int i = 0; i < int(elements.size()); ++i)
            {
                if (elements[i].node)
                {
                    return i;
                }
            }
        }
        return -1;
    }

    /**
     * @brief Builds the print elements of a row (the reference getPrintElements()).
     * @param row Row.
     * @param out Output row.
     */
    void build_row(int row, log_graph_row_t& out) const
    {
        const std::vector<element_t>& elements = m_rows[row];
        const auto add_edge = [&](int position, int id, bool from_node)
        {
            const edge_t& edge = m_edges[id];
            const e_arrow arrow = arrow_type(edge, row);
            const int down = end_position(id, row + 1, false);
            const int up = end_position(id, row - 1, true);
            const int color = edge_color(edge);
            if (down >= 0)
            {
                out.elements.push_back(
                    { position, down, false, true, false, arrow == e_arrow::down, edge.dashed, color });
            }
            else if (!from_node && arrow == e_arrow::down)
            {
                out.elements.push_back({ position, position, false, true, true, true, edge.dashed, color });
            }
            if (up >= 0)
            {
                out.elements.push_back({ position, up, false, false, false, arrow == e_arrow::up, edge.dashed, color });
            }
            else if (!from_node && arrow == e_arrow::up)
            {
                out.elements.push_back({ position, position, false, false, true, true, edge.dashed, color });
            }
        };
        for (int position = 0; position < int(elements.size()); ++position)
        {
            const element_t& element = elements[position];
            if (element.node)
            {
                for (const int id : m_adjacent[row])
                {
                    add_edge(position, id, true);
                }
                out.node_position = position;
                out.node_color = node_color(row);
            }
            else
            {
                add_edge(position, element.id, false);
            }
        }
        log_print_element_t node;
        node.node = true;
        node.position = out.node_position;
        node.color_id = out.node_color;
        out.elements.push_back(node);
        for (const log_print_element_t& element : out.elements)
        {
            out.max_index = std::max(out.max_index, float(element.position));
            if (!element.node)
            {
                out.max_index = std::max(out.max_index, (element.position + element.other_position) / 2.0f);
            }
        }
    }

    /**
     * @brief Returns the reference calculateRecommendedWidth().
     * @return Width in elements.
     */
    int recommended_width() const
    {
        if (m_count <= 1)
        {
            return m_count;
        }
        const int n = std::min(k_sample_size, m_count);
        double sum = 0;
        double sum_squares = 0;
        int edges_count = 0;
        std::unordered_set<int> current;
        for (int i = 0; i < n; ++i)
        {
            int up_arrows = 0;
            int down_arrows = 0;
            for (const int id : m_adjacent[i])
            {
                const edge_t& edge = m_edges[id];
                if (edge.down < 0)
                {
                    ++down_arrows;
                }
                else if (edge.down == i)
                {
                    current.erase(id);
                }
                else
                {
                    current.insert(id);
                }
            }
            int new_edges = 0;
            for (const int id : current)
            {
                if (visible_in_row(m_edges[id], i))
                {
                    ++new_edges;
                }
                else
                {
                    const e_arrow arrow = arrow_type(m_edges[id], i);
                    down_arrows += arrow == e_arrow::down ? 1 : 0;
                    up_arrows += arrow == e_arrow::up ? 1 : 0;
                }
            }
            const int width = std::max(edges_count + up_arrows, new_edges + down_arrows);
            const double weight = 2.0 / (n * 1.1) * (1 + -0.9 * i / (n - 1));
            sum += width * weight;
            sum_squares += double(width) * width * weight;
            edges_count = new_edges;
        }
        const double deviation = std::sqrt(std::max(0.0, sum_squares - sum * sum));
        return int(std::lround(sum + deviation));
    }

    const std::vector<log_graph_input_t>& m_input; ///< Per-row input.
    int m_count;                                   ///< Number of rows.
    std::vector<edge_t> m_edges;                   ///< Edges.
    std::vector<std::vector<int>> m_adjacent;      ///< Edges per node (up and down).
    std::vector<int> m_layout;                     ///< Layout index per row.
    std::vector<int> m_head_rows;                  ///< Rows of the important heads in layout order.
    std::vector<int> m_head_layouts;               ///< Layout index of each important head.
    std::vector<std::vector<element_t>> m_rows;    ///< Sorted visible elements per row.
    int m_long_edge_size;                          ///< Edges at least this long are collapsed.
    int m_visible_part_size;                       ///< Rows shown at both ends of a collapsed edge.
    int m_edge_with_arrow_size;                    ///< Edges at least this long get arrows.
};

} // namespace

int java_string_hash(const QString& text)
{
    quint32 hash = 0;
    for (const QChar ch : text)
    {
        hash = hash * 31u + ch.unicode();
    }
    return int(qint32(hash));
}

void build_log_graph(const std::vector<log_graph_input_t>& input, bool long_edges, std::vector<log_graph_row_t>& rows,
                     int& recommended)
{
    c_graph_builder builder(input, long_edges);
    builder.build(rows, recommended);
}

} // namespace ts_ide
