/**
 * @file core/check_icons.h
 * @brief Check box and radio button icons of the reference (LafIconLookup "checkBox*" / "radio*").
 *
 * The new-UI themes use the 24 px expUI icons recoloured by the theme's "ColorPalette" Checkbox.* keys (the
 * reference NewThemeCheckboxPatcher patches fill / stroke by element id), the classic themes use the 19 px Darcula /
 * IntelliJ icons unchanged.
 */
#pragma once

#include <QRect>
#include <Qt>

class QPainter;

namespace ts_ide
{

/**
 * @brief Kind of check indicator.
 */
enum class e_check_kind
{
    check_box, ///< Check box ("checkBox*" icons).
    radio      ///< Radio button ("radio*" icons).
};

/**
 * @brief Layout of a check box / radio button of the active theme.
 */
struct check_metrics_t
{
    int cell = 24;    ///< Icon cell (CheckBox.iconSize / RadioButton.iconSize), the icon is painted at its origin.
    int inset = 4;    ///< Transparent space left of the visible box (CheckBox.borderInsets left, the visual padding).
    int text_gap = 4; ///< Gap between the icon cell and the text (CheckBox.textIconGap / RadioButton.iconTextGap).
};

/**
 * @brief Returns the check box / radio layout of the active theme.
 * @param kind Indicator kind.
 * @return Metrics.
 */
check_metrics_t check_metrics(e_check_kind kind);

/**
 * @brief Paints the themed indicator icon at the origin of the cell, vertically centred in it.
 * @param painter Painter.
 * @param cell    Indicator cell (the icon is centred vertically and starts at its left edge).
 * @param kind    Indicator kind.
 * @param state   Check state (PartiallyChecked paints the indeterminate icon of check boxes).
 * @param focused Paints the focused variant (Checkbox.Focus.Wide ring).
 * @param enabled False paints the disabled variant.
 */
void paint_check_icon(QPainter& painter, const QRect& cell, e_check_kind kind, Qt::CheckState state, bool focused,
                      bool enabled);

} // namespace ts_ide
