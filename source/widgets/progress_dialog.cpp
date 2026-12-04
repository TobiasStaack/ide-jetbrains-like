/**
 * @file widgets/progress_dialog.cpp
 * @brief Implementation of the modal progress dialog.
 */
#include "widgets/progress_dialog.h"
#include "core/theme.h"
#include "widgets/progress_bar.h"

#include <QApplication>
#include <QDir>
#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Height of the title strip (Popup.headerHeight(false)).
constexpr int k_title_height = 24;
/// Width of the progress column (ProgressDialogUI: scale(450)).
constexpr int k_column_width = 450;
/// Horizontal gap of the reference GridLayoutManager (hgap -1).
constexpr int k_hgap = 10;
/// Vertical gap of the reference GridLayoutManager (vgap -1).
constexpr int k_vgap = 5;

/**
 * @brief Shortens a text from the left at path separators until it fits (the reference's fitTextToLabel).
 * @param text  Full text.
 * @param label Label that shows it.
 * @return Text to show (" " for an empty text so the line keeps its height).
 */
QString fit_text(const QString& text, const QLabel* label)
{
    if (text.isEmpty())
    {
        return QStringLiteral(" ");
    }
    QString fitted = text.right(500);
    const QFontMetrics metrics(label->font());
    const QChar separator = QDir::separator();
    while (metrics.horizontalAdvance(fitted) > label->width())
    {
        const int index = fitted.indexOf(separator, 4);
        if (index < 0)
        {
            return fitted;
        }
        fitted = QStringLiteral("...") + fitted.mid(index);
    }
    return fitted;
}

} // namespace

c_progress_dialog::c_progress_dialog(const QString& title, QWidget* parent) : QDialog(parent, Qt::FramelessWindowHint)
{
    setWindowModality(Qt::ApplicationModal);
    setWindowTitle(title);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(1, 1, 1, 1);
    root->setSpacing(0);

    m_title = new QLabel(title, this);
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setFixedHeight(k_title_height);
    root->addWidget(m_title);

    auto* body = new QGridLayout();
    body->setContentsMargins(10, 6, 10, 10);
    body->setHorizontalSpacing(k_hgap);
    body->setVerticalSpacing(0);
    root->addLayout(body);

    auto* column = new QVBoxLayout();
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(k_vgap);
    m_text = new QLabel(QStringLiteral(" "), this);
    m_text->setFixedWidth(k_column_width - k_hgap - 4);
    m_bar = new c_progress_bar(this);
    m_bar->setFixedWidth(k_column_width);
    m_details = new QLabel(QStringLiteral(" "), this);
    m_details->setFixedWidth(k_column_width - k_hgap - 4);
    column->addWidget(m_text);
    column->addWidget(m_bar);
    column->addWidget(m_details);
    column->addStretch(1);
    body->addLayout(column, 0, 0, Qt::AlignTop);

    auto* buttons = new QVBoxLayout();
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(k_vgap);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_cancel->setAutoDefault(false);
    m_cancel->setFocusPolicy(Qt::NoFocus);
    m_minimize = new QPushButton(tr("&Minimize"), this);
    m_minimize->setAutoDefault(false);
    m_minimize->setVisible(false);
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_minimize);
    buttons->addStretch(1);
    body->addLayout(buttons, 0, 1, Qt::AlignTop);

    connect(m_cancel, &QPushButton::clicked, this, &c_progress_dialog::reject);

    m_show_timer = new QTimer(this);
    m_show_timer->setSingleShot(true);
    connect(m_show_timer, &QTimer::timeout, this,
            [this]()
            {
                if (m_finished)
                {
                    return;
                }
                adjustSize();
                if (QWidget* owner = parentWidget() ? parentWidget()->window() : nullptr)
                {
                    move(owner->geometry().center() - rect().center());
                }
                show();
                fit_texts();
            });

    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         m_title->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
                         m_text->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
                         m_details->setStyleSheet(QStringLiteral("color: %1;").arg(pal.info_text.name()));
                         update();
                     });
}

void c_progress_dialog::start()
{
    m_finished = false;
    m_show_timer->start(c_show_delay_ms);
}

void c_progress_dialog::finish()
{
    m_finished = true;
    m_show_timer->stop();
    hide();
}

void c_progress_dialog::set_text(const QString& text)
{
    m_full_text = text;
    m_text->setText(fit_text(text, m_text));
}

void c_progress_dialog::set_details(const QString& details)
{
    m_full_details = details;
    m_details->setText(fit_text(details, m_details));
}

void c_progress_dialog::set_fraction(double fraction)
{
    m_bar->set_fraction(fraction);
}

void c_progress_dialog::set_indeterminate(bool indeterminate)
{
    m_bar->set_indeterminate(indeterminate);
}

void c_progress_dialog::paintEvent(QPaintEvent*)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.fillRect(rect(), pal.popup_border);
    const QRect inner = rect().adjusted(1, 1, -1, -1);
    painter.fillRect(inner, pal.popup_bg);
    painter.fillRect(QRect(inner.left(), inner.top(), inner.width(), k_title_height), pal.popup_header_bg);
}

void c_progress_dialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    fit_texts();
}

void c_progress_dialog::reject()
{
    if (m_canceled)
    {
        return;
    }
    m_canceled = true;
    m_cancel->setEnabled(false);
    emit cancel_requested();
}

void c_progress_dialog::mousePressEvent(QMouseEvent* event)
{
    m_drag_offset = (event->button() == Qt::LeftButton && m_title->geometry().contains(event->pos()))
                        ? event->globalPosition().toPoint() - frameGeometry().topLeft()
                        : QPoint();
    QDialog::mousePressEvent(event);
}

void c_progress_dialog::mouseMoveEvent(QMouseEvent* event)
{
    if ((event->buttons() & Qt::LeftButton) && !m_drag_offset.isNull())
    {
        move(event->globalPosition().toPoint() - m_drag_offset);
    }
    QDialog::mouseMoveEvent(event);
}

void c_progress_dialog::fit_texts()
{
    m_text->setText(fit_text(m_full_text, m_text));
    m_details->setText(fit_text(m_full_details, m_details));
}

} // namespace ts_ide
