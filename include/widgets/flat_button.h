/**
 * @file widgets/flat_button.h
 * @brief Flat, rounded button with an optional procedural icon and trailing chevron.
 */
#pragma once

#include "core/theme.h"

#include <QAbstractButton>

namespace ts_ide
{

/**
 * @brief Visual variants supported by c_flat_button.
 */
enum class e_button_style
{
    filled,   ///< Always shows a rounded background (e.g. "Open", "New Markdown File").
    ghost,    ///< Background only while hovered (toolbar / footer buttons).
    selected, ///< Permanently highlighted with the accent colour (active tool window).
    pill,     ///< Ghost button that shows a subtle selection fill while checked (panel tabs).
    toggle    ///< Ghost button that turns into the accent colour while checked (tool strip).
};

/**
 * @brief Custom-painted push button resembling IntelliJ's flat buttons.
 */
class c_flat_button : public QAbstractButton
{
    Q_OBJECT

public:
    /**
     * @brief Constructs the button.
     * @param icon   Icon drawn on the left (or centred if text is empty).
     * @param text   Label text; may be empty for icon-only buttons.
     * @param style  Visual variant.
     * @param parent Owning widget.
     */
    c_flat_button(e_icon icon, const QString& text, e_button_style style, QWidget* parent = nullptr);

    /**
     * @brief Enables or disables a small chevron on the right edge.
     * @param trailing_chevron True to show the chevron.
     * @param align_right      True to pin it to the far right instead of right after the text.
     */
    void set_chevron(bool trailing_chevron, bool align_right = false);

    /**
     * @brief Shows a small coloured badge dot on the icon's top-right corner.
     * @param color Badge colour; an invalid colour hides the badge.
     */
    void set_badge(const QColor& color);

    /**
     * @brief Shows the badge dot in a colour of the active palette, which follows theme switches.
     * @param role Palette field of the badge colour.
     */
    void set_badge(QColor palette_t::* role);

    /**
     * @brief Overrides the icon colour (defaults to palette_t::icon).
     * @param color New icon colour.
     */
    void set_icon_color(const QColor& color);

    /**
     * @brief Paints the icon in a colour of the active palette, which follows theme switches.
     * @param role Palette field of the icon colour.
     */
    void set_icon_color(QColor palette_t::* role);

    /**
     * @brief Overrides the hover background (e.g. the stronger tool window stripe hover).
     * @param color Hover colour; invalid restores the palette default.
     */
    void set_hover_color(const QColor& color);

    /**
     * @brief Sets the palette field that fills a checked pill (e.g. SearchEverywhere.Tab.selectedBackground).
     * @param role Palette field; the default is the selection colour.
     */
    void set_checked_role(QColor palette_t::* role);

    /**
     * @brief Marks a checked toggle as belonging to the focused tool window; only then is it painted blue.
     * @param active True while the tool window holds the focus.
     */
    void set_tool_active(bool active);

    /**
     * @brief Switches to the reference HeaderToolbarButtonLook of the main toolbar: pressed shows the hover fill and
     *        keyboard focus shows only the focus ring.
     * @param header True inside the main toolbar.
     */
    void set_header_look(bool header);

    /**
     * @brief Tells whether this stripe toggle is checked and its tool window holds the focus in the active window.
     * @return True if the button paints the selected stripe colours.
     */
    bool is_stripe_selected() const;

    /**
     * @brief Drops a stale hover state (e.g. after a drag that grabbed the mouse and suppressed the leave event).
     */
    void clear_hover();

    /**
     * @brief Sets the left/right padding.
     * @param padding Horizontal padding in pixels.
     */
    void set_padding(int padding);

    /**
     * @brief Overrides the label colour (defaults to palette_t::text).
     * @param color New text colour.
     */
    void set_text_color(const QColor& color);

    /**
     * @brief Paints the label in a colour of the active palette, which follows theme switches.
     * @param role Palette field of the label colour.
     */
    void set_text_color(QColor palette_t::* role);

    /**
     * @brief Changes the leading icon.
     * @param icon New icon.
     */
    void set_icon(e_icon icon);

    /**
     * @brief Uses an SVG resource (":/icons/<name>.svg") as the leading icon instead of an e_icon.
     * @param name Resource name (empty = back to the e_icon).
     */
    void set_svg(const QString& name);

    /**
     * @brief Recolours the SVG icon with a colour of the active palette (none = original colours).
     * @param role Palette field, or nullptr.
     */
    void set_svg_tint(QColor palette_t::* role);

    /**
     * @brief Sets the icon size (16 = default, 20 = tool window stripe / main toolbar like IntelliJ).
     * @param size Edge length in pixels.
     */
    void set_icon_size(int size);

    /**
     * @brief Sets the gap between icon and label (default 10; IntelliJ's main toolbar dropdowns use 4).
     * @param gap Gap in pixels.
     */
    void set_icon_gap(int gap);

    /**
     * @brief Sets the corner radius of the hover / pressed background.
     * @param radius Radius in pixels (default 6).
     */
    void set_corner_radius(qreal radius);

    /**
     * @brief Overlays the reference "dropdown" corner triangle on the icon (an action that opens a popup).
     * @param dropdown True to draw the triangle.
     */
    void set_dropdown_corner(bool dropdown);

    /**
     * @brief Computes the preferred size from icon, text and padding.
     * @return Preferred size.
     */
    QSize sizeHint() const override;

protected:
    /**
     * @brief Paints background, icon, text and chevron.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* event) override;

    /**
     * @brief Triggers a repaint when the hover state changes.
     * @param event Enter event.
     */
    void enterEvent(QEnterEvent* event) override;

    /**
     * @brief Triggers a repaint when the hover state changes.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override;

    /**
     * @brief Shows the focus state when the focus arrives by keyboard.
     * @param event Focus event.
     */
    void focusInEvent(QFocusEvent* event) override;

    /**
     * @brief Clears the focus state.
     * @param event Focus event.
     */
    void focusOutEvent(QFocusEvent* event) override;

    /**
     * @brief Repaints a checked toggle when its window gains or loses activation.
     * @param event Change event.
     */
    void changeEvent(QEvent* event) override;

private:
    e_icon m_icon;                ///< Leading icon.
    e_button_style m_style;       ///< Visual variant.
    bool m_chevron = false;       ///< Whether a chevron is drawn.
    bool m_chevron_right = false; ///< Chevron pinned to the right edge.
    QColor m_badge;               ///< Badge colour (invalid = hidden).
    QColor palette_t::* m_svg_tint = nullptr; ///< Palette field that recolours the SVG icon (nullptr = none).
    QColor m_icon_color;          ///< Fixed icon stroke colour (invalid = m_icon_role).
    QColor m_text_color;          ///< Fixed label colour (invalid = m_text_role).
    QColor palette_t::* m_icon_role = &palette_t::icon; ///< Palette field of the icon colour.
    QColor palette_t::* m_text_role = &palette_t::text; ///< Palette field of the label colour.
    QColor palette_t::* m_badge_role = nullptr;         ///< Palette field of the badge colour (nullptr = m_badge).
    QString m_svg;                ///< Optional SVG icon overriding m_icon.
    int m_gap = 10;               ///< Icon-to-label gap.
    int m_icon_size = 16;         ///< Icon edge length (20 for stripe / main toolbar buttons).
    int m_padding = 10;           ///< Horizontal padding.
    bool m_hovered = false;       ///< True while the mouse is over the button.
    bool m_keyboard_focus = false; ///< True while the button holds focus that arrived by keyboard.
    bool m_header_look = false;    ///< Main toolbar look (HeaderToolbarButtonLook).
    QColor m_hover_color;         ///< Hover override (invalid = palette).
    QColor palette_t::* m_checked_role { &palette_t::selection }; ///< Fill of a checked pill.
    bool m_tool_active = false;   ///< The tool window of this stripe button holds the focus.
    qreal m_radius = 6.0;         ///< Corner radius of the background.
    bool m_dropdown = false;      ///< Draws the dropdown corner triangle over the icon.
};

} // namespace ts_ide
