/**
 * @file vcs/git_log_graph.h
 * @brief Commit graph layout of the Log tab, a port of the reference GraphLayoutBuilder, PrintElementGeneratorImpl,
 *        GraphElementComparatorByLayoutIndex and GraphColorGetterByHead.
 */
#pragma once

#include <QString>
#include <QVector>

#include <vector>

namespace ts_ide
{

/**
 * @brief One painted part of the graph in a row (the reference NodePrintElement and EdgePrintElement).
 */
struct log_print_element_t
{
    int position = 0;       ///< Position in the current row.
    int other_position = 0; ///< Position in the row above or below (edges only).
    bool node = false;      ///< True for the commit node.
    bool down = true;       ///< Edge leads to the row below (false: to the row above).
    bool terminal = false;  ///< Edge ends in this row with an arrow (the reference TerminalEdgePrintElement).
    bool arrow = false;     ///< Edge carries an arrow (collapsed long edge or not loaded parent).
    bool dashed = false;    ///< Edge connects commits through hidden ones (filtered log) or a not loaded parent.
    int color_id = 0;       ///< Colour id for the reference DefaultColorGenerator.
};

/**
 * @brief Graph input for one commit: the rows of its parents.
 */
struct log_graph_parent_t
{
    int row = -1;        ///< Row of the parent, or -1 if the parent is not loaded.
    bool dashed = false; ///< The connection skips hidden commits.
};

/**
 * @brief Graph input for one commit.
 */
struct log_graph_input_t
{
    std::vector<log_graph_parent_t> parents; ///< Parents in commit order.
    bool has_refs = false;                   ///< The commit is a branch or tag head.
    int head_rank = 0;                       ///< Rank of its best reference in the branch layout order.
    QString head_ref;                        ///< Name of its best reference (colour of the head fragment).
};

/**
 * @brief Graph output for one row.
 */
struct log_graph_row_t
{
    std::vector<log_print_element_t> elements; ///< Edges and the node.
    int node_position = 0;                     ///< Position of the node.
    int node_color = 0;                        ///< Colour id of the node.
    float max_index = 0;                       ///< Rightmost position used (the reference getGraphWidth()).
};

/**
 * @brief Lays out the whole graph.
 * @param input        One entry per row in log order (children before parents).
 * @param long_edges   Shows long edges (the reference Long Edges option).
 * @param rows         Receives one entry per row.
 * @param recommended  Receives the reference getRecommendedWidth() in elements.
 */
void build_log_graph(const std::vector<log_graph_input_t>& input, bool long_edges, std::vector<log_graph_row_t>& rows,
                     int& recommended);

/**
 * @brief Returns the Java String.hashCode() of a text, which the reference uses as the colour id of a branch head.
 * @param text Text.
 * @return Hash code.
 */
int java_string_hash(const QString& text);

} // namespace ts_ide
