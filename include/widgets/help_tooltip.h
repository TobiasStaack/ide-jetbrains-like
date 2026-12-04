/**
 * @file widgets/help_tooltip.h
 * @brief Rich action tooltip (title, grey shortcut, description) matching the reference "HelpTooltip".
 */
#pragma once

#include <QPointer>
#include <QTimer>
#include <QWidget>

class QLabel;

namespace ts_ide
{

/**
 * @brief Popup used as the tooltip of toolbar and header buttons.
 *
 * It follows the reference HelpTooltip of the new UI: a rounded (6 px, 8 px when multi-line) popup filled with
 * ToolTip.background, the title in ToolTip.foreground followed by two spaces and the shortcut in
 * ToolTip.shortcutForeground, and an optional description in ToolTip.infoForeground one point smaller. It opens
 * 500 ms after the pointer enters the owner, 20 px below the cursor, hides 150 ms after the pointer leaves and
 * dismisses itself after 10 s (30 s when multi-line).
 */
class c_help_tooltip : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Installs the tooltip on a widget, replacing its plain Qt tooltip.
     *
     * Calling it again only updates the texts. With an empty title the owner's QWidget::toolTip() is used, so
     * widgets that keep calling setToolTip() stay in sync.
     *
     * @param owner       Widget that shows the tooltip on hover.
     * @param title       Action text (may be empty to use the owner's toolTip()).
     * @param shortcut    Shortcut text shown in grey after the title (may be empty).
     * @param description Optional description shown below the title.
     */
    static void install(QWidget* owner, const QString& title = {}, const QString& shortcut = {},
                        const QString& description = {});

    /**
     * @brief Hides the tooltip that is currently shown, if any.
     */
    static void hide_current();

protected:
    /**
     * @brief Paints the rounded background.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Tracks the owners' hover state and suppresses their plain Qt tooltips.
     * @param watched Owner widget.
     * @param event   Event.
     * @return True if the event was consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /**
     * @brief Creates the popup.
     */
    c_help_tooltip();

    /**
     * @brief Returns the single popup instance.
     * @return Popup.
     */
    static c_help_tooltip* instance();

    /**
     * @brief Fills the popup with the owner's texts and shows it next to the cursor.
     */
    void show_for_owner();

    QPointer<QWidget> m_owner;       ///< Widget the tooltip is scheduled or shown for.
    QLabel* m_title = nullptr;       ///< Title and shortcut line.
    QLabel* m_description = nullptr; ///< Description paragraph.
    QTimer m_show_timer;             ///< Initial delay before showing.
    QTimer m_hide_timer;             ///< Hide delay after leaving and the auto-dismiss timeout.
    bool m_multiline = false;        ///< True for the larger multi-line layout.
};

} // namespace ts_ide
