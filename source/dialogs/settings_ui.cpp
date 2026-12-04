/**
 * @file dialogs/settings_ui.cpp
 * @brief Implementation of the settings page building blocks.
 */
#include "dialogs/settings_ui.h"
#include "core/theme.h"
#include "dialogs/settings_icons.h"

#include <QAbstractScrollArea>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace ts_ide::settings_ui
{

QFormLayout* form_layout()
{
    auto* form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::DontWrapRows);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8); // reference: 8 px between rows
    return form;
}

QWidget* titled_separator(const QString& title, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    widget->setProperty("ts_section", true); // search filtering hides empty sections
    auto* row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 20, 0, 8); // reference titled separator
    row->setSpacing(8);
    auto* label = new QLabel(title, widget);
    row->addWidget(label);
    auto* line = new QFrame(widget);
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    on_theme_changed(line, [=]()
                     { line->setStyleSheet(QStringLiteral("background: %1;").arg(get_palette().menu_border.name())); });
    row->addWidget(line, 1, Qt::AlignVCenter);
    return widget;
}

QLabel* action_link(const QString& text, QWidget* parent)
{
    /** @brief Re-renders the link for hover, enabled state and theme changes. */
    class c_link_filter : public QObject
    {
    public:
        /**
         * @brief Creates the filter.
         * @param label Link label.
         * @param text  Plain link text.
         */
        c_link_filter(QLabel* label, QString text) : QObject(label), m_label(label), m_text(std::move(text))
        {
            label->installEventFilter(this);
        }

        /** @brief Sets the label's rich text for the current state. */
        void render()
        {
            const palette_t& p = get_palette();
            const bool enabled = m_label->isEnabled();
            const bool underline = enabled && m_label->underMouse();
            const QColor colour = !enabled ? p.text_disabled : m_pressed ? p.link_pressed : p.link;
            m_label->setText(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:%2;\">%3</a>")
                                 .arg(colour.name(),
                                      underline ? QStringLiteral("underline") : QStringLiteral("none"),
                                      m_text.toHtmlEscaped()));
        }

    protected:
        /**
         * @brief Re-renders on hover and enabled changes.
         * @param watched Label.
         * @param event   Event.
         * @return False (events pass on).
         */
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            const QEvent::Type type = event->type();
            if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::Leave)
            {
                m_pressed = type == QEvent::MouseButtonPress;
            }
            if (type == QEvent::Enter || type == QEvent::Leave || type == QEvent::EnabledChange ||
                type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease)
            {
                render();
            }
            return QObject::eventFilter(watched, event);
        }

    private:
        QLabel* m_label;        ///< Link label.
        QString m_text;         ///< Plain link text.
        bool m_pressed = false; ///< Whether the mouse button is down on the link (Link.pressedForeground).
    };

    auto* label = new QLabel(parent);
    label->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    label->setCursor(Qt::PointingHandCursor);
    auto* filter = new c_link_filter(label, text);
    on_theme_changed(label, [filter]() { filter->render(); });
    return label;
}

QLabel* comment_label(const QString& text, QWidget* parent, int indent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setOpenExternalLinks(true);
    QFont font = label->font();
    font.setPixelSize(qMax(10, font.pixelSize() > 0 ? font.pixelSize() - 1 : 12));
    label->setFont(font);
    on_theme_changed(
        label,
        [=]()
        {
            label->setStyleSheet(
                QStringLiteral("color: %1; margin-left: %2px;").arg(get_palette().text_muted.name()).arg(indent));
            // Links in comments take Link.activeForeground from the palette (the anchors carry no colour).
            QPalette palette = label->palette();
            palette.setColor(QPalette::Link, get_palette().link);
            label->setPalette(palette);
        });
    label->setProperty("ts_comment", true);
    return label;
}

QWidget* checkbox_with_comment(const QString& text, const QString& comment, QCheckBox** out, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* column = new QVBoxLayout(widget);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4); // 4 px between control and its comment
    auto* box = new QCheckBox(text, widget);
    column->addWidget(box);
    column->addWidget(comment_label(comment, widget, k_checkbox_indent));
    if (out)
    {
        *out = box;
    }
    return widget;
}

/**
 * @brief Small flat button used at the right end of a field.
 */
static QToolButton* field_button(QWidget* parent, const QString& glyph, const QString& tip)
{
    auto* button = new QToolButton(parent);
    button->setText(glyph);
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setFixedSize(24, 24);
    button->setCursor(Qt::PointingHandCursor);
    settings_icons::apply_glyph_icon(button);
    return button;
}

QWidget* browse_field(QLineEdit** out, const QString& dialog_title, bool directory, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    auto* edit = new QLineEdit(widget);
    row->addWidget(edit, 1);
    QToolButton* browse = field_button(widget, QStringLiteral("📁"), QObject::tr("Browse..."));
    row->addWidget(browse);
    QObject::connect(browse, &QToolButton::clicked, widget,
                     [edit, dialog_title, directory]()
                     {
                         const QString chosen =
                             directory ? QFileDialog::getExistingDirectory(edit, dialog_title, edit->text())
                                       : QFileDialog::getOpenFileName(edit, dialog_title, edit->text());
                         if (!chosen.isEmpty())
                         {
                             edit->setText(chosen);
                         }
                     });
    if (out)
    {
        *out = edit;
    }
    return widget;
}

QWidget* expandable_field(QLineEdit** out, const QString& dialog_title, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    auto* edit = new QLineEdit(widget);
    row->addWidget(edit, 1);
    QToolButton* expand = field_button(widget, QStringLiteral("⤢"), QObject::tr("Expand (Shift+Enter)"));
    row->addWidget(expand);
    QObject::connect(expand, &QToolButton::clicked, widget,
                     [edit, dialog_title]()
                     {
                         QDialog popup(edit->window());
                         popup.setWindowTitle(dialog_title);
                         popup.resize(qMax(420, edit->width()), 220);
                         auto* layout = new QVBoxLayout(&popup);
                         auto* text = new QPlainTextEdit(&popup);
                         text->setPlainText(edit->text());
                         layout->addWidget(text, 1);
                         auto* buttons =
                             new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &popup);
                         layout->addWidget(buttons);
                         QObject::connect(buttons, &QDialogButtonBox::accepted, &popup, &QDialog::accept);
                         QObject::connect(buttons, &QDialogButtonBox::rejected, &popup, &QDialog::reject);
                         if (popup.exec() == QDialog::Accepted)
                         {
                             edit->setText(text->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts)
                                               .join(QLatin1Char(' ')));
                         }
                     });
    if (out)
    {
        *out = edit;
    }
    return widget;
}

static void normalize_layout(QLayout* layout, bool top)
{
    if (!layout)
    {
        return;
    }
    if (auto* form = qobject_cast<QFormLayout*>(layout))
    {
        form->setVerticalSpacing(qMax(8, form->verticalSpacing()));
        form->setHorizontalSpacing(qMax(12, form->horizontalSpacing()));
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    }
    else if (auto* box = qobject_cast<QBoxLayout*>(layout))
    {
        if (box->spacing() >= 0 && box->spacing() < 4 && box->direction() == QBoxLayout::TopToBottom)
        {
            box->setSpacing(4);
        }
    }
    if (top)
    {
        // The page already sits inside the dialog's 16 px content margin; keep only bottom/right air.
        const QMargins m = layout->contentsMargins();
        layout->setContentsMargins(qMin(m.left(), 0), qMin(m.top(), 4), qMax(m.right(), 8), qMax(m.bottom(), 16));
    }
    for (int i = 0; i < layout->count(); ++i)
    {
        normalize_layout(layout->itemAt(i)->layout(), false);
    }
}

void normalize_metrics(QWidget* page)
{
    if (!page)
    {
        return;
    }
    normalize_layout(page->layout(), true);
    for (QWidget* child : page->findChildren<QWidget*>())
    {
        // Nested containers (sections, rows) – margins stay as designed, only spacing is normalised.
        if (child->layout() && !qobject_cast<QAbstractScrollArea*>(child->parentWidget()))
        {
            normalize_layout(child->layout(), false);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// c_menu_combo
// ---------------------------------------------------------------------------------------------------------------

c_menu_combo::c_menu_combo(QWidget* parent) : QComboBox(parent)
{
    setSizeAdjustPolicy(QComboBox::AdjustToContents);
}

void c_menu_combo::set_flat(bool flat)
{
    m_flat = flat;
    setCursor(flat ? Qt::PointingHandCursor : Qt::ArrowCursor);
    setAttribute(Qt::WA_TranslucentBackground, flat);
    updateGeometry();
    update();
}

QSize c_menu_combo::sizeHint() const
{
    if (!m_flat)
    {
        QSize s = QComboBox::sizeHint();
        const QString suffix = m_suffixes.value(currentIndex());
        if (!suffix.isEmpty())
        {
            s.rwidth() += fontMetrics().horizontalAdvance(QStringLiteral("  ") + suffix);
        }
        return s;
    }
    QFont f = font();
    f.setPixelSize(qMax(10, (f.pixelSize() > 0 ? f.pixelSize() : 13) - 2));
    const QFontMetrics fm(f);
    int w = 0;
    for (int i = 0; i < count(); ++i)
    {
        w = qMax(w, fm.horizontalAdvance(itemText(i)));
    }
    return { w + 8, 22 };
}

void c_menu_combo::paintEvent(QPaintEvent* event)
{
    if (!m_flat && m_suffixes.isEmpty())
    {
        QComboBox::paintEvent(event);
        return;
    }
    if (!m_flat)
    {
        // Frame and arrow from the style, then "Default" + grey "IDE" ourselves.
        QStylePainter painter(this);
        QStyleOptionComboBox opt;
        initStyleOption(&opt);
        opt.currentText.clear();
        painter.drawComplexControl(QStyle::CC_ComboBox, opt);
        const QRect field = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
        QFont bold = font();
        bold.setWeight(QFont::DemiBold);
        painter.setFont(bold);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text));
        const QString text = currentText();
        painter.drawText(field, Qt::AlignVCenter | Qt::AlignLeft, text);
        const int x =
            QFontMetrics(bold).horizontalAdvance(text) + QFontMetrics(bold).horizontalAdvance(QLatin1Char(' '));
        painter.setFont(font());
        painter.setPen(get_palette().text_muted);
        painter.drawText(field.adjusted(x, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                         m_suffixes.value(currentIndex()));
        return;
    }
    QPainter painter(this);
    QFont f = font();
    f.setPixelSize(qMax(10, (f.pixelSize() > 0 ? f.pixelSize() : 13) - 2));
    painter.setFont(f);
    painter.setPen(isEnabled() ? palette().color(QPalette::Text) : get_palette().text_disabled);
    painter.drawText(rect().adjusted(0, 0, -2, 0), Qt::AlignVCenter | Qt::AlignLeft,
                     QFontMetrics(f).elidedText(currentText(), Qt::ElideRight, width() - 2));
}

void c_menu_combo::showPopup()
{
    QMenu menu(this);
    for (int i = 0; i < count(); ++i)
    {
        if (m_sections.contains(i))
        {
            menu.addSection(m_sections.value(i));
        }
        QAction* a = menu.addAction(itemText(i));
        a->setCheckable(!m_sections.contains(0)); // Sectioned popups (schemes) mark the current item by selection.
        a->setChecked(i == currentIndex());
        a->setData(i);
    }
    if (!m_flat)
    {
        menu.setMinimumWidth(width());
    }
    QAction* current = menu.actions().value(0);
    for (QAction* a : menu.actions())
    {
        if (a->data().isValid() && a->data().toInt() == currentIndex())
        {
            current = a;
        }
    }
    menu.setActiveAction(current);
    // Below the field (as in the reference); placing the current item under the cursor would let the release of the
    // opening click trigger it right away.
    const QPoint at = mapToGlobal(QPoint(m_flat ? -8 : 0, height() + 2));
    if (QAction* chosen = menu.exec(at); chosen && chosen->data().isValid())
    {
        setCurrentIndex(chosen->data().toInt());
    }
    // QComboBox::hidePopup() resets the pressed state of the style.
    QComboBox::hidePopup();
}

namespace
{

constexpr int k_tab_pad_x = 10;    ///< Horizontal text padding of a tab (QTabBar::tab padding).
constexpr int k_tab_pad_y = 11;    ///< Vertical text padding of a tab (TabbedPane.tabHeight 40).
constexpr int k_tab_gap = 0;       ///< Gap between neighbouring tabs.
constexpr int k_tab_row_gap = 2;   ///< Gap between wrapped tab rows.
constexpr int k_tab_bottom = 0;    ///< Gap between the last row and the separator.
constexpr int k_tab_radius = 2;    ///< Corner radius of the selection underline (tabSelectionArc 4).
constexpr int k_tab_underline = 3; ///< Height of the selection underline (TabbedPane.tabSelectionHeight).

} // namespace

c_wrapping_tab_widget::c_wrapping_tab_widget(QWidget* parent) : QTabWidget(parent)
{
    tabBar()->hide();
    setMouseTracking(true);
    connect(this, &QTabWidget::currentChanged, this, [this]() { update(); });
}

QSize c_wrapping_tab_widget::minimumSizeHint() const
{
    QSize size = QTabWidget::minimumSizeHint();
    int widest = 0;
    for (int i = 0; i < count(); ++i)
    {
        widest = qMax(widest, fontMetrics().horizontalAdvance(tabText(i)) + 2 * k_tab_pad_x);
    }
    int header = 0;
    tab_rects(widest, &header);
    return QSize(qMax(size.width(), widest), size.height() + header);
}

QVector<QRect> c_wrapping_tab_widget::tab_rects(int width, int* height) const
{
    QVector<QRect> rects;
    const QFontMetrics fm = fontMetrics();
    const int tab_height = fm.height() + 2 * k_tab_pad_y + 2;
    int x = 0;
    int y = 0;
    for (int i = 0; i < count(); ++i)
    {
        const int w = fm.horizontalAdvance(tabText(i)) + 2 * k_tab_pad_x + 2;
        if (x > 0 && x + w > width)
        {
            x = 0;
            y += tab_height + k_tab_row_gap;
        }
        rects << QRect(x, y, w, tab_height);
        x += w + k_tab_gap;
    }
    if (height)
    {
        *height = count() > 0 ? y + tab_height + k_tab_bottom : 0;
    }
    return rects;
}

void c_wrapping_tab_widget::relayout()
{
    m_rects = tab_rects(width(), &m_header);
    if (auto* stack = findChild<QStackedWidget*>(QString(), Qt::FindDirectChildrenOnly))
    {
        const int top = m_header + 1;
        stack->setGeometry(0, top, width(), qMax(0, height() - top));
    }
    update();
}

int c_wrapping_tab_widget::tab_at(const QPoint& pos) const
{
    for (int i = 0; i < m_rects.size(); ++i)
    {
        if (m_rects[i].contains(pos))
        {
            return i;
        }
    }
    return -1;
}

void c_wrapping_tab_widget::paintEvent(QPaintEvent* /*event*/)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < m_rects.size(); ++i)
    {
        const QRectF r = QRectF(m_rects[i]).adjusted(0.5, 0.5, -0.5, -0.5);
        // The reference's tabbed pane fills the hovered tab and marks the selected one with an underline only.
        painter.setPen(Qt::NoPen);
        if (i == m_hover)
        {
            painter.fillRect(m_rects[i], pal.button_hover);
        }
        if (i == currentIndex())
        {
            painter.setBrush(pal.accent);
            painter.drawRoundedRect(QRectF(r.left(), r.bottom() + 0.5 - k_tab_underline, r.width(), k_tab_underline),
                                    k_tab_radius, k_tab_radius);
        }
        painter.setPen(isTabEnabled(i) ? pal.text : pal.text_disabled);
        painter.drawText(m_rects[i], Qt::AlignCenter, tabText(i));
    }
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(pal.menu_border);
    painter.drawLine(0, m_header, width() - 1, m_header);
}

void c_wrapping_tab_widget::resizeEvent(QResizeEvent* event)
{
    QTabWidget::resizeEvent(event);
    relayout();
}

void c_wrapping_tab_widget::showEvent(QShowEvent* event)
{
    QTabWidget::showEvent(event);
    relayout();
}

bool c_wrapping_tab_widget::event(QEvent* event)
{
    const bool result = QTabWidget::event(event);
    switch (event->type())
    {
    case QEvent::LayoutRequest:
    case QEvent::FontChange:
    case QEvent::StyleChange:
    case QEvent::Polish:
        relayout();
        break;
    default:
        break;
    }
    return result;
}

void c_wrapping_tab_widget::mousePressEvent(QMouseEvent* event)
{
    const int index = tab_at(event->position().toPoint());
    if (event->button() == Qt::LeftButton && index >= 0 && isTabEnabled(index))
    {
        setCurrentIndex(index);
        return;
    }
    QTabWidget::mousePressEvent(event);
}

void c_wrapping_tab_widget::mouseMoveEvent(QMouseEvent* event)
{
    const int index = tab_at(event->position().toPoint());
    if (index != m_hover)
    {
        m_hover = index;
        update();
    }
    QTabWidget::mouseMoveEvent(event);
}

void c_wrapping_tab_widget::leaveEvent(QEvent* event)
{
    m_hover = -1;
    update();
    QTabWidget::leaveEvent(event);
}

void c_wrapping_tab_widget::tabInserted(int index)
{
    QTabWidget::tabInserted(index);
    relayout();
}

void c_wrapping_tab_widget::tabRemoved(int index)
{
    QTabWidget::tabRemoved(index);
    relayout();
}

} // namespace ts_ide::settings_ui
