/**
 * @file app/projects_panel.cpp
 * @brief Implementation of c_projects_panel.
 */
#include "app/projects_panel.h"
#include "core/icon_painter.h"
#include "widgets/flat_button.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Height of the panel header row.
constexpr int k_header_height = 40;
/// Height of the search row.
constexpr int k_search_height = 42;

/**
 * @brief Draws a recent project as badge + bold name + muted path (two lines).
 */
class c_recent_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints one entry.
     * @param painter Painter.
     * @param option  Style options.
     * @param index   Item.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect r = option.rect.adjusted(8, 2, -8, -2);
        if (option.state & QStyle::State_Selected)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.selection);
            painter->drawRoundedRect(r, 6, 6);
        }
        else if (option.state & QStyle::State_MouseOver)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.button_hover);
            painter->drawRoundedRect(r, 6, 6);
        }

        const QString path = index.data(Qt::UserRole).toString();
        const QString name = QFileInfo(path).fileName();
        const QRect badge(r.left() + 10, r.center().y() - 14, 28, 28);
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.project_badge);
        painter->drawRoundedRect(badge, 6, 6);
        QFont font = option.font;
        font.setBold(true);
        font.setPixelSize(12);
        painter->setFont(font);
        painter->setPen(Qt::white);
        painter->drawText(badge, Qt::AlignCenter, name.left(2).toUpper());

        font.setPixelSize(13);
        painter->setFont(font);
        painter->setPen(pal.text);
        painter->drawText(QRect(badge.right() + 12, r.top() + 6, r.width() - 60, 18), Qt::AlignLeft | Qt::AlignVCenter,
                          name);
        font.setBold(false);
        painter->setFont(font);
        painter->setPen(pal.text_muted);
        QString shown = path;
        if (shown.startsWith(QDir::homePath()))
        {
            shown = QLatin1Char('~') + shown.mid(QDir::homePath().size());
        }
        painter->drawText(QRect(badge.right() + 12, r.top() + 24, r.width() - 60, 18), Qt::AlignLeft | Qt::AlignVCenter,
                          shown);
        painter->restore();
    }

    /**
     * @brief Fixed two-line row height.
     * @param option Unused.
     * @param index  Unused.
     * @return Size hint.
     */
    QSize sizeHint(const QStyleOptionViewItem& /*option*/, const QModelIndex& /*index*/) const override
    {
        return { 200, 52 };
    }
};

} // namespace

c_projects_panel::c_projects_panel(QWidget* parent) : QWidget(parent)
{

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header: title with chevron, kebab menu, minimise.
    auto* header = new QHBoxLayout();
    header->setContentsMargins(4, 4, 8, 4);
    auto* title = new c_flat_button(e_icon::none, QStringLiteral("Projects and Files"), e_button_style::ghost, this);
    title->set_chevron(true);
    title->set_padding(8);
    QFont bold = title->font();
    bold.setWeight(QFont::DemiBold);
    title->setFont(bold);
    auto* kebab = new c_flat_button(e_icon::dots_v, {}, e_button_style::ghost, this);
    kebab->setFixedSize(26, 26);
    auto* hide = new c_flat_button(e_icon::minus, {}, e_button_style::ghost, this);
    hide->setFixedSize(26, 26);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(kebab);
    header->addWidget(hide);
    root->addLayout(header);

    // Action buttons.
    auto* actions = new QVBoxLayout();
    actions->setContentsMargins(20, 8, 20, 26);
    actions->setSpacing(8);
    auto* open = new c_flat_button(e_icon::folder, QStringLiteral("Open"), e_button_style::filled, this);
    auto* create = new c_flat_button(e_icon::plus, QStringLiteral("New"), e_button_style::filled, this);
    create->set_chevron(true, true);
    auto* clone = new c_flat_button(e_icon::branch, QStringLiteral("Clone Repository"), e_button_style::filled, this);
    for (c_flat_button* button : { open, create, clone })
    {
        button->set_padding(14);
        actions->addWidget(button);
    }
    root->addLayout(actions);
    connect(open, &QAbstractButton::clicked, this, &c_projects_panel::open_requested);
    connect(create, &QAbstractButton::clicked, this,
            [this, create]() { emit new_requested(create->mapToGlobal(QPoint(0, create->height() + 4))); });
    connect(clone, &QAbstractButton::clicked, this, &c_projects_panel::clone_requested);

    // Search row (icon is painted in paintEvent, the edit is offset).
    auto* search_row = new QHBoxLayout();
    search_row->setContentsMargins(44, 0, 20, 0);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(QStringLiteral("Search projects"));
    m_search->setFrame(false);
    m_search->setFixedHeight(k_search_height);
    on_theme_changed(
        m_search,
        [=]()
        {
            const palette_t& pal = get_palette();
            m_search->setStyleSheet(
                QStringLiteral("QLineEdit { background: transparent; border: none; color: %1; }").arg(pal.text.name()));
        });
    search_row->addWidget(m_search);
    root->addLayout(search_row);
    connect(m_search, &QLineEdit::textChanged, this, &c_projects_panel::filter);

    // Recent projects.
    m_recent = new QListWidget(this);
    m_recent->setItemDelegate(new c_recent_delegate(m_recent));
    m_recent->setFrameShape(QFrame::NoFrame);
    m_recent->setMouseTracking(true);
    m_recent->setContextMenuPolicy(Qt::CustomContextMenu);
    m_recent->setStyleSheet(
        QStringLiteral("QListWidget { background: transparent; } QListWidget::item { height: 52px; }"));
    root->addWidget(m_recent, 1);
    connect(m_recent, &QListWidget::itemActivated, this,
            [this](QListWidgetItem* item) { emit recent_activated(item->data(Qt::UserRole).toString()); });
    connect(m_recent, &QListWidget::itemClicked, this,
            [this](QListWidgetItem* item) { emit recent_activated(item->data(Qt::UserRole).toString()); });
    connect(m_recent, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                QListWidgetItem* item = m_recent->itemAt(pos);
                if (!item)
                {
                    return;
                }
                QMenu menu(this);
                QAction* remove = menu.addAction(tr("Remove from Recent Projects..."));
                if (menu.exec(m_recent->viewport()->mapToGlobal(pos)) == remove)
                {
                    emit recent_removed(item->data(Qt::UserRole).toString());
                }
            });

    // Pre-compute separator positions from the fixed row heights.
    m_separator_top = k_header_height + 8 + 3 * 34 + 2 * 8 + 26;
    m_separator_bottom = m_separator_top + k_search_height;
}

void c_projects_panel::set_recent_projects(const QStringList& projects)
{
    m_recent->clear();
    for (const QString& path : projects)
    {
        auto* item = new QListWidgetItem(m_recent);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    }
    filter();
}

void c_projects_panel::filter()
{
    const QString text = m_search->text();
    for (int i = 0; i < m_recent->count(); ++i)
    {
        m_recent->item(i)->setHidden(
            !m_recent->item(i)->data(Qt::UserRole).toString().contains(text, Qt::CaseInsensitive));
    }
    update();
}

void c_projects_panel::paintEvent(QPaintEvent* /*event*/)
{
    const palette_t& pal = get_palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(pal.island_bg);
    painter.drawRoundedRect(QRectF(rect()), 10, 10);

    painter.setPen(pal.separator);
    painter.drawLine(0, m_separator_top, width(), m_separator_top);
    painter.drawLine(0, m_separator_bottom, width(), m_separator_bottom);

    const QRect search_geo = m_search->geometry();
    c_icon_painter::draw(painter, QRectF(22, search_geo.center().y() - 7, 14, 14), e_icon::search, pal.icon);

    if (m_recent->count() == 0 || m_recent->findItems(QString(), Qt::MatchContains).isEmpty())
    {
        painter.setPen(pal.text_muted);
        painter.drawText(m_recent->geometry(), Qt::AlignCenter, tr("No recent projects"));
    }
}

} // namespace ts_ide
