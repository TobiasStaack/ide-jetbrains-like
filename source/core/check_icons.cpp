/**
 * @file core/check_icons.cpp
 * @brief Implementation of the themed check box / radio icons.
 */
#include "core/check_icons.h"
#include "core/theme.h"

#include <QFile>
#include <QHash>
#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>

namespace ts_ide
{

namespace
{

/**
 * @brief Icon set of a theme.
 */
enum class e_check_set
{
    new_ui,  ///< "themes/expUI/icons/dark" (24 px), recoloured per theme.
    darcula, ///< Classic "laf/icons/darcula" (19 px).
    intellij ///< Classic "laf/icons/intellij" (19 px).
};

/**
 * @brief Returns the icon set of a theme (the classic themes keep the LaF icons, every new-UI theme maps them to the
 *        expUI icons).
 * @param theme Theme.
 * @return Icon set.
 */
e_check_set set_of(e_theme theme)
{
    switch (theme)
    {
    case e_theme::darcula:
        return e_check_set::darcula;
    case e_theme::intellij_light:
        return e_check_set::intellij;
    default:
        return e_check_set::new_ui;
    }
}

/**
 * @brief Returns the theme's "icons" › "ColorPalette" Checkbox.* entries (resolved, parents merged).
 * @param theme Theme.
 * @return Palette key to colour; empty keeps the colours of the SVG.
 */
QHash<QString, QString> palette_of(e_theme theme)
{
    switch (theme)
    {
    case e_theme::islands_light:
    case e_theme::light:
    case e_theme::light_with_light_header:
        // ManyIslandsLight; expUI_light names the same colours (Gray14, Gray8, Blue4, Gray9, Gray13, Gray11).
        return { { QStringLiteral("Checkbox.Background.Default"), QStringLiteral("#FFFFFF") },
                 { QStringLiteral("Checkbox.Border.Default"), QStringLiteral("#A8ADBD") },
                 { QStringLiteral("Checkbox.Foreground.Selected"), QStringLiteral("#FFFFFF") },
                 { QStringLiteral("Checkbox.Background.Selected"), QStringLiteral("#3574F0") },
                 { QStringLiteral("Checkbox.Border.Selected"), QStringLiteral("#3574F0") },
                 { QStringLiteral("Checkbox.Focus.Wide"), QStringLiteral("#3574F0") },
                 { QStringLiteral("Checkbox.Foreground.Disabled"), QStringLiteral("#C9CCD6") },
                 { QStringLiteral("Checkbox.Background.Disabled"), QStringLiteral("#F7F8FA") },
                 { QStringLiteral("Checkbox.Border.Disabled"), QStringLiteral("#DFE1E5") } };
    case e_theme::islands_darcula:
        return { { QStringLiteral("Checkbox.Background.Default"), QStringLiteral("#363738") },
                 { QStringLiteral("Checkbox.Border.Default"), QStringLiteral("#6B6B6B") },
                 { QStringLiteral("Checkbox.Border.Selected"), QStringLiteral("#6B6B6B") },
                 { QStringLiteral("Checkbox.Foreground.Selected"), QStringLiteral("#A7A7A7") },
                 { QStringLiteral("Checkbox.Focus.Wide"), QStringLiteral("#366799") },
                 { QStringLiteral("Checkbox.Background.Disabled"), QStringLiteral("#43494A") },
                 { QStringLiteral("Checkbox.Background.Selected"), QStringLiteral("#363738") },
                 { QStringLiteral("Checkbox.Border.Disabled"), QStringLiteral("#545556") },
                 { QStringLiteral("Checkbox.Foreground.Disabled"), QStringLiteral("#606060") } };
    case e_theme::high_contrast:
        // The selected fill and border keep the blue of the SVG.
        return { { QStringLiteral("Checkbox.Background.Default"), QStringLiteral("#000000") },
                 { QStringLiteral("Checkbox.Border.Default"), QStringLiteral("#FFFFFF") },
                 { QStringLiteral("Checkbox.Foreground.Selected"), QStringLiteral("#FFFFFF") },
                 { QStringLiteral("Checkbox.Focus.Wide"), QStringLiteral("#1AEBFF") },
                 { QStringLiteral("Checkbox.Background.Disabled"), QStringLiteral("#000000") },
                 { QStringLiteral("Checkbox.Border.Disabled"), QStringLiteral("#AA6E28") },
                 { QStringLiteral("Checkbox.Foreground.Disabled"), QStringLiteral("#AA6E28") } };
    default:
        return {};
    }
}

/**
 * @brief Recolours the SVG like the reference NewThemeCheckboxPatcher: every painted element has an id "fill_stroke"
 *        (or a single key for both) naming the palette entries of its fill and stroke.
 * @param svg     SVG source.
 * @param palette Palette.
 * @return Patched SVG.
 */
QByteArray patch_svg(const QByteArray& svg, const QHash<QString, QString>& palette)
{
    if (palette.isEmpty())
    {
        return svg;
    }
    static const QRegularExpression element(QStringLiteral("<(rect|path|circle)\\b[^>]*>"));
    static const QRegularExpression id(QStringLiteral("\\bid=\"([^\"]+)\""));
    QString text = QString::fromUtf8(svg);
    QString result;
    qsizetype last = 0;
    for (auto it = element.globalMatch(text); it.hasNext();)
    {
        const QRegularExpressionMatch match = it.next();
        result += QStringView(text).mid(last, match.capturedStart() - last);
        QString tag = match.captured();
        const QRegularExpressionMatch id_match = id.match(tag);
        if (id_match.hasMatch())
        {
            const QStringList keys = id_match.captured(1).split(QLatin1Char('_'));
            const QString fill_key = keys.first();
            const QString stroke_key = keys.size() == 2 ? keys.last() : keys.first();
            auto patch = [&tag](const QString& attribute, const QString& colour)
            {
                if (colour.isEmpty())
                {
                    return;
                }
                const QRegularExpression value(QStringLiteral("\\b%1=\"[^\"]*\"").arg(attribute));
                tag.replace(value, QStringLiteral("%1=\"%2\"").arg(attribute, colour));
            };
            patch(QStringLiteral("fill"), palette.value(fill_key));
            patch(QStringLiteral("stroke"), palette.value(stroke_key));
        }
        result += tag;
        last = match.capturedEnd();
    }
    result += QStringView(text).mid(last);
    return result.toUtf8();
}

/**
 * @brief Returns the cached renderer of an icon for the active theme.
 * @param theme Theme.
 * @param name  Icon name ("checkBoxSelectedFocused" …).
 * @return Renderer, never null.
 */
QSvgRenderer* renderer_for(e_theme theme, const QString& name)
{
    static QHash<QString, QSvgRenderer*> cache;
    const QString key = QString::number(static_cast<int>(theme)) + QLatin1Char('|') + name;
    if (QSvgRenderer* renderer = cache.value(key))
    {
        return renderer;
    }
    static const char* const prefixes[] = { "new", "darcula", "intellij" };
    QFile file(
        QStringLiteral(":/icons/checks_%1_%2.svg").arg(QLatin1String(prefixes[static_cast<int>(set_of(theme))]), name));
    file.open(QIODevice::ReadOnly);
    auto* renderer = new QSvgRenderer(patch_svg(file.readAll(), palette_of(theme)));
    cache.insert(key, renderer);
    return renderer;
}

} // namespace

check_metrics_t check_metrics(e_check_kind kind)
{
    switch (active_theme())
    {
    case e_theme::darcula:
        // darcula.theme.json: CheckBox.textIconGap 5, borderInsets 2,3,3,3 (radio 2,2,2,2); the default icon sizes
        // are 18 (check box) and 19 (radio) and the default RadioButton.iconTextGap is 4.
        return kind == e_check_kind::check_box ? check_metrics_t { 18, 3, 5 } : check_metrics_t { 19, 2, 4 };
    case e_theme::intellij_light:
        // intellijlaf.theme.json: CheckBox.iconSize 19, textIconGap 4; RadioButton.iconTextGap 3.
        return kind == e_check_kind::check_box ? check_metrics_t { 19, 3, 4 } : check_metrics_t { 19, 2, 3 };
    default:
        // expUI: iconSize 24, borderInsets 4,4,4,4, textIconGap / iconTextGap 4.
        return { 24, 4, 4 };
    }
}

void paint_check_icon(QPainter& painter, const QRect& cell, e_check_kind kind, Qt::CheckState state, bool focused,
                      bool enabled)
{
    // LafIconLookup: name, "Indeterminate" (check boxes), "Selected", then "Focused" or "Disabled".
    QString name = kind == e_check_kind::check_box ? QStringLiteral("checkBox") : QStringLiteral("radio");
    if (kind == e_check_kind::check_box && state == Qt::PartiallyChecked)
    {
        name += QStringLiteral("Indeterminate");
    }
    if (state != Qt::Unchecked)
    {
        name += QStringLiteral("Selected");
    }
    if (focused && enabled)
    {
        name += QStringLiteral("Focused");
    }
    else if (!enabled)
    {
        name += QStringLiteral("Disabled");
    }
    const e_theme theme = active_theme();
    QSvgRenderer* renderer = renderer_for(theme, name);
    // The icon keeps its natural size (24, classic 19) and starts at the origin of the reference icon cell.
    const QSize size = renderer->defaultSize();
    const check_metrics_t metrics = check_metrics(kind);
    const QPointF origin(cell.left(), cell.top() + (cell.height() - metrics.cell) / 2);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    renderer->render(&painter, QRectF(origin, QSizeF(size)));
    painter.restore();
}

} // namespace ts_ide
