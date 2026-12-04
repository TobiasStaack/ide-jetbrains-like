/**
 * @file widgets/progress_bar.h
 * @brief Thin progress bar painted like the reference's DarculaProgressBarUI.
 */
#pragma once

#include <QWidget>

class QTimer;

namespace ts_ide
{

/**
 * @brief Progress bar of the reference's DarculaProgressBarUI.
 *
 * The bar is a 4 px stripe with fully rounded ends, centred vertically. Determinate: the track in
 * ProgressBar.trackColor and the done part in ProgressBar.progressColor. Indeterminate: a cyclic gradient from
 * ProgressBar.indeterminateStartColor to ProgressBar.indeterminateEndColor that moves 12 px every 50 ms and repeats
 * after 16 frames (cycle time 800 ms).
 */
class c_progress_bar : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates an indeterminate bar.
     * @param parent Parent widget.
     */
    explicit c_progress_bar(QWidget* parent = nullptr);

    /**
     * @brief Shows a determinate fraction.
     * @param fraction Done part between 0 and 1.
     */
    void set_fraction(double fraction);

    /**
     * @brief Switches to the moving indeterminate gradient.
     * @param indeterminate True for the indeterminate mode.
     */
    void set_indeterminate(bool indeterminate);

    /**
     * @brief Returns whether the bar is indeterminate.
     * @return True in the indeterminate mode.
     */
    bool is_indeterminate() const { return m_indeterminate; }

    /**
     * @brief Returns the shown fraction.
     * @return Done part between 0 and 1.
     */
    double fraction() const { return m_fraction; }

    /**
     * @brief Returns the preferred size (the 4 px stripe).
     * @return Size hint.
     */
    QSize sizeHint() const override;

protected:
    /**
     * @brief Paints the stripe.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Starts the animation when the bar becomes visible.
     * @param event Show event.
     */
    void showEvent(QShowEvent* event) override;

    /**
     * @brief Stops the animation while the bar is hidden.
     * @param event Hide event.
     */
    void hideEvent(QHideEvent* event) override;

private:
    double m_fraction = 0.0;     ///< Done part (determinate mode).
    bool m_indeterminate = true; ///< True while the gradient moves.
    int m_frame = 0;             ///< Animation index (0 … 15).
    QTimer* m_timer = nullptr;   ///< 50 ms repaint timer of the indeterminate mode.

    /** @brief Starts or stops the animation timer for the current mode and visibility. */
    void update_timer();
};

} // namespace ts_ide
