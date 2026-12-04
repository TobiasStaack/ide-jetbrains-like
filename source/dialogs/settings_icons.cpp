/**
 * @file dialogs/settings_icons.cpp
 * @brief Implementation of the settings page icon helpers.
 */
#include "dialogs/settings_icons.h"

#include "core/icon_painter.h"
#include "core/theme.h"

#include <QFile>
#include <QHash>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>
#include <QToolButton>

namespace ts_ide::settings_icons
{

/**
 * @brief Renders an SVG resource with the stock reference grey replaced by @p color.
 */
static QPixmap render(const QString& name, int size, const QColor& color, qreal dpr)
{
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    QByteArray svg = file.readAll();
    svg.replace("#CED0D6", color.name().toLatin1());
    svg.replace("#ced0d6", color.name().toLatin1());
    QSvgRenderer renderer(svg);
    QPixmap pixmap(QSize(size, size) * dpr);
    pixmap.fill(Qt::transparent);
    pixmap.setDevicePixelRatio(dpr);
    QPainter painter(&pixmap);
    renderer.render(&painter, QRectF(0, 0, size, size));
    return pixmap;
}

QIcon icon(const QString& name, int size)
{
    static QHash<QString, QIcon> cache;
    const QString key = QStringLiteral("%1/%2").arg(name).arg(size);
    if (auto it = cache.constFind(key); it != cache.constEnd())
    {
        return *it;
    }
    // The icon rebuilds its pixmaps with the active palette after a theme switch.
    const QIcon result = c_icon_painter::themed_icon(
        [name, size]()
        {
            const palette_t& p = get_palette();
            QIcon pixmaps;
            for (qreal dpr : { 1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0 }) // every common Windows scale factor
            {
                pixmaps.addPixmap(render(name, size, p.icon, dpr), QIcon::Normal);
                pixmaps.addPixmap(render(name, size, p.text_disabled, dpr), QIcon::Disabled);
            }
            return pixmaps;
        });
    cache.insert(key, result);
    return result;
}

QToolButton* tool_button(QWidget* parent, const QString& name, const QString& tip)
{
    auto* button = new QToolButton(parent);
    button->setIcon(icon(name));
    button->setIconSize(QSize(16, 16));
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setFixedSize(26, 26);
    return button;
}

QToolButton* field_button(QWidget* parent, const QString& name, const QString& tip)
{
    auto* button = new QToolButton(parent);
    button->setIcon(icon(name));
    button->setIconSize(QSize(16, 16));
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setFixedSize(24, 24);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QString glyph_icon(const QString& glyph)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("+"), QStringLiteral("add") },
        { QStringLiteral("−"), QStringLiteral("remove") },
        { QStringLiteral("-"), QStringLiteral("remove") },
        { QStringLiteral("⧉"), QStringLiteral("copy") },
        { QStringLiteral("↑"), QStringLiteral("move_up") },
        { QStringLiteral("↓"), QStringLiteral("move_down") },
        { QString::fromUtf8("ð"), QStringLiteral("browse_folder") },
        { QString::fromUtf8("ð"), QStringLiteral("list_file") },
        { QStringLiteral("⤢"), QStringLiteral("expand_field") },
        { QStringLiteral("⟲"), QStringLiteral("reset_all") },
        { QStringLiteral("↶"), QStringLiteral("undo") },
    };
    return map.value(glyph);
}

void apply_glyph_icon(QToolButton* button)
{
    const QString name = glyph_icon(button->text());
    if (name.isEmpty())
    {
        return;
    }
    button->setText(QString());
    button->setIcon(icon(name));
    button->setIconSize(QSize(16, 16));
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
}

void set_status(QLabel* label, bool ok, const QString& text)
{
    // Coloured reference status glyph (green check / red cross) followed by the text, on one rich-text line.
    label->setTextFormat(Qt::RichText);
    label->setText(QStringLiteral("<img src=\":/icons/%1.svg\" width=\"12\" height=\"12\" "
                                  "style=\"vertical-align:middle\">&nbsp;%2")
                       .arg(ok ? QStringLiteral("success") : QStringLiteral("failure"), text.toHtmlEscaped()));
}

} // namespace ts_ide::settings_icons
