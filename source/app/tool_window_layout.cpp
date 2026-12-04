/**
 * @file app/tool_window_layout.cpp
 * @brief Implementation of c_tool_window_layout.
 */
#include "app/tool_window_layout.h"
#include "core/theme.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Number of slots.
constexpr int k_slots = static_cast<int>(e_tool_slot::count);
/// Edge length of a stripe button (and of the insertion gap) in pixels.
constexpr int k_button_size = 30;
/// Distance from a stripe in which a drag still targets it, in pixels.
constexpr int k_stripe_reach = 40;
/// Longest side of the tool window thumbnail shown while dragging outside every drop target (THUMB_SIZE).
constexpr int k_thumbnail_size = 220;
/// Opacity of the drag image window (THUMB_OPACITY).
constexpr qreal k_drag_image_opacity = 0.85;
/// Corner radius of the drop gap and of the dragged button: half of the stripe button arc of 12 px.
constexpr qreal k_button_radius = 6.0;
/// Corner radius of the drop area highlight: half of Island.arc (20 px).
constexpr qreal k_area_radius = 10.0;
/// Edge length of the dashed split hint square in pixels.
constexpr int k_split_hint_size = 30;
/// Distance between the drag image and the drop tooltip in pixels.
constexpr int k_tip_distance = 10;
/// Default width or height of a tool window area that is not shown yet, in pixels.
constexpr int k_default_area_size = 350;
/// Minimum height of a bottom area that is not shown yet, in pixels.
constexpr int k_min_bottom_height = 200;

/// Fill of the drop gap in a stripe (ToolWindow.Button.DragAndDrop.buttonDropBackground).
const QColor k_button_drop_bg(0x36, 0x71, 0xe5, 0x80);
/// Fill behind the icon of the dragged button (ToolWindow.Button.DragAndDrop.buttonFloatingBackground, gray-50).
const QColor k_button_floating_bg(0x40, 0x43, 0x4a);
/// Fill of the drop area highlight (ToolWindow.DragAndDrop.areaBackground).
const QColor k_area_bg(0x36, 0x6a, 0xcf, 0x4d);
/// Stripe separator outside a drag (ToolWindow.Stripe.separatorColor, #FFFFFF21).
const char* const k_separator_style = "background: rgba(255, 255, 255, 33);";

/**
 * @brief Drop gap in a stripe: a rounded fill of the button size, optionally with the dashed split border.
 */
class c_drop_gap : public QWidget
{
public:
    /**
     * @brief Creates the gap.
     * @param parent Parent widget.
     */
    explicit c_drop_gap(QWidget* parent) : QWidget(parent) { setAttribute(Qt::WA_TransparentForMouseEvents); }

    /**
     * @brief Shows or hides the dashed border of the split hint around the fill.
     * @param dashed True to draw the border.
     */
    void set_dashed(bool dashed)
    {
        m_dashed = dashed;
        update();
    }

protected:
    /**
     * @brief Paints the fill and the optional border.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(k_button_drop_bg);
        painter.drawRoundedRect(QRectF(rect()), k_button_radius, k_button_radius);
        if (m_dashed)
        {
            paint_dashed_square(painter, rect());
        }
    }

public:
    /**
     * @brief Paints the dashed square of the split hint centred in an area.
     * @param painter Painter.
     * @param area    Area to centre the square in.
     */
    static void paint_dashed_square(QPainter& painter, const QRect& area)
    {
        // The reference draws four 1 px lines with a 4 px dash pattern in buttonDropBorderColor.
        QPen pen(get_palette().accent, 1.0, Qt::CustomDashLine, Qt::SquareCap, Qt::MiterJoin);
        pen.setDashPattern({ 4.0, 4.0 });
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(pen);
        const int size = k_split_hint_size - 1;
        painter.drawRect(area.x() + (area.width() - size) / 2 - 1, area.y() + (area.height() - size) / 2 - 1, size,
                         size);
    }

private:
    bool m_dashed = false; ///< Draw the dashed split border.
};

/**
 * @brief Dashed square shown below the separator of an empty split group while dragging over a stripe.
 */
class c_split_hint : public QWidget
{
public:
    /**
     * @brief Creates the hint.
     * @param parent Parent widget.
     */
    explicit c_split_hint(QWidget* parent) : QWidget(parent) { setAttribute(Qt::WA_TransparentForMouseEvents); }

protected:
    /**
     * @brief Paints the dashed square.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        c_drop_gap::paint_dashed_square(painter, rect());
    }
};

/**
 * @brief Translucent rounded highlight of the area in which a dropped tool window will appear.
 */
class c_drop_area : public QWidget
{
public:
    /**
     * @brief Creates the highlight.
     * @param parent Parent widget.
     */
    explicit c_drop_area(QWidget* parent) : QWidget(parent) { setAttribute(Qt::WA_TransparentForMouseEvents); }

protected:
    /**
     * @brief Paints the fill.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(k_area_bg);
        const qreal radius = qMin<qreal>(k_area_radius, qMin(width(), height()) / 2.0);
        painter.drawRoundedRect(QRectF(rect()), radius, radius);
    }
};

/**
 * @brief Returns the drop tooltip text of a slot.
 * @param slot Slot.
 * @return Text such as "Move to Left Top".
 */
QString move_text(e_tool_slot slot)
{
    static const char* const names[] = { "Left Top",  "Left Bottom",  "Bottom Left",
                                         "Right Top", "Right Bottom", "Bottom Right" };
    return QStringLiteral("Move to ") + QString::fromLatin1(names[static_cast<int>(slot)]);
}

/**
 * @brief Applies an opacity to a pixmap.
 * @param source  Pixmap.
 * @param opacity Opacity.
 * @return Translucent copy.
 */
QPixmap with_opacity(const QPixmap& source, qreal opacity)
{
    QPixmap result(source.size());
    result.setDevicePixelRatio(source.devicePixelRatio());
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setOpacity(opacity);
    painter.drawPixmap(0, 0, source);
    return result;
}

/**
 * @brief Returns the persistence name of a slot.
 * @param slot Slot.
 * @return Name used in the QSettings key.
 */
QString slot_name(e_tool_slot slot)
{
    static const char* const names[k_slots] = {
        "left", "left_split", "bottom", "right", "right_split", "bottom_split"
    };
    return QString::fromLatin1(names[static_cast<int>(slot)]);
}

/**
 * @brief Converts an index into a slot.
 * @param index Slot index.
 * @return Slot.
 */
e_tool_slot slot_at(int index)
{
    return static_cast<e_tool_slot>(index);
}

} // namespace

c_tool_window_layout::c_tool_window_layout(QWidget* host) : QObject(host), m_host(host)
{
    m_left_stripe = make_stripe(true);
    m_right_stripe = make_stripe(false);

    auto make_area = [this](Qt::Orientation orientation, e_tool_slot first, e_tool_slot second)
    {
        auto* area = new QSplitter(orientation, m_host);
        area->setHandleWidth(5);
        area->setProperty("island_gap", true);
        area->setChildrenCollapsible(false);
        for (e_tool_slot slot : { first, second })
        {
            auto* stack = new QStackedWidget(area);
            area->addWidget(stack);
            stack->hide();
            m_stacks[static_cast<int>(slot)] = stack;
        }
        area->hide();
        return area;
    };
    m_left_area = make_area(Qt::Vertical, e_tool_slot::left, e_tool_slot::left_split);
    m_right_area = make_area(Qt::Vertical, e_tool_slot::right, e_tool_slot::right_split);
    m_bottom_area = make_area(Qt::Horizontal, e_tool_slot::bottom, e_tool_slot::bottom_split);

    // The gap has the size of a stripe button, so the other buttons shift exactly like in the reference.
    m_gap = new c_drop_gap(m_left_stripe);
    m_gap->setFixedSize(k_button_size, k_button_size);
    m_gap->hide();
    m_split_hint = new c_split_hint(m_left_stripe);
    m_split_hint->setFixedSize(k_button_size, k_button_size);
    m_split_hint->hide();

    m_host->installEventFilter(this);
}

QWidget* c_tool_window_layout::make_stripe(bool left)
{
    // The left stripe ends 41 px from the window edge, the right stripe is 40 px wide.
    auto* stripe = new QWidget(m_host);
    stripe->setFixedWidth(left ? 36 : 34);
    auto* layout = new QVBoxLayout(stripe);
    // Stripe buttons are centred 21 px from the window edge in the reference; on the right their centre lies 20 px
    // from the island edge.
    layout->setContentsMargins(left ? 5 : 1, 2, left ? 1 : 3, 8);
    layout->setSpacing(10); // The reference stacks 40 px cells: 30 px buttons, 10 px apart.

    auto make_group = [layout](e_tool_slot slot, QVBoxLayout** groups)
    {
        auto* group = new QVBoxLayout();
        group->setContentsMargins(0, 0, 0, 0);
        group->setSpacing(10);
        layout->addLayout(group);
        groups[static_cast<int>(slot)] = group;
    };

    make_group(left ? e_tool_slot::left : e_tool_slot::right, m_groups);
    auto* separator = new QWidget(stripe);
    // The reference stripe separator is 24 px wide in #FFFFFF21, centred under the buttons.
    separator->setFixedSize(24, 1);
    separator->setStyleSheet(QString::fromLatin1(k_separator_style));
    layout->addWidget(separator, 0, Qt::AlignHCenter);
    make_group(left ? e_tool_slot::left_split : e_tool_slot::right_split, m_groups);
    if (left)
    {
        m_left_separator = separator;
        m_left_extras = new QVBoxLayout();
        m_left_extras->setContentsMargins(0, 0, 0, 0);
        m_left_extras->setSpacing(10);
        layout->addLayout(m_left_extras);
    }
    else
    {
        m_right_separator = separator;
        separator->hide();
    }
    layout->addStretch(1);
    make_group(left ? e_tool_slot::bottom : e_tool_slot::bottom_split, m_groups);
    return stripe;
}

void c_tool_window_layout::add_tool(int id, const QString& key, c_tool_window* window, c_flat_button* button,
                                    e_tool_slot slot, bool on_stripe)
{
    tool_t tool;
    tool.on_stripe = on_stripe;
    tool.default_on_stripe = on_stripe;
    tool.key = key;
    tool.window = window;
    tool.button = button;
    tool.default_slot = slot;
    tool.slot = slot;
    m_tools.insert(id, tool);
    m_order << id;

    button->installEventFilter(this);
    // The stripe button is blue only while its tool window holds the focus.
    connect(qApp, &QApplication::focusChanged, button,
            [window, button](QWidget*, QWidget* now) { button->set_tool_active(now && window->isAncestorOf(now)); });
    window->header_widget()->installEventFilter(this);
    window->title_button()->installEventFilter(this);
    connect(window, &c_tool_window::hide_requested, this, [this, id]() { hide_tool(id); });
    // The reference AbstractSquareStripeButton PopupHandler: right click opens ToolWindowStripeButtonPopup.
    button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(button, &QWidget::customContextMenuRequested, this,
            [this, id, button](const QPoint& pos)
            {
                QMenu menu(button);
                add_stripe_options(&menu, id);
                menu.exec(button->mapToGlobal(pos));
            });
}

void c_tool_window_layout::add_left_extra(QWidget* widget)
{
    m_left_extras->addWidget(widget);
}

void c_tool_window_layout::restore()
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    QHash<QString, int> by_key;
    for (int id : m_order)
    {
        by_key.insert(m_tools.value(id).key, id);
    }

    // Persisted groups first, in their saved order; tools unknown to the saved layout keep their default slot.
    QList<int> placed;
    QList<QPair<int, e_tool_slot>> placements;
    for (int s = 0; s < k_slots; ++s)
    {
        const QStringList keys = store.value(QStringLiteral("tool_windows/") + slot_name(slot_at(s))).toStringList();
        for (const QString& key : keys)
        {
            const int id = by_key.value(key, -1);
            if (id >= 0 && !placed.contains(id))
            {
                placed << id;
                placements.append({ id, slot_at(s) });
            }
        }
    }
    for (int id : m_order)
    {
        if (!placed.contains(id))
        {
            placements.append({ id, m_tools.value(id).default_slot });
        }
    }
    for (const auto& placement : placements)
    {
        tool_t& tool = m_tools[placement.first];
        tool.slot = placement.second;
        m_groups[static_cast<int>(tool.slot)]->addWidget(tool.button);
        m_stacks[static_cast<int>(tool.slot)]->addWidget(tool.window);
    }
    const QStringList removed = store.value(QStringLiteral("tool_windows/removed")).toStringList();
    const QStringList added = store.value(QStringLiteral("tool_windows/added")).toStringList();
    for (int id : m_order)
    {
        tool_t& tool = m_tools[id];
        tool.on_stripe = tool.default_on_stripe ? !removed.contains(tool.key) : added.contains(tool.key);
        tool.button->setVisible(tool.on_stripe && tool.available);
    }
    update_areas();
    update_separators();
}

void c_tool_window_layout::reset()
{
    for (int id : m_order)
    {
        m_tools[id].on_stripe = m_tools.value(id).default_on_stripe;
        place(id, m_tools.value(id).default_slot, -1);
    }
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.remove(QStringLiteral("tool_windows"));
    emit changed();
}

QWidget* c_tool_window_layout::left_stripe() const
{
    return m_left_stripe;
}

QWidget* c_tool_window_layout::right_stripe() const
{
    return m_right_stripe;
}

QSplitter* c_tool_window_layout::left_area() const
{
    return m_left_area;
}

QSplitter* c_tool_window_layout::right_area() const
{
    return m_right_area;
}

QSplitter* c_tool_window_layout::bottom_area() const
{
    return m_bottom_area;
}

bool c_tool_window_layout::is_shown(int id) const
{
    const auto it = m_tools.constFind(id);
    return it != m_tools.constEnd() && m_active[static_cast<int>(it->slot)] == id;
}

bool c_tool_window_layout::is_slot_busy(int id) const
{
    const auto it = m_tools.constFind(id);
    return it != m_tools.constEnd() && m_active[static_cast<int>(it->slot)] >= 0;
}

void c_tool_window_layout::show_tool(int id)
{
    const auto it = m_tools.constFind(id);
    if (it == m_tools.constEnd())
    {
        return;
    }
    // Opening a tool window puts its button back on the stripe, as in the reference.
    if (!it->on_stripe)
    {
        set_on_stripe(id, true);
    }
    m_active[static_cast<int>(it->slot)] = id;
    update_areas();
    emit changed();
}

void c_tool_window_layout::hide_tool(int id)
{
    if (!is_shown(id))
    {
        return;
    }
    m_active[static_cast<int>(m_tools.value(id).slot)] = -1;
    update_areas();
    emit changed();
}

void c_tool_window_layout::hide_all()
{
    for (int& active : m_active)
    {
        active = -1;
    }
    update_areas();
    emit changed();
}

void c_tool_window_layout::move_tool(int id, e_tool_slot slot)
{
    if (!m_tools.contains(id) || m_tools.value(id).slot == slot)
    {
        return;
    }
    place(id, slot, -1);
    save();
    emit changed();
}

void c_tool_window_layout::add_window_options(QMenu* menu, int id)
{
    if (!m_tools.contains(id))
    {
        return;
    }
    // The reference ToolWindowImpl.GearActionGroup after the tool window's own options.
    // View Mode (TW.ViewModeGroup): only "Dock Pinned" exists here.
    QMenu* view_mode = menu->addMenu(tr("View Mode"));
    const QStringList modes = { tr("Dock Pinned"), tr("Dock Unpinned"), tr("Undock"), tr("Float"), tr("Window") };
    for (const QString& mode : modes)
    {
        QAction* action = view_mode->addAction(mode);
        action->setCheckable(true);
        action->setChecked(mode == modes.first());
        // TODO: Unpinned, undocked, floating and windowed tool windows are not supported yet.
        action->setEnabled(mode == modes.first());
    }

    // Move To (ToolWindowMoveAction.Group of the new UI, without the top anchors); the current place is disabled.
    QMenu* move_to = menu->addMenu(tr("Move To"));
    const std::pair<e_tool_slot, QString> anchors[] = {
        { e_tool_slot::left, tr("Left Top") },
        { e_tool_slot::left_split, tr("Left Bottom") },
        { e_tool_slot::bottom, tr("Bottom Left") },
        { e_tool_slot::bottom_split, tr("Bottom Right") },
        { e_tool_slot::right_split, tr("Right Bottom") },
        { e_tool_slot::right, tr("Right Top") },
    };
    const e_tool_slot current = m_tools.value(id).slot;
    for (const auto& [slot, text] : anchors)
    {
        QAction* action = move_to->addAction(text);
        action->setEnabled(slot != current);
        const e_tool_slot target = slot;
        connect(action, &QAction::triggered, this, [this, id, target]() { move_tool(id, target); });
    }

    // Resize (ResizeActionGroup).
    QMenu* resize = menu->addMenu(tr("Resize"));
    const QStringList resize_actions = { tr("Stretch to Left\tCtrl+Alt+Shift+Left"),
                                         tr("Stretch to Right\tCtrl+Alt+Shift+Right"),
                                         tr("Stretch to Top\tCtrl+Alt+Shift+Up"),
                                         tr("Stretch to Bottom\tCtrl+Alt+Shift+Down"),
                                         tr("Maximize Tool Window\tCtrl+Shift+'") };
    for (const QString& text : resize_actions)
    {
        // TODO: Keyboard resizing and maximising of tool windows are not implemented yet.
        resize->addAction(text)->setEnabled(false);
    }

    menu->addSeparator();
    // The reference HideToolWindowStripeButtonAction: hides the tool window and removes its stripe button; the
    // tool stays reachable through the "More Tool Windows" button.
    connect(menu->addAction(tr("Remove from Sidebar")), &QAction::triggered, this,
            [this, id]()
            {
                hide_tool(id);
                set_on_stripe(id, false);
            });
    menu->addSeparator();
    // TODO: There is no help system yet; the reference shows "Help" when the tool window has a help topic.
    menu->addAction(tr("Help"))->setEnabled(false);
}

void c_tool_window_layout::add_stripe_options(QMenu* menu, int id)
{
    if (!m_tools.contains(id))
    {
        return;
    }
    // HideToolWindowStripeButton: "Hide" in the stripe popup, same action as "Remove from Sidebar".
    connect(menu->addAction(tr("Hide")), &QAction::triggered, this,
            [this, id]()
            {
                hide_tool(id);
                set_on_stripe(id, false);
            });
    menu->addSeparator();
    // TW.MoveToGroup is the same ToolWindowMoveAction.Group as in the Options menu.
    QMenu* move_to = menu->addMenu(tr("Move To"));
    const std::pair<e_tool_slot, QString> anchors[] = {
        { e_tool_slot::left, tr("Left Top") },
        { e_tool_slot::left_split, tr("Left Bottom") },
        { e_tool_slot::bottom, tr("Bottom Left") },
        { e_tool_slot::bottom_split, tr("Bottom Right") },
        { e_tool_slot::right_split, tr("Right Bottom") },
        { e_tool_slot::right, tr("Right Top") },
    };
    const e_tool_slot current = m_tools.value(id).slot;
    for (const auto& [slot, text] : anchors)
    {
        QAction* action = move_to->addAction(text);
        action->setEnabled(slot != current);
        const e_tool_slot target = slot;
        connect(action, &QAction::triggered, this, [this, id, target]() { move_tool(id, target); });
    }
    menu->addSeparator();
    QAction* names = menu->addAction(tr("Show Tool Window Names"));
    names->setCheckable(true);
    // TODO: Stripe buttons with names below the icon (ToolWindowShowNamesAction) are not implemented yet.
    names->setEnabled(false);
}

QList<int> c_tool_window_layout::tool_ids() const
{
    return m_order;
}

c_flat_button* c_tool_window_layout::tool_button(int id) const
{
    return m_tools.value(id).button;
}

bool c_tool_window_layout::is_on_stripe(int id) const
{
    return m_tools.value(id).on_stripe;
}

bool c_tool_window_layout::is_available(int id) const
{
    return m_tools.value(id).available;
}

void c_tool_window_layout::set_available(int id, bool available)
{
    if (!m_tools.contains(id) || m_tools.value(id).available == available)
    {
        return;
    }
    tool_t& tool = m_tools[id];
    if (!available && is_shown(id))
    {
        hide_tool(id);
    }
    tool.available = available;
    tool.button->setVisible(tool.on_stripe && available);
    update_separators();
    emit changed();
}

void c_tool_window_layout::set_on_stripe(int id, bool on)
{
    if (!m_tools.contains(id) || m_tools.value(id).on_stripe == on)
    {
        return;
    }
    tool_t& tool = m_tools[id];
    tool.on_stripe = on;
    tool.button->setVisible(on && tool.available);
    QStringList removed;
    QStringList added;
    for (int other : m_order)
    {
        const tool_t& t = m_tools.value(other);
        if (t.default_on_stripe && !t.on_stripe)
        {
            removed << t.key;
        }
        else if (!t.default_on_stripe && t.on_stripe)
        {
            added << t.key;
        }
    }
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.setValue(QStringLiteral("tool_windows/removed"), removed);
    store.setValue(QStringLiteral("tool_windows/added"), added);
    update_separators();
    emit changed();
}

void c_tool_window_layout::place(int id, e_tool_slot slot, int index)
{
    tool_t& tool = m_tools[id];
    const bool shown = is_shown(id);
    const int from = static_cast<int>(tool.slot);
    if (m_active[from] == id)
    {
        m_active[from] = -1;
    }
    m_groups[from]->removeWidget(tool.button);
    m_stacks[from]->removeWidget(tool.window);

    tool.slot = slot;
    const int to = static_cast<int>(slot);
    m_groups[to]->insertWidget(index < 0 ? -1 : layout_index(slot, index), tool.button);
    tool.button->setVisible(tool.on_stripe && tool.available);
    m_stacks[to]->addWidget(tool.window);
    // A shown tool window stays visible at its new place, replacing the one shown there.
    if (shown)
    {
        m_active[to] = id;
    }
    update_areas();
    update_separators();
}

void c_tool_window_layout::update_areas()
{
    for (int s = 0; s < k_slots; ++s)
    {
        QStackedWidget* stack = m_stacks[s];
        if (m_active[s] >= 0)
        {
            stack->setCurrentWidget(m_tools.value(m_active[s]).window);
        }
        stack->setVisible(m_active[s] >= 0);
    }
    auto busy = [this](e_tool_slot first, e_tool_slot second)
    { return m_active[static_cast<int>(first)] >= 0 || m_active[static_cast<int>(second)] >= 0; };
    m_left_area->setVisible(busy(e_tool_slot::left, e_tool_slot::left_split));
    m_right_area->setVisible(busy(e_tool_slot::right, e_tool_slot::right_split));
    m_bottom_area->setVisible(busy(e_tool_slot::bottom, e_tool_slot::bottom_split));
}

void c_tool_window_layout::update_separators()
{
    update_split_hint();
}

bool c_tool_window_layout::is_placeholder(const QWidget* widget) const
{
    return widget == m_gap || widget == m_split_hint;
}

bool c_tool_window_layout::is_split_empty(bool left) const
{
    QVBoxLayout* group = m_groups[static_cast<int>(left ? e_tool_slot::left_split : e_tool_slot::right_split)];
    QWidget* dragged = m_drag_tool >= 0 ? m_tools.value(m_drag_tool).button : nullptr;
    for (int i = 0; i < group->count(); ++i)
    {
        QWidget* widget = group->itemAt(i)->widget();
        if (widget && !is_placeholder(widget) && widget != dragged && !widget->isHidden())
        {
            return false;
        }
    }
    return true;
}

void c_tool_window_layout::update_split_hint()
{
    // Without a drag the right separator only appears above split buttons; the left one stays as the "More" divider.
    const bool dragging = m_drag_tool >= 0 && m_target.valid;
    const bool target_left = m_target.slot == e_tool_slot::left || m_target.slot == e_tool_slot::left_split ||
                             m_target.slot == e_tool_slot::bottom;
    auto* gap = static_cast<c_drop_gap*>(m_gap);
    gap->set_dashed(false);
    for (QVBoxLayout* group : m_groups)
    {
        group->removeWidget(m_split_hint);
    }
    m_split_hint->hide();
    for (bool left : { true, false })
    {
        QWidget* separator = left ? m_left_separator : m_right_separator;
        const bool empty = is_split_empty(left);
        // The reference turns the separator of the target stripe blue while it only exists for the drag.
        const bool dnd = dragging && target_left == left && empty;
        separator->setStyleSheet(dnd ? QStringLiteral("background: %1;").arg(get_palette().accent.name())
                                     : QString::fromLatin1(k_separator_style));
        if (!left)
        {
            separator->setVisible(!empty || dnd);
        }
        if (!dnd)
        {
            continue;
        }
        // An empty split group shows a dashed square below the separator: around the gap when dropping there, else
        // as its own placeholder.
        const e_tool_slot split = left ? e_tool_slot::left_split : e_tool_slot::right_split;
        if (m_target.slot == split)
        {
            gap->set_dashed(true);
        }
        else
        {
            m_groups[static_cast<int>(split)]->addWidget(m_split_hint);
            m_split_hint->show();
        }
    }
}

void c_tool_window_layout::save() const
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    for (int s = 0; s < k_slots; ++s)
    {
        QStringList keys;
        QVBoxLayout* group = m_groups[s];
        for (int i = 0; i < group->count(); ++i)
        {
            QWidget* widget = group->itemAt(i)->widget();
            for (int id : m_order)
            {
                if (m_tools.value(id).button == widget)
                {
                    keys << m_tools.value(id).key;
                }
            }
        }
        store.setValue(QStringLiteral("tool_windows/") + slot_name(slot_at(s)), keys);
    }
}

int c_tool_window_layout::tool_of(QObject* watched) const
{
    for (auto it = m_tools.constBegin(); it != m_tools.constEnd(); ++it)
    {
        if (watched == it->button || watched == it->window->header_widget() || watched == it->window->title_button())
        {
            return it.key();
        }
    }
    return -1;
}

bool c_tool_window_layout::eventFilter(QObject* watched, QEvent* event)
{
    if (m_drag_tool >= 0 && watched == m_host)
    {
        // The host grabs mouse and keyboard during a drag, so every drag event arrives here.
        if (event->type() == QEvent::MouseMove)
        {
            update_drag(static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease)
        {
            end_drag(true);
            return true;
        }
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
        {
            end_drag(false);
            return true;
        }
        return false;
    }

    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
    {
        return false;
    }
    const int id = tool_of(watched);
    if (id < 0)
    {
        return false;
    }
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (type == QEvent::MouseButtonPress)
    {
        if (mouse->button() == Qt::LeftButton)
        {
            m_press_tool = id;
            m_press_header = watched != m_tools.value(id).button;
            m_press_pos = mouse->globalPosition().toPoint();
        }
        // The bare header accepts the press so that it keeps receiving the moves that may start a drag.
        return watched == m_tools.value(id).window->header_widget();
    }
    if (type == QEvent::MouseButtonRelease)
    {
        m_press_tool = -1;
        return false;
    }
    if (m_press_tool == id && (mouse->buttons() & Qt::LeftButton) &&
        (mouse->globalPosition().toPoint() - m_press_pos).manhattanLength() >= QApplication::startDragDistance())
    {
        begin_drag(id, m_press_header, mouse->globalPosition().toPoint());
        return true;
    }
    return false;
}

void c_tool_window_layout::begin_drag(int id, bool from_header, const QPoint& global_pos)
{
    const tool_t& tool = m_tools.value(id);
    m_press_tool = -1;
    m_drag_tool = id;

    // The pressed button must neither fire a click nor keep its pressed or hover look.
    tool.button->setDown(false);
    tool.button->clear_hover();
    tool.window->title_button()->setDown(false);
    tool.window->title_button()->clear_hover();

    // The reference drags the icon of the stripe button on a buttonFloatingBackground rounded square, also for a
    // header drag; the tool window thumbnail only replaces it outside every drop target.
    QPixmap icon;
    {
        const QSignalBlocker blocker(tool.button);
        const bool checked = tool.button->isChecked();
        tool.button->setChecked(false);
        icon = tool.button->grab();
        tool.button->setChecked(checked);
    }
    QPixmap button_image(icon.size());
    button_image.setDevicePixelRatio(icon.devicePixelRatio());
    button_image.fill(Qt::transparent);
    {
        QPainter painter(&button_image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(k_button_floating_bg);
        painter.drawRoundedRect(QRectF(QPointF(0, 0), icon.deviceIndependentSize()), k_button_radius, k_button_radius);
        painter.drawPixmap(0, 0, icon);
    }
    m_button_image = with_opacity(button_image, k_drag_image_opacity);

    m_thumbnail_image = QPixmap();
    if (tool.window->isVisible() && !tool.window->size().isEmpty())
    {
        const QPixmap full = tool.window->grab();
        const QPixmap scaled = qMax(full.width(), full.height()) > k_thumbnail_size * full.devicePixelRatio()
                                   ? full.scaled(QSize(k_thumbnail_size, k_thumbnail_size) * full.devicePixelRatio(),
                                                 Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                   : full;
        m_thumbnail_image = with_opacity(scaled, k_drag_image_opacity);
    }

    if (from_header)
    {
        // A header drag holds the image at a quarter of its size, like the reference.
        const QSize size = m_button_image.deviceIndependentSize().toSize();
        m_drag_hotspot = QPoint(size.width() / 4, size.height() / 4);
    }
    else
    {
        m_drag_hotspot = tool.button->mapFromGlobal(m_press_pos);
    }

    m_drop_area = new c_drop_area(m_host);
    m_drop_area->hide();
    m_drop_tip = new QLabel(m_host);
    m_drop_tip->setAttribute(Qt::WA_TransparentForMouseEvents);
    on_theme_changed(
        m_drop_tip,
        [=]()
        {
            m_drop_tip->setStyleSheet(
                QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; "
                               "border-radius: 6px; padding: 6px 10px; }")
                    .arg(get_palette().tooltip_bg.name(), get_palette().text.name(), get_palette().menu_border.name()));
        });
    m_drop_tip->hide();

    m_drag_image = new QLabel(m_host);
    m_drag_image->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_drag_out = true;
    set_drag_out(false);
    m_drag_image->show();
    m_drag_image->raise();

    // The button leaves its stripe; the gap shows where it will land.
    tool.button->hide();
    update_separators();
    m_host->grabMouse();
    m_host->grabKeyboard();
    update_drag(global_pos);
}

void c_tool_window_layout::update_drag(const QPoint& global_pos)
{
    m_drag_image->move(m_host->mapFromGlobal(global_pos) - m_drag_hotspot);
    m_drag_image->raise();
    update_drop_feedback();

    const drop_target_t target = target_at(global_pos);
    if (target.valid == m_target.valid &&
        (!target.valid || (target.slot == m_target.slot && target.index == m_target.index)))
    {
        return;
    }
    m_target = target;
    for (QVBoxLayout* group : m_groups)
    {
        group->removeWidget(m_gap);
    }
    if (target.valid)
    {
        m_groups[static_cast<int>(target.slot)]->insertWidget(layout_index(target.slot, target.index), m_gap);
        m_gap->show();
    }
    else
    {
        m_gap->hide();
    }
    update_split_hint();
    set_drag_out(!target.valid);
    update_drop_feedback();
}

void c_tool_window_layout::set_drag_out(bool drag_out)
{
    if (drag_out == m_drag_out)
    {
        return;
    }
    m_drag_out = drag_out;
    const QPixmap& image = drag_out && !m_thumbnail_image.isNull() ? m_thumbnail_image : m_button_image;
    m_drag_image->setPixmap(image);
    m_drag_image->resize(image.deviceIndependentSize().toSize());
}

QRect c_tool_window_layout::drop_area_rect(e_tool_slot slot) const
{
    auto in_host = [this](const QWidget* widget) { return QRect(widget->mapTo(m_host, QPoint(0, 0)), widget->size()); };

    // The pane is the space between the stripes.
    const QRect left_stripe = in_host(m_left_stripe);
    const QRect right_stripe = in_host(m_right_stripe);
    const QRect pane(QPoint(left_stripe.right() + 1, left_stripe.top()),
                     QPoint(right_stripe.left() - 1, left_stripe.bottom()));

    const bool bottom = slot == e_tool_slot::bottom || slot == e_tool_slot::bottom_split;
    const bool left = slot == e_tool_slot::left || slot == e_tool_slot::left_split;
    const bool second =
        slot == e_tool_slot::left_split || slot == e_tool_slot::right_split || slot == e_tool_slot::bottom_split;
    QSplitter* area = bottom ? m_bottom_area : (left ? m_left_area : m_right_area);

    QRect bounds;
    if (area->isVisible())
    {
        // A shown area is the drop area itself.
        bounds = in_host(area);
    }
    else if (bottom)
    {
        const int height = qMax(k_min_bottom_height, pane.height() / 4);
        bounds = QRect(pane.left(), pane.bottom() + 1 - height, pane.width(), height);
    }
    else
    {
        // A hidden side area is as wide as the shown tool window of that side would be, next to the document.
        int width = k_default_area_size;
        if (area->width() > 0 && area->width() < pane.width() / 2)
        {
            width = area->width();
        }
        int bottom_edge = pane.bottom();
        if (m_bottom_area->isVisible())
        {
            bottom_edge = in_host(m_bottom_area).top() - 1;
        }
        bounds = QRect(left ? pane.left() : pane.right() + 1 - width, pane.top(), width, bottom_edge + 1 - pane.top());
    }

    // The highlight covers the half of the area the slot occupies.
    if (bottom)
    {
        const int half = bounds.width() / 2;
        return second ? bounds.adjusted(half, 0, 0, 0) : QRect(bounds.left(), bounds.top(), half, bounds.height());
    }
    const int half = bounds.height() / 2;
    return second ? bounds.adjusted(0, half, 0, 0) : QRect(bounds.left(), bounds.top(), bounds.width(), half);
}

void c_tool_window_layout::update_drop_feedback()
{
    if (!m_target.valid)
    {
        m_drop_area->hide();
        m_drop_tip->hide();
        m_drag_image->raise();
        return;
    }
    m_drop_area->setGeometry(drop_area_rect(m_target.slot));
    m_drop_area->show();
    m_drop_area->raise();
    m_drag_image->raise();

    m_drop_tip->setText(move_text(m_target.slot));
    m_drop_tip->adjustSize();
    // The tooltip sits 10 px beside the drag image, towards the editor.
    const bool left = m_target.slot == e_tool_slot::left || m_target.slot == e_tool_slot::left_split ||
                      m_target.slot == e_tool_slot::bottom;
    const QRect image = m_drag_image->geometry();
    const int x = left ? image.right() + 1 + k_tip_distance : image.left() - k_tip_distance - m_drop_tip->width();
    m_drop_tip->move(x, image.top() + (image.height() - m_drop_tip->height()) / 2);
    m_drop_tip->show();
    m_drop_tip->raise();
}

void c_tool_window_layout::end_drag(bool drop)
{
    m_host->releaseMouse();
    m_host->releaseKeyboard();
    delete m_drag_image;
    m_drag_image = nullptr;
    delete m_drop_area;
    m_drop_area = nullptr;
    delete m_drop_tip;
    m_drop_tip = nullptr;
    m_button_image = QPixmap();
    m_thumbnail_image = QPixmap();
    for (QVBoxLayout* group : m_groups)
    {
        group->removeWidget(m_gap);
    }
    m_gap->hide();

    const int id = m_drag_tool;
    m_drag_tool = -1;
    if (drop && m_target.valid)
    {
        place(id, m_target.slot, m_target.index);
        save();
    }
    else
    {
        m_tools.value(id).button->setVisible(m_tools.value(id).available);
    }
    m_target = drop_target_t();
    update_separators();

    // The grab suppressed enter and leave events, so no stripe button may keep a hover highlight.
    for (const tool_t& tool : std::as_const(m_tools))
    {
        tool.button->clear_hover();
    }
    emit changed();
}

c_tool_window_layout::drop_target_t c_tool_window_layout::target_at(const QPoint& global_pos) const
{
    drop_target_t target;
    QWidget* stripe = nullptr;
    for (QWidget* candidate : { m_left_stripe, m_right_stripe })
    {
        if (!candidate->isVisible())
        {
            continue;
        }
        const QPoint local = candidate->mapFromGlobal(global_pos);
        const bool left = candidate == m_left_stripe;
        const bool inside_x = left ? local.x() < candidate->width() + k_stripe_reach : local.x() >= -k_stripe_reach;
        const bool inside_y = local.y() >= 0 && local.y() < candidate->height();
        const bool near = left ? local.x() >= -k_stripe_reach : local.x() < candidate->width() + k_stripe_reach;
        if (inside_x && inside_y && near)
        {
            stripe = candidate;
            break;
        }
    }
    if (!stripe)
    {
        return target;
    }

    const bool left = stripe == m_left_stripe;
    const e_tool_slot primary = left ? e_tool_slot::left : e_tool_slot::right;
    const e_tool_slot split = left ? e_tool_slot::left_split : e_tool_slot::right_split;
    const e_tool_slot lower = left ? e_tool_slot::bottom : e_tool_slot::bottom_split;
    QWidget* separator = left ? m_left_separator : m_right_separator;
    const int y = stripe->mapFromGlobal(global_pos).y();

    // Buttons of a group in visual order, without the dragged one and the gap.
    auto buttons = [this](e_tool_slot slot)
    {
        QList<QWidget*> result;
        QVBoxLayout* group = m_groups[static_cast<int>(slot)];
        for (int i = 0; i < group->count(); ++i)
        {
            QWidget* widget = group->itemAt(i)->widget();
            if (widget && !is_placeholder(widget) && !widget->isHidden())
            {
                result << widget;
            }
        }
        return result;
    };

    // The top section ends below its last widget; the bottom group starts at its first button.
    int top_end = separator->geometry().bottom();
    QList<QWidget*> top_widgets = buttons(primary) + buttons(split);
    if (left)
    {
        for (int i = 0; i < m_left_extras->count(); ++i)
        {
            if (QWidget* widget = m_left_extras->itemAt(i)->widget(); widget && !widget->isHidden())
            {
                top_widgets << widget;
            }
        }
    }
    for (QWidget* widget : std::as_const(top_widgets))
    {
        top_end = qMax(top_end, widget->geometry().bottom());
    }
    const QList<QWidget*> lower_buttons = buttons(lower);
    const int bottom_start =
        lower_buttons.isEmpty() ? stripe->height() - k_button_size : lower_buttons.first()->geometry().top();

    if (y > (top_end + bottom_start) / 2)
    {
        target.slot = lower;
    }
    else if (y < separator->geometry().center().y())
    {
        target.slot = primary;
    }
    else
    {
        target.slot = split;
    }
    for (QWidget* button : buttons(target.slot))
    {
        if (button->geometry().center().y() < y)
        {
            ++target.index;
        }
    }
    target.valid = true;
    return target;
}

int c_tool_window_layout::layout_index(e_tool_slot slot, int index) const
{
    QVBoxLayout* group = m_groups[static_cast<int>(slot)];
    QWidget* dragged = m_drag_tool >= 0 ? m_tools.value(m_drag_tool).button : nullptr;
    int seen = 0;
    for (int i = 0; i < group->count(); ++i)
    {
        QWidget* widget = group->itemAt(i)->widget();
        if (is_placeholder(widget) || widget == dragged)
        {
            continue;
        }
        if (seen == index)
        {
            return i;
        }
        ++seen;
    }
    return group->count();
}

} // namespace ts_ide
