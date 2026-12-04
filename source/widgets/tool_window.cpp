/**
 * @file widgets/tool_window.cpp
 * @brief Implementation of c_tool_window.
 */
#include "widgets/tool_window.h"
#include "widgets/flat_button.h"

#include <QButtonGroup>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace ts_ide
{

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
    QFont bold = m_title->font();
    bold.setWeight(QFont::DemiBold);
    m_title->setFont(bold);
    m_header->addWidget(m_title);
    m_header->addStretch(1);

    m_kebab = new c_flat_button(e_icon::dots_v, {}, e_button_style::ghost, header_widget);
    m_kebab->setFixedSize(26, 26);
    m_kebab->setToolTip(tr("Options"));
    auto* hide = new c_flat_button(e_icon::minus, {}, e_button_style::ghost, header_widget);
    hide->setFixedSize(26, 26);
    hide->setToolTip(tr("Hide"));
    add_hover_action(m_kebab);
    add_hover_action(hide);
    m_header->addWidget(m_kebab);
    m_header->addWidget(hide);
    m_right_insert = m_header->count() - 2;
    connect(hide, &QAbstractButton::clicked, this, &c_tool_window::hide_requested);

    m_tabs = new QButtonGroup(this);
    m_tabs->setExclusive(true);
    connect(m_tabs, &QButtonGroup::idClicked, this, &c_tool_window::tab_changed);

    m_root->addWidget(header_widget);
}

int c_tool_window::add_tab(const QString& text)
{
    auto* tab = new c_flat_button(e_icon::none, text, e_button_style::pill, this);
    tab->setFixedHeight(26);
    tab->set_padding(8);
    const int index = static_cast<int>(m_tabs->buttons().size());
    m_tabs->addButton(tab, index);
    if (index == 0)
    {
        tab->setChecked(true);
    }
    m_header->insertWidget(m_left_insert++, tab);
    ++m_right_insert;
    return index;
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
    ++m_right_insert;
}

c_flat_button* c_tool_window::add_left_action(e_icon icon, const QString& tooltip)
{
    auto* button = new c_flat_button(icon, {}, e_button_style::ghost, this);
    button->setFixedSize(26, 26);
    button->setToolTip(tooltip);
    m_header->insertWidget(m_left_insert++, button);
    ++m_right_insert;
    return button;
}

c_flat_button* c_tool_window::add_action(e_icon icon, const QString& tooltip)
{
    auto* button = new c_flat_button(icon, {}, e_button_style::ghost, this);
    button->setFixedSize(26, 26);
    button->setToolTip(tooltip);
    m_header->insertWidget(m_right_insert++, button);
    add_hover_action(button);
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
        button->show();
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
