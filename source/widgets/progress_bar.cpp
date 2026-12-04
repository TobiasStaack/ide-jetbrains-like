/**
 * @file widgets/progress_bar.cpp
 * @brief Implementation of the thin progress bar.
 */
#include "widgets/progress_bar.h"
#include "core/theme.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

namespace ts_ide
{

namespace
{

/// Stripe width of DarculaProgressBarUI (DEFAULT_WIDTH).
constexpr int k_stripe = 4;
/// Repaint interval of the indeterminate animation (REPAINT_INTERVAL_DEFAULT).
constexpr int k_repaint_ms = 50;
/// Frames of one cycle (CYCLE_TIME_DEFAULT 800 ms / 50 ms).
constexpr int k_frames = 16;
/// Gradient step of one frame in pixels (scale(6)).
constexpr int k_step = 6;

} // namespace

c_progress_bar::c_progress_bar(QWidget* parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_timer = new QTimer(this);
    m_timer->setInterval(k_repaint_ms);
    connect(m_timer, &QTimer::timeout, this,
            [this]()
            {
                m_frame = (m_frame + 1) % k_frames;
                update();
            });
    on_theme_changed(this, [this]() { update(); });
}

void c_progress_bar::set_fraction(double fraction)
{
    const double clamped = qBound(0.0, fraction, 1.0);
    if (!m_indeterminate && qFuzzyCompare(clamped + 1.0, m_fraction + 1.0))
    {
        return;
    }
    m_fraction = clamped;
    m_indeterminate = false;
    update_timer();
    update();
}

void c_progress_bar::set_indeterminate(bool indeterminate)
{
    if (m_indeterminate == indeterminate)
    {
        return;
    }
    m_indeterminate = indeterminate;
    update_timer();
    update();
}

QSize c_progress_bar::sizeHint() const
{
    return { 146, k_stripe };
}

void c_progress_bar::paintEvent(QPaintEvent*)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const qreal y = (height() - k_stripe) / 2;
    const QRectF full(0, y, width(), k_stripe);
    const qreal radius = k_stripe / 2.0;
    if (m_indeterminate)
    {
        const qreal x1 = m_frame * k_step * 2;
        const qreal x2 = k_frames * k_step + m_frame * k_step * 2;
        QLinearGradient gradient(QPointF(x1, 0), QPointF(x2, 0));
        gradient.setSpread(QGradient::ReflectSpread);
        gradient.setColorAt(0.0, pal.progress_start);
        gradient.setColorAt(1.0, pal.progress_end);
        painter.setBrush(gradient);
        painter.drawRoundedRect(full, radius, radius);
        return;
    }
    painter.setBrush(pal.progress_track);
    painter.drawRoundedRect(full, radius, radius);
    const qreal done = width() * m_fraction;
    if (done > 0)
    {
        painter.setBrush(pal.progress_fill);
        painter.drawRoundedRect(QRectF(0, y, done, k_stripe), radius, radius);
    }
}

void c_progress_bar::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    update_timer();
}

void c_progress_bar::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    update_timer();
}

void c_progress_bar::update_timer()
{
    if (m_indeterminate && isVisible())
    {
        m_timer->start();
    }
    else
    {
        m_timer->stop();
    }
}

} // namespace ts_ide
