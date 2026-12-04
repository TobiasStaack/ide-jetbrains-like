/**
 * @file core/icon_painter.h
 * @brief Procedural painter for the small line icons used throughout the IDE.
 */
#pragma once

#include "core/theme.h"

#include <QIcon>
#include <QPainter>
#include <QRectF>
#include <QString>

#include <functional>

namespace ts_ide
{

/**
 * @brief Stateless helper that draws an e_icon into a rectangle.
 */
class c_icon_painter
{
public:
    /**
     * @brief Draws an icon centred inside the given rectangle.
     * @param painter Active painter; its state is saved and restored.
     * @param rect    Target area; icons scale to its smaller side.
     * @param icon    Which icon to draw.
     * @param color   Stroke colour for the icon.
     */
    static void draw(QPainter& painter, const QRectF& rect, e_icon icon, const QColor& color);

    /**
     * @brief Renders an icon into a QIcon (used by menus, trees and tabs).
     * @param icon  Which icon to render.
     * @param color Stroke colour; an invalid colour selects palette_t::icon.
     * @param size  Logical edge length in pixels.
     * @return Icon containing a high-DPI pixmap.
     */
    static QIcon make_icon(e_icon icon, const QColor& color = QColor(), int size = 16);

    /**
     * @brief Renders an icon in a colour of the active palette into a QIcon that follows theme switches.
     * @param icon Which icon to render.
     * @param role Palette field the stroke colour is read from.
     * @param size Logical edge length in pixels.
     * @return Icon.
     */
    static QIcon make_icon(e_icon icon, QColor palette_t::* role, int size = 16);

    /**
     * @brief Renders an SVG of ":/icons/" into a QIcon that follows theme switches (light variants, tint).
     * @param name    Resource base name (without ".svg").
     * @param size    Logical edge length in pixels.
     * @param opacity Opacity the SVG is drawn with.
     * @return Icon.
     */
    static QIcon svg_icon(const QString& name, int size = 16, qreal opacity = 1.0);

    /**
     * @brief Wraps a paint function into a QIcon that repaints its pixmaps after every theme switch.
     * @param paint Draws the icon with the active palette into a rectangle of the logical icon size.
     * @param size  Logical edge length in pixels.
     * @return Icon.
     */
    static QIcon themed_icon(std::function<void(QPainter&, const QRectF&)> paint, int size = 16);

    /**
     * @brief Wraps an icon builder into a QIcon that calls it again after every theme switch.
     * @param build Builds the icon (all modes and sizes) with the active palette.
     * @return Icon.
     */
    static QIcon themed_icon(std::function<QIcon()> build);

    /**
     * @brief Picks a file-type icon from a file name.
     * @param file_name File name including extension.
     * @return Matching file icon.
     */
    static e_icon icon_for_file(const QString& file_name);

    /**
     * @brief Returns the SVG resource name ("ft_cpp") that represents a file in the IntelliJ icon set.
     * @param file_name File name including extension.
     * @return Resource base name inside ":/icons/".
     */
    static QString file_svg(const QString& file_name);

    /**
     * @brief Creates the IntelliJ file type icon for a file name.
     * @param file_name File name including extension.
     * @param size      Logical size in pixels.
     * @return Icon.
     */
    static QIcon file_icon(const QString& file_name, int size = 16);

    /**
     * @brief Draws an SVG from ":/icons/" into a rectangle, optionally tinted.
     * @param painter Active painter.
     * @param rect    Target rectangle.
     * @param name    Resource base name (without ".svg").
     * @param tint    Invalid = original colours; otherwise every pixel is recoloured.
     * @return False if the resource does not exist.
     */
    static bool draw_svg(QPainter& painter, const QRectF& rect, const QString& name, const QColor& tint = QColor());

    /**
     * @brief Applies the reference GrayFilter (the "grayFilter" UI key used by IconLoader.getDisabledIcon) to a colour.
     * @param color Source colour.
     * @param dark  True for the Darcula filter (-70,-70,100), false for the IntelliJ filter (33,-35,100).
     * @return The disabled colour.
     */
    static QColor disabled_color(const QColor& color, bool dark);

    /**
     * @brief Draws an SVG through the reference disabled-icon filter, like IconLoader.getDisabledIcon.
     * @param painter Active painter.
     * @param rect    Target rectangle.
     * @param name    Resource base name (without ".svg").
     * @param dark    True for the Darcula filter, false for the IntelliJ filter.
     * @param tint    Invalid = original colours; otherwise every pixel is recoloured before filtering.
     * @return False if the resource does not exist.
     */
    static bool draw_svg_disabled(QPainter& painter, const QRectF& rect, const QString& name, bool dark,
                                  const QColor& tint = QColor());

    /**
     * @brief Returns the SVG resource name for an icon id.
     * @param icon Icon id.
     * @return Resource base name, or an empty string for procedurally drawn icons.
     */
    static QString svg_name(e_icon icon);
};

} // namespace ts_ide
