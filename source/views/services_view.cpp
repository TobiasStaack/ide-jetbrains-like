/**
 * @file views/services_view.cpp
 * @brief Implementation of c_services_view.
 */
#include "views/services_view.h"
#include "core/theme.h"

#include <QPainter>

namespace ts_ide
{

c_services_view::c_services_view(QWidget* parent) : QWidget(parent) {}

void c_services_view::paintEvent(QPaintEvent* /*event*/)
{
    // ExecutionBundle "service.view.empty.tree.text" and "service.view.empty.tree.suggestion.add.service".
    QPainter painter(this);
    const int h = fontMetrics().height();
    QRect rect(0, height() / 2 - h, width(), h);
    painter.setPen(get_palette().text_muted);
    painter.drawText(rect, Qt::AlignCenter, tr("No services configured."));
    rect.translate(0, h);
    // TODO: There are no service contributors (Docker, run dashboards) yet, so the link has no target.
    painter.setPen(get_palette().link);
    painter.drawText(rect, Qt::AlignCenter, tr("Add service"));
}

} // namespace ts_ide
