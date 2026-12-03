/**
 * @file widgets/status_bar.cpp
 * @brief Implementation of c_status_bar.
 */
#include "ts_ide/widgets/status_bar.h"
#include "ts_ide/core/icon_painter.h"
#include "ts_ide/widgets/flat_button.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QTimer>

namespace ts_ide
{

namespace
{

/**
 * @brief Label that emits clicked() on mouse release.
 */
class c_click_label : public QLabel
{
public:
    /**
     * @brief Creates the label.
     * @param text     Text.
     * @param on_click Callback.
     * @param parent   Owner.
     */
    c_click_label(const QString& text, std::function<void()> on_click, QWidget* parent)
        : QLabel(text, parent), m_on_click(std::move(on_click))
    {
        setCursor(Qt::PointingHandCursor);
    }

protected:
    /**
     * @brief Invokes the callback.
     * @param event Mouse event.
     */
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_on_click)
        {
            m_on_click();
        }
    }

private:
    std::function<void()> m_on_click; ///< Click callback.
};

} // namespace

c_status_bar::c_status_bar(QWidget* parent) : QWidget(parent)
{
    const palette_t& pal = get_palette();
    setFixedHeight(32);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 0, 14, 0);
    layout->setSpacing(18);

    m_crumbs = new QHBoxLayout();
    m_crumbs->setSpacing(4);
    layout->addLayout(m_crumbs);

    m_message = new QLabel(this);
    m_message->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    layout->addWidget(m_message);
    layout->addStretch(1);

    m_branch = new c_click_label(QString(), [this]() { emit branch_clicked(); }, this);
    m_caret = new c_click_label(QStringLiteral("1:1"), [this]() { emit caret_clicked(); }, this);
    m_line_sep = new QLabel(QStringLiteral("LF"), this);
    m_encoding = new QLabel(QStringLiteral("UTF-8"), this);
    m_indent = new QLabel(QStringLiteral("4 spaces"), this);
    m_language = new QLabel(this);
    for (QLabel* label : { m_branch, m_language, m_caret, m_line_sep, m_encoding, m_indent })
    {
        label->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
        layout->addWidget(label);
    }
    m_branch->hide();
    set_file_info_visible(false);

    m_message_timer = new QTimer(this);
    m_message_timer->setSingleShot(true);
    connect(m_message_timer, &QTimer::timeout, m_message, &QLabel::clear);
}

void c_status_bar::set_location(const QString& project_root, const QString& file_path)
{
    while (QLayoutItem* item = m_crumbs->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    if (project_root.isEmpty() && file_path.isEmpty())
    {
        return;
    }

    const palette_t& pal = get_palette();
    auto* icon = new QLabel(this);
    icon->setPixmap(c_icon_painter::make_icon(e_icon::project_root, pal.icon, 14).pixmap(14, 14));
    m_crumbs->addWidget(icon);

    QStringList segments;
    QString base = project_root;
    if (!project_root.isEmpty())
    {
        segments << QFileInfo(project_root).fileName();
        if (!file_path.isEmpty() && file_path.startsWith(project_root))
        {
            segments += file_path.mid(project_root.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        }
    }
    else
    {
        base = QFileInfo(file_path).absolutePath();
        segments << QFileInfo(file_path).fileName();
    }

    QString path = project_root.isEmpty() ? base : QFileInfo(project_root).absolutePath();
    for (int i = 0; i < segments.size(); ++i)
    {
        path += QLatin1Char('/') + segments.at(i);
        if (i > 0)
        {
            auto* chevron = new QLabel(this);
            chevron->setPixmap(c_icon_painter::make_icon(e_icon::chevron_right, pal.text_muted, 12).pixmap(12, 12));
            m_crumbs->addWidget(chevron);
        }
        if (i == segments.size() - 1 && !file_path.isEmpty())
        {
            auto* file_icon = new QLabel(this);
            file_icon->setPixmap(c_icon_painter::file_icon(segments.at(i), 14).pixmap(14, 14));
            m_crumbs->addWidget(file_icon);
        }
        const QString target = path;
        auto* label = new c_click_label(segments.at(i), [this, target]() { emit breadcrumb_clicked(target); }, this);
        label->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
        m_crumbs->addWidget(label);
    }
}

void c_status_bar::set_caret(int line, int column)
{
    m_caret->setText(QStringLiteral("%1:%2").arg(line).arg(column));
}

void c_status_bar::set_file_info_visible(bool visible, const QString& language)
{
    for (QLabel* label : { m_caret, m_line_sep, m_encoding, m_indent, m_language })
    {
        label->setVisible(visible);
    }
    m_language->setText(language);
}

void c_status_bar::show_message(const QString& text, int timeout)
{
    m_message->setText(text);
    if (timeout > 0)
    {
        m_message_timer->start(timeout);
    }
    else
    {
        m_message_timer->stop();
    }
}

void c_status_bar::set_branch(const QString& branch)
{
    m_branch->setText(branch.isEmpty() ? QString() : QStringLiteral("⎇ ") + branch);
    m_branch->setVisible(!branch.isEmpty());
}

} // namespace ts_ide
