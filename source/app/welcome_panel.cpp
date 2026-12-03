/**
 * @file app/welcome_panel.cpp
 * @brief Implementation of c_welcome_panel.
 */
#include "ts_ide/app/welcome_panel.h"
#include "ts_ide/widgets/flat_button.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QVBoxLayout>

namespace ts_ide
{

c_welcome_panel::c_welcome_panel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 18);
    root->addStretch(1);

    // Centre row of quick actions.
    auto* quick = new QHBoxLayout();
    quick->setSpacing(16);
    quick->addStretch(1);
    auto* markdown =
        new c_flat_button(e_icon::markdown, QStringLiteral("New Markdown File"), e_button_style::filled, this);
    auto* open_file = new c_flat_button(e_icon::folder, QStringLiteral("Open File"), e_button_style::filled, this);
    auto* terminal = new c_flat_button(e_icon::terminal, QStringLiteral("Open Terminal"), e_button_style::filled, this);
    for (c_flat_button* button : { markdown, open_file, terminal })
    {
        button->setFixedHeight(36);
        button->set_padding(14);
        quick->addWidget(button);
    }
    quick->addStretch(1);
    root->addLayout(quick);
    root->addStretch(1);
    connect(open_file, &QAbstractButton::clicked, this, &c_welcome_panel::open_file_requested);
    connect(markdown, &QAbstractButton::clicked, this, &c_welcome_panel::new_markdown_requested);
    connect(terminal, &QAbstractButton::clicked, this, &c_welcome_panel::open_terminal_requested);

    // Footer row.
    auto* footer = new QHBoxLayout();
    footer->setSpacing(20);
    footer->addStretch(1);
    auto* plugins = new c_flat_button(e_icon::plugin, QStringLiteral("Plugins"), e_button_style::ghost, this);
    auto* theme = new c_flat_button(e_icon::moon, QStringLiteral("Theme: Islands Dark"), e_button_style::ghost, this);
    theme->set_chevron(true);
    auto* keymap = new c_flat_button(e_icon::keyboard, QStringLiteral("Keymap: KDE"), e_button_style::ghost, this);
    keymap->set_chevron(true);
    for (c_flat_button* button : { plugins, theme, keymap })
    {
        button->set_padding(6);
        footer->addWidget(button);
    }
    footer->addStretch(1);
    root->addLayout(footer);
    connect(plugins, &QAbstractButton::clicked, this, &c_welcome_panel::plugins_requested);
    connect(theme, &QAbstractButton::clicked, this,
            [this, theme]() { emit theme_requested(theme->mapToGlobal(QPoint(0, -4))); });
    connect(keymap, &QAbstractButton::clicked, this,
            [this, keymap]() { emit keymap_requested(keymap->mapToGlobal(QPoint(0, -4))); });
}

void c_welcome_panel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(get_palette().island_bg);
    painter.drawRoundedRect(QRectF(rect()), 10, 10);
}

} // namespace ts_ide
