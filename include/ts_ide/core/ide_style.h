/**
 * @file ts_ide/core/ide_style.h
 * @brief Application style: Fusion plus IntelliJ-exact rendering of popup menu items.
 */
#pragma once

#include <QProxyStyle>

namespace ts_ide
{

/**
 * @brief Proxy style over Fusion that paints menu items with the metrics of IntelliJ's Islands theme.
 *
 * Measured on the real IDE: 26 px rows, 9 px separators, icon at 16 px and text at 36 px from the popup edge,
 * shortcuts right-aligned in the accelerator colour, a chevron for submenus and a rounded selection inset by 6 px.
 */
class c_ide_style : public QProxyStyle
{
    Q_OBJECT

public:
    /** @brief Creates the style on top of Fusion. */
    c_ide_style();

    /**
     * @brief Computes item sizes (menu rows / separators).
     * @param type     Content type.
     * @param option   Style option.
     * @param size     Contents size.
     * @param widget   Widget being styled.
     * @return Size.
     */
    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                           const QWidget* widget) const override;

    /**
     * @brief Paints menu items; everything else is delegated to Fusion.
     * @param element Control element.
     * @param option  Style option.
     * @param painter Painter.
     * @param widget  Widget being painted.
     */
    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget) const override;

    /**
     * @brief Pixel metrics (menu margins, icon size).
     * @param metric Metric.
     * @param option Style option.
     * @param widget Widget.
     * @return Value in pixels.
     */
    int pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override;

    /**
     * @brief Paints the rounded popup panel (menus are translucent so the corners can be rounded).
     * @param element Primitive.
     * @param option  Style option.
     * @param painter Painter.
     * @param widget  Widget.
     */
    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget) const override;

    /**
     * @brief Makes menus translucent and frameless for rounded corners.
     * @param widget Widget being polished.
     */
    void polish(QWidget* widget) override;
    using QProxyStyle::polish;
};

} // namespace ts_ide
