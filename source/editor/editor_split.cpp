/**
 * @file editor/editor_split.cpp
 * @brief Implementation of c_editor_tab_bar, c_editor_split and c_editor_window.
 */
#include "editor/editor_split.h"

#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "editor/editor_options.h"
#include "widgets/flat_button.h"

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QTimer>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Island.arc of the Islands Dark theme (20 px diameter), the corner rounding of the drop area at the island corners.
constexpr qreal c_drop_area_radius = 10.0;

/// Ratio of the edge bands that split the editor (registry key ide.tabbedPane.dragToSplitRatio of the reference).
constexpr double c_drag_to_split_ratio = 0.2;

/**
 * @brief Translucent highlight of the zone a drag would drop into, painted above the split.
 *
 * Like the reference's drop area painter, it fills the target with DragAndDrop.areaBackground and no border, and
 * rounds its corners only where it reaches a rounded corner of the editor island.
 */
class c_drop_overlay : public QWidget
{
public:
    /**
     * @brief Creates the hidden overlay.
     * @param parent Split to cover.
     */
    explicit c_drop_overlay(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        hide();
    }

    /**
     * @brief Sets the highlighted rectangle.
     * @param area        Rectangle in overlay coordinates, empty hides the overlay.
     * @param corner_area Rounded island rectangle in overlay coordinates that clips the area.
     * @param radius      Corner radius of the island, 0 for square corners.
     */
    void set_area(const QRect& area, const QRect& corner_area, qreal radius)
    {
        if (area == m_area && corner_area == m_corner_area && isVisible() == !area.isEmpty())
        {
            return;
        }
        m_area = area;
        m_corner_area = corner_area;
        m_radius = radius;
        setVisible(!area.isEmpty());
        raise();
        update();
    }

protected:
    /**
     * @brief Paints the highlight.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath island;
        island.addRoundedRect(QRectF(m_corner_area), m_radius, m_radius);
        QPainterPath area;
        area.addRect(QRectF(m_area));
        painter.fillPath(island.intersected(area), get_palette().drop_area_bg);
    }

private:
    QRect m_area;        ///< Highlighted rectangle.
    QRect m_corner_area; ///< Island rectangle whose rounded corners clip the highlight.
    qreal m_radius = 0;  ///< Island corner radius.
};

/**
 * @brief Builds the empty-editor page with the shortcut hints.
 * @param parent Owner.
 * @return Page widget.
 */
QWidget* create_empty_page(QWidget* parent)
{
    auto* page = new QWidget(parent);
    auto* outer = new QVBoxLayout(page);
    outer->addStretch(1);
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(10);
    const std::pair<const char*, const char*> hints[] = { { "Search Everywhere", "Double Shift" },
                                                          { "Go to File", "Ctrl+Shift+N" },
                                                          { "Recent Files", "Ctrl+E" },
                                                          { "Run Current File", "Shift+F10" },
                                                          { "Drop files here to open them", "" } };
    int row = 0;
    for (const auto& [label, keys] : hints)
    {
        auto* name = new QLabel(QString::fromLatin1(label), page);
        auto* shortcut = new QLabel(QString::fromLatin1(keys), page);
        on_theme_changed(page,
                         [name, shortcut]()
                         {
                             const palette_t& pal = get_palette();
                             name->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                             shortcut->setStyleSheet(QStringLiteral("color: %1;").arg(pal.link.name()));
                         });
        if (*keys)
        {
            grid->addWidget(name, row, 0, Qt::AlignRight);
            grid->addWidget(shortcut, row, 1, Qt::AlignLeft);
        }
        else
        {
            grid->addWidget(name, row, 0, 1, 2, Qt::AlignCenter);
        }
        ++row;
    }
    auto* center = new QHBoxLayout();
    center->addStretch(1);
    center->addLayout(grid);
    center->addStretch(1);
    outer->addLayout(center);
    outer->addStretch(1);
    return page;
}

/**
 * @brief Tab action button like the reference InplaceButton: no background, the hovered icon while the mouse is over it
 * or presses it.
 */
class c_inplace_button : public QAbstractButton
{
public:
    /**
     * @brief Creates the button.
     * @param icon    Normal SVG icon name.
     * @param hovered SVG icon name while hovered or pressed.
     * @param parent  Parent widget.
     */
    c_inplace_button(const QString& icon, const QString& hovered, QWidget* parent)
        : QAbstractButton(parent), m_icon(icon), m_hovered(hovered)
    {
        setAttribute(Qt::WA_Hover, true);
        setFocusPolicy(Qt::NoFocus);
    }

    /** @return Preferred size: the 16 px icon. */
    QSize sizeHint() const override { return { 16, 16 }; }

protected:
    /**
     * @brief Paints the icon of the current state centred.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool hot = isEnabled() && (underMouse() || isDown());
        c_icon_painter::draw_svg(painter, QRectF((width() - 16) / 2, (height() - 16) / 2, 16, 16),
                                 hot ? m_hovered : m_icon);
    }

    /**
     * @brief Repaints on hover changes.
     * @param event Event.
     * @return Base class result.
     */
    bool event(QEvent* event) override
    {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
        {
            update();
        }
        return QAbstractButton::event(event);
    }

private:
    QString m_icon;    ///< Normal icon.
    QString m_hovered; ///< Hovered and pressed icon.
};

} // namespace

// --- c_editor_tab_bar ---

c_editor_tab_bar::c_editor_tab_bar(c_editor_split* split, QWidget* parent) : QTabBar(parent), m_split(split) {}

int c_editor_tab_bar::insertion_index(const QPoint& pos) const
{
    for (int i = 0; i < count(); ++i)
    {
        if (pos.x() < tabRect(i).center().x())
        {
            return i;
        }
    }
    return count();
}

void c_editor_tab_bar::set_drop_indicator(int index, int width, bool filled)
{
    if (index < 0)
    {
        width = 0;
    }
    if (index == m_drop_index && width == m_drop_width && filled == m_drop_filled)
    {
        return;
    }
    if (m_drop_index >= 0 && m_drop_width > 0)
    {
        shift_buttons(m_drop_index, -m_drop_width);
    }
    m_drop_index = index;
    m_drop_width = width;
    m_drop_filled = filled;
    if (m_drop_index >= 0 && m_drop_width > 0)
    {
        shift_buttons(m_drop_index, m_drop_width);
    }
    update();
}

void c_editor_tab_bar::shift_buttons(int index, int dx)
{
    for (int i = index; i < count(); ++i)
    {
        for (const ButtonPosition side : { LeftSide, RightSide })
        {
            if (QWidget* button = tabButton(i, side))
            {
                button->move(button->pos() + QPoint(dx, 0));
            }
        }
    }
}

namespace
{
constexpr int k_tab_margin_top = 2;    ///< Top margin of a tab in the tab style sheet.
constexpr int k_tab_margin_bottom = 6; ///< Bottom margin of a tab in the tab style sheet.
constexpr int k_tab_margin_right = 2;  ///< Right margin of a tab in the tab style sheet.
constexpr int k_tab_inset = 8;         ///< EditorTabs.tabInsets left and right of the reference.
constexpr int k_tab_icon_gap = 4;      ///< Gap between the file icon and the title.
constexpr int k_tab_close_left = 4;    ///< EditorTabs.tabContentActionsRightInsets left of the reference.
constexpr int k_tab_close_right = 2;   ///< EditorTabs.tabContentActionsRightInsets right of the reference.
constexpr int k_tab_close_size = 18;   ///< Size of the close button.
} // namespace

QFont c_editor_tab_bar::tab_font(int index) const
{
    // The reference paints the title of the preview tab in italics.
    QFont result = font();
    result.setItalic(c_editor_split::is_preview(tabData(index).value<c_code_editor*>()));
    return result;
}

QSize c_editor_tab_bar::tabSizeHint(int index) const
{
    int width = k_tab_inset + QFontMetrics(tab_font(index)).horizontalAdvance(tabText(index)) + k_tab_inset +
                k_tab_margin_right;
    if (!tabIcon(index).isNull())
    {
        width += 16 + k_tab_icon_gap;
    }
    if (tabButton(index, RightSide))
    {
        width += k_tab_close_left + k_tab_close_size + k_tab_close_right;
    }
    return QSize(width, QTabBar::tabSizeHint(index).height());
}

void c_editor_tab_bar::paint_tab_background(QPainter& painter, const QStyleOptionTab& option, const QRect& box) const
{
    const palette_t& pal = get_palette();
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver) && isEnabled();
    const bool active = property("active").toBool();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (pal.islands)
    {
        // The reference IslandsTabPainter: a rounded fill and 1 px border (Button.hoverArc) per state; a hovered
        // selected tab without focus takes the hover fill and keeps the inactive border.
        QColor fill;
        QColor border;
        if (selected && active)
        {
            fill = pal.etab_selected_bg;
            border = pal.etab_selected_border;
        }
        else if (selected)
        {
            fill = hovered ? pal.etab_hover : pal.etab_inactive_bg;
            border = pal.etab_inactive_border;
        }
        else if (hovered)
        {
            fill = pal.etab_hover;
        }
        const QRectF rect = QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setPen(border.isValid() ? QPen(border, 1.0) : Qt::NoPen);
        painter.setBrush(fill.isValid() ? QBrush(fill) : Qt::NoBrush);
        if (fill.isValid() || border.isValid())
        {
            painter.drawRoundedRect(rect, 6.0, 6.0);
        }
    }
    else
    {
        // The reference JBEditorTabPainter: the whole tab is filled (underlinedTabBackground when selected, the hover
        // colour otherwise) and the selected tab gets the underline at its bottom edge.
        const QRect rect = option.rect;
        if (selected)
        {
            painter.fillRect(rect, pal.etab_selected_bg);
        }
        else if (hovered)
        {
            painter.fillRect(rect, active ? pal.etab_hover : pal.etab_hover_inactive);
        }
        if (selected)
        {
            const int height = pal.etab_underline_height;
            const QRectF line(rect.left(), rect.bottom() + 1 - height, rect.width(), height);
            painter.setPen(Qt::NoPen);
            painter.setBrush(active ? pal.etab_underline : pal.etab_underline_inactive);
            painter.drawRoundedRect(line, pal.etab_underline_arc / 2, pal.etab_underline_arc / 2);
        }
    }
    painter.restore();
}

void c_editor_tab_bar::draw_tab(QPainter& painter, QStyleOptionTab option, int index) const
{
    const QIcon icon = option.icon;
    const QString text = option.text;
    QColor color = option.palette.color(foregroundRole());
    // The reference EditorTabLabel dims a tab that is neither selected nor hovered: the title is blended over the
    // background (EditorTabs.unselectedBlend) and the icon drawn with EditorTabs.unselectedAlpha.
    const palette_t& pal = get_palette();
    const bool dimmed =
        !option.state.testFlag(QStyle::State_Selected) && !option.state.testFlag(QStyle::State_MouseOver);
    if (dimmed)
    {
        const qreal blend = pal.etab_unselected_blend;
        const QColor& bg = pal.editor_bg;
        color = QColor::fromRgbF(bg.redF() * (1 - blend) + color.redF() * blend,
                                 bg.greenF() * (1 - blend) + color.greenF() * blend,
                                 bg.blueF() * (1 - blend) + color.blueF() * blend);
    }
    option.icon = QIcon();
    option.text.clear();
    style()->drawControl(QStyle::CE_TabBarTab, &option, &painter, this);
    // The content box is the tab rectangle without the style sheet margins.
    const QRect box = option.rect.adjusted(0, k_tab_margin_top, -k_tab_margin_right, -k_tab_margin_bottom);
    paint_tab_background(painter, option, box);
    int x = box.left() + k_tab_inset;
    if (!icon.isNull())
    {
        painter.save();
        painter.setOpacity(dimmed ? pal.etab_unselected_alpha : 1.0);
        icon.paint(&painter, QRect(x, box.top() + (box.height() - 16) / 2, 16, 16));
        painter.restore();
        x += 16 + k_tab_icon_gap;
    }
    painter.setPen(color);
    painter.setFont(tab_font(index));
    painter.drawText(QRect(x, box.top(), box.right() - x, box.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
}

QPixmap c_editor_tab_bar::label_image(int index) const
{
    // The reference paints a fresh tab label of the dragged file: icon and title, not selected, no close button,
    // on the opaque background of the drag window.
    const QRect tab = tabRect(index);
    const qreal dpr = devicePixelRatioF();
    QPixmap image(tab.size() * dpr);
    image.setDevicePixelRatio(dpr);
    image.fill(get_palette().window_bg);
    QPainter painter(&image);
    QStyleOptionTab option;
    initStyleOption(&option, index);
    option.rect = QRect(QPoint(0, 0), tab.size());
    option.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
    option.rightButtonSize = QSize();
    draw_tab(painter, option, index);
    return image;
}

void c_editor_tab_bar::mousePressEvent(QMouseEvent* event)
{
    QTabBar::mousePressEvent(event);
    m_press_index = event->button() == Qt::LeftButton ? tabAt(event->position().toPoint()) : -1;
    if (m_press_index >= 0)
    {
        m_press_pos = event->position().toPoint();
    }
}

void c_editor_tab_bar::mouseMoveEvent(QMouseEvent* event)
{
    const QPoint pos = event->position().toPoint();
    // Inside the strip QTabBar moves the tab live; leaving it vertically (or far sideways) drags the tab out,
    // like the reference's drag-out threshold around the tabs.
    if (m_press_index < 0 || !(event->buttons() & Qt::LeftButton) || rect().adjusted(-24, -10, 24, 10).contains(pos))
    {
        QTabBar::mouseMoveEvent(event);
        return;
    }
    // Let QTabBar finish its own move at the press position, which puts the tab back to where it started.
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(m_press_pos), QPointF(mapToGlobal(m_press_pos)),
                        Qt::LeftButton, Qt::NoButton, event->modifiers());
    QTabBar::mouseReleaseEvent(&release);

    const int index = m_press_index;
    m_press_index = -1;
    // This widget may be removed from its split while the drag runs, so nothing may touch it afterwards.
    m_split->area()->start_tab_drag(m_split, index);
}

void c_editor_tab_bar::mouseReleaseEvent(QMouseEvent* event)
{
    m_press_index = -1;
    QTabBar::mouseReleaseEvent(event);
}

void c_editor_tab_bar::paintEvent(QPaintEvent* event)
{
    if (m_drop_index < 0 || count() == 0)
    {
        // QTabBar lays the close button out from the style sheet box; place it at the reference's insets instead:
        // 2 px after it and the 8 px tab inset before the tab's right border.
        for (int i = 0; i < count(); ++i)
        {
            if (QWidget* close = tabButton(i, RightSide))
            {
                const QRect tab = tabRect(i);
                const int top = tab.top() + k_tab_margin_top;
                const int height = tab.height() - k_tab_margin_top - k_tab_margin_bottom;
                const QPoint pos(tab.right() - k_tab_margin_right - k_tab_inset - k_tab_close_right - close->width() +
                                     1,
                                 top + (height - close->height()) / 2);
                if (close->pos() != pos)
                {
                    close->move(pos);
                }
            }
        }
        // Same order as QTabBar: the other tabs first, the current tab on top.
        QPainter painter(this);
        for (int i = 0; i < count(); ++i)
        {
            if (i != currentIndex())
            {
                QStyleOptionTab option;
                initStyleOption(&option, i);
                if (option.rect.intersects(event->rect()))
                {
                    draw_tab(painter, option, i);
                }
            }
        }
        if (currentIndex() >= 0)
        {
            QStyleOptionTab option;
            initStyleOption(&option, currentIndex());
            draw_tab(painter, option, currentIndex());
        }
        return;
    }
    const int x = m_drop_index < count() ? tabRect(m_drop_index).left() : tabRect(count() - 1).right() + 1;
    if (m_drop_width <= 0)
    {
        // Line marker of a file drop, which has no tab to make room for.
        QTabBar::paintEvent(event);
        const QRect first = tabRect(0);
        QPainter painter(this);
        painter.fillRect(QRect(qMax(0, x - 2), first.top() + 2, 2, first.height() - 8), get_palette().accent);
        return;
    }
    // The reference lays the drop placeholder tab out like a real tab, so the tabs after it move aside, and
    // fills its bounds with DragAndDrop.areaBackground while the drop goes into the strip.
    QStylePainter painter(this);
    for (int i = 0; i < count(); ++i)
    {
        QStyleOptionTab option;
        initStyleOption(&option, i);
        if (i >= m_drop_index)
        {
            option.rect.translate(m_drop_width, 0);
        }
        draw_tab(painter, option, i);
    }
    if (m_drop_filled)
    {
        painter.fillRect(QRect(x, 0, m_drop_width, height()), get_palette().drop_area_bg);
    }
}

// --- c_editor_split ---

c_editor_split::c_editor_split(c_editor_area* area, QWidget* parent) : QWidget(parent), m_area(area)
{
    setAcceptDrops(true);

    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);

    m_tab_row = new QWidget(this);
    m_tab_row->setFixedHeight(40);
    auto* row = new QHBoxLayout(m_tab_row);
    row->setContentsMargins(8, 4, 8, 0);
    m_tabs = new c_editor_tab_bar(this, m_tab_row);
    // Double-clicking the preview tab keeps it open, like the reference.
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this](int index) { set_preview(editor_at(index), false); });
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setMovable(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideNone);
    m_tabs->setDrawBase(false);
    m_tabs->setIconSize(QSize(16, 16));
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tabs->setProperty("active", false);
    row->addWidget(m_tabs, 1);
    // The reference TabListAction (AllIcons.Toolbar.Expand) appears before the tab actions while tabs are hidden.
    m_overflow = new c_flat_button(e_icon::none, {}, e_button_style::ghost, m_tab_row);
    m_overflow->set_svg(QStringLiteral("chevron_down"));
    m_overflow->setFixedSize(26, 26);
    m_overflow->setToolTip(tr("Show Hidden Tabs"));
    m_overflow->hide();
    row->addWidget(m_overflow, 0, Qt::AlignVCenter);
    connect(m_overflow, &QAbstractButton::clicked, this, &c_editor_split::show_hidden_tabs);
    m_kebab = new c_flat_button(e_icon::dots_v, {}, e_button_style::ghost, m_tab_row);
    m_kebab->setFixedSize(26, 26);
    row->addWidget(m_kebab, 0, Qt::AlignVCenter);
    m_layout->addWidget(m_tab_row);
    m_tab_row->hide();

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(create_empty_page(m_stack));
    m_layout->addWidget(m_stack, 1);

    m_overlay = new c_drop_overlay(this);
    on_theme_changed(this, [this]() { apply_palette(); });

    connect(m_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                c_code_editor* editor = editor_at(index);
                // addTab() emits currentChanged before the tab data is set; insert_editor() re-emits later.
                if (index >= 0 && !editor)
                {
                    return;
                }
                if (editor)
                {
                    m_stack->setCurrentWidget(editor);
                }
                else
                {
                    m_stack->setCurrentIndex(0);
                }
                m_tab_row->setVisible(m_tabs->count() > 0);
                update_overflow();
                if (editor && m_area->m_current == this)
                {
                    editor->setFocus();
                    const QTextCursor cursor = editor->textCursor();
                    emit m_area->caret_moved(cursor.blockNumber() + 1, cursor.positionInBlock() + 1);
                }
                if (m_area->m_current == this)
                {
                    emit m_area->current_editor_changed(editor);
                }
            });
    connect(m_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                if (c_code_editor* editor = editor_at(index))
                {
                    m_area->close_editor(editor);
                }
            });
    connect(m_tabs, &QWidget::customContextMenuRequested, this, &c_editor_split::show_tab_menu);
    connect(m_kebab, &QAbstractButton::clicked, this,
            [this]() { show_tab_menu(m_tabs->mapFromGlobal(m_kebab->mapToGlobal(QPoint(0, m_kebab->height())))); });
}

void c_editor_split::apply_palette()
{
    const palette_t& pal = get_palette();
    // EditorTabs.background of the reference is the editor background of the scheme.
    m_tab_row->setAutoFillBackground(!pal.islands); // Islands draw the rounded island behind the row.
    QPalette row_palette = m_tab_row->palette();
    row_palette.setColor(QPalette::Window, pal.editor_bg);
    m_tab_row->setPalette(row_palette);
    // The tab states (selected, focused, hovered) are painted by c_editor_tab_bar::paint_tab_background().
    m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar { background: transparent; }
        QTabBar::tab { background: transparent; color: %1; padding: 0px 10px 0px 0px; margin: 2px 2px 6px 0px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; min-height: 26px; max-height: 26px; }
        QTabBar::close-button { image: url(:/icons/close_small%4.svg); subcontrol-position: right; }
        QTabBar::close-button:hover { background: %2; border-radius: 3px; }
        QTabBar QToolButton { background: %3; border: none; }
        QTabBar::tear { image: none; width: 0px; border: none; background: transparent; }
        QTabBar::scroller { width: 0px; }
    )")
                              .arg(pal.text.name(), css_colour(pal.button_hover), pal.editor_bg.name(),
                                   pal.dark ? QString() : QStringLiteral("_light")));
}

c_editor_area* c_editor_split::area() const
{
    return m_area;
}

c_editor_tab_bar* c_editor_split::tab_bar() const
{
    return m_tabs;
}

int c_editor_split::count() const
{
    return m_tabs->count();
}

c_code_editor* c_editor_split::editor_at(int index) const
{
    return index >= 0 && index < m_tabs->count() ? m_tabs->tabData(index).value<c_code_editor*>() : nullptr;
}

int c_editor_split::index_of(const c_code_editor* editor) const
{
    for (int i = 0; i < m_tabs->count(); ++i)
    {
        if (editor_at(i) == editor)
        {
            return i;
        }
    }
    return -1;
}

int c_editor_split::index_of_path(const QString& path) const
{
    for (int i = 0; i < m_tabs->count(); ++i)
    {
        if (editor_at(i)->file_path() == path)
        {
            return i;
        }
    }
    return -1;
}

c_code_editor* c_editor_split::current_editor() const
{
    return editor_at(m_tabs->currentIndex());
}

void c_editor_split::set_current(int index)
{
    if (index == m_tabs->currentIndex())
    {
        emit m_tabs->currentChanged(index);
    }
    else
    {
        m_tabs->setCurrentIndex(index);
    }
}

void c_editor_split::insert_editor(c_code_editor* editor, int index)
{
    m_stack->addWidget(editor);
    watch_editor(editor);
    const QFileInfo info(editor->file_path());
    index = m_tabs->insertTab(index < 0 ? m_tabs->count() : index, info.fileName());
    if (editor_options_t::current().tab_show_icon)
    {
        // The tab bar paints the icon itself at the reference's insets (draw_tab).
        // Pages of c_editor_area::open_page() name their icon in the "tab_svg" property.
        const QString svg = editor->property("tab_svg").toString();
        m_tabs->setTabIcon(index,
                           svg.isEmpty() ? c_icon_painter::file_icon(info.fileName()) : c_icon_painter::svg_icon(svg));
    }
    m_tabs->setTabData(index, QVariant::fromValue(editor));
    m_tabs->setTabToolTip(index, editor->file_path());

    update_tab_button(editor);
    update_tab_title(editor);
    m_tab_row->show();
    set_current(index);
    update_overflow();
}

void c_editor_split::take_editor(c_code_editor* editor)
{
    const int index = index_of(editor);
    if (index < 0)
    {
        return;
    }
    editor->removeEventFilter(this);
    editor->viewport()->removeEventFilter(this);
    // Remove the page first so the currentChanged emitted by removeTab() never shows the taken editor.
    m_stack->removeWidget(editor);
    m_tabs->removeTab(index);
    if (m_tabs->count() == 0)
    {
        m_stack->setCurrentIndex(0);
        m_tab_row->hide();
    }
    update_overflow();
}

void c_editor_split::update_tab_title(c_code_editor* editor)
{
    const int index = index_of(editor);
    if (index < 0)
    {
        return;
    }
    const editor_options_t& o = editor_options_t::current();
    const QFileInfo info(editor->file_path());
    const QString name =
        o.tab_show_extension || info.completeBaseName().isEmpty() ? info.fileName() : info.completeBaseName();
    // Settings › Editor › Editor Tabs › Mark modified.
    m_tabs->setTabText(index, o.tab_mark_modified && editor->document()->isModified() ? QLatin1Char('*') + name : name);
}

void c_editor_split::update_tab_button(c_code_editor* editor)
{
    const int index = index_of(editor);
    if (index < 0)
    {
        return;
    }
    const bool pinned = is_pinned(editor);
    // The reference tab actions are InplaceButtons: closeSmall turns into closeSmallHovered under the mouse, and a
    // pinned tab shows AllIcons.Actions.PinTab, which unpins it.
    QAbstractButton* button = nullptr;
    if (pinned)
    {
        button = new c_inplace_button(QStringLiteral("pin"), QStringLiteral("pin"), m_tabs);
        button->setToolTip(tr("Unpin Tab"));
        connect(button, &QAbstractButton::clicked, this, [this, editor]() { set_pinned(editor, false); });
    }
    else
    {
        button = new c_inplace_button(QStringLiteral("close_small"), QStringLiteral("close_small_hovered"), m_tabs);
        button->setToolTip(tr("Close"));
        connect(button, &QAbstractButton::clicked, this, [this, editor]() { m_area->close_editor(editor); });
    }
    button->setFixedSize(18, 18);
    if (QWidget* old = m_tabs->tabButton(index, QTabBar::RightSide))
    {
        old->deleteLater();
    }
    m_tabs->setTabButton(index, QTabBar::RightSide, button);
}

bool c_editor_split::is_pinned(const c_code_editor* editor)
{
    return editor && editor->property("tab_pinned").toBool();
}

bool c_editor_split::is_preview(const c_code_editor* editor)
{
    return editor && editor->property("tab_preview").toBool();
}

void c_editor_split::set_pinned(c_code_editor* editor, bool pinned)
{
    const int index = index_of(editor);
    if (index < 0 || is_pinned(editor) == pinned)
    {
        return;
    }
    // The reference makes a pinned preview tab permanent and moves pinned tabs behind the other pinned ones.
    set_preview(editor, false);
    int target = 0;
    while (target < m_tabs->count() && is_pinned(editor_at(target)))
    {
        ++target;
    }
    editor->setProperty("tab_pinned", pinned);
    m_tabs->moveTab(index, pinned ? target : qMax(0, target - 1));
    update_tab_button(editor);
    m_tabs->update();
}

void c_editor_split::set_preview(c_code_editor* editor, bool preview)
{
    if (index_of(editor) < 0 || is_preview(editor) == preview)
    {
        return;
    }
    editor->setProperty("tab_preview", preview);
    if (preview)
    {
        // Editing the file makes the preview tab permanent, like the reference.
        connect(editor->document(), &QTextDocument::modificationChanged, editor,
                [this, editor](bool modified)
                {
                    if (modified)
                    {
                        set_preview(editor, false);
                    }
                });
    }
    update_tab_title(editor);
    m_tabs->updateGeometry();
    m_tabs->update();
}

void c_editor_split::set_active(bool active)
{
    if (active != m_tabs->property("active").toBool())
    {
        m_tabs->setProperty("active", active);
        m_tabs->style()->unpolish(m_tabs);
        m_tabs->style()->polish(m_tabs);
        m_tabs->update();
    }
}

void c_editor_split::set_top_widget(QWidget* widget)
{
    if (widget && widget->parentWidget() != this)
    {
        const bool visible = !widget->isHidden();
        m_layout->insertWidget(1, widget);
        widget->setVisible(visible);
    }
}

e_drop_zone c_editor_split::zone_at(const QPoint& pos) const
{
    if (m_tab_row->isVisible() && m_tab_row->geometry().contains(pos))
    {
        return e_drop_zone::tabs;
    }
    // The reference splits the editor into four trapezoids along the edges, each reaching 20 % into the editor,
    // and a centre rectangle; the right, left, bottom and top shapes are tested in that order.
    const QRectF body(rect());
    const double w = body.width();
    const double h = body.height();
    const double r = c_drag_to_split_ratio;
    const QPointF p = QPointF(pos) - body.topLeft();
    const QPolygonF top({ { 0, 0 }, { w, 0 }, { w * (1 - r), h * r }, { w * r, h * r } });
    const QPolygonF left({ { 0, 0 }, { w * r, h * r }, { w * r, h * (1 - r) }, { 0, h } });
    const QPolygonF bottom({ { 0, h }, { w * r, h * (1 - r) }, { w * (1 - r), h * (1 - r) }, { w, h } });
    const QPolygonF right({ { w, 0 }, { w * (1 - r), h * r }, { w * (1 - r), h * (1 - r) }, { w, h } });
    if (right.containsPoint(p, Qt::OddEvenFill))
    {
        return e_drop_zone::right;
    }
    if (left.containsPoint(p, Qt::OddEvenFill))
    {
        return e_drop_zone::left;
    }
    if (bottom.containsPoint(p, Qt::OddEvenFill))
    {
        return e_drop_zone::bottom;
    }
    if (top.containsPoint(p, Qt::OddEvenFill))
    {
        return e_drop_zone::top;
    }
    return e_drop_zone::center;
}

void c_editor_split::show_drop_feedback(e_drop_zone zone, const QPoint& pos)
{
    const QRect r = rect();
    QRect area;
    switch (zone)
    {
    case e_drop_zone::center:
        area = r;
        break;
    case e_drop_zone::left:
        area = QRect(r.left(), r.top(), r.width() / 2, r.height());
        break;
    case e_drop_zone::right:
        area = QRect(r.left() + r.width() / 2, r.top(), r.width() - r.width() / 2, r.height());
        break;
    case e_drop_zone::top:
        area = QRect(r.left(), r.top(), r.width(), r.height() / 2);
        break;
    case e_drop_zone::bottom:
        area = QRect(r.left(), r.top() + r.height() / 2, r.width(), r.height() - r.height() / 2);
        break;
    default:
        break;
    }
    // The highlight is clipped by the rounded corners of the editor island, a floating editor window is square.
    QRect corner_area = r;
    qreal radius = 0;
    if (window() == m_area->window())
    {
        corner_area = QRect(mapFrom(m_area, QPoint(0, 0)), m_area->size());
        radius = c_drop_area_radius;
    }
    static_cast<c_drop_overlay*>(m_overlay)->set_area(area, corner_area, radius);

    const c_editor_area::tab_drag_t& drag = m_area->m_drag;
    if (zone == e_drop_zone::none)
    {
        m_tabs->set_drop_indicator(-1);
    }
    else if (!drag.active)
    {
        // Files dropped from elsewhere get a line marker in the strip.
        m_tabs->set_drop_indicator(zone == e_drop_zone::tabs ? m_tabs->insertion_index(m_tabs->mapFrom(this, pos))
                                                             : -1);
    }
    else
    {
        // A dragged tab gets an empty slot of its width: at the drop position while over the strip, and unfilled at
        // the end of the strip while over the editor of another split. No slot is opened next to the tab itself.
        const int source = drag.source == this ? index_of(drag.editor) : -1;
        const int index = zone == e_drop_zone::tabs ? m_tabs->insertion_index(m_tabs->mapFrom(this, pos))
                          : source < 0              ? count()
                                                    : -1;
        const bool same_place = source >= 0 && (index == source || index == source + 1);
        m_tabs->set_drop_indicator(same_place ? -1 : index, drag.tab_width, zone == e_drop_zone::tabs);
    }
}

void c_editor_split::watch_editor(c_code_editor* editor)
{
    editor->installEventFilter(this);
    editor->viewport()->installEventFilter(this);
}

void c_editor_split::dragEnterEvent(QDragEnterEvent* event)
{
    handle_drag(event, event->position().toPoint());
}

void c_editor_split::dragMoveEvent(QDragMoveEvent* event)
{
    handle_drag(event, event->position().toPoint());
}

void c_editor_split::dragLeaveEvent(QDragLeaveEvent* /*event*/)
{
    show_drop_feedback(e_drop_zone::none, {});
}

void c_editor_split::dropEvent(QDropEvent* event)
{
    handle_drag(event, event->position().toPoint());
}

bool c_editor_split::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type())
    {
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop:
    {
        auto* drop = static_cast<QDropEvent*>(event);
        const QPoint pos = static_cast<QWidget*>(watched)->mapTo(this, drop->position().toPoint());
        return handle_drag(drop, pos);
    }
    case QEvent::DragLeave:
        show_drop_feedback(e_drop_zone::none, {});
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void c_editor_split::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_overlay->setGeometry(rect());
    update_overflow();
}

void c_editor_split::update_overflow()
{
    QTimer::singleShot(0, this,
                       [this]()
                       {
                           bool hidden = false;
                           for (int i = 0; i < m_tabs->count() && !hidden; ++i)
                           {
                               hidden = !m_tabs->rect().contains(m_tabs->tabRect(i));
                           }
                           if (m_overflow->isVisible() != hidden)
                           {
                               m_overflow->setVisible(hidden);
                           }
                       });
}

void c_editor_split::show_hidden_tabs()
{
    QMenu menu(this);
    for (int i = 0; i < m_tabs->count(); ++i)
    {
        if (!m_tabs->rect().contains(m_tabs->tabRect(i)))
        {
            QAction* action = menu.addAction(m_tabs->tabIcon(i), m_tabs->tabText(i));
            connect(action, &QAction::triggered, this, [this, i]() { set_current(i); });
        }
    }
    menu.exec(m_overflow->mapToGlobal(QPoint(0, m_overflow->height())));
}

bool c_editor_split::handle_drag(QDropEvent* event, const QPoint& pos)
{
    const QMimeData* mime = event->mimeData();
    if (!m_area->accepts_drop(mime))
    {
        return false;
    }
    // Ctrl keeps the tab open in its split, like the reference's copy drop.
    const bool copy = event->modifiers().testFlag(Qt::ControlModifier);
    const e_drop_zone zone = m_area->drop_zone(this, pos, mime, copy);
    const bool is_drop = event->type() == QEvent::Drop;
    show_drop_feedback(is_drop ? e_drop_zone::none : zone, pos);
    if (zone == e_drop_zone::none)
    {
        // A drag enter must be accepted to receive the move events that may reach a valid zone.
        if (event->type() == QEvent::DragEnter)
        {
            event->acceptProposedAction();
        }
        else
        {
            event->ignore();
        }
        return true;
    }
    if (event->possibleActions().testFlag(copy ? Qt::CopyAction : Qt::MoveAction))
    {
        event->setDropAction(copy ? Qt::CopyAction : Qt::MoveAction);
        event->accept();
    }
    else
    {
        event->acceptProposedAction();
    }
    if (is_drop)
    {
        const int index = m_tabs->insertion_index(m_tabs->mapFrom(this, pos));
        m_area->drop(this, zone, index, mime, copy);
    }
    return true;
}

void c_editor_split::show_tab_menu(const QPoint& pos)
{
    const int index = m_tabs->tabAt(pos) >= 0 ? m_tabs->tabAt(pos) : m_tabs->currentIndex();
    c_code_editor* editor = editor_at(index);
    QMenu menu(this);
    QAction* close = menu.addAction(tr("Close\tCtrl+F4"));
    QAction* others = menu.addAction(tr("Close Other Tabs"));
    QAction* all = menu.addAction(tr("Close All Tabs"));
    bool any_pinned = false;
    for (int i = 0; i < m_tabs->count(); ++i)
    {
        any_pinned = any_pinned || is_pinned(editor_at(i));
    }
    // The reference offers "Close All but Pinned" only while a tab is pinned.
    QAction* all_but_pinned = any_pinned ? menu.addAction(tr("Close All but Pinned")) : nullptr;
    menu.addSeparator();
    QAction* pin = menu.addAction(is_pinned(editor) ? tr("Unpin Tab") : tr("Pin Tab"));
    pin->setEnabled(editor);
    menu.addSeparator();
    QAction* copy_path = menu.addAction(tr("Copy Path"));
    menu.addSeparator();
    // The reference's tab menu split actions: "Split" keeps the tab, "Split and Move" moves it.
    QAction* split_right = menu.addAction(tr("Split Right"));
    QAction* split_down = menu.addAction(tr("Split Down"));
    QAction* move_right = menu.addAction(tr("Split and Move Right"));
    QAction* move_down = menu.addAction(tr("Split and Move Down"));
    close->setEnabled(editor);
    others->setEnabled(m_tabs->count() > 1);
    all->setEnabled(m_tabs->count() > 0);
    copy_path->setEnabled(editor);
    split_right->setEnabled(editor);
    split_down->setEnabled(editor);
    move_right->setEnabled(editor && m_tabs->count() > 1);
    move_down->setEnabled(editor && m_tabs->count() > 1);

    QAction* chosen = menu.exec(m_tabs->mapToGlobal(pos));
    if (!chosen)
    {
        return;
    }
    if (chosen == close)
    {
        m_area->close_editor(editor);
    }
    else if (chosen == pin)
    {
        set_pinned(editor, !is_pinned(editor));
    }
    else if (chosen == all || chosen == others || (all_but_pinned && chosen == all_but_pinned))
    {
        // Closing the last tab may remove this split, so the loop works on a copy of the editor list. Close Other
        // Tabs and Close All but Pinned keep the pinned tabs, like the reference.
        QList<c_code_editor*> victims;
        for (int i = m_tabs->count() - 1; i >= 0; --i)
        {
            const bool keep_pinned = chosen != all && is_pinned(editor_at(i));
            if ((chosen != others || editor_at(i) != editor) && !keep_pinned)
            {
                victims << editor_at(i);
            }
        }
        for (c_code_editor* victim : victims)
        {
            if (!m_area->close_editor(victim))
            {
                break;
            }
        }
    }
    else if (chosen == copy_path)
    {
        QGuiApplication::clipboard()->setText(editor->file_path());
    }
    else if (chosen == split_right || chosen == move_right)
    {
        m_area->split_editor(editor, e_drop_zone::right, chosen == split_right);
    }
    else if (chosen == split_down || chosen == move_down)
    {
        m_area->split_editor(editor, e_drop_zone::bottom, chosen == split_down);
    }
}

// --- c_editor_window ---

c_editor_window::c_editor_window(c_editor_area* area) : QWidget(area, Qt::Window), m_area(area)
{
    on_theme_changed(this,
                     [this]()
                     {
                         QPalette p = palette();
                         p.setColor(QPalette::Window, get_palette().editor_bg);
                         setPalette(p);
                     });
    setAutoFillBackground(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 8);
    layout->setSpacing(0);
}

void c_editor_window::set_root(QWidget* root)
{
    layout()->addWidget(root);
}

void c_editor_window::closeEvent(QCloseEvent* event)
{
    if (m_area->close_window(this))
    {
        event->accept();
    }
    else
    {
        event->ignore();
    }
}

} // namespace ts_ide
