/**
 * @file widgets/help_tooltip.cpp
 * @brief Implementation of c_help_tooltip.
 */
#include "widgets/help_tooltip.h"
#include "core/theme.h"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QScreen>
#include <QVBoxLayout>

namespace ts_ide
{

/// Owner property holding the tooltip title.
static const char* const k_title_property = "ts_help_tooltip_title";
/// Owner property holding the shortcut text.
static const char* const k_shortcut_property = "ts_help_tooltip_shortcut";
/// Owner property holding the description.
static const char* const k_description_property = "ts_help_tooltip_description";
/// Owner property marking that the event filter is installed.
static const char* const k_installed_property = "ts_help_tooltip_installed";

/// Delay before the tooltip opens (reference registry "ide.tooltip.initialReshowDelay").
static constexpr int k_initial_delay = 500;
/// Delay before the tooltip hides after the pointer left the owner ("ide.tooltip.initialDelay.highlighter").
static constexpr int k_hide_delay = 150;
/// Auto-dismiss timeout of a single-line tooltip ("ide.helptooltip.regular.dismissDelay").
static constexpr int k_dismiss_delay = 10000;
/// Auto-dismiss timeout of a multi-line tooltip ("ide.helptooltip.full.dismissDelay").
static constexpr int k_full_dismiss_delay = 30000;
/// Vertical distance between the cursor and the tooltip ("HelpTooltip.mouseCursorOffset").
static constexpr int k_cursor_offset = 20;
/// Maximum text width before the text wraps ("HelpTooltip.maxWidth").
static constexpr int k_max_width = 250;
/// Gap between the title and the description ("HelpTooltip.verticalGap" of Islands Dark).
static constexpr int k_vertical_gap = 6;
/// Corner radius of a single-line tooltip ("ToolTip.borderCornerRadius").
static constexpr qreal k_radius = 6.0;
/// Corner radius of a multi-line tooltip ("ToolTip.multilineBorderCornerRadius").
static constexpr qreal k_multiline_radius = 8.0;

c_help_tooltip::c_help_tooltip() : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(k_vertical_gap);
    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::RichText);
    m_description = new QLabel(this);
    m_description->setTextFormat(Qt::RichText);
    m_description->setWordWrap(true);
    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         QPalette title_palette = m_title->palette();
                         title_palette.setColor(QPalette::WindowText, pal.text); // ToolTip.foreground (#D1D3D9).
                         m_title->setPalette(title_palette);
                         QPalette description_palette = m_description->palette();
                         // ToolTip.infoForeground (#9FA2A8).
                         description_palette.setColor(QPalette::WindowText, pal.text_muted);
                         m_description->setPalette(description_palette);
                     });
    layout->addWidget(m_title);
    layout->addWidget(m_description);

    m_show_timer.setSingleShot(true);
    m_hide_timer.setSingleShot(true);
    connect(&m_show_timer, &QTimer::timeout, this, &c_help_tooltip::show_for_owner);
    connect(&m_hide_timer, &QTimer::timeout, this, &QWidget::hide);
}

c_help_tooltip* c_help_tooltip::instance()
{
    static QPointer<c_help_tooltip> popup;
    if (!popup)
    {
        popup = new c_help_tooltip();
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, popup.data(), &QObject::deleteLater);
    }
    return popup;
}

void c_help_tooltip::install(QWidget* owner, const QString& title, const QString& shortcut, const QString& description)
{
    if (!owner)
    {
        return;
    }
    owner->setProperty(k_title_property, title);
    owner->setProperty(k_shortcut_property, shortcut);
    owner->setProperty(k_description_property, description);
    if (!owner->property(k_installed_property).toBool())
    {
        owner->setProperty(k_installed_property, true);
        owner->setAttribute(Qt::WA_Hover, true);
        owner->installEventFilter(instance());
    }
}

void c_help_tooltip::hide_current()
{
    c_help_tooltip* popup = instance();
    popup->m_show_timer.stop();
    popup->m_hide_timer.stop();
    popup->hide();
}

bool c_help_tooltip::eventFilter(QObject* watched, QEvent* event)
{
    auto* owner = qobject_cast<QWidget*>(watched);
    if (!owner)
    {
        return false;
    }
    switch (event->type())
    {
    case QEvent::ToolTip:
        // The plain Qt tooltip is replaced by this popup.
        return true;
    case QEvent::Enter:
    case QEvent::HoverEnter:
        if (m_owner != owner || !isVisible())
        {
            hide();
            m_owner = owner;
            m_hide_timer.stop();
            m_show_timer.start(k_initial_delay);
        }
        else
        {
            m_hide_timer.stop();
        }
        break;
    case QEvent::Leave:
    case QEvent::HoverLeave:
        if (m_owner == owner)
        {
            m_show_timer.stop();
            if (isVisible())
            {
                m_hide_timer.start(k_hide_delay);
            }
        }
        break;
    case QEvent::MouseButtonPress:
    case QEvent::Hide:
    case QEvent::Destroy:
        if (m_owner == owner)
        {
            hide_current();
        }
        break;
    default:
        break;
    }
    return false;
}

void c_help_tooltip::show_for_owner()
{
    QWidget* owner = m_owner;
    if (!owner || !owner->isVisible() || !owner->underMouse())
    {
        return;
    }
    QString title = owner->property(k_title_property).toString();
    if (title.isEmpty())
    {
        title = owner->toolTip();
    }
    const QString shortcut = owner->property(k_shortcut_property).toString();
    const QString description = owner->property(k_description_property).toString();
    if (title.isEmpty() && description.isEmpty())
    {
        return;
    }

    // Title followed by two non-breaking spaces and the shortcut in ToolTip.shortcutForeground.
    QString html = title.toHtmlEscaped();
    if (!shortcut.isEmpty())
    {
        html += QStringLiteral("&nbsp;&nbsp;<font color=\"%1\">%2</font>")
                    .arg(get_palette().text_muted.name(), shortcut.toHtmlEscaped());
    }
    m_title->setText(html);
    m_title->setVisible(!title.isEmpty());
    m_title->setWordWrap(false);
    if (m_title->sizeHint().width() > k_max_width)
    {
        m_title->setWordWrap(true);
        m_title->setFixedWidth(k_max_width);
    }
    else
    {
        m_title->setMinimumWidth(0);
        m_title->setMaximumWidth(QWIDGETSIZE_MAX);
    }

    // The description is one point smaller than the title on Linux ("HelpTooltip.descriptionSizeDelta").
    QFont description_font = font();
    description_font.setPointSizeF(description_font.pointSizeF() - 1.0);
    m_description->setFont(description_font);
    m_description->setText(description);
    m_description->setVisible(!description.isEmpty());
    const int description_width = m_description->fontMetrics().horizontalAdvance(description);
    m_description->setFixedWidth(qMin(description_width + 1, k_max_width));

    m_multiline = !description.isEmpty() && !title.isEmpty();
    m_multiline = m_multiline || m_title->wordWrap() || description_width > k_max_width;
    // Text insets: "HelpTooltip.defaultTextBorderInsets" (multi-line) or "smallTextBorderInsets" (single line).
    layout()->setContentsMargins(m_multiline ? QMargins(16, 12, 16, 16) : QMargins(12, 8, 12, 9));
    layout()->activate();
    adjustSize();

    // Placement like the reference "CURSOR" alignment: below the cursor, moved to fit the screen, and above the
    // cursor if the popup would cover it.
    const QPoint cursor = QCursor::pos();
    QRect bounds(QPoint(cursor.x(), cursor.y() + k_cursor_offset), size());
    if (const QScreen* screen = QApplication::screenAt(cursor))
    {
        const QRect available = screen->availableGeometry();
        bounds.moveRight(qMin(bounds.right(), available.right()));
        bounds.moveLeft(qMax(bounds.left(), available.left()));
        if (bounds.bottom() > available.bottom())
        {
            bounds.moveBottom(available.bottom());
        }
        if (bounds.contains(cursor))
        {
            bounds.moveBottom(cursor.y() - 5);
        }
    }
    move(bounds.topLeft());
    show();
    raise();
    m_hide_timer.start(m_multiline ? k_full_dismiss_delay : k_dismiss_delay);
}

void c_help_tooltip::paintEvent(QPaintEvent* /*event*/)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // ToolTip.background and ToolTip.borderColor are both #33353B in Islands Dark; the 1 px border is painted
    // ("ToolTip.paintBorder" on Linux) but invisible against the fill.
    const qreal radius = m_multiline ? k_multiline_radius : k_radius;
    painter.setPen(QPen(pal.tooltip_bg, 1.0));
    painter.setBrush(pal.tooltip_bg);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

} // namespace ts_ide
