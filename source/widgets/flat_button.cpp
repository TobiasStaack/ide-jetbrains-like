/**
 * @file widgets/flat_button.cpp
 * @brief Implementation of c_flat_button.
 */
#include "widgets/flat_button.h"
#include "core/icon_painter.h"
#include "widgets/help_tooltip.h"

#include <QEnterEvent>
#include <QFile>
#include <QFocusEvent>
#include <QPainter>
#include <QPainterPath>

namespace ts_ide
{

/// Edge length of the leading icon in pixels.
static constexpr int k_icon_size = 16;
/// Gap between icon, text and chevron in pixels.
static constexpr int k_gap = 10;
/// Edge length of the trailing chevron in pixels.
static constexpr int k_chevron_size = 16; // expui chevronDown is a 16 px icon

c_flat_button::c_flat_button(e_icon icon, const QString& text, e_button_style style, QWidget* parent)
    : QAbstractButton(parent), m_icon(icon), m_style(style)
{
    setText(text);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setFixedHeight(text.isEmpty() ? 30 : 34);
    if (style == e_button_style::pill || style == e_button_style::toggle)
    {
        setCheckable(true);
    }
    // Tooltips set with setToolTip() are shown in the reference action tooltip style.
    c_help_tooltip::install(this);
}

void c_flat_button::set_corner_radius(qreal radius)
{
    m_radius = radius;
    update();
}

void c_flat_button::set_dropdown_corner(bool dropdown)
{
    m_dropdown = dropdown;
    update();
}

void c_flat_button::set_text_color(const QColor& color)
{
    m_text_color = color;
    update();
}

void c_flat_button::set_text_color(QColor palette_t::* role)
{
    m_text_color = QColor();
    m_text_role = role;
    update();
}

void c_flat_button::set_icon(e_icon icon)
{
    m_icon = icon;
    update();
}

void c_flat_button::set_icon_gap(int gap)
{
    m_gap = gap;
    updateGeometry();
    update();
}

void c_flat_button::set_icon_size(int size)
{
    m_icon_size = size;
    updateGeometry();
    update();
}

void c_flat_button::set_svg(const QString& name)
{
    m_svg = name;
    updateGeometry();
    update();
}

void c_flat_button::set_chevron(bool trailing_chevron, bool align_right)
{
    m_chevron = trailing_chevron;
    m_chevron_right = align_right;
    updateGeometry();
    update();
}

void c_flat_button::set_badge(const QColor& color)
{
    m_badge = color;
    m_badge_role = nullptr;
    update();
}

void c_flat_button::set_badge(QColor palette_t::* role)
{
    m_badge = QColor();
    m_badge_role = role;
    update();
}

void c_flat_button::set_svg_tint(QColor palette_t::* role)
{
    m_svg_tint = role;
    update();
}

void c_flat_button::set_icon_color(const QColor& color)
{
    m_icon_color = color;
    update();
}

void c_flat_button::set_icon_color(QColor palette_t::* role)
{
    m_icon_color = QColor();
    m_icon_role = role;
    update();
}

void c_flat_button::set_hover_color(const QColor& color)
{
    m_hover_color = color;
    update();
}

void c_flat_button::set_checked_role(QColor palette_t::* role)
{
    m_checked_role = role;
    update();
}

void c_flat_button::clear_hover()
{
    m_hovered = false;
    update();
}

void c_flat_button::set_padding(int padding)
{
    m_padding = padding;
    updateGeometry();
}

QSize c_flat_button::sizeHint() const
{
    int width = m_padding * 2;
    if (m_icon != e_icon::none || !m_svg.isEmpty())
    {
        width += k_icon_size;
    }
    if (!text().isEmpty())
    {
        width += (m_icon != e_icon::none || !m_svg.isEmpty() ? m_gap : 0) + fontMetrics().horizontalAdvance(text());
    }
    if (m_chevron)
    {
        width += k_chevron_size;
    }
    return { qMax(width, height()), height() };
}

void c_flat_button::paintEvent(QPaintEvent* /*event*/)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Background depending on style and hover state.
    QColor bg;
    // A checked stripe toggle is blue only while its tool window holds the focus in the active window; an open but
    // unfocused tool window (or an inactive window) shows the grey pressed fill, like the reference.
    const bool checked_toggle = m_style == e_button_style::toggle && isChecked();
    const bool stripe_selected = is_stripe_selected();
    const bool accent = m_style == e_button_style::selected || stripe_selected;
    if (stripe_selected)
    {
        // The reference SquareStripeButtonLook: ToolWindow.Button.selectedBackground while the tool window is focused.
        bg = pal.stripe_selected_bg;
    }
    else if (accent)
    {
        bg = pal.accent;
    }
    else if (checked_toggle)
    {
        bg = pal.button_pressed;
    }
    else if (m_style == e_button_style::pill && isChecked())
    {
        bg = pal.*m_checked_role;
    }
    else if (m_header_look && isDown() && isEnabled())
    {
        // The reference HeaderToolbarButtonLook (project colours active) uses the transparent hover fill for pressed.
        bg = m_hover_color.isValid() ? m_hover_color : pal.button_hover;
    }
    else if ((isDown() && isEnabled()) || (isCheckable() && isChecked() && m_style != e_button_style::pill))
    {
        // The reference ActionButton paints a selected (toggled) action pushed, and a disabled one never pushed.
        bg = pal.button_pressed;
    }
    else if ((m_hovered || (m_keyboard_focus && !m_header_look)) && isEnabled())
    {
        // The reference ActionButton reports a focused button as its hover state (getPopState 2).
        bg = m_hover_color.isValid() ? m_hover_color : pal.button_hover;
    }
    else if (m_style == e_button_style::filled)
    {
        bg = pal.button_bg;
    }

    if (bg.isValid())
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(bg);
        painter.drawRoundedRect(QRectF(rect()), m_radius, m_radius);
    }

    if (m_keyboard_focus && isEnabled())
    {
        // The reference DarculaNewUIUtil.drawRoundedRectangle: a ring of DarculaUIUtil.BW (2 px) along the edge.
        constexpr qreal k_focus_width = 2.0;
        QPainterPath ring;
        ring.setFillRule(Qt::OddEvenFill);
        ring.addRoundedRect(QRectF(rect()), m_radius, m_radius);
        const qreal inner_radius = qMax<qreal>(0.0, m_radius - k_focus_width);
        ring.addRoundedRect(QRectF(rect()).adjusted(k_focus_width, k_focus_width, -k_focus_width, -k_focus_width),
                            inner_radius, inner_radius);
        painter.setPen(Qt::NoPen);
        painter.setBrush(pal.action_focus_border);
        painter.drawPath(ring);
    }

    // A disabled icon goes through the reference GrayFilter, like IconLoader.getDisabledIcon.
    const QColor base_icon_color = m_icon_color.isValid() ? m_icon_color : pal.*m_icon_role;
    // A focused stripe button strokes its icon in ToolWindow.Button.selectedForeground, if the theme defines it.
    const QColor selected_icon = stripe_selected ? pal.stripe_selected_fg : QColor(Qt::white);
    const QColor icon_color =
        accent && selected_icon.isValid()
            ? selected_icon
            : (isEnabled() ? base_icon_color : c_icon_painter::disabled_color(base_icon_color, pal.dark));
    const bool icon_only = text().isEmpty() && !m_chevron;
    int x = m_padding;

    if (!m_svg.isEmpty())
    {
        // An icon-only button centres its icon horizontally too, like the reference's ActionButton.
        const int left = icon_only ? (width() - k_icon_size) / 2 : x;
        const QRectF svg_rect(left, (height() - k_icon_size) / 2, k_icon_size, k_icon_size);
        const QColor svg_tint = m_svg_tint ? pal.*m_svg_tint : QColor();
        if (isEnabled())
        {
            c_icon_painter::draw_svg(painter, svg_rect, m_svg, svg_tint);
        }
        else
        {
            c_icon_painter::draw_svg_disabled(painter, svg_rect, m_svg, pal.dark, svg_tint);
        }
        x += k_icon_size + m_gap;
    }
    else if (m_icon != e_icon::none)
    {
        // The main menu icon is IntelliJ's 20x20 "windowsMenu" icon; everything else is 16x16.
        // Integer centring like the reference's ActionButton, so the icon never lands on a half pixel.
        const int size = m_icon == e_icon::hamburger ? 20 : m_icon_size;
        const int top = (height() - size) / 2;
        const QRectF icon_rect = icon_only ? QRectF((width() - size) / 2, top, size, size) : QRectF(x, top, size, size);
        QString disabled_svg = isEnabled() ? QString() : c_icon_painter::svg_name(m_icon);
        if (!disabled_svg.isEmpty() && size >= 19 &&
            QFile::exists(QStringLiteral(":/icons/%1@20.svg").arg(disabled_svg)))
        {
            disabled_svg += QStringLiteral("@20");
        }
        // A disabled SVG icon goes through the reference GrayFilter (IconLoader.getDisabledIcon) as a whole image.
        if (disabled_svg.isEmpty() || !c_icon_painter::draw_svg_disabled(painter, icon_rect, disabled_svg, pal.dark))
        {
            c_icon_painter::draw(painter, icon_rect, m_icon, icon_color);
        }
        if (m_dropdown)
        {
            // The reference LayeredIcon.ADD_WITH_DROPDOWN: the icon plus general/dropdown in the same 16x16 box.
            if (isEnabled())
            {
                c_icon_painter::draw_svg(painter, icon_rect, QStringLiteral("dropdown"));
            }
            else
            {
                c_icon_painter::draw_svg_disabled(painter, icon_rect, QStringLiteral("dropdown"), pal.dark);
            }
        }

        const QColor badge = m_badge_role ? pal.*m_badge_role : m_badge;
        if (badge.isValid())
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(badge);
            painter.drawEllipse(icon_rect.topRight() + QPointF(-2, 2), 3, 3);
        }
        x += k_icon_size + m_gap;
    }

    if (!text().isEmpty())
    {
        painter.setPen(isEnabled() ? (m_text_color.isValid() ? m_text_color : pal.*m_text_role) : pal.text_disabled);
        const int text_width = fontMetrics().horizontalAdvance(text());
        painter.drawText(QRect(x, 0, text_width + 2, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
        x += text_width + 4;
    }

    if (m_chevron)
    {
        const int chevron_x = m_chevron_right ? width() - m_padding - k_chevron_size : x;
        // Untinted: the SVG already carries IntelliJ's colour (#B4B8BF).
        const QRectF chevron_rect(chevron_x - 2, (height() - k_chevron_size) / 2, k_chevron_size, k_chevron_size);
        if (isEnabled())
        {
            c_icon_painter::draw_svg(painter, chevron_rect, QStringLiteral("chevron_down"));
        }
        else
        {
            c_icon_painter::draw_svg_disabled(painter, chevron_rect, QStringLiteral("chevron_down"), pal.dark);
        }
    }
}

bool c_flat_button::is_stripe_selected() const
{
    return m_style == e_button_style::toggle && isChecked() && m_tool_active && window()->isActiveWindow();
}

void c_flat_button::set_header_look(bool header)
{
    m_header_look = header;
    update();
}

void c_flat_button::set_tool_active(bool active)
{
    if (m_tool_active != active)
    {
        m_tool_active = active;
        update();
    }
}

void c_flat_button::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::ActivationChange)
    {
        update();
    }
    QAbstractButton::changeEvent(event);
}

void c_flat_button::focusInEvent(QFocusEvent* event)
{
    // Only keyboard focus shows the focus state: a mouse click never leaves a reference action button focused.
    const Qt::FocusReason reason = event->reason();
    m_keyboard_focus = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason;
    update();
    QAbstractButton::focusInEvent(event);
}

void c_flat_button::focusOutEvent(QFocusEvent* event)
{
    m_keyboard_focus = false;
    update();
    QAbstractButton::focusOutEvent(event);
}

void c_flat_button::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QAbstractButton::enterEvent(event);
}

void c_flat_button::leaveEvent(QEvent* event)
{
    m_hovered = false;
    update();
    QAbstractButton::leaveEvent(event);
}

} // namespace ts_ide
