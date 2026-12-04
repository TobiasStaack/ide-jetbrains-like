/**
 * @file widgets/progress_dialog.h
 * @brief Modal progress window like the reference's ProgressWindow / ProgressDialogUI of the new UI.
 */
#pragma once

#include <QDialog>

class QLabel;
class QPushButton;
class QTimer;

namespace ts_ide
{

class c_progress_bar;

/**
 * @brief Undecorated modal progress dialog of the reference (ProgressDialog with ProgressDialogUI).
 *
 * The reference's layout: a 24 px title strip (TitlePanel, Popup.Header.activeBackground, centred title), below it a
 * body with insets 6 / 10 / 10 / 10 in Popup.background holding a 450 px wide column (the text line, the 4 px
 * progress bar and the grey details line in Label.infoForeground) and, right of it, the Cancel and the hidden
 * "Minimize" (background) buttons. Escape presses Cancel, which then disables itself. ProgressWindow shows the dialog
 * only 300 ms after the task starts, so short tasks never show it. Long texts are shortened from the left at path
 * separators with "..." (fitTextToLabel).
 */
class c_progress_dialog : public QDialog
{
    Q_OBJECT

public:
    /// The reference's ProgressWindow.delayInMillis.
    static constexpr int c_show_delay_ms = 300;

    /**
     * @brief Creates the hidden dialog.
     * @param title  Title (the task's progress title, e.g. "Reformat Code").
     * @param parent Parent window.
     */
    explicit c_progress_dialog(const QString& title, QWidget* parent = nullptr);

    /** @brief Starts the task: the dialog appears after c_show_delay_ms unless finish() is called earlier. */
    void start();

    /** @brief Ends the task and closes the dialog. */
    void finish();

    /**
     * @brief Sets the text line above the bar (ProgressIndicator.setText).
     * @param text Text.
     */
    void set_text(const QString& text);

    /**
     * @brief Sets the grey details line below the bar (ProgressIndicator.setText2).
     * @param details Details text.
     */
    void set_details(const QString& details);

    /**
     * @brief Shows a determinate fraction (ProgressIndicator.setFraction).
     * @param fraction Done part between 0 and 1.
     */
    void set_fraction(double fraction);

    /**
     * @brief Switches the bar to the indeterminate mode.
     * @param indeterminate True for the indeterminate mode.
     */
    void set_indeterminate(bool indeterminate);

    /**
     * @brief Returns whether Cancel was pressed.
     * @return True after a cancel request.
     */
    bool is_canceled() const { return m_canceled; }

public slots:
    /** @brief Cancel, Escape: requests cancellation instead of closing the dialog. */
    void reject() override;

signals:
    /** @brief Cancel (or Escape) was pressed. */
    void cancel_requested();

protected:
    /**
     * @brief Paints the title strip, the body and the 1 px border.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Re-fits the texts to the new label widths.
     * @param event Resize event.
     */
    void resizeEvent(QResizeEvent* event) override;

    /**
     * @brief Moves the undecorated dialog when its title strip is dragged.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override;

    /**
     * @brief Moves the undecorated dialog when its title strip is dragged.
     * @param event Mouse event.
     */
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    QLabel* m_title = nullptr;         ///< Title in the strip.
    QLabel* m_text = nullptr;          ///< Text line.
    QLabel* m_details = nullptr;       ///< Grey details line.
    c_progress_bar* m_bar = nullptr;   ///< Progress bar.
    QPushButton* m_cancel = nullptr;   ///< Cancel button.
    QPushButton* m_minimize = nullptr; ///< "Minimize" (hidden: the reformat task cannot be sent to background).
    QTimer* m_show_timer = nullptr;    ///< Delays the appearance by c_show_delay_ms.
    QString m_full_text;               ///< Unshortened text line.
    QString m_full_details;            ///< Unshortened details line.
    QPoint m_drag_offset;              ///< Pointer offset of a title drag.
    bool m_canceled = false;           ///< True after a cancel request.
    bool m_finished = false;           ///< True after finish().

    /** @brief Shortens the texts to the label widths (the reference's fitTextToLabel). */
    void fit_texts();
};

} // namespace ts_ide
