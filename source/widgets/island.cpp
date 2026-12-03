/**
 * @file widgets/island.cpp
 * @brief Implementation of c_island.
 */
#include "ts_ide/widgets/island.h"
#include "ts_ide/core/theme.h"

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
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(get_palette().island_bg);
    painter.drawRoundedRect(QRectF(rect()), 10, 10);
}

} // namespace ts_ide
