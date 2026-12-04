/**
 * @file widgets/tool_window.cpp
 * @brief Implementation of c_tool_window.
 */
#include "widgets/tool_window.h"
#include "widgets/flat_button.h"
#include "widgets/help_tooltip.h"

#include "core/icon_painter.h"
#include "widgets/list_popup.h"

#include <QApplication>
#include <QButtonGroup>
#include <QEnterEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace ts_ide
{

namespace
{

/**
 * @brief Applies the reference GrayFilter (NTSC grey, brightness, contrast, alpha) to an image in place.
 * @param image      ARGB32 image (not premultiplied).
 * @param brightness Brightness in [-100, 100].
 * @param contrast   Contrast in [-100, 100].
 * @param alpha      Alpha in [0, 100].
 */
void apply_gray_filter(QImage& image, int brightness, int contrast, int alpha)
{
    const float b = static_cast<float>(std::pow(brightness, 3) / (100.0 * 100.0));
    const float c = contrast / 100.0f;
    for (int y = 0; y < image.height(); ++y)
    {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x)
        {
            const QRgb rgb = line[x];
            int gray = static_cast<int>(0.30 * qRed(rgb) + 0.59 * qGreen(rgb) + 0.11 * qBlue(rgb));
            gray = b >= 0 ? static_cast<int>((gray + b * 255) / (1 + b)) : static_cast<int>(gray / (1 - b));
            if (c >= 0)
            {
                gray = gray >= 127 ? static_cast<int>(gray + (255 - gray) * c) : static_cast<int>(gray - gray * c);
            }
            else
            {
                gray = static_cast<int>(127 + (gray - 127) * (c + 1));
            }
            gray = qBound(0, gray, 255);
            line[x] = qRgba(gray, gray, gray, qAlpha(rgb) * alpha / 100);
        }
    }
}

/**
 * @brief Button of the overflow popup that mirrors a toolbar item and clicks it.
 */
class c_overflow_proxy : public QAbstractButton
{
public:
    /**
     * @brief Creates the proxy.
     * @param source Toolbar item.
     * @param parent Popup.
     */
    c_overflow_proxy(QWidget* source, QWidget* parent) : QAbstractButton(parent), m_source(source)
    {
        setFixedSize(source->sizeHint().expandedTo(QSize(22, 22)));
        setEnabled(source->isEnabled());
        if (!qobject_cast<c_action_button*>(source))
        {
            // Other widgets paint themselves; the snapshot has no hover fill because the mouse is over the toolbar.
            m_image = source->grab();
        }
        const QString text = source->property("action_text").toString();
        c_help_tooltip::install(this, text.isEmpty() ? source->toolTip() : text);
        connect(this, &QAbstractButton::clicked, this,
                [this]()
                {
                    QWidget* popup = window();
                    if (auto* button = qobject_cast<QAbstractButton*>(m_source.data()))
                    {
                        popup->hide();
                        button->click();
                    }
                });
    }

protected:
    /**
     * @brief Paints the hover fill and the source item.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (isEnabled() && (underMouse() || isDown()))
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(isDown() ? get_palette().button_pressed : get_palette().button_hover);
            painter.drawRoundedRect(QRectF(rect()), 4, 4);
        }
        if (auto* action = qobject_cast<c_action_button*>(m_source.data()))
        {
            c_action_button::paint_icon(painter, QRectF((width() - 16) / 2, (height() - 16) / 2, 16, 16),
                                        action->svg(), action->isEnabled());
        }
        else if (!m_image.isNull())
        {
            const QSizeF size = m_image.deviceIndependentSize();
            painter.drawPixmap(
                QPointF(std::floor((width() - size.width()) / 2.0), std::floor((height() - size.height()) / 2.0)),
                m_image);
        }
    }
    /**
     * @brief Repaints the hover fill.
     * @param event Enter event.
     */
    void enterEvent(QEnterEvent* event) override
    {
        QAbstractButton::enterEvent(event);
        update();
    }
    /**
     * @brief Repaints the hover fill.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override
    {
        QAbstractButton::leaveEvent(event);
        update();
    }

private:
    QPointer<QWidget> m_source; ///< Mirrored toolbar item.
    QPixmap m_image;            ///< Snapshot of a source that is not a c_action_button.
};

/**
 * @brief Separator item of c_action_toolbar (painted by the toolbar).
 */
class c_toolbar_separator : public QWidget
{
public:
    /**
     * @brief Creates the separator.
     * @param parent Toolbar.
     */
    explicit c_toolbar_separator(QWidget* parent) : QWidget(parent) { setAttribute(Qt::WA_TransparentForMouseEvents); }
};

/// Chevron area width of the reference overflow (AllIcons.Ide.Link, 16 px, painted 1 px from the edge).
constexpr int k_chevron_size = 16;
/// Separator length of the reference MySeparator (2 * gap + center).
constexpr int k_separator_length = 7;

} // namespace

c_action_button::c_action_button(const QString& svg, const QString& text, const QString& shortcut, QWidget* parent)
    : QAbstractButton(parent), m_svg(svg)
{
    setProperty("action_text", text);
    setFocusPolicy(Qt::NoFocus);
    c_help_tooltip::install(this, text, shortcut);
    setFixedSize(sizeHint());
}

void c_action_button::set_svg(const QString& svg)
{
    m_svg = svg;
    update();
}

QString c_action_button::svg() const
{
    return m_svg;
}

void c_action_button::set_dropdown(bool dropdown)
{
    m_dropdown = dropdown;
    update();
}

QSize c_action_button::sizeHint() const
{
    return QSize(22, 22);
}

void c_action_button::paint_icon(QPainter& painter, const QRectF& rect, const QString& svg, bool enabled)
{
    if (enabled)
    {
        c_icon_painter::draw_svg(painter, rect, svg);
        return;
    }
    // The reference IconLoader.getDisabledIcon: the icon through "Component.grayFilter" (Darcula -70,-70,100;
    // IntelliJ 33,-35,100).
    const qreal dpr = painter.device()->devicePixelRatioF();
    QImage image(QSize(qCeil(rect.width() * dpr), qCeil(rect.height() * dpr)), QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    {
        QPainter p(&image);
        c_icon_painter::draw_svg(p, QRectF(QPointF(0, 0), image.size()), svg);
    }
    if (get_palette().dark)
    {
        apply_gray_filter(image, -70, -70, 100);
    }
    else
    {
        apply_gray_filter(image, 33, -35, 100);
    }
    image.setDevicePixelRatio(dpr);
    painter.drawImage(rect.topLeft(), image);
}

void c_action_button::paintEvent(QPaintEvent* /*event*/)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QColor bg;
    if (isEnabled() && (isDown() || isChecked()))
    {
        bg = pal.button_pressed; // ActionButton.pressedBackground, also the "selected" state of toggle actions.
    }
    else if (isEnabled() && m_hovered)
    {
        bg = pal.button_hover;
    }
    if (bg.isValid())
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(bg);
        painter.drawRoundedRect(QRectF(rect()), 4, 4);
    }
    const QRectF icon((width() - 16) / 2, (height() - 16) / 2, 16, 16);
    paint_icon(painter, icon, m_svg, isEnabled());
    if (m_dropdown)
    {
        c_icon_painter::draw_svg(painter, icon, QStringLiteral("dropdown"), isEnabled() ? QColor() : pal.text_disabled);
    }
}

void c_action_button::enterEvent(QEnterEvent* event)
{
    QAbstractButton::enterEvent(event);
    m_hovered = true;
    update();
}

void c_action_button::leaveEvent(QEvent* event)
{
    QAbstractButton::leaveEvent(event);
    m_hovered = false;
    update();
}

c_action_toolbar::~c_action_toolbar()
{
    // The children are deleted by the QWidget destructor after m_items is gone, so their destroyed handlers must not
    // run any more.
    for (QWidget* item : std::as_const(m_items))
    {
        disconnect(item, &QObject::destroyed, this, nullptr);
    }
}

c_action_toolbar::c_action_toolbar(Qt::Orientation orientation, QWidget* parent)
    : QWidget(parent), m_orientation(orientation)
{
    setMouseTracking(true);
    setSizePolicy(orientation == Qt::Horizontal ? QSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed)
                                                : QSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred));
}

c_action_button* c_action_toolbar::add_action(const QString& svg, const QString& text, const QString& shortcut)
{
    auto* button = new c_action_button(svg, text, shortcut, this);
    insert_widget(-1, button);
    return button;
}

void c_action_toolbar::insert_widget(int index, QWidget* widget)
{
    widget->setParent(this);
    widget->installEventFilter(this);
    if (index < 0 || index > m_items.size())
    {
        index = static_cast<int>(m_items.size());
    }
    m_items.insert(index, widget);
    if (!widget->isHidden() || !widget->testAttribute(Qt::WA_WState_ExplicitShowHide))
    {
        widget->show();
    }
    connect(widget, &QObject::destroyed, this,
            [this, widget]()
            {
                m_items.removeAll(widget);
                relayout();
            });
    updateGeometry();
    relayout();
}

int c_action_toolbar::index_of(QWidget* widget) const
{
    return static_cast<int>(m_items.indexOf(widget));
}

void c_action_toolbar::add_separator()
{
    insert_widget(-1, new c_toolbar_separator(this));
}

void c_action_toolbar::set_button_gaps(int directional, int orthogonal)
{
    m_directional = directional;
    m_orthogonal = orthogonal;
    updateGeometry();
    relayout();
}

bool c_action_toolbar::takes_space(QWidget* item)
{
    return !item->isHidden() || item->sizePolicy().retainSizeWhenHidden();
}

int c_action_toolbar::item_length(QWidget* item) const
{
    if (dynamic_cast<c_toolbar_separator*>(item))
    {
        return k_separator_length;
    }
    const QSize size = item->sizeHint();
    return (m_orientation == Qt::Horizontal ? size.width() : size.height()) + 2 * m_directional;
}

QSize c_action_toolbar::sizeHint() const
{
    int length = 0;
    int thickness = 0;
    for (QWidget* item : m_items)
    {
        if (!takes_space(item))
        {
            continue;
        }
        length += item_length(item);
        if (!dynamic_cast<c_toolbar_separator*>(item))
        {
            const QSize size = item->sizeHint();
            thickness =
                qMax(thickness, (m_orientation == Qt::Horizontal ? size.height() : size.width()) + 2 * m_orthogonal);
        }
    }
    const QMargins m = contentsMargins();
    return m_orientation == Qt::Horizontal ? QSize(length + m.left() + m.right(), thickness + m.top() + m.bottom())
                                           : QSize(thickness + m.left() + m.right(), length + m.top() + m.bottom());
}

QSize c_action_toolbar::minimumSizeHint() const
{
    const QSize full = sizeHint();
    return m_orientation == Qt::Horizontal ? QSize(qMin(full.width(), k_chevron_size + 2), full.height())
                                           : QSize(full.width(), qMin(full.height(), k_chevron_size + 2));
}

void c_action_toolbar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    relayout();
}

bool c_action_toolbar::eventFilter(QObject* watched, QEvent* event)
{
    if ((event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent ||
         event->type() == QEvent::LayoutRequest) &&
        !m_layout_pending)
    {
        // Hover-only actions toggle together; one relayout afterwards is enough.
        m_layout_pending = true;
        QTimer::singleShot(0, this,
                           [this]()
                           {
                               m_layout_pending = false;
                               updateGeometry();
                               relayout();
                           });
    }
    return QWidget::eventFilter(watched, event);
}

void c_action_toolbar::relayout()
{
    const QRect area = contentsRect();
    const bool horizontal = m_orientation == Qt::Horizontal;
    const int available = horizontal ? area.width() : area.height();
    int total = 0;
    for (QWidget* item : m_items)
    {
        total += takes_space(item) ? item_length(item) : 0;
    }
    // The reference NoWrapLayoutStrategy: items past the edge are moved out of sight; the rest of the toolbar shows
    // the chevron.
    const int limit = total <= available ? available : available - k_chevron_size;
    int offset = 0;
    int edge = 0;
    m_first_outside = -1;
    for (int i = 0; i < m_items.size(); ++i)
    {
        QWidget* item = m_items[i];
        if (!takes_space(item))
        {
            continue;
        }
        const int length = item_length(item);
        if (m_first_outside < 0 && offset + length > limit)
        {
            m_first_outside = i;
        }
        if (m_first_outside >= 0)
        {
            item->setGeometry(-10000, -10000, item->width(), item->height());
            continue;
        }
        if (dynamic_cast<c_toolbar_separator*>(item))
        {
            item->setGeometry(horizontal ? QRect(area.left() + offset, area.top(), length, area.height())
                                         : QRect(area.left(), area.top() + offset, area.width(), length));
        }
        else
        {
            const QSize size = item->sizeHint();
            const int d = m_directional;
            item->setGeometry(horizontal
                                  ? QRect(area.left() + offset + d, area.top() + (area.height() - size.height()) / 2,
                                          size.width(), size.height())
                                  : QRect(area.left() + (area.width() - size.width()) / 2, area.top() + offset + d,
                                          size.width(), size.height()));
        }
        offset += length;
        edge = offset;
    }
    if (m_first_outside >= 0)
    {
        m_chevron = horizontal ? QRect(area.left() + edge, area.top(), area.width() - edge, area.height())
                               : QRect(area.left(), area.top() + edge, area.width(), area.height() - edge);
    }
    else
    {
        m_chevron = QRect();
    }
    update();
}

void c_action_toolbar::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    const palette_t& pal = get_palette();
    for (QWidget* item : m_items)
    {
        if (!dynamic_cast<c_toolbar_separator*>(item) || item->x() < -1000 || !takes_space(item))
        {
            continue;
        }
        // The reference MySeparator: a 1 px line in Toolbar.separatorColor, 3 px into the 7 px cell, 2 px insets.
        const QRect r = item->geometry();
        painter.setPen(Qt::NoPen);
        painter.setBrush(pal.separator);
        if (m_orientation == Qt::Horizontal)
        {
            painter.drawRect(QRect(r.left() + 3, r.top() + 2, 1, r.height() - 4));
        }
        else
        {
            painter.drawRect(QRect(r.left() + 2, r.top() + 3, r.width() - 4, 1));
        }
    }
    if (!m_chevron.isEmpty())
    {
        // AllIcons.Ide.Link (new UI: general/chevronRight) at the far end of the free area.
        const QRectF icon =
            m_orientation == Qt::Horizontal
                ? QRectF(m_chevron.right() - k_chevron_size, m_chevron.center().y() - k_chevron_size / 2.0 + 1,
                         k_chevron_size, k_chevron_size)
                : QRectF(m_chevron.center().x() - k_chevron_size / 2.0 + 1, m_chevron.bottom() - k_chevron_size,
                         k_chevron_size, k_chevron_size);
        c_icon_painter::draw_svg(painter, icon, QStringLiteral("chevron_right"));
    }
}

void c_action_toolbar::mouseMoveEvent(QMouseEvent* event)
{
    QWidget::mouseMoveEvent(event);
    if (m_chevron.contains(event->position().toPoint()))
    {
        show_overflow_popup();
    }
}

void c_action_toolbar::mousePressEvent(QMouseEvent* event)
{
    if (m_chevron.contains(event->position().toPoint()))
    {
        show_overflow_popup();
        return;
    }
    QWidget::mousePressEvent(event);
}

void c_action_toolbar::show_overflow_popup()
{
    if (m_first_outside < 0 || findChild<QFrame*>(QStringLiteral("overflow_popup")))
    {
        return;
    }
    // The reference showAutoPopup: a horizontal toolbar shows the whole group, a vertical one the hidden actions.
    auto* popup = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint);
    popup->setObjectName(QStringLiteral("overflow_popup"));
    popup->setAttribute(Qt::WA_DeleteOnClose);
    const palette_t& pal = get_palette();
    popup->setStyleSheet(QStringLiteral("QFrame#overflow_popup { background: %1; border: 1px solid %2; }")
                             .arg(pal.menu_bg.name(), pal.menu_border.name()));
    auto* layout = new QHBoxLayout(popup);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(2);
    const int first = m_orientation == Qt::Horizontal ? 0 : m_first_outside;
    for (int i = first; i < m_items.size(); ++i)
    {
        QWidget* item = m_items[i];
        if (!takes_space(item) || dynamic_cast<c_toolbar_separator*>(item))
        {
            continue;
        }
        layout->addWidget(new c_overflow_proxy(item, popup));
    }
    popup->adjustSize();
    QPoint pos = m_orientation == Qt::Horizontal ? mapToGlobal(QPoint(width() - popup->width(), height()))
                                                 : mapToGlobal(QPoint(m_chevron.right(), m_chevron.top()));
    if (const QScreen* screen = this->screen())
    {
        const QRect avail = screen->availableGeometry();
        pos.setX(qBound(avail.left(), pos.x(), avail.right() - popup->width()));
        pos.setY(qBound(avail.top(), pos.y(), avail.bottom() - popup->height()));
    }
    popup->move(pos);
    popup->show();
}

c_content_tab::c_content_tab(const QString& text, bool closable, QWidget* parent)
    : QAbstractButton(parent), m_closable(closable)
{
    setText(text);
    setCheckable(true);
    setMouseTracking(true);
    setFixedHeight(32);
}

QSize c_content_tab::sizeHint() const
{
    // ContentTabLabel insets: 8 px around the text, the close icon 16 px after a 4 px gap.
    const int text_width = fontMetrics().horizontalAdvance(text());
    return { 2 + 8 + text_width + (m_closable ? 7 + 16 + 4 : 8) + 2, 32 };
}

QRect c_content_tab::close_rect() const
{
    return m_closable ? QRect(width() - 2 - 4 - 16, (height() - 16) / 2, 16, 16) : QRect();
}

void c_content_tab::paintEvent(QPaintEvent*)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // IslandsTabPainter.paintTab(): the pill is 28 px high at most and keeps at least 8 px vertical offset.
    const qreal v_offset = std::max<qreal>(height() - 28, 8);
    const QRectF pill(2.5, std::floor(v_offset / 2) + 0.5, width() - 5, height() - v_offset - 1);
    const QWidget* focus = QApplication::focusWidget();
    const QWidget* tool_window = parentWidget() ? parentWidget()->parentWidget() : nullptr;
    const bool active = focus && tool_window && tool_window->isAncestorOf(focus) && window()->isActiveWindow();
    QColor fill;
    QColor border;
    if (isChecked())
    {
        if (pal.islands)
        {
            fill = active ? pal.etab_selected_bg : (m_hovered ? pal.etab_hover : pal.etab_inactive_bg);
            border = active ? pal.etab_selected_border : pal.etab_inactive_border;
        }
        else
        {
            fill = active ? pal.tab_selected : pal.selection_idle;
        }
    }
    else if (m_hovered)
    {
        fill = pal.islands ? pal.etab_hover : pal.button_hover;
    }
    const qreal radius = 4; // Button.hoverArc() / 2.
    if (fill.isValid())
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(pill, radius, radius);
    }
    if (border.isValid())
    {
        painter.setPen(QPen(border, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(pill, radius, radius);
    }
    painter.setPen(pal.text);
    painter.setFont(font());
    painter.drawText(QRect(10, 0, fontMetrics().horizontalAdvance(text()) + 1, height()), Qt::AlignVCenter, text());
    if (m_closable)
    {
        c_icon_painter::draw_svg(painter, close_rect(),
                                 m_close_hover ? QStringLiteral("close_small_hovered") : QStringLiteral("close_small"));
    }
}

void c_content_tab::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QAbstractButton::enterEvent(event);
}

void c_content_tab::leaveEvent(QEvent* event)
{
    m_hovered = false;
    m_close_hover = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void c_content_tab::mouseMoveEvent(QMouseEvent* event)
{
    const bool over = close_rect().contains(event->position().toPoint());
    if (over != m_close_hover)
    {
        m_close_hover = over;
        update();
    }
    QAbstractButton::mouseMoveEvent(event);
}

void c_content_tab::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_closable && (event->button() == Qt::MiddleButton ||
                       (event->button() == Qt::LeftButton && close_rect().contains(event->position().toPoint()))))
    {
        setDown(false);
        emit close_requested();
        return;
    }
    QAbstractButton::mouseReleaseEvent(event);
}

c_tool_window::c_tool_window(const QString& title, bool title_chevron, QWidget* parent) : c_island(parent)
{
    m_root = new QVBoxLayout(this);
    m_root->setContentsMargins(0, 0, 0, 0);
    m_root->setSpacing(0);

    auto* header_widget = new QWidget(this);
    m_header_widget = header_widget;
    header_widget->setFixedHeight(41);
    m_header = new QHBoxLayout(header_widget);
    m_header->setContentsMargins(4, 6, 8, 3);
    m_header->setSpacing(4);

    m_title = new c_flat_button(e_icon::none, title, e_button_style::ghost, header_widget);
    m_title->set_chevron(title_chevron);
    m_title->set_padding(8);
    m_title->setFixedHeight(28);
    // BaseLabel(ui, bold = isNewUI()): ToolWindow.headerFont() in bold; the plain id label has no hover state (only the
    // combo title of tool windows with a chevron reacts to the mouse).
    QFont bold = m_title->font();
    bold.setWeight(QFont::Bold);
    m_title->setFont(bold);
    if (!title_chevron)
    {
        m_title->set_hover_color(QColor(0, 0, 0, 0));
    }
    m_header->addWidget(m_title);
    m_header->addStretch(1);

    // Right toolbar: the reference ToolWindowHeader toolbar has 22x22 action buttons without gaps and an 8 px
    // right inset ("ToolWindow.Header.toolbarLeftRightInsets").
    // The header toolbar uses the NOWRAP strategy, so actions that do not fit move behind the overflow chevron.
    m_actions = new c_action_toolbar(Qt::Horizontal, header_widget);
    m_header->addWidget(m_actions, 0);

    m_kebab = make_action_button(e_icon::dots_v);
    // The reference gear group of the new UI: AllIcons.Actions.More with the text "Options".
    c_help_tooltip::install(m_kebab, tr("Options"));
    auto* hide = make_action_button(e_icon::minus);
    // The reference HideAction copies "HideActiveWindow" (Shift+Escape) and is titled "Hide".
    c_help_tooltip::install(hide, tr("Hide"), QStringLiteral("Shift+Escape"));
    add_hover_action(m_kebab);
    add_hover_action(hide);
    m_actions->insert_widget(-1, m_kebab);
    m_actions->insert_widget(-1, hide);
    connect(hide, &QAbstractButton::clicked, this, &c_tool_window::hide_requested);
    connect(m_kebab, &QAbstractButton::clicked, this,
            [this]()
            {
                c_help_tooltip::hide_current();
                emit options_requested(m_kebab->mapToGlobal(QPoint(0, m_kebab->height())));
            });

    m_tabs = new QButtonGroup(this);
    m_tabs->setExclusive(true);
    connect(m_tabs, &QButtonGroup::idClicked, this, &c_tool_window::tab_changed);
    // The selected tab turns blue while the tool window has the focus (IslandsTabPainter active colours).
    connect(qApp, &QApplication::focusChanged, this,
            [this]()
            {
                for (QAbstractButton* tab : m_tabs->buttons())
                {
                    tab->update();
                }
            });

    m_root->addWidget(header_widget);
}

int c_tool_window::add_tab(const QString& text, bool closable)
{
    auto* tab = new c_content_tab(text, closable, m_header_widget);
    const int index = m_next_tab++;
    m_tabs->addButton(tab, index);
    if (m_tabs->buttons().size() == 1)
    {
        tab->setChecked(true);
    }
    connect(tab, &c_content_tab::close_requested, this, [this, index]() { emit tab_close_requested(index); });
    m_header->insertWidget(m_left_insert++, tab);
    if (m_tabs->buttons().size() == 1)
    {
        // The reference gap between the title and the first content tab.
        m_header->insertSpacing(m_left_insert - 1, 5);
        ++m_left_insert;
    }
    return index;
}

void c_tool_window::remove_tab(int index)
{
    QAbstractButton* tab = m_tabs->button(index);
    if (!tab)
    {
        return;
    }
    const bool current = tab->isChecked();
    const QList<QAbstractButton*> buttons = m_tabs->buttons();
    const int position = int(buttons.indexOf(tab));
    m_tabs->removeButton(tab);
    m_header->removeWidget(tab);
    --m_left_insert;
    tab->deleteLater();
    if (current && !m_tabs->buttons().isEmpty())
    {
        QAbstractButton* next = m_tabs->buttons().at(std::max(0, position - 1));
        next->setChecked(true);
        emit tab_changed(m_tabs->id(next));
    }
}

void c_tool_window::set_tab_actions(const QString& tooltip, std::function<std::vector<list_popup_item_t>()> dropdown)
{
    if (m_new_tab)
    {
        return;
    }
    // ToolWindowContentUi.setTabActions(): a NOWRAP toolbar after the last tab with the window's tab actions.
    m_new_tab = new c_flat_button(e_icon::none, QString(), e_button_style::ghost, m_header_widget);
    m_new_tab->set_svg(QStringLiteral("add"));
    m_new_tab->set_svg_tint(&palette_t::accelerator);
    m_new_tab->setFixedSize(22, 22);
    m_new_tab->set_padding(3);
    c_help_tooltip::install(m_new_tab, tooltip);
    m_header->insertWidget(m_left_insert++, m_new_tab);
    int inserted = 1;
    if (dropdown)
    {
        m_tab_list = new c_flat_button(e_icon::none, QString(), e_button_style::ghost, m_header_widget);
        m_tab_list->set_svg(QStringLiteral("chevron_down"));
        m_tab_list->set_svg_tint(&palette_t::accelerator);
        m_tab_list->setFixedSize(22, 22);
        m_tab_list->set_padding(3);
        m_header->insertWidget(m_left_insert++, m_tab_list);
        ++inserted;
        connect(m_tab_list, &QAbstractButton::clicked, this,
                [this, dropdown]()
                {
                    auto* popup = new c_list_popup(QString(), dropdown(), true, this);
                    popup->show_at(m_tab_list->mapToGlobal(QPoint(0, m_tab_list->height())));
                });
    }
    m_left_insert -= inserted; // New tabs go before the tab actions.
    connect(m_new_tab, &QAbstractButton::clicked, this, &c_tool_window::new_tab_requested);
}

void c_tool_window::set_current_tab(int index)
{
    if (QAbstractButton* button = m_tabs->button(index))
    {
        button->setChecked(true);
    }
}

int c_tool_window::current_tab() const
{
    return m_tabs->checkedId();
}

void c_tool_window::add_header_widget(QWidget* widget)
{
    m_header->insertWidget(m_left_insert++, widget);
}

c_flat_button* c_tool_window::add_left_action(e_icon icon, const QString& tooltip)
{
    auto* button = new c_flat_button(icon, {}, e_button_style::ghost, this);
    button->setFixedSize(26, 26);
    button->setToolTip(tooltip);
    m_header->insertWidget(m_left_insert++, button);
    return button;
}

c_flat_button* c_tool_window::add_action(e_icon icon, const QString& tooltip, const QString& shortcut,
                                         const QString& description)
{
    c_flat_button* button = make_action_button(icon);
    c_help_tooltip::install(button, tooltip, shortcut, description);
    m_actions->insert_widget(m_actions->index_of(m_kebab), button);
    add_hover_action(button);
    return button;
}

c_flat_button* c_tool_window::make_action_button(e_icon icon)
{
    auto* button = new c_flat_button(icon, {}, e_button_style::ghost, m_actions);
    button->setFixedSize(22, 22); // ActionToolbar.DEFAULT_MINIMUM_BUTTON_SIZE.
    button->set_corner_radius(4); // IdeaActionButtonLook: arc "Button.arc" (8) used as diameter.
    return button;
}

void c_tool_window::add_hover_action(QWidget* button)
{
    QSizePolicy policy = button->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    button->setSizePolicy(policy);
    button->setVisible(underMouse());
    m_hover_actions << button;
}

void c_tool_window::enterEvent(QEnterEvent* event)
{
    QWidget::enterEvent(event);
    for (QWidget* button : m_hover_actions)
    {
        button->setVisible(!m_unavailable.contains(button));
    }
}

void c_tool_window::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    for (QWidget* button : m_hover_actions)
    {
        button->hide();
    }
}

void c_tool_window::set_action_available(QWidget* button, bool available)
{
    if (available)
    {
        m_unavailable.removeAll(button);
    }
    else if (!m_unavailable.contains(button))
    {
        m_unavailable << button;
    }
    // An unavailable action takes no space, like an invisible action of the reference toolbar.
    QSizePolicy policy = button->sizePolicy();
    policy.setRetainSizeWhenHidden(available);
    button->setSizePolicy(policy);
    button->setVisible(available && underMouse());
}

void c_tool_window::set_content(QWidget* content)
{
    if (m_content)
    {
        m_root->removeWidget(m_content);
        m_content->deleteLater();
    }
    m_content = content;
    content->setParent(this);
    m_root->addWidget(content, 1);
}

c_flat_button* c_tool_window::kebab_button() const
{
    return m_kebab;
}

c_flat_button* c_tool_window::title_button() const
{
    return m_title;
}

QWidget* c_tool_window::header_widget() const
{
    return m_header_widget;
}

} // namespace ts_ide
