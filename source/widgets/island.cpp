/**
 * @file widgets/island.cpp
 * @brief Implementation of c_island.
 */
#include "widgets/island.h"
#include "core/theme.h"

#include <QPainter>

namespace ts_ide
{

c_island::c_island(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, false);
}

void c_island::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    const palette_t& pal = get_palette();
    // The editor island uses the colour scheme background, tool windows ToolWindow.background.
    const QColor& fill = inherits("ts_ide::c_editor_area") ? pal.editor_bg : pal.island_bg;
    if (!pal.islands)
    {
        // Without islands the panels are plain rectangles that touch each other.
        painter.fillRect(rect(), fill);
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(fill);
    if (pal.island_border.alpha() == 0)
    {
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(QRectF(rect()), pal.island_radius, pal.island_radius);
        return;
    }
    painter.setPen(QPen(pal.island_border, 1));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), pal.island_radius, pal.island_radius);
}

} // namespace ts_ide
