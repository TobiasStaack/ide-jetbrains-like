/**
 * @file core/ide_style.cpp
 * @brief Implementation of c_ide_style.
 */
#include "core/ide_style.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStyleFactory>
#include <QStyleOptionMenuItem>

namespace ts_ide
{

namespace
{

constexpr int k_row_height = 26;      ///< Menu row height.
constexpr int k_separator_height = 9; ///< Separator row height.
constexpr int k_selection_inset = 5;  ///< Horizontal inset of the selection (plus the 1 px border = 6).
constexpr int k_icon_x = 15;          ///< Icon left edge (plus border = 16).
constexpr int k_text_x = 35;          ///< Text left edge (plus border = 36).
constexpr int k_right_margin = 18;    ///< Space right of the shortcut / chevron.
constexpr int k_shortcut_gap = 40;    ///< Minimum gap between text and shortcut.

} // namespace

c_ide_style::c_ide_style() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}

int c_ide_style::pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const
{
    switch (metric)
    {
    case PM_MenuHMargin:
        return 0;
    case PM_MenuVMargin:
        return 3;
    case PM_MenuPanelWidth:
        return 1;
    case PM_SmallIconSize:
        return 16;
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

void c_ide_style::polish(QWidget* widget)
{
    QProxyStyle::polish(widget);
    if (qobject_cast<QMenu*>(widget))
    {
        widget->setAttribute(Qt::WA_TranslucentBackground);
        widget->setWindowFlags(widget->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    }
}

void c_ide_style::drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                                const QWidget* widget) const
{
    if (element == PE_FrameMenu)
    {
        return; // drawn together with the panel
    }
    if (element == PE_PanelMenu || (element == PE_Widget && qobject_cast<const QMenu*>(widget)))
    {
        // Popup.background / Popup.borderColor with the 8 px Component.arc of the Islands theme.
        const palette_t& pal = get_palette();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(pal.menu_border, 1));
        painter->setBrush(pal.menu_bg);
        painter->drawRoundedRect(QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        painter->restore();
        return;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

QSize c_ide_style::sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                                    const QWidget* widget) const
{
    if (type != CT_MenuItem)
    {
        return QProxyStyle::sizeFromContents(type, option, size, widget);
    }
    const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
    if (!item)
    {
        return QProxyStyle::sizeFromContents(type, option, size, widget);
    }
    if (item->menuItemType == QStyleOptionMenuItem::Separator)
    {
        return { 10, k_separator_height };
    }

    const QFontMetrics metrics(item->font);
    QString text = item->text;
    const qsizetype tab = text.indexOf(QLatin1Char('\t'));
    const QString label = tab >= 0 ? text.left(tab) : text;
    const QString shortcut = tab >= 0 ? text.mid(tab + 1) : QString();
    int width = k_text_x + metrics.horizontalAdvance(QString(label).remove(QLatin1Char('&'))) + k_right_margin;
    if (!shortcut.isEmpty())
    {
        width += k_shortcut_gap + metrics.horizontalAdvance(shortcut);
    }
    else if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
    {
        width += k_shortcut_gap;
    }
    // QMenu aligns shortcut columns itself through tabWidth; keep enough room for the widest one.
    width += item->reservedShortcutWidth > 0 && shortcut.isEmpty() ? item->reservedShortcutWidth : 0;
    const bool list_popup = widget && widget->property("ts_list_popup").toBool();
    return { qMax(width, list_popup ? 140 : 180), list_popup ? 24 : k_row_height };
}

void c_ide_style::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                              const QWidget* widget) const
{
    const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
    if (element != CE_MenuItem || !item)
    {
        QProxyStyle::drawControl(element, option, painter, widget);
        return;
    }

    const palette_t& pal = get_palette();
    const QRect r = item->rect;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    if (item->menuItemType == QStyleOptionMenuItem::Separator)
    {
        const int y = r.center().y();
        painter->setPen(QPen(pal.menu_border, 1));
        painter->drawLine(QPointF(r.left() + 7.5, y + 0.5), QPointF(r.right() - 7.5, y + 0.5));
        painter->restore();
        return;
    }

    const bool enabled = item->state & State_Enabled;
    const bool selected = enabled && (item->state & State_Selected);
    if (selected)
    {
        QPainterPath path;
        path.addRoundedRect(QRectF(r.adjusted(k_selection_inset, 0, -k_selection_inset, 0)), 4, 4);
        painter->fillPath(path, pal.selection);
    }

    // Icon (or check mark for checkable entries without icon).
    const QRect icon_rect(r.left() + k_icon_x, r.top() + (r.height() - 16) / 2, 16, 16);
    if (!item->icon.isNull())
    {
        item->icon.paint(painter, icon_rect, Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
    }
    else if (item->checkType != QStyleOptionMenuItem::NotCheckable && item->checked)
    {
        // e_icon::check maps to the commit icon; menus need the plain check mark.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(enabled ? pal.text : pal.text_disabled, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->translate(icon_rect.topLeft());
        painter->drawPolyline(QPolygonF({ QPointF(3, 8.5), QPointF(6.5, 12), QPointF(13, 4.5) }));
        painter->restore();
    }

    // Label (with mnemonic underline, like IntelliJ) and right-aligned shortcut.
    const qsizetype tab = item->text.indexOf(QLatin1Char('\t'));
    const QString label = tab >= 0 ? item->text.left(tab) : item->text;
    const QString shortcut = tab >= 0 ? item->text.mid(tab + 1) : QString();
    painter->setFont(item->font);
    painter->setPen(enabled ? pal.text : pal.text_disabled);
    const QRect text_rect(r.left() + k_text_x, r.top(), r.width() - k_text_x - k_right_margin, r.height());
    painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic, label);

    if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
    {
        const QRectF chevron(r.right() - k_right_margin - 6, r.top() + (r.height() - 16) / 2.0, 16, 16);
        c_icon_painter::draw_svg(*painter, chevron, QStringLiteral("chevron_right"));
    }
    else if (!shortcut.isEmpty())
    {
        painter->setPen(enabled ? QColor(0x73, 0x76, 0x7c) : pal.text_disabled); // *.acceleratorForeground
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignRight, shortcut);
    }
    painter->restore();
}

} // namespace ts_ide
