/**
 * @file core/ide_style.cpp
 * @brief Implementation of c_ide_style.
 */
#include "core/ide_style.h"
#include "core/check_icons.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QStyleFactory>
#include <QStyleOptionButton>
#include <QStyleOptionMenuItem>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>

namespace ts_ide
{

namespace
{

constexpr int k_row_height = 26;      ///< Menu row height.
constexpr int k_separator_height = 9; ///< Separator row height.
constexpr int k_selection_inset = 7;  ///< PopupMenu.Selection.outerInsets (plus the 1 px border = 8).
constexpr int k_icon_x = 15;          ///< Icon left edge (plus border = 16).
constexpr int k_text_x = 35;          ///< Text left edge (plus border = 36).
constexpr int k_right_margin = 18;    ///< Space right of the shortcut / chevron.
constexpr int k_shortcut_gap = 40;    ///< Minimum gap between text and shortcut.

/**
 * @brief Default item delegate that colours selected rows like the reference SimpleColoredComponent: a fragment keeps
 *        its own colour (grey, file status) unless the theme's selection foreground differs from the normal text.
 */
class c_row_text_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    /** @copydoc QStyledItemDelegate::initStyleOption */
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        // The reference selection follows the view's keyboard focus, not the window activation.
        const bool focused = view_has_focus(option->widget);
        if (focused)
        {
            option->state |= QStyle::State_Active;
        }
        else
        {
            option->state &= ~QStyle::State_Active;
        }
        const palette_t& pal = get_palette();
        const QVariant foreground = index.data(Qt::ForegroundRole);
        const QColor color = foreground.isValid() ? row_text_color(foreground.value<QBrush>().color(), true, focused)
                                                  : (focused ? pal.selection_text : pal.selection_text_idle);
        option->palette.setColor(QPalette::Active, QPalette::HighlightedText, color);
        option->palette.setColor(QPalette::Inactive, QPalette::HighlightedText, color);
    }
};

/**
 * @brief Mirrors an item view's keyboard focus into the "ts_row_focus" property that the style sheet uses for the
 *        focused / unfocused selection and hover colours (the reference DefaultTreeUI checks the tree focus).
 */
class c_row_focus_tracker : public QObject
{
public:
    /** @brief Returns the shared tracker. */
    static c_row_focus_tracker* instance()
    {
        static auto* tracker = new c_row_focus_tracker();
        return tracker;
    }

    /**
     * @brief Updates the property of a view and re-applies the style sheet when it changed.
     * @param view Item view.
     */
    static void update(QAbstractItemView* view)
    {
        const bool focused = view_has_focus(view);
        const QVariant old = view->property("ts_row_focus");
        if (old.isValid() && old.toBool() == focused)
        {
            return;
        }
        view->setProperty("ts_row_focus", focused);
        if (old.isValid())
        {
            view->style()->unpolish(view);
            view->style()->polish(view);
            view->viewport()->update();
        }
    }

protected:
    /**
     * @brief Tracks focus changes.
     * @param watched Item view.
     * @param event   Event.
     * @return False (events pass on).
     */
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)
        {
            if (auto* view = qobject_cast<QAbstractItemView*>(watched))
            {
                update(view);
            }
        }
        return false;
    }
};

/**
 * @brief Tells whether a check box / radio keeps its visible box at its left edge, like the reference UI DSL panels
 *        (Settings), which remove the visual paddings (CheckBox.borderInsets) so that the box aligns with the column.
 *        Elsewhere (form layouts, item views) the icon cell starts at the component edge, so the box sits at the inset.
 * @param widget Widget.
 * @return True for the box at the edge.
 */
bool box_at_edge(const QWidget* widget)
{
    if (!widget || !widget->window() || !widget->window()->inherits("ts_ide::c_settings_dialog"))
    {
        return false;
    }
    for (const QWidget* parent = widget->parentWidget(); parent; parent = parent->parentWidget())
    {
        if (qobject_cast<const QAbstractItemView*>(parent))
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief Returns the check metrics for a check box or radio sub element / contents type.
 * @param radio True for radio buttons.
 * @return Metrics.
 */
check_metrics_t button_metrics(bool radio)
{
    return check_metrics(radio ? e_check_kind::radio : e_check_kind::check_box);
}

/**
 * @brief Paints the part of a focused check box / radio icon that lies left of the button (the box sits at the edge
 *        there, so the focus ring reaches into the parent's gutter, which the button itself cannot paint).
 */
class c_focus_ring_overlay : public QWidget
{
public:
    /**
     * @brief Creates the overlay.
     * @param parent Widget the overlay paints on.
     */
    explicit c_focus_ring_overlay(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
    }

    QPointer<QAbstractButton> m_button; ///< Focused button.
    QPoint m_cell_origin;               ///< Icon cell origin in overlay coordinates (the gutter starts the cell).
    int m_cell_height = 0;              ///< Icon cell height.

protected:
    /** @brief Paints the focused icon; only the part left of the button lies inside the overlay. */
    void paintEvent(QPaintEvent*) override
    {
        if (!m_button)
        {
            return;
        }
        QPainter painter(this);
        const bool radio = !m_button->inherits("QCheckBox");
        Qt::CheckState state = m_button->isChecked() ? Qt::Checked : Qt::Unchecked;
        if (!radio && m_button->property("checkState").toInt() == Qt::PartiallyChecked)
        {
            state = Qt::PartiallyChecked;
        }
        const check_metrics_t metrics = check_metrics(radio ? e_check_kind::radio : e_check_kind::check_box);
        paint_check_icon(painter, QRect(m_cell_origin, QSize(metrics.cell, m_cell_height)),
                         radio ? e_check_kind::radio : e_check_kind::check_box, state, true, true);
    }
};

/**
 * @brief Keeps the focus ring overlay on the focused edge-aligned check box / radio.
 */
class c_focus_ring_tracker : public QObject
{
public:
    /** @brief Returns the shared tracker. */
    static c_focus_ring_tracker* instance()
    {
        static auto* tracker = new c_focus_ring_tracker();
        return tracker;
    }

protected:
    /**
     * @brief Shows, moves or hides the overlay as the button gains focus, repaints (state, scrolling) or loses it.
     * @param watched Button.
     * @param event   Event.
     * @return False (events pass on).
     */
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        auto* button = static_cast<QAbstractButton*>(watched);
        switch (event->type())
        {
        case QEvent::FocusIn:
        case QEvent::Paint:
            if (button->hasFocus() && button->isEnabled() && box_at_edge(button))
            {
                place(button);
            }
            break;
        case QEvent::FocusOut:
        case QEvent::Hide:
        case QEvent::EnabledChange:
            if (m_overlay && m_overlay->m_button == button)
            {
                m_overlay->hide();
                m_overlay->m_button = nullptr;
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    /**
     * @brief Positions the overlay over the gutter left of the button, inside the nearest scroll viewport.
     * @param button Focused button.
     */
    void place(QAbstractButton* button)
    {
        QWidget* host = button->window();
        for (QWidget* parent = button->parentWidget(); parent; parent = parent->parentWidget())
        {
            if (auto* area = qobject_cast<QAbstractScrollArea*>(parent))
            {
                host = area->viewport();
                break;
            }
        }
        if (!m_overlay || m_overlay->parentWidget() != host)
        {
            delete m_overlay;
            m_overlay = new c_focus_ring_overlay(host);
        }
        const bool radio = !button->inherits("QCheckBox");
        const check_metrics_t metrics = check_metrics(radio ? e_check_kind::radio : e_check_kind::check_box);
        const QPoint origin = button->mapTo(host, QPoint(0, 0));
        const QRect gutter(origin.x() - metrics.inset, origin.y(), metrics.inset, button->height());
        if (m_overlay->geometry() != gutter || m_overlay->m_button != button)
        {
            m_overlay->setGeometry(gutter);
        }
        m_overlay->m_button = button;
        m_overlay->m_cell_origin = QPoint(0, 0);
        m_overlay->m_cell_height = button->height();
        m_overlay->raise();
        m_overlay->show();
        m_overlay->update();
    }

    QPointer<c_focus_ring_overlay> m_overlay; ///< Overlay (one focus at a time).
};

/**
 * @brief Tells whether a widget gets the reference's 2 px focus / outline ring (form controls in dialogs).
 * @param widget Widget.
 * @return True for ring controls.
 */
bool has_control_ring(const QWidget* widget)
{
    if (!widget || !widget->parentWidget() || !widget->window() || !widget->window()->inherits("QDialog"))
    {
        return false;
    }
    if (const auto* button = qobject_cast<const QPushButton*>(widget))
    {
        return !button->isFlat();
    }
    if (const auto* edit = qobject_cast<const QLineEdit*>(widget))
    {
        // Line edits inside spin boxes and combo boxes share the ring of their owner.
        const QWidget* parent = edit->parentWidget();
        return edit->hasFrame() && !qobject_cast<const QAbstractSpinBox*>(parent) &&
               !qobject_cast<const QComboBox*>(parent);
    }
    return qobject_cast<const QComboBox*>(widget) || qobject_cast<const QAbstractSpinBox*>(widget);
}

/**
 * @brief Returns the widget that hosts a control's ring: the nearest ancestor (up to the scroll viewport or the window)
 *        in which the ring is not clipped. Layout wrappers exactly as tall as their control would otherwise cut the
 *        ring off, whereas the reference reserves the ring's room in the component insets.
 * @param control Control.
 * @return Host widget.
 */
QWidget* ring_host(QWidget* control)
{
    constexpr int k_ring = 2;
    QWidget* host = control->parentWidget();
    while (host)
    {
        const QRect ring(control->mapTo(host, QPoint(0, 0)) - QPoint(k_ring, k_ring),
                         control->size() + QSize(2 * k_ring, 2 * k_ring));
        if (host->rect().contains(ring) || host->isWindow() ||
            host->objectName() == QLatin1String("qt_scrollarea_viewport"))
        {
            break;
        }
        host = host->parentWidget();
    }
    return host;
}

/**
 * @brief Paints the reference focus ring (Component.focusColor) or the error / warning outline 2 px outside the 1 px
 *        border of a form control. The overlay lives in ring_host(), so the control keeps its layout size.
 */
class c_control_ring_overlay : public QWidget
{
public:
    static constexpr int k_width = 2; ///< Component.focusWidth.

    /**
     * @brief Creates the overlay for a control.
     * @param control Control the ring surrounds.
     */
    explicit c_control_ring_overlay(QWidget* control) : QWidget(ring_host(control)), m_control(control)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
    }

    /**
     * @brief Returns the ring colour for the control's state.
     * @return Ring colour, or an invalid colour without a ring.
     */
    QColor ring_colour() const
    {
        if (!m_control || !m_control->isVisible() || !m_control->isEnabled())
        {
            return {};
        }
        const palette_t& p = get_palette();
        const bool focused = m_control->hasFocus();
        const QString outline = m_control->property("outline").toString();
        if (outline == QLatin1String("error"))
        {
            return focused ? p.error_focus : p.error_inactive;
        }
        if (outline == QLatin1String("warning"))
        {
            return focused ? p.warning_focus : p.warning_inactive;
        }
        return focused ? p.focus_ring : QColor();
    }

    /** @brief Places, shows or hides the overlay for the control's current state. */
    void sync()
    {
        if (!m_control || ring_host(m_control) != parentWidget() || !ring_colour().isValid())
        {
            hide();
            return;
        }
        setGeometry(QRect(m_control->mapTo(parentWidget(), QPoint(0, 0)), m_control->size())
                        .adjusted(-k_width, -k_width, k_width, k_width));
        raise();
        show();
        update();
    }

protected:
    /** @brief Paints the ring between the control's border and the overlay edge. */
    void paintEvent(QPaintEvent*) override
    {
        const QColor colour = ring_colour();
        if (!colour.isValid())
        {
            return;
        }
        const palette_t& p = get_palette();
        const qreal radius = qobject_cast<QPushButton*>(m_control.data()) ? p.button_radius : p.field_radius;
        QPainterPath ring;
        ring.setFillRule(Qt::OddEvenFill);
        ring.addRoundedRect(QRectF(rect()), radius + k_width, radius + k_width);
        ring.addRoundedRect(QRectF(rect()).adjusted(k_width, k_width, -k_width, -k_width), radius, radius);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(ring, colour);
    }

private:
    QPointer<QWidget> m_control; ///< Control the ring surrounds.
};

/**
 * @brief Keeps a ring overlay next to every form control in dialogs.
 */
class c_control_ring_tracker : public QObject
{
public:
    /** @brief Returns the shared tracker. */
    static c_control_ring_tracker* instance()
    {
        static auto* tracker = new c_control_ring_tracker();
        return tracker;
    }

protected:
    /**
     * @brief Re-syncs the overlay when the control's geometry, focus, visibility or outline changes.
     * @param watched Control.
     * @param event   Event.
     * @return False (events pass on).
     */
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        switch (event->type())
        {
        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::Move:
        case QEvent::Resize:
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::EnabledChange:
        case QEvent::DynamicPropertyChange:
        case QEvent::ParentChange:
            overlay(static_cast<QWidget*>(watched))->sync();
            break;
        default:
            break;
        }
        return false;
    }

private:
    /**
     * @brief Returns the overlay of a control, creating it in the control's current parent.
     * @param control Control.
     * @return Overlay.
     */
    static c_control_ring_overlay* overlay(QWidget* control)
    {
        auto* existing = qobject_cast<QWidget*>(control->property("ts_control_ring").value<QObject*>());
        auto* ring = static_cast<c_control_ring_overlay*>(existing);
        if (ring && ring->parentWidget() == ring_host(control))
        {
            return ring;
        }
        delete ring;
        ring = new c_control_ring_overlay(control);
        QObject::connect(control, &QObject::destroyed, ring, &QObject::deleteLater);
        control->setProperty("ts_control_ring", QVariant::fromValue<QObject*>(ring));
        return ring;
    }
};

} // namespace

c_ide_style::c_ide_style() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}

int c_ide_style::pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const
{
    switch (metric)
    {
    case PM_MenuHMargin:
        return 0;
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical:
        // The reference never shifts a pressed button's icon or text; Fusion would move it by one pixel.
        return 0;
    case PM_MenuVMargin:
        return 5; // Menu.borderInsets top / bottom 6 including the 1 px panel.
    case PM_MenuPanelWidth:
        return 1;
    case PM_SmallIconSize:
        return 16;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
        return check_metrics(e_check_kind::check_box).cell;
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight:
        return check_metrics(e_check_kind::radio).cell;
    case PM_CheckBoxLabelSpacing:
        return check_metrics(e_check_kind::check_box).text_gap;
    case PM_RadioButtonLabelSpacing:
        return check_metrics(e_check_kind::radio).text_gap;
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

QRect c_ide_style::subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const
{
    switch (element)
    {
    case SE_CheckBoxLayoutItem:
    case SE_RadioButtonLayoutItem:
    {
        // The icon cell starts with transparent space (CheckBox.borderInsets left); layouts with a margin align the
        // visible box, like the visual paddings of the reference. The 24 px cell counts as 22 px in vertical layouts.
        const check_metrics_t metrics = button_metrics(element == SE_RadioButtonLayoutItem);
        const int vertical = qMax(0, (metrics.cell - 22) / 2);
        return option->rect.adjusted(box_at_edge(widget) ? 0 : metrics.inset, vertical, 0, -vertical);
    }
    case SE_CheckBoxIndicator:
    case SE_RadioButtonIndicator:
    {
        // The icon cell at the left edge (shifted left by the inset when the box sits at the edge), centred vertically.
        const check_metrics_t metrics = button_metrics(element == SE_RadioButtonIndicator);
        const QRect& r = option->rect;
        const int x = r.left() - (box_at_edge(widget) ? metrics.inset : 0);
        return QStyle::visualRect(option->direction, r,
                                  QRect(x, r.top() + (r.height() - metrics.cell) / 2, metrics.cell, metrics.cell));
    }
    case SE_CheckBoxContents:
    case SE_RadioButtonContents:
    {
        // The text after the cell and CheckBox.textIconGap / RadioButton.iconTextGap.
        const bool radio = element == SE_RadioButtonContents;
        const check_metrics_t metrics = button_metrics(radio);
        const QRect indicator = subElementRect(radio ? SE_RadioButtonIndicator : SE_CheckBoxIndicator, option, widget);
        const QRect& r = option->rect;
        const int x = QStyle::visualRect(option->direction, r, indicator).right() + 1 + metrics.text_gap;
        return QStyle::visualRect(option->direction, r, QRect(x, r.top(), qMax(0, r.right() + 1 - x), r.height()));
    }
    default:
        return QProxyStyle::subElementRect(element, option, widget);
    }
}

void c_ide_style::polish(QWidget* widget)
{
    QProxyStyle::polish(widget);
    if (auto* view = qobject_cast<QAbstractItemView*>(widget);
        view && view->itemDelegate() && view->itemDelegate()->metaObject() == &QStyledItemDelegate::staticMetaObject)
    {
        // Views with the default delegate get one that keeps the item colours on selected rows.
        view->setItemDelegate(new c_row_text_delegate(view));
    }
    if (auto* view = qobject_cast<QAbstractItemView*>(widget))
    {
        view->removeEventFilter(c_row_focus_tracker::instance());
        view->installEventFilter(c_row_focus_tracker::instance());
        if (!view->property("ts_row_focus").isValid())
        {
            view->setProperty("ts_row_focus", view_has_focus(view));
        }
    }
    if (qobject_cast<QMenu*>(widget))
    {
        widget->setAttribute(Qt::WA_TranslucentBackground);
        widget->setWindowFlags(widget->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    }
    if (widget->inherits("QCheckBox") || widget->inherits("QRadioButton"))
    {
        // Edge-aligned buttons (Settings) need their focus ring painted into the gutter.
        widget->removeEventFilter(c_focus_ring_tracker::instance());
        widget->installEventFilter(c_focus_ring_tracker::instance());
    }
    if (has_control_ring(widget))
    {
        widget->removeEventFilter(c_control_ring_tracker::instance());
        widget->installEventFilter(c_control_ring_tracker::instance());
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
    if (element == PE_IndicatorCheckBox || element == PE_IndicatorRadioButton ||
        element == PE_IndicatorItemViewItemCheck)
    {
        // LafIconLookup "checkBox*" / "radio*" icons; item views paint them like the reference renderer check box,
        // which never has the focus.
        const Qt::CheckState state = (option->state & State_NoChange) ? Qt::PartiallyChecked
                                     : (option->state & State_On)     ? Qt::Checked
                                                                      : Qt::Unchecked;
        const bool focused = element != PE_IndicatorItemViewItemCheck && (option->state & State_HasFocus);
        paint_check_icon(*painter, option->rect,
                         element == PE_IndicatorRadioButton ? e_check_kind::radio : e_check_kind::check_box, state,
                         focused, option->state & State_Enabled);
        return;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

QSize c_ide_style::sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                                    const QWidget* widget) const
{
    if (type == CT_CheckBox || type == CT_RadioButton)
    {
        // Icon cell, gap and text (no gap without text); the cell's leading inset is outside when the box is at the
        // edge.
        const check_metrics_t metrics = button_metrics(type == CT_RadioButton);
        const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option);
        const bool has_text = button && (!button->text.isEmpty() || !button->icon.isNull());
        const int width =
            metrics.cell - (box_at_edge(widget) ? metrics.inset : 0) + (has_text ? metrics.text_gap + size.width() : 0);
        return { width, qMax(metrics.cell, size.height()) };
    }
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
    // QMenu adds the widest shortcut (reservedShortcutWidth) to every row itself, so only the gap is added here.
    if (!shortcut.isEmpty() || item->menuItemType == QStyleOptionMenuItem::SubMenu)
    {
        width += k_shortcut_gap;
    }
    const bool list_popup = widget && widget->property("ts_list_popup").toBool();
    return { qMax(width, list_popup ? 140 : 180), list_popup ? 24 : k_row_height };
}

void c_ide_style::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                              const QWidget* widget) const
{
    const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option);
    if ((element == CE_CheckBox || element == CE_RadioButton) && button)
    {
        // The icon (with its own focus ring) and the label; the reference paints no focus rectangle around the text.
        const bool radio = element == CE_RadioButton;
        QStyleOptionButton sub = *button;
        sub.rect = subElementRect(radio ? SE_RadioButtonIndicator : SE_CheckBoxIndicator, button, widget);
        drawPrimitive(radio ? PE_IndicatorRadioButton : PE_IndicatorCheckBox, &sub, painter, widget);
        sub.rect = subElementRect(radio ? SE_RadioButtonContents : SE_CheckBoxContents, button, widget);
        drawControl(radio ? CE_RadioButtonLabel : CE_CheckBoxLabel, &sub, painter, widget);
        return;
    }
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
        // IdeaMenuUI.paintRoundSelection: PopupMenu.Selection.outerInsets (1, 7) and arc diameter 8.
        path.addRoundedRect(QRectF(r.adjusted(k_selection_inset, 1, -k_selection_inset, -1)), 4, 4);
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
    // BegMenuItemUI: MenuItem.selectionForeground on the armed row.
    painter->setPen(!enabled ? pal.text_disabled : selected ? pal.selection_text : pal.text);
    const QRect text_rect(r.left() + k_text_x, r.top(), r.width() - k_text_x - k_right_margin, r.height());
    painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic, label);

    if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
    {
        const QRectF chevron(r.right() - k_right_margin - 6, r.top() + (r.height() - 16) / 2.0, 16, 16);
        // IconUtil.paintSelectionAwareIcon only patches the old icon colours (iconColorsOnSelection); the new UI
        // chevron keeps its colour on the armed row.
        c_icon_painter::draw_svg(*painter, chevron, QStringLiteral("chevron_right"));
    }
    else if (!shortcut.isEmpty())
    {
        // MenuItem.acceleratorForeground, MenuItem.acceleratorSelectionForeground on the armed row.
        painter->setPen(!enabled ? pal.text_disabled : selected ? pal.accelerator_selected : pal.accelerator);
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignRight, shortcut);
    }
    painter->restore();
}

} // namespace ts_i