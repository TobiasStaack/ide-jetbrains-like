/**
 * @file widgets/diff_viewer.h
 * @brief The reference diff viewer: side-by-side and unified modes, change highlighting with inner word fragments,
 *        synchronized scrolling, difference navigation (F7 / Shift+F7) and a diff dialog built on it.
 */
#pragma once

#include <functional>

#include <QStringList>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QStackedWidget;

namespace ts_ide
{

/**
 * @brief Kind of a diff chunk.
 */
enum class e_diff_kind
{
    equal,    ///< Unchanged lines.
    inserted, ///< Lines only on the right.
    deleted,  ///< Lines only on the left.
    modified  ///< Lines replaced by other lines.
};

/**
 * @brief A run of lines with the same kind.
 */
struct diff_chunk_t
{
    e_diff_kind kind = e_diff_kind::equal; ///< Chunk kind.
    int left_start = 0;                    ///< First left line (0-based).
    int left_count = 0;                    ///< Number of left lines.
    int right_start = 0;                   ///< First right line (0-based).
    int right_count = 0;                   ///< Number of right lines.
};

/**
 * @brief Computes the line diff of two texts (Myers algorithm), merging adjacent deletes and inserts into
 *        modified chunks.
 * @param left  Left lines.
 * @param right Right lines.
 * @return Chunks covering both sides in order.
 */
QVector<diff_chunk_t> compute_line_diff(const QStringList& left, const QStringList& right);

/**
 * @brief Side-by-side / unified diff viewer.
 */
class c_diff_viewer : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates an empty viewer.
     * @param parent Parent widget.
     */
    explicit c_diff_viewer(QWidget* parent = nullptr);

    /**
     * @brief Shows the difference of two texts.
     * @param left_title  Title above the left side.
     * @param left        Left (old) text.
     * @param right_title Title above the right side.
     * @param right       Right (new) text.
     */
    void set_texts(const QString& left_title, const QString& left, const QString& right_title, const QString& right);

    /**
     * @brief Switches between the side-by-side and unified viewer.
     * @param unified True for the unified viewer.
     */
    void set_unified(bool unified);

    /**
     * @brief Moves to the next or previous difference.
     * @param forward True for Next Difference (F7).
     * @return True if the caret moved.
     */
    bool go_to_difference(bool forward);

    /** @return Number of non-equal chunks. */
    int difference_count() const;

    /** @return Index of the current difference (-1 before the first). */
    int current_difference() const { return m_current; }

    /** @return The chunks. */
    const QVector<diff_chunk_t>& chunks() const { return m_chunks; }

protected:
    /**
     * @brief Handles F7 / Shift+F7.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Rebuilds both views from the texts and chunks. */
    void rebuild();

    /**
     * @brief Applies line backgrounds and inner word fragments to one side.
     * @param view  Side editor.
     * @param left  True for the left side.
     */
    void highlight_side(QPlainTextEdit* view, bool left);

    /** @brief Fills the unified view. */
    void build_unified();

    /** @brief Updates the "N differences" label. */
    void update_status();

    QStringList m_left;                     ///< Left lines.
    QStringList m_right;                    ///< Right lines.
    QVector<diff_chunk_t> m_chunks;         ///< Diff chunks.
    int m_current = -1;                     ///< Current difference index.
    std::function<void()> m_update_navigation; ///< Enables Previous / Next Difference.
    QComboBox* m_mode = nullptr;            ///< Viewer selector.
    QLabel* m_status = nullptr;             ///< Difference count.
    QLabel* m_left_title = nullptr;         ///< Left title.
    QLabel* m_right_title = nullptr;        ///< Right title.
    QStackedWidget* m_stack = nullptr;      ///< Side-by-side / unified pages.
    QPlainTextEdit* m_left_view = nullptr;  ///< Left editor.
    QPlainTextEdit* m_right_view = nullptr; ///< Right editor.
    QWidget* m_divider = nullptr;           ///< Connector strip between the sides.
    QPlainTextEdit* m_unified = nullptr;    ///< Unified editor.
    QVector<int> m_unified_rows;            ///< Unified row of the first line of each chunk.
    bool m_syncing = false;                 ///< Guards scroll synchronization.
};

/**
 * @brief Shows the diff dialog for two texts.
 * @param parent      Parent widget.
 * @param title       Dialog title.
 * @param left_title  Left side title.
 * @param left        Left text.
 * @param right_title Right side title.
 * @param right       Right text.
 */
void show_text_diff_dialog(QWidget* parent, const QString& title, const QString& left_title, const QString& left,
                           const QString& right_title, const QString& right);

/**
 * @brief Shows a unified diff (git output, possibly several files) in the diff viewer: each file's hunks are split
 *        into their old and new sides.
 * @param parent Parent widget.
 * @param title  Dialog title.
 * @param diff   Unified diff text.
 */
void show_unified_diff_dialog(QWidget* parent, const QString& title, const QString& diff);

} // namespace ts_ide
