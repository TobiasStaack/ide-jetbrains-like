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
#include <QPainter>
#include <QPlainTextEdit>
#include <QStyleOptionComboBox>
#include <QStylePainter>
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
    line->setStyleSheet(QStringLiteral("background: %1;").arg(get_palette().menu_border.name()));
    row->addWidget(line, 1, Qt::AlignVCenter);
    return widget;
}

QLabel* comment_label(const QString& text, QWidget* parent, int indent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setOpenExternalLinks(true);
    QFont font = label->font();
    font.setPixelSize(qMax(10, font.pixelSize() > 0 ? font.pixelSize() - 1 : 12));
    label->setFont(font);
    label->setStyleSheet(QStringLiteral("color: %1; margin-left: %2px;")
                             .arg(get_palette().text_muted.name())
                             .arg(indent));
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

} // namespace ts_ide::settings_ui
