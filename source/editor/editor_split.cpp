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
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// DragAndDrop.areaBackground of the Islands Dark theme (#FFFFFF10), the fill of every drop placeholder.
const QColor c_drop_area_bg(255, 255, 255, 0x10);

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
        painter.fillPath(island.intersected(area), c_drop_area_bg);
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
    const palette_t& pal = get_palette();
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
        name->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
        auto* shortcut = new QLabel(QString::fromLatin1(keys), page);
        shortcut->setStyleSheet(QStringLiteral("color: %1;").arg(pal.link.name()));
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
    style()->drawControl(QStyle::CE_TabBarTab, &option, &painter, this);
    if (QWidget* icon = tabButton(index, LeftSide))
    {
        icon->render(&painter, icon->pos() - tab.topLeft(), QRegion(), QWidget::DrawChildren);
    }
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
        QTabBar::paintEvent(event);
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
        painter.drawControl(QStyle::CE_TabBarTab, option);
    }
    if (m_drop_filled)
    {
        painter.fillRect(QRect(x, 0, m_drop_width, height()), c_drop_area_bg);
    }
}

// --- c_editor_split ---

c_editor_split::c_editor_split(c_editor_area* area, QWidget* parent) : QWidget(parent), m_area(area)
{
    const palette_t& pal = get_palette();
    setAcceptDrops(true);

    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);

    m_tab_row = new QWidget(this);
    m_tab_row->setFixedHeight(40);
    auto* row = new QHBoxLayout(m_tab_row);
    row->setContentsMargins(8, 4, 8, 0);
    m_tabs = new c_editor_tab_bar(this, m_tab_row);
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setMovable(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideNone);
    m_tabs->setDrawBase(false);
    m_tabs->setIconSize(QSize(16, 16));
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    // EditorTabs of the Islands theme: blue-40 fill / blue-60 border while the editor has focus,
    // gray-30 / gray-50 otherwise (inactiveUnderlinedTab*). The file icon is a left tab button so the
    // icon-text gap is IntelliJ's 4 px.
    m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar { background: transparent; }
        QTabBar::tab { background: transparent; color: %1; padding: 0px 4px 0px 0px; margin: 2px 2px 6px 0px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; }
        QTabBar::tab:selected { background: #26282C; border: 1px solid #40434A; }
        QTabBar[active="true"]::tab:selected { background: #233558; border: 1px solid #2E4D89; }
        QTabBar::tab:hover:!selected { background: %2; }
        QTabBar::close-button { image: url(:/icons/close_small.svg); subcontrol-position: right; }
        QTabBar::close-button:hover { background: rgba(255,255,255,23); border-radius: 3px; }
        QTabBar QToolButton { background: %3; border: none; }
    )")
                              .arg(pal.text.name(), QStringLiteral("rgba(255,255,255,23)"), pal.island_bg.name()));
    m_tabs->setProperty("active", false);
    row->addWidget(m_tabs, 1);
    m_kebab = new c_flat_button(e_icon::dots_v, {}, e_button_style::ghost, m_tab_row);
    m_kebab->setFixedSize(26, 26);
    row->addWidget(m_kebab, 0, Qt::AlignVCenter);
    m_layout->addWidget(m_tab_row);
    m_tab_row->hide();

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(create_empty_page(m_stack));
    m_layout->addWidget(m_stack, 1);

    m_overlay = new c_drop_overlay(this);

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
        // Measured in IntelliJ: icon 8 px inside the tab border, title 4 px after the icon.
        auto* icon = new QLabel(m_tabs);
        QPixmap pixmap(52, 32);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);
        {
            QPainter painter(&pixmap);
            c_icon_painter::file_icon(info.fileName()).paint(&painter, QRect(9, 0, 16, 16));
        }
        icon->setPixmap(pixmap);
        icon->setFixedSize(24, 16);
        icon->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        icon->setAttribute(Qt::WA_TransparentForMouseEvents);
        icon->setStyleSheet(QStringLiteral("background: transparent;"));
        m_tabs->setTabButton(index, QTabBar::LeftSide, icon);
    }
    m_tabs->setTabData(index, QVariant::fromValue(editor));
    m_tabs->setTabToolTip(index, editor->file_path());

    auto* close = new c_flat_button(e_icon::close_small, {}, e_button_style::ghost, m_tabs);
    close->setFixedSize(18, 18);
    close->set_icon_color(get_palette().text_muted);
    connect(close, &QAbstractButton::clicked, this, [this, editor]() { m_area->close_editor(editor); });
    m_tabs->setTabButton(index, QTabBar::RightSide, close);
    update_tab_title(editor);
    m_tab_row->show();
    set_current(index);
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
        m_tabs->set_drop_indicator(zone == e_drop_zone::tabs ? m_tabs->insertion_index(m_tabs->mapFrom(this, pos)) : -1);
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
    else if (chosen == all || chosen == others)
    {
        // Closing the last tab may remove this split, so the loop works on a copy of the editor list.
        QList<c_code_editor*> victims;
        for (int i = m_tabs->count() - 1; i >= 0; --i)
        {
            if (chosen == all || editor_at(i) != editor)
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
    QPalette p = palette();
    p.setColor(QPalette::Window, get_palette().island_bg);
    setPalette(p);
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
