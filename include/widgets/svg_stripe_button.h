/**
 * @file widgets/svg_stripe_button.h
 * @brief Tool window stripe button that paints an icon resource by name (no e_icon entry needed).
 */
#pragma once

#include "widgets/flat_button.h"

namespace ts_ide
{

/**
 * @brief Stripe toggle button drawing ":/icons/<name>@20.svg" centred, like the reference stripe buttons.
 */
class c_svg_stripe_button : public c_flat_button
{
    Q_OBJECT

public:
    /**
     * @brief Creates the button.
     * @param svg    Icon resource base name (without "@20" and ".svg").
     * @param parent Owning widget.
     */
    c_svg_stripe_button(const QString& svg, QWidget* parent = nullptr);

protected:
    /**
     * @brief Paints the flat button background, then the 20x20 icon on top.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    QString m_svg_name; ///< Icon resource base name.
};

} // namespace ts_ide
