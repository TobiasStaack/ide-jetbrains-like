/**
 * @file editor/folding_model.h
 * @brief Brace and block-comment based code folding, fold markers in the gutter, indent guides and the right margin.
 */
#pragma once

#include <QObject>
#include <QVector>

class QPainter;
class QPlainTextEdit;
class QRect;

namespace ts_ide
{

/**
 * @brief One foldable region spanning whole lines.
 */
struct fold_region_t
{
    int start_block = 0;    ///< Line holding the opening brace / comment start.
    int end_block = 0;      ///< Line holding the closing brace / comment end.
    int indent_column = 0;  ///< Visual indentation column of the start line (indent guide position).
    bool comment = false;   ///< Block comment region (no indent guide).
    bool collapsed = false; ///< Region is folded.
};

/**
 * @brief Folding state of one editor plus the painting of its fold markers, folded placeholders, indent guides
 *        and right margin, following the reference editor (new UI).
 *
 * The model is a child object of the editor, created on first use by for_editor(). Regions are recomputed lazily
 * after every document change; collapsed regions keep their state when their start line still opens a region.
 */
class c_folding_model : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Returns the folding model of an editor, creating it on first use.
     * @param editor Editor.
     * @return The model (owned by the editor).
     */
    static c_folding_model* for_editor(QPlainTextEdit* editor);

    /**
     * @brief Width of the folding area at the right end of the gutter.
     * @return Width in pixels.
     */
    static int area_width();

    /**
     * @brief Returns the current regions, recomputing them when the document changed.
     * @return Regions ordered by start line.
     */
    const QVector<fold_region_t>& regions();

    /**
     * @brief Paints the fold marker of one gutter row.
     * @param painter Gutter painter.
     * @param x       Left edge of the folding area.
     * @param top     Row top.
     * @param height  Row height.
     * @param block   Block number of the row.
     */
    void paint_gutter_row(QPainter& painter, int x, int top, int height, int block);

    /**
     * @brief Paints indent guides, the right margin and folded placeholders into the editor viewport.
     * @param painter Viewport painter.
     * @param clip    Area to repaint.
     */
    void paint_viewport(QPainter& painter, const QRect& clip);

    /**
     * @brief Toggles the region starting or ending on a line.
     * @param block Block number.
     * @return True if a region was toggled.
     */
    bool toggle_at(int block);

    /**
     * @brief Sets whether the mouse is over the gutter (expanded markers are only shown then).
     * @param hovered Mouse inside the gutter.
     */
    void set_gutter_hovered(bool hovered);

    /**
     * @brief Expands every collapsed region or collapses every region.
     * @param collapsed Target state.
     */
    void set_all_collapsed(bool collapsed);

    /**
     * @brief Sets the collapsed state of one region without updating the view (call commit() afterwards).
     * @param index     Index into regions().
     * @param collapsed Target state.
     */
    void set_region_collapsed(int index, bool collapsed);

    /**
     * @brief Applies changed region states: moves a hidden caret to the start of its folded region and updates
     *        the block visibility.
     */
    void commit();

private:
    /**
     * @brief Creates the model.
     * @param editor Owning editor.
     */
    explicit c_folding_model(QPlainTextEdit* editor);

    /**
     * @brief Scans the document for regions.
     */
    void rebuild();

    /**
     * @brief Applies the collapsed state of all regions to block visibility.
     */
    void apply_visibility();

    /**
     * @brief Expands the regions hiding the caret line.
     */
    void reveal_caret();

    /**
     * @brief Returns the innermost expanded brace region containing the caret.
     * @return Region index or -1.
     */
    int caret_region() const;

    QPlainTextEdit* m_editor;         ///< Owning editor.
    QVector<fold_region_t> m_regions; ///< Regions ordered by start line.
    bool m_dirty = true;              ///< Regions must be recomputed.
    bool m_hovered = false;           ///< Mouse is over the gutter.
};

} // namespace ts_ide
