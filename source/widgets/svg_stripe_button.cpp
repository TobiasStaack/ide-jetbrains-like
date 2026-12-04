/**
 * @file widgets/svg_stripe_button.cpp
 * @brief Implementation of c_svg_stripe_button.
 */
#include "widgets/svg_stripe_button.h"
#include "core/icon_painter.h"

#include <QFile>
#include <QPainter>

namespace ts_ide
{

c_svg_stripe_button::c_svg_stripe_button(const QString& svg, QWidget* parent)
    : c_flat_button(e_icon::none, {}, e_button_style::toggle, parent), m_svg_name(svg)
{
}

void c_svg_stripe_button::paintEvent(QPaintEvent* event)
{
    c_flat_button::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // The reference stripes use the dedicated 20x20 variant; fall back to the 16x16 icon.
    const bool large = QFile::exists(QStringLiteral(":/icons/%1@20.svg").arg(m_svg_name));
    const qreal size = large ? 20.0 : 16.0;
    const QRectF rect((width() - size) / 2.0, (height() - size) / 2.0, size, size);
    QColor tint;
    if (!isEnabled())
    {
        tint = get_palette().text_disabled;
    }
    c_icon_painter::draw_svg(painter, rect, large ? m_svg_name + QStringLiteral("@20") : m_svg_name, tint);
}

} // namespace ts_ide
