/**
 * @file core/theme.cpp
 * @brief Implementation of the theme registry, font loading and the global style sheet.
 */
#include "core/theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QChildEvent>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QListWidgetItem>
#include <QMenu>
#include <QPalette>
#include <QSet>
#include <QSettings>
#include <QStyle>
#include <QTableWidgetItem>
#include <QTreeWidgetItem>
#include <QWidget>

namespace ts_ide
{

namespace
{
/** @brief Preference key of the active theme; holds the display name, as written by the Appearance page. */
const char* const k_theme_key = "appearance/theme";

/** @brief The palette get_palette() hands out; apply_theme() overwrites it in place. */
palette_t& active_palette()
{
    static palette_t palette {};
    return palette;
}

/** @brief Palette of the main toolbar; make_header_palette() of the active palette. */
palette_t& header_palette()
{
    static palette_t palette {};
    return palette;
}

/** @brief Number of live c_header_palette_scope objects; get_palette() returns header_palette() while positive. */
int& header_scope_depth()
{
    static int depth = 0;
    return depth;
}

/**
 * @brief Paints the widgets of the main toolbar, and the children added to it later, inside a
 *        c_header_palette_scope.
 */
class c_header_paint_filter : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::ChildAdded)
        {
            if (auto* child = qobject_cast<QWidget*>(static_cast<QChildEvent*>(event)->child()))
            {
                child->installEventFilter(this);
            }
            return false;
        }
        if (event->type() != QEvent::Paint || m_painting || !watched->isWidgetType())
        {
            return false;
        }
        // Deliver the paint event again with the header palette active; the nested delivery passes this filter.
        const c_header_palette_scope scope;
        m_painting = true;
        QCoreApplication::sendEvent(watched, event);
        m_painting = false;
        return true;
    }

private:
    bool m_painting = false; ///< Whether the nested delivery of a paint event is in progress.
};

/**
 * @brief Takes a hidden widget tree out of the restyling of a theme switch.
 *
 * The widgets are marked unpolished, so the style polishes them with the new theme when they are shown, as on a
 * fresh start. Until the switch ends they also count as having their own style, which makes Qt skip them while it
 * restyles the application; that is what makes a switch with many hidden widgets (detached settings pages) fast.
 *
 * @param widget  Root of the tree.
 * @param skipped Receives the widgets whose Qt::WA_SetStyle attribute must be cleared again after the switch.
 */
void defer_polish(QWidget* widget, QList<QWidget*>& skipped)
{
    widget->setAttribute(Qt::WA_WState_Polished, false);
    if (!widget->testAttribute(Qt::WA_SetStyle))
    {
        widget->setAttribute(Qt::WA_SetStyle, true);
        skipped.append(widget);
    }
    for (QObject* child : widget->children())
    {
        if (child->isWidgetType())
        {
            defer_polish(static_cast<QWidget*>(child), skipped);
        }
    }
}

/**
 * @brief Lists the polished widgets of a tree.
 * @param widget   Root of the tree.
 * @param polished Receives the widgets.
 */
void collect_polished(QWidget* widget, QList<QWidget*>& polished)
{
    if (widget->testAttribute(Qt::WA_WState_Polished))
    {
        polished.append(widget);
    }
    for (QObject* child : widget->children())
    {
        if (child->isWidgetType())
        {
            collect_polished(static_cast<QWidget*>(child), polished);
        }
    }
}

/** @brief Item data role holding the palette field (as byte offset) a themed foreground follows. */
constexpr int k_themed_foreground_role = Qt::UserRole + 0x7a00;

/**
 * @brief Converts a palette field to its byte offset inside palette_t, which item data can hold.
 * @param role Palette field.
 * @return Offset.
 */
int field_offset(QColor palette_t::* role)
{
    static const palette_t probe {};
    return int(reinterpret_cast<const char*>(&(probe.*role)) - reinterpret_cast<const char*>(&probe));
}

/**
 * @brief Reads a palette colour by its field offset.
 * @param pal    Palette.
 * @param offset Offset from field_offset().
 * @return Colour.
 */
const QColor& field_at(const palette_t& pal, int offset)
{
    return *reinterpret_cast<const QColor*>(reinterpret_cast<const char*>(&pal) + offset);
}

/**
 * @brief Re-applies the themed foregrounds (set_themed_foreground()) of a model, recursively.
 * @param model  Model.
 * @param parent Parent whose rows are visited.
 */
void refresh_themed_items(QAbstractItemModel& model, const QModelIndex& parent)
{
    const int columns = model.columnCount(parent);
    for (int row = 0, rows = model.rowCount(parent); row < rows; ++row)
    {
        for (int column = 0; column < columns; ++column)
        {
            const QModelIndex index = model.index(row, column, parent);
            if (const QVariant field = model.data(index, k_themed_foreground_role); field.isValid())
            {
                model.setData(index, QBrush(field_at(get_palette(), field.toInt())), Qt::ForegroundRole);
            }
        }
        if (const QModelIndex first = model.index(row, 0, parent); model.hasChildren(first))
        {
            refresh_themed_items(model, first);
        }
    }
}

/**
 * @brief Runs theme refreshes of hidden widgets when the widgets are shown.
 */
class c_deferred_refresh : public QObject
{
public:
    /**
     * @brief Queues a refresh until the widget is shown.
     * @param widget  Hidden widget.
     * @param refresh Refresh function.
     */
    static void defer(QWidget* widget, const std::function<void()>& refresh)
    {
        auto* filter = static_cast<c_deferred_refresh*>(
            widget->findChild<QObject*>(QLatin1String(k_name), Qt::FindDirectChildrenOnly));
        if (!filter)
        {
            filter = new c_deferred_refresh(widget);
            filter->setObjectName(QLatin1String(k_name));
            widget->installEventFilter(filter);
        }
        filter->m_pending.push_back(refresh);
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Show)
        {
            watched->removeEventFilter(this);
            const std::vector<std::function<void()>> pending = std::move(m_pending);
            deleteLater();
            for (const std::function<void()>& refresh : pending)
            {
                refresh();
            }
        }
        return false;
    }

private:
    using QObject::QObject;

    static constexpr const char* k_name = "ts_ide_deferred_refresh"; ///< Object name of the filter.

    std::vector<std::function<void()>> m_pending; ///< Refreshes queued since the widget was hidden.
};

/** @brief Counter behind theme_generation(). */
int& generation_ref()
{
    static int generation = 0;
    return generation;
}

/** @brief The theme active_palette() was built from. */
e_theme& active_theme_ref()
{
    static e_theme theme = e_theme::islands_dark;
    return theme;
}

/**
 * @brief Builds the application QPalette for everything the style sheet does not cover.
 * @param pal Theme palette.
 * @return Qt palette.
 */
QPalette make_qt_palette(const palette_t& pal)
{
    QPalette palette;
    palette.setColor(QPalette::Window, pal.window_bg);
    palette.setColor(QPalette::WindowText, pal.text);
    palette.setColor(QPalette::Base, pal.island_bg);
    palette.setColor(QPalette::AlternateBase, pal.window_bg);
    palette.setColor(QPalette::Text, pal.text);
    palette.setColor(QPalette::Button, pal.window_bg);
    palette.setColor(QPalette::ButtonText, pal.text);
    palette.setColor(QPalette::Highlight, pal.selection);
    palette.setColor(QPalette::HighlightedText, pal.text);
    palette.setColor(QPalette::ToolTipBase, pal.tooltip_bg);
    palette.setColor(QPalette::ToolTipText, pal.tooltip_text);
    palette.setColor(QPalette::PlaceholderText, pal.text_muted);
    palette.setColor(QPalette::Link, pal.link);
    palette.setColor(QPalette::Disabled, QPalette::Text, pal.text_disabled);
    palette.setColor(QPalette::Disabled, QPalette::WindowText, pal.text_disabled);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, pal.text_disabled);
    return palette;
}

} // namespace

QString css_colour(const QColor& color)
{
    if (color.alpha() == 255)
    {
        return color.name();
    }
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

void show_theme_switcher(QWidget* parent, const QPoint& pos)
{
    QMenu menu(parent);
    menu.addSection(QObject::tr("Theme"));
    for (const theme_info_t& info : themes())
    {
        QAction* action = menu.addAction(info.name);
        action->setCheckable(true);
        action->setChecked(info.theme == active_theme());
        action->setData(static_cast<int>(info.theme));
    }
    if (QAction* chosen = menu.exec(pos); chosen && chosen->data().isValid())
    {
        apply_theme(static_cast<e_theme>(chosen->data().toInt()));
    }
}

c_theme_notifier* c_theme_notifier::instance()
{
    static c_theme_notifier notifier;
    return &notifier;
}

int theme_generation()
{
    return generation_ref();
}

void on_theme_changed(QObject* context, const std::function<void()>& refresh)
{
    refresh();
    auto* widget = qobject_cast<QWidget*>(context);
    QObject::connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, context,
                     [widget, refresh]()
                     {
                         // Hidden widgets (pages not shown yet, closed popups) refresh when they are shown next.
                         if (widget && !widget->isVisible())
                         {
                             c_deferred_refresh::defer(widget, refresh);
                         }
                         else
                         {
                             refresh();
                         }
                     });
}

void set_themed_foreground(QTreeWidgetItem* item, int column, QColor palette_t::* role)
{
    item->setData(column, k_themed_foreground_role, field_offset(role));
    item->setForeground(column, get_palette().*role);
}

void set_themed_foreground(QListWidgetItem* item, QColor palette_t::* role)
{
    item->setData(k_themed_foreground_role, field_offset(role));
    item->setForeground(get_palette().*role);
}

void set_themed_foreground(QTableWidgetItem* item, QColor palette_t::* role)
{
    item->setData(k_themed_foreground_role, field_offset(role));
    item->setForeground(get_palette().*role);
}

const palette_t& get_palette()
{
    return header_scope_depth() > 0 ? header_palette() : active_palette();
}

palette_t make_header_palette(const palette_t& pal)
{
    if (pal.header_bg == pal.window_bg)
    {
        return pal;
    }
    // A header that differs from the frame is the dark main toolbar of the "Light" theme: its controls use the
    // MainToolbar.* keys of expUI_light.theme.json and the dark icon variants.
    palette_t header = pal;
    header.dark = true;
    header.window_bg = pal.header_bg;
    header.button_bg = pal.header_bg;
    header.text = pal.header_text;
    header.icon = QColor(0xce, 0xd0, 0xd6);
    header.text_muted = QColor(0x81, 0x85, 0x94);     // TitlePane.infoForeground.
    header.button_hover = QColor(0x38, 0x3a, 0x42);   // MainToolbar.Icon.hoverBackground.
    header.button_pressed = QColor(0x38, 0x3a, 0x42); // MainToolbar.Icon.pressedBackground.
    header.separator = QColor(0x49, 0x4b, 0x57);      // MainToolbar.separatorColor.
    header.text_disabled = QColor(0x6f, 0x73, 0x7a);
    return header;
}

c_header_palette_scope::c_header_palette_scope()
{
    ++header_scope_depth();
}

c_header_palette_scope::~c_header_palette_scope()
{
    --header_scope_depth();
}

void install_header_palette(QWidget* header)
{
    static auto* const filter = new c_header_paint_filter(QCoreApplication::instance());
    header->installEventFilter(filter);
    for (QWidget* child : header->findChildren<QWidget*>())
    {
        child->installEventFilter(filter);
    }
}

const std::vector<theme_info_t>& themes()
{
    static const std::vector<theme_info_t> list = {
        { e_theme::islands_dark, QStringLiteral("islands_dark"), QStringLiteral("Islands Dark"), true },
        { e_theme::islands_light, QStringLiteral("islands_light"), QStringLiteral("Islands Light"), false },
        { e_theme::islands_darcula, QStringLiteral("islands_darcula"), QStringLiteral("Islands Darcula"), true },
        { e_theme::dark, QStringLiteral("dark"), QStringLiteral("Dark"), true },
        { e_theme::light, QStringLiteral("light"), QStringLiteral("Light"), false },
        { e_theme::light_with_light_header, QStringLiteral("light_with_light_header"),
          QStringLiteral("Light with Light Header"), false },
        { e_theme::darcula, QStringLiteral("darcula"), QStringLiteral("Darcula"), true },
        { e_theme::intellij_light, QStringLiteral("intellij_light"), QStringLiteral("IntelliJ Light"), false },
        { e_theme::high_contrast, QStringLiteral("high_contrast"), QStringLiteral("High Contrast"), true },
    };
    return list;
}

/**
 * @brief Sets the reference code defaults of the log colours, used by the classic dark themes without
 * VersionControl.* keys.
 * @param p Palette to update.
 */
static void set_classic_dark_log_colors(palette_t& p)
{
    p.log_head = QColor(0xe1, 0xc7, 0x31);
    p.log_local = QColor(0x3c, 0xb4, 0x5c);
    p.log_remote = QColor(0x9f, 0x79, 0xb5);
    p.log_tag = QColor(0x99, 0x99, 0x99);
    p.log_reference_text = QColor(0x90, 0x90, 0x90);
    p.log_current_branch_bg = QColor(0x3f, 0x47, 0x49);
    p.log_hover = QColor(0x46, 0x4a, 0x4d);
    p.log_graph_saturation = 0.4;
    p.log_graph_brightness = 0.65;
}

palette_t make_palette(e_theme theme)
{
    // Values resolved from the reference's *.theme.json chain (parentTheme, named colours, "*" wildcards) and its
    // editor colour schemes (parent_scheme chain, baseAttributes). Fields not listed keep the Islands Dark default.
    palette_t p {};
    switch (theme)
    {
    case e_theme::islands_dark:
        break;
    case e_theme::islands_light:
        p.dark = false;
        p.window_bg = QColor(0xe9, 0xea, 0xee);
        p.island_bg = QColor(0xff, 0xff, 0xff);
        p.button_bg = QColor(0xe9, 0xea, 0xee);
        p.button_hover = QColor(0x00, 0x00, 0x00, 0x12);
        p.button_pressed = QColor(0x00, 0x00, 0x00, 0x20);
        p.row_hover = QColor(0x00, 0x00, 0x00, 0x08);
        p.separator = QColor(0xe9, 0xea, 0xee);
        p.divider = QColor(0xff, 0xff, 0xff, 0x00);
        p.text = QColor(0x00, 0x00, 0x00);
        p.text_muted = QColor(0x5f, 0x62, 0x69);
        p.text_disabled = QColor(0x9f, 0xa2, 0xa8);
        p.icon = QColor(0x6c, 0x70, 0x7e);
        p.link = QColor(0x2f, 0x5e, 0xb9);
        p.badge = QColor(0xc5, 0x4e, 0x58);
        p.error = QColor(0x7f, 0x00, 0x00);
        p.warning = QColor(0xf2, 0xbf, 0x57);
        p.selection = QColor(0xd0, 0xdf, 0xfe);
        p.selection_idle = QColor(0xe9, 0xea, 0xee);
        p.menu_bg = QColor(0xff, 0xff, 0xff);
        p.menu_border = QColor(0xd1, 0xd3, 0xd9);
        p.field_border = QColor(0xd1, 0xd3, 0xd9);
        p.tooltip_bg = QColor(0xff, 0xff, 0xff);
        p.tooltip_text = QColor(0x00, 0x00, 0x00);
        p.tooltip_border = QColor(0xd1, 0xd3, 0xd9);
        p.tab_selected = QColor(0xe3, 0xeb, 0xfe);
        p.tab_selected_border = QColor(0xd0, 0xdf, 0xfe);
        p.banner_bg = QColor(0xf7, 0xf8, 0xff);
        p.banner_border = QColor(0xbd, 0xd3, 0xff);
        p.success = QColor(0x33, 0x85, 0x55);
        p.header_bg = QColor(0xe9, 0xea, 0xee);
        p.header_text = QColor(0x00, 0x00, 0x00);
        p.run_widget_fg = QColor(0x00, 0x00, 0x00);
        p.run_widget_icon = QColor(0x73, 0x76, 0x7c);
        p.run_widget_run = QColor(0x36, 0x96, 0x50);
        p.editor_bg = QColor(0xff, 0xff, 0xff);
        p.editor_text = QColor(0x08, 0x08, 0x08);
        p.line_number = QColor(0xae, 0xb3, 0xc2);
        p.line_number_cur = QColor(0x76, 0x7a, 0x8a);
        p.current_line = QColor(0xf5, 0xf8, 0xfe);
        p.text_selection = QColor(0xa6, 0xd2, 0xff);
        p.caret = QColor(0x00, 0x00, 0x00);
        p.whitespace = QColor(0xad, 0xad, 0xad);
        p.usage_bg = QColor(0xed, 0xeb, 0xfc);
        p.usage_stripe = QColor(0xd0, 0xa1, 0xff);
        p.search_bg = QColor(0xcc, 0xcc, 0xff);
        p.error_stripe = QColor(0xcf, 0x5b, 0x56);
        p.warning_stripe = QColor(0xf2, 0xbf, 0x57);
        p.diff_added_bg = QColor(0xbe, 0xe6, 0xbe);
        p.diff_deleted_bg = QColor(0xd6, 0xd6, 0xd6);
        p.syn_keyword = QColor(0x00, 0x33, 0xb3);
        p.syn_string = QColor(0x06, 0x7d, 0x17);
        p.syn_number = QColor(0x17, 0x50, 0xeb);
        p.syn_comment = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc_tag = QColor(0x8c, 0x8c, 0x8c);
        p.syn_preproc = QColor(0x9e, 0x88, 0x0d);
        p.syn_type = QColor(0x00, 0x7e, 0x8a);
        p.syn_function = QColor(0x00, 0x62, 0x7a);
        p.syn_macro = QColor(0x1f, 0x54, 0x2e);
        p.vcs_modified = QColor(0x00, 0x33, 0xb3);
        p.vcs_added = QColor(0x06, 0x7d, 0x17);
        p.vcs_deleted = QColor(0x6c, 0x70, 0x7e);
        p.vcs_unknown = QColor(0xb2, 0x32, 0x47);
        p.vcs_ignored = QColor(0x8c, 0x4f, 0x00);
        p.vcs_merged = QColor(0x64, 0x3c, 0xb8);
        break;
    case e_theme::islands_darcula:
        p.dark = true;
        p.window_bg = QColor(0x3c, 0x3f, 0x41);
        p.island_bg = QColor(0x2b, 0x2b, 0x2b);
        p.button_bg = QColor(0x3c, 0x3f, 0x41);
        p.button_hover = QColor(0xff, 0xff, 0xff, 0x12);
        p.button_pressed = QColor(0xff, 0xff, 0xff, 0x26);
        p.row_hover = QColor(0x39, 0x3b, 0x40);
        p.separator = QColor(0x40, 0x40, 0x40);
        p.divider = QColor(0x51, 0x51, 0x51);
        p.text = QColor(0xbb, 0xbb, 0xbb);
        p.text_muted = QColor(0x9d, 0xa0, 0xa8);
        p.text_disabled = QColor(0x5a, 0x5d, 0x63);
        p.accelerator = QColor(0x6f, 0x73, 0x7a);
        p.icon = QColor(0xce, 0xd0, 0xd6);
        p.accent = QColor(0x36, 0x58, 0x80);
        p.link = QColor(0x58, 0x9d, 0xf6);
        p.badge = QColor(0xdb, 0x5c, 0x5c);
        p.error = QColor(0xff, 0x6b, 0x68);
        p.warning = QColor(0xbe, 0x91, 0x17);
        p.selection = QColor(0x30, 0x4c, 0x80);
        p.selection_idle = QColor(0x47, 0x4a, 0x4d);
        p.menu_bg = QColor(0x33, 0x33, 0x33);
        p.menu_border = QColor(0x47, 0x47, 0x47);
        p.field_border = QColor(0x5c, 0x5c, 0x5c);
        p.tooltip_bg = QColor(0x4b, 0x4d, 0x4d);
        p.tooltip_text = QColor(0xbf, 0xbf, 0xbf);
        p.tooltip_border = QColor(0x61, 0x61, 0x61);
        p.tab_selected = QColor(0x2e, 0x43, 0x6e);
        p.tab_selected_border = QColor(0x35, 0x53, 0x8f);
        p.banner_bg = QColor(0x25, 0x32, 0x4d);
        p.banner_border = QColor(0x35, 0x53, 0x8f);
        p.success = QColor(0x5f, 0xb8, 0x65);
        p.header_bg = QColor(0x3c, 0x3f, 0x41);
        p.header_text = QColor(0xbb, 0xbb, 0xbb);
        p.run_widget_fg = QColor(0xbb, 0xbb, 0xbb);
        p.run_widget_icon = QColor(0xdf, 0xe1, 0xe5);
        p.run_widget_run = QColor(0x5f, 0xad, 0x65);
        p.editor_bg = QColor(0x2b, 0x2b, 0x2b);
        p.editor_text = QColor(0xa9, 0xb7, 0xc6);
        p.line_number = QColor(0x60, 0x63, 0x66);
        p.line_number_cur = QColor(0xa4, 0xa3, 0xa3);
        p.current_line = QColor(0x32, 0x32, 0x32);
        p.caret = QColor(0xbb, 0xbb, 0xbb);
        p.whitespace = QColor(0x60, 0x60, 0x60);
        p.usage_bg = QColor(0x34, 0x41, 0x34);
        p.usage_stripe = QColor(0x03, 0x6b, 0x13);
        p.search_bg = QColor(0x15, 0x52, 0x21);
        p.error_stripe = QColor(0x9e, 0x29, 0x27);
        p.warning_stripe = QColor(0xbe, 0x91, 0x17);
        p.syn_keyword = QColor(0xcc, 0x78, 0x32);
        p.syn_string = QColor(0x6a, 0x87, 0x59);
        p.syn_number = QColor(0x68, 0x97, 0xbb);
        p.syn_comment = QColor(0x80, 0x80, 0x80);
        p.syn_doc = QColor(0x62, 0x97, 0x55);
        p.syn_doc_tag = QColor(0x62, 0x97, 0x55);
        p.syn_preproc = QColor(0xbb, 0xb5, 0x29);
        p.syn_type = QColor(0x50, 0x78, 0x74);
        p.syn_function = QColor(0xff, 0xc6, 0x6d);
        p.vcs_modified = QColor(0x68, 0x97, 0xbb);
        p.vcs_added = QColor(0x62, 0x97, 0x55);
        p.vcs_deleted = QColor(0x6c, 0x6c, 0x6c);
        p.vcs_unknown = QColor(0xd1, 0x67, 0x5a);
        p.vcs_ignored = QColor(0x84, 0x85, 0x04);
        p.vcs_merged = QColor(0x98, 0x76, 0xaa);
        break;
    case e_theme::dark:
        p.dark = true;
        p.islands = false;
        p.window_bg = QColor(0x2b, 0x2d, 0x30);
        p.island_bg = QColor(0x2b, 0x2d, 0x30);
        p.button_bg = QColor(0x2b, 0x2d, 0x30);
        p.button_hover = QColor(0xff, 0xff, 0xff, 0x16);
        p.button_pressed = QColor(0xff, 0xff, 0xff, 0x26);
        p.row_hover = QColor(0x39, 0x3b, 0x40);
        p.separator = QColor(0x39, 0x3b, 0x40);
        p.divider = QColor(0x1e, 0x1f, 0x22);
        p.text = QColor(0xdf, 0xe1, 0xe5);
        p.text_muted = QColor(0x9d, 0xa0, 0xa8);
        p.text_disabled = QColor(0x5a, 0x5d, 0x63);
        p.accelerator = QColor(0x6f, 0x73, 0x7a);
        p.icon = QColor(0xce, 0xd0, 0xd6);
        p.accent = QColor(0x35, 0x74, 0xf0);
        p.link = QColor(0x6b, 0x9b, 0xfa);
        p.badge = QColor(0xdb, 0x5c, 0x5c);
        p.selection = QColor(0x2e, 0x43, 0x6e);
        p.selection_idle = QColor(0x43, 0x45, 0x4a);
        p.menu_bg = QColor(0x2b, 0x2d, 0x30);
        p.menu_border = QColor(0x43, 0x45, 0x4a);
        p.field_border = QColor(0x4e, 0x51, 0x57);
        p.tooltip_bg = QColor(0x39, 0x3b, 0x40);
        p.tooltip_text = QColor(0xf0, 0xf1, 0xf2);
        p.tooltip_border = QColor(0x43, 0x45, 0x4a);
        p.tab_selected = QColor(0x2e, 0x43, 0x6e);
        p.tab_selected_border = QColor(0x35, 0x53, 0x8f);
        p.banner_bg = QColor(0x25, 0x32, 0x4d);
        p.banner_border = QColor(0x35, 0x53, 0x8f);
        p.success = QColor(0x5f, 0xb8, 0x65);
        p.header_bg = QColor(0x2b, 0x2d, 0x30);
        p.header_text = QColor(0xdf, 0xe1, 0xe5);
        p.run_widget_fg = QColor(0xdf, 0xe1, 0xe5);
        p.run_widget_icon = QColor(0xdf, 0xe1, 0xe5);
        p.run_widget_run = QColor(0x5f, 0xad, 0x65);
        p.editor_bg = QColor(0x1e, 0x1f, 0x22);
        p.current_line = QColor(0x26, 0x28, 0x2e);
        break;
    case e_theme::light:
        p.dark = false;
        p.islands = false;
        p.window_bg = QColor(0xf7, 0xf8, 0xfa);
        p.island_bg = QColor(0xf7, 0xf8, 0xfa);
        p.button_bg = QColor(0xf7, 0xf8, 0xfa);
        p.button_hover = QColor(0x00, 0x00, 0x00, 0x12);
        p.button_pressed = QColor(0x00, 0x00, 0x00, 0x1d);
        p.row_hover = QColor(0xed, 0xf3, 0xff);
        p.separator = QColor(0xeb, 0xec, 0xf0);
        p.divider = QColor(0xeb, 0xec, 0xf0);
        p.text = QColor(0x00, 0x00, 0x00);
        p.text_muted = QColor(0x6c, 0x70, 0x7e);
        p.text_disabled = QColor(0xa8, 0xad, 0xbd);
        p.accelerator = QColor(0x81, 0x85, 0x94);
        p.icon = QColor(0x6c, 0x70, 0x7e);
        p.accent = QColor(0x35, 0x74, 0xf0);
        p.link = QColor(0x31, 0x5f, 0xbd);
        p.badge = QColor(0xdb, 0x3b, 0x4b);
        p.error = QColor(0x7f, 0x00, 0x00);
        p.warning = QColor(0xf2, 0xbf, 0x57);
        p.selection = QColor(0xd4, 0xe2, 0xff);
        p.selection_idle = QColor(0xdf, 0xe1, 0xe5);
        p.menu_bg = QColor(0xff, 0xff, 0xff);
        p.menu_border = QColor(0xb9, 0xbd, 0xc9);
        p.field_border = QColor(0xc9, 0xcc, 0xd6);
        p.tooltip_bg = QColor(0x27, 0x28, 0x2e);
        p.tooltip_text = QColor(0xff, 0xff, 0xff);
        p.tooltip_border = QColor(0x27, 0x28, 0x2e);
        p.tab_selected = QColor(0xd4, 0xe2, 0xff);
        p.tab_selected_border = QColor(0xd4, 0xe2, 0xff);
        p.banner_bg = QColor(0xf5, 0xf8, 0xfe);
        p.banner_border = QColor(0xc2, 0xd6, 0xfc);
        p.success = QColor(0x20, 0x8a, 0x3c);
        p.header_bg = QColor(0x27, 0x28, 0x2e);
        p.header_text = QColor(0xeb, 0xec, 0xf0);
        p.run_widget_fg = QColor(0xeb, 0xec, 0xf0);
        p.run_widget_icon = QColor(0xeb, 0xec, 0xf0);
        p.run_widget_run = QColor(0x5f, 0xad, 0x65);
        p.editor_bg = QColor(0xff, 0xff, 0xff);
        p.editor_text = QColor(0x08, 0x08, 0x08);
        p.line_number = QColor(0xae, 0xb3, 0xc2);
        p.line_number_cur = QColor(0x76, 0x7a, 0x8a);
        p.current_line = QColor(0xf5, 0xf8, 0xfe);
        p.text_selection = QColor(0xa6, 0xd2, 0xff);
        p.caret = QColor(0x00, 0x00, 0x00);
        p.whitespace = QColor(0xad, 0xad, 0xad);
        p.usage_bg = QColor(0xed, 0xeb, 0xfc);
        p.usage_stripe = QColor(0xd0, 0xa1, 0xff);
        p.search_bg = QColor(0xcc, 0xcc, 0xff);
        p.error_stripe = QColor(0xcf, 0x5b, 0x56);
        p.warning_stripe = QColor(0xf2, 0xbf, 0x57);
        p.diff_added_bg = QColor(0xbe, 0xe6, 0xbe);
        p.diff_deleted_bg = QColor(0xd6, 0xd6, 0xd6);
        p.syn_keyword = QColor(0x00, 0x33, 0xb3);
        p.syn_string = QColor(0x06, 0x7d, 0x17);
        p.syn_number = QColor(0x17, 0x50, 0xeb);
        p.syn_comment = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc_tag = QColor(0x8c, 0x8c, 0x8c);
        p.syn_preproc = QColor(0x9e, 0x88, 0x0d);
        p.syn_type = QColor(0x00, 0x7e, 0x8a);
        p.syn_function = QColor(0x00, 0x62, 0x7a);
        p.syn_macro = QColor(0x1f, 0x54, 0x2e);
        p.vcs_modified = QColor(0x00, 0x33, 0xb3);
        p.vcs_added = QColor(0x06, 0x7d, 0x17);
        p.vcs_deleted = QColor(0x6c, 0x70, 0x7e);
        p.vcs_unknown = QColor(0xb2, 0x32, 0x47);
        p.vcs_ignored = QColor(0x8c, 0x4f, 0x00);
        p.vcs_merged = QColor(0x64, 0x3c, 0xb8);
        break;
    case e_theme::light_with_light_header:
        p.dark = false;
        p.islands = false;
        p.window_bg = QColor(0xf7, 0xf8, 0xfa);
        p.island_bg = QColor(0xf7, 0xf8, 0xfa);
        p.button_bg = QColor(0xf7, 0xf8, 0xfa);
        p.button_hover = QColor(0x00, 0x00, 0x00, 0x12);
        p.button_pressed = QColor(0x00, 0x00, 0x00, 0x1d);
        p.row_hover = QColor(0xed, 0xf3, 0xff);
        p.separator = QColor(0xeb, 0xec, 0xf0);
        p.divider = QColor(0xeb, 0xec, 0xf0);
        p.text = QColor(0x00, 0x00, 0x00);
        p.text_muted = QColor(0x6c, 0x70, 0x7e);
        p.text_disabled = QColor(0xa8, 0xad, 0xbd);
        p.accelerator = QColor(0x81, 0x85, 0x94);
        p.icon = QColor(0x6c, 0x70, 0x7e);
        p.accent = QColor(0x35, 0x74, 0xf0);
        p.link = QColor(0x31, 0x5f, 0xbd);
        p.badge = QColor(0xdb, 0x3b, 0x4b);
        p.error = QColor(0x7f, 0x00, 0x00);
        p.warning = QColor(0xf2, 0xbf, 0x57);
        p.selection = QColor(0xd4, 0xe2, 0xff);
        p.selection_idle = QColor(0xdf, 0xe1, 0xe5);
        p.menu_bg = QColor(0xff, 0xff, 0xff);
        p.menu_border = QColor(0xb9, 0xbd, 0xc9);
        p.field_border = QColor(0xc9, 0xcc, 0xd6);
        p.tooltip_bg = QColor(0xff, 0xff, 0xff);
        p.tooltip_text = QColor(0x00, 0x00, 0x00);
        p.tooltip_border = QColor(0xdf, 0xe1, 0xe5);
        p.tab_selected = QColor(0xd4, 0xe2, 0xff);
        p.tab_selected_border = QColor(0xd4, 0xe2, 0xff);
        p.banner_bg = QColor(0xf5, 0xf8, 0xfe);
        p.banner_border = QColor(0xc2, 0xd6, 0xfc);
        p.success = QColor(0x20, 0x8a, 0x3c);
        p.header_bg = QColor(0xf7, 0xf8, 0xfa);
        p.header_text = QColor(0x00, 0x00, 0x00);
        p.run_widget_fg = QColor(0x00, 0x00, 0x00);
        p.run_widget_icon = QColor(0x6c, 0x70, 0x7e);
        p.run_widget_run = QColor(0x36, 0x96, 0x50);
        p.editor_bg = QColor(0xff, 0xff, 0xff);
        p.editor_text = QColor(0x08, 0x08, 0x08);
        p.line_number = QColor(0xae, 0xb3, 0xc2);
        p.line_number_cur = QColor(0x76, 0x7a, 0x8a);
        p.current_line = QColor(0xf5, 0xf8, 0xfe);
        p.text_selection = QColor(0xa6, 0xd2, 0xff);
        p.caret = QColor(0x00, 0x00, 0x00);
        p.whitespace = QColor(0xad, 0xad, 0xad);
        p.usage_bg = QColor(0xed, 0xeb, 0xfc);
        p.usage_stripe = QColor(0xd0, 0xa1, 0xff);
        p.search_bg = QColor(0xcc, 0xcc, 0xff);
        p.error_stripe = QColor(0xcf, 0x5b, 0x56);
        p.warning_stripe = QColor(0xf2, 0xbf, 0x57);
        p.diff_added_bg = QColor(0xbe, 0xe6, 0xbe);
        p.diff_deleted_bg = QColor(0xd6, 0xd6, 0xd6);
        p.syn_keyword = QColor(0x00, 0x33, 0xb3);
        p.syn_string = QColor(0x06, 0x7d, 0x17);
        p.syn_number = QColor(0x17, 0x50, 0xeb);
        p.syn_comment = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc_tag = QColor(0x8c, 0x8c, 0x8c);
        p.syn_preproc = QColor(0x9e, 0x88, 0x0d);
        p.syn_type = QColor(0x00, 0x7e, 0x8a);
        p.syn_function = QColor(0x00, 0x62, 0x7a);
        p.syn_macro = QColor(0x1f, 0x54, 0x2e);
        p.vcs_modified = QColor(0x00, 0x33, 0xb3);
        p.vcs_added = QColor(0x06, 0x7d, 0x17);
        p.vcs_deleted = QColor(0x6c, 0x70, 0x7e);
        p.vcs_unknown = QColor(0xb2, 0x32, 0x47);
        p.vcs_ignored = QColor(0x8c, 0x4f, 0x00);
        p.vcs_merged = QColor(0x64, 0x3c, 0xb8);
        break;
    case e_theme::darcula:
        p.dark = true;
        p.islands = false;
        p.window_bg = QColor(0x3c, 0x3f, 0x41);
        p.island_bg = QColor(0x3c, 0x3f, 0x41);
        p.button_bg = QColor(0x3c, 0x3f, 0x41);
        p.button_hover = QColor(0x4c, 0x50, 0x52);
        p.button_pressed = QColor(0x5c, 0x61, 0x64);
        p.separator = QColor(0x51, 0x51, 0x51);
        p.divider = QColor(0x32, 0x32, 0x32);
        p.text = QColor(0xbb, 0xbb, 0xbb);
        p.text_muted = QColor(0xbb, 0xbb, 0xbb);
        p.text_disabled = QColor(0x77, 0x77, 0x77);
        p.accelerator = QColor(0xbc, 0xbc, 0xbc);
        p.icon = QColor(0xaf, 0xb1, 0xb3);
        p.accent = QColor(0x36, 0x58, 0x80);
        p.link = QColor(0x58, 0x9d, 0xf6);
        p.badge = QColor(0xdb, 0x5c, 0x5c);
        p.error = QColor(0xff, 0x6b, 0x68);
        p.warning = QColor(0xbe, 0x91, 0x17);
        p.selection = QColor(0x2f, 0x65, 0xca);
        p.selection_idle = QColor(0x0d, 0x29, 0x3e);
        p.menu_bg = QColor(0x3c, 0x3f, 0x41);
        p.menu_border = QColor(0x61, 0x61, 0x61);
        p.field_border = QColor(0x64, 0x64, 0x64);
        p.tooltip_bg = QColor(0x4b, 0x4d, 0x4d);
        p.tooltip_text = QColor(0xbf, 0xbf, 0xbf);
        p.tooltip_border = QColor(0x61, 0x61, 0x61);
        p.tab_selected = QColor(0x55, 0x5a, 0x5e);
        p.tab_selected_border = QColor(0x3d, 0x4b, 0x5c);
        p.banner_bg = QColor(0x25, 0x32, 0x4d);
        p.banner_border = QColor(0x35, 0x53, 0x8f);
        p.success = QColor(0x5f, 0xb8, 0x65);
        p.header_bg = QColor(0x3c, 0x3f, 0x41);
        p.header_text = QColor(0xbb, 0xbb, 0xbb);
        p.run_widget_fg = QColor(0xbb, 0xbb, 0xbb);
        p.run_widget_icon = QColor(0xbb, 0xbb, 0xbb);
        p.run_widget_run = QColor(0x5f, 0xad, 0x65);
        p.editor_bg = QColor(0x2b, 0x2b, 0x2b);
        p.editor_text = QColor(0xa9, 0xb7, 0xc6);
        p.line_number = QColor(0x60, 0x63, 0x66);
        p.line_number_cur = QColor(0xa4, 0xa3, 0xa3);
        p.current_line = QColor(0x32, 0x32, 0x32);
        p.caret = QColor(0xbb, 0xbb, 0xbb);
        p.whitespace = QColor(0x60, 0x60, 0x60);
        p.usage_bg = QColor(0x34, 0x41, 0x34);
        p.usage_stripe = QColor(0x03, 0x6b, 0x13);
        p.search_bg = QColor(0x15, 0x52, 0x21);
        p.error_stripe = QColor(0x9e, 0x29, 0x27);
        p.warning_stripe = QColor(0xbe, 0x91, 0x17);
        p.syn_keyword = QColor(0xcc, 0x78, 0x32);
        p.syn_string = QColor(0x6a, 0x87, 0x59);
        p.syn_number = QColor(0x68, 0x97, 0xbb);
        p.syn_comment = QColor(0x80, 0x80, 0x80);
        p.syn_doc = QColor(0x62, 0x97, 0x55);
        p.syn_doc_tag = QColor(0x62, 0x97, 0x55);
        p.syn_preproc = QColor(0xbb, 0xb5, 0x29);
        p.syn_type = QColor(0x50, 0x78, 0x74);
        p.syn_function = QColor(0xff, 0xc6, 0x6d);
        p.vcs_modified = QColor(0x68, 0x97, 0xbb);
        p.vcs_added = QColor(0x62, 0x97, 0x55);
        p.vcs_deleted = QColor(0x6c, 0x6c, 0x6c);
        p.vcs_unknown = QColor(0xd1, 0x67, 0x5a);
        p.vcs_ignored = QColor(0x84, 0x85, 0x04);
        p.vcs_merged = QColor(0x98, 0x76, 0xaa);
        break;
    case e_theme::intellij_light:
        p.dark = false;
        p.islands = false;
        p.window_bg = QColor(0xf2, 0xf2, 0xf2);
        p.island_bg = QColor(0xff, 0xff, 0xff);
        p.button_bg = QColor(0xf2, 0xf2, 0xf2);
        p.button_hover = QColor(0xdf, 0xdf, 0xdf);
        p.button_pressed = QColor(0xd1, 0xd1, 0xd1);
        p.row_hover = QColor(0xed, 0xf5, 0xfc);
        p.separator = QColor(0xd1, 0xd1, 0xd1);
        p.divider = QColor(0xd1, 0xd1, 0xd1);
        p.text = QColor(0x00, 0x00, 0x00);
        p.text_muted = QColor(0x00, 0x00, 0x00);
        p.text_disabled = QColor(0x8c, 0x8c, 0x8c);
        p.accelerator = QColor(0x80, 0x80, 0x80);
        p.icon = QColor(0x6e, 0x6e, 0x6e);
        p.accent = QColor(0x52, 0x8c, 0xc7);
        p.link = QColor(0x24, 0x70, 0xb3);
        p.badge = QColor(0xc7, 0x22, 0x2d);
        p.error = QColor(0x7f, 0x00, 0x00);
        p.warning = QColor(0xeb, 0xc7, 0x00);
        p.selection = QColor(0x26, 0x75, 0xbf);
        p.selection_idle = QColor(0xd5, 0xd5, 0xd5);
        p.menu_bg = QColor(0xf2, 0xf2, 0xf2);
        p.menu_border = QColor(0xab, 0xab, 0xab);
        p.field_border = QColor(0xc4, 0xc4, 0xc4);
        p.tooltip_bg = QColor(0xf7, 0xf7, 0xf7);
        p.tooltip_text = QColor(0x00, 0x00, 0x00);
        p.tooltip_border = QColor(0xab, 0xab, 0xab);
        p.tab_selected = QColor(0xdf, 0xdf, 0xdf);
        p.tab_selected_border = QColor(0xda, 0xe4, 0xed);
        p.banner_bg = QColor(0xf5, 0xf8, 0xfe);
        p.banner_border = QColor(0xc2, 0xd6, 0xfc);
        p.success = QColor(0x20, 0x8a, 0x3c);
        p.header_bg = QColor(0xf2, 0xf2, 0xf2);
        p.header_text = QColor(0x00, 0x00, 0x00);
        p.run_widget_fg = QColor(0x00, 0x00, 0x00);
        p.run_widget_icon = QColor(0x00, 0x00, 0x00);
        p.run_widget_run = QColor(0x5f, 0xad, 0x65);
        p.editor_bg = QColor(0xff, 0xff, 0xff);
        p.editor_text = QColor(0x08, 0x08, 0x08);
        p.line_number = QColor(0xad, 0xad, 0xad);
        p.line_number_cur = QColor(0x76, 0x7a, 0x8a);
        p.current_line = QColor(0xfc, 0xfa, 0xed);
        p.text_selection = QColor(0xa6, 0xd2, 0xff);
        p.caret = QColor(0x00, 0x00, 0x00);
        p.whitespace = QColor(0xad, 0xad, 0xad);
        p.usage_bg = QColor(0xed, 0xeb, 0xfc);
        p.usage_stripe = QColor(0xd0, 0xa1, 0xff);
        p.search_bg = QColor(0xcc, 0xcc, 0xff);
        p.error_stripe = QColor(0xcf, 0x5b, 0x56);
        p.warning_stripe = QColor(0xeb, 0xc7, 0x00);
        p.diff_added_bg = QColor(0xbe, 0xe6, 0xbe);
        p.diff_deleted_bg = QColor(0xd6, 0xd6, 0xd6);
        p.syn_keyword = QColor(0x00, 0x33, 0xb3);
        p.syn_string = QColor(0x06, 0x7d, 0x17);
        p.syn_number = QColor(0x17, 0x50, 0xeb);
        p.syn_comment = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc = QColor(0x8c, 0x8c, 0x8c);
        p.syn_doc_tag = QColor(0x8c, 0x8c, 0x8c);
        p.syn_preproc = QColor(0x9e, 0x88, 0x0d);
        p.syn_type = QColor(0x00, 0x7e, 0x8a);
        p.syn_function = QColor(0x00, 0x62, 0x7a);
        p.syn_macro = QColor(0x1f, 0x54, 0x2e);
        p.vcs_modified = QColor(0x00, 0x32, 0xa0);
        p.vcs_added = QColor(0x0a, 0x77, 0x00);
        p.vcs_deleted = QColor(0x61, 0x61, 0x61);
        p.vcs_unknown = QColor(0x99, 0x33, 0x00);
        p.vcs_ignored = QColor(0x72, 0x72, 0x38);
        p.vcs_merged = QColor(0x75, 0x03, 0xdc);
        break;
    case e_theme::high_contrast:
        p.dark = true;
        p.island_radius = 0;                        // Island.arc 0.
        p.island_border = QColor(0xc4, 0xc4, 0xc4); // Island.borderColor ("*.borderColor").
        p.window_bg = QColor(0x00, 0x00, 0x00);
        p.island_bg = QColor(0x00, 0x00, 0x00);
        p.button_bg = QColor(0x00, 0x00, 0x00);
        p.button_hover = QColor(0x00, 0x00, 0x00);
        p.button_pressed = QColor(0x00, 0x00, 0x00);
        p.separator = QColor(0x00, 0x00, 0x00);
        p.divider = QColor(0xc4, 0xc4, 0xc4);
        p.text = QColor(0xff, 0xff, 0xff);
        p.text_muted = QColor(0xff, 0xff, 0xff);
        p.text_disabled = QColor(0xe0, 0x86, 0x1f);
        p.accelerator = QColor(0xe6, 0xe6, 0xe6);
        p.icon = QColor(0xce, 0xd0, 0xd6);
        p.accent = QColor(0x1a, 0xeb, 0xff);
        p.link = QColor(0xd2, 0xf5, 0x3c);
        p.badge = QColor(0xfa, 0x32, 0x32);
        p.error = QColor(0xf2, 0x49, 0x5a);
        p.warning = QColor(0xff, 0xb3, 0x00);
        p.selection = QColor(0x33, 0x33, 0xff);
        p.selection_idle = QColor(0x42, 0x42, 0x4f);
        p.menu_bg = QColor(0x00, 0x00, 0x00);
        p.menu_border = QColor(0xc4, 0xc4, 0xc4);
        p.field_border = QColor(0xc4, 0xc4, 0xc4);
        p.tooltip_bg = QColor(0x45, 0x00, 0x73);
        p.tooltip_text = QColor(0xff, 0xff, 0xff);
        p.tooltip_border = QColor(0xc4, 0xc4, 0xc4);
        p.tab_selected = QColor(0x33, 0x33, 0xff);
        p.tab_selected_border = QColor(0x0f, 0x67, 0x80);
        p.banner_bg = QColor(0x45, 0x00, 0x73);
        p.banner_border = QColor(0xe6, 0xe6, 0xe6);
        p.success = QColor(0x50, 0xa6, 0x61);
        p.header_bg = QColor(0x00, 0x00, 0x00);
        p.header_text = QColor(0xff, 0xff, 0xff);
        p.run_widget_fg = QColor(0xff, 0xff, 0xff);
        p.editor_bg = QColor(0x00, 0x00, 0x00);
        p.editor_text = QColor(0xeb, 0xeb, 0xeb);
        p.line_number = QColor(0x99, 0x99, 0x99);
        p.line_number_cur = QColor(0xff, 0xff, 0xff);
        p.current_line = QColor(0x00, 0x00, 0x66);
        p.text_selection = QColor(0x00, 0x62, 0x80);
        p.caret = QColor(0xff, 0xff, 0xff);
        p.whitespace = QColor(0xff, 0xff, 0xff);
        p.usage_bg = QColor(0x00, 0x3b, 0x0a);
        p.usage_stripe = QColor(0x00, 0x8c, 0x1a);
        p.search_bg = QColor(0x00, 0x61, 0x12);
        p.error_stripe = QColor(0xff, 0x0d, 0x25);
        p.warning_stripe = QColor(0xff, 0xb3, 0x00);
        p.diff_added_bg = QColor(0x00, 0x40, 0x0f);
        p.diff_deleted_bg = QColor(0x4d, 0x2e, 0x08);
        p.syn_keyword = QColor(0xed, 0x86, 0x4a);
        p.syn_string = QColor(0x54, 0xb3, 0x3e);
        p.syn_number = QColor(0x33, 0xcc, 0xff);
        p.syn_comment = QColor(0x7e, 0xc3, 0xe6);
        p.syn_doc = QColor(0x49, 0x99, 0x36);
        p.syn_doc_tag = QColor(0x49, 0x99, 0x36);
        p.syn_preproc = QColor(0xa9, 0xb8, 0x37);
        p.syn_type = QColor(0x37, 0xcc, 0xcc);
        p.syn_function = QColor(0xff, 0xcf, 0x40);
        p.syn_macro = QColor(0xed, 0x94, 0xff);
        p.vcs_modified = QColor(0x4f, 0xf0, 0xff);
        p.vcs_added = QColor(0x62, 0xcc, 0x47);
        p.vcs_deleted = QColor(0xed, 0x86, 0x4a);
        p.vcs_unknown = QColor(0xd1, 0x67, 0x5a);
        p.vcs_ignored = QColor(0xa9, 0xb8, 0x37);
        p.vcs_merged = QColor(0xed, 0x94, 0xff);
        break;
    }
    // Coverage line markers from each theme's editor scheme: Islands Dark / Dark use IslandSchemeDark and
    // expUI_darkScheme, the light themes inherit the Default scheme, the Darcula themes the Darcula scheme and High
    // Contrast its own highContrastScheme.
    switch (theme)
    {
    case e_theme::islands_light:
    case e_theme::light:
    case e_theme::light_with_light_header:
    case e_theme::intellij_light:
        p.coverage_full = QColor(0xcc, 0xff, 0xcc);
        p.coverage_partial = QColor(0xff, 0xff, 0xcc);
        p.coverage_none = QColor(0xff, 0xcc, 0xcc);
        // The expUI_light VersionControl.* values.
        p.log_head = QColor(0xff, 0xaf, 0x0f);
        p.log_local = QColor(0x36, 0x96, 0x50);
        p.log_remote = QColor(0x83, 0x4d, 0xf0);
        p.log_tag = QColor(0x6c, 0x70, 0x7e);
        p.log_reference_text = QColor(0x6c, 0x70, 0x7e);
        p.log_current_branch_bg = QColor(0xed, 0xf3, 0xff);
        p.log_hover = QColor(0xe9, 0xea, 0xec);
        p.log_graph_brightness = 0.7;
        if (theme == e_theme::intellij_light)
        {
            // The classic Light theme sets no VersionControl.* keys, so the reference code defaults apply.
            p.log_head = QColor(0xff, 0xd1, 0x00);
            p.log_local = QColor(0x3c, 0xb4, 0x5c);
            p.log_remote = QColor(0x9f, 0x79, 0xb5);
            p.log_tag = QColor(0x7a, 0x7a, 0x7a);
            p.log_reference_text = QColor(0x7a, 0x7a, 0x7a);
            p.log_current_branch_bg = QColor(0xe4, 0xfa, 0xff);
            p.log_hover = QColor(0xc3, 0xd2, 0xe3, 0x66);
            p.log_graph_saturation = 0.4;
            p.log_graph_brightness = 0.65;
        }
        break;
    case e_theme::islands_darcula:
    case e_theme::darcula:
        p.coverage_full = QColor(0x48, 0x58, 0x48);
        p.coverage_partial = QColor(0x80, 0x80, 0x5a);
        p.coverage_none = QColor(0x71, 0x53, 0x53);
        if (theme == e_theme::islands_darcula)
        {
            // Islands Darcula inherits the expUI_dark VersionControl.* values.
            p.log_current_branch_bg = QColor(0x28, 0x30, 0x44);
        }
        else
        {
            set_classic_dark_log_colors(p);
        }
        break;
    case e_theme::high_contrast:
        p.coverage_full = QColor(0x40, 0x80, 0x40);
        p.coverage_partial = QColor(0x80, 0x62, 0x26);
        p.coverage_none = QColor(0x99, 0x36, 0x36);
        set_classic_dark_log_colors(p);
        break;
    case e_theme::dark:
        // The expUI_dark VersionControl.* values; only the current branch background differs from Islands Dark.
        p.log_current_branch_bg = QColor(0x28, 0x30, 0x44);
        break;
    default:
        break;
    }
    return p;
}

e_theme theme_from_id(const QString& id)
{
    for (const theme_info_t& info : themes())
    {
        if (id.compare(info.id, Qt::CaseInsensitive) == 0 || id.compare(info.name, Qt::CaseInsensitive) == 0)
        {
            return info.theme;
        }
    }
    return e_theme::islands_dark;
}

e_theme active_theme()
{
    return active_theme_ref();
}

e_theme stored_theme()
{
    return theme_from_id(
        QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")).value(QLatin1String(k_theme_key)).toString());
}

void apply_theme(e_theme theme, bool store)
{
    if (store)
    {
        for (const theme_info_t& info : themes())
        {
            if (info.theme == theme)
            {
                QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"))
                    .setValue(QLatin1String(k_theme_key), info.name);
            }
        }
    }
    active_palette() = make_palette(theme);
    header_palette() = make_header_palette(active_palette());
    active_theme_ref() = theme;
    ++generation_ref();

    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!app)
    {
        return;
    }
    // Freeze painting while every widget rebuilds its theme-dependent state; one repaint follows at the end.
    // Hidden top-level widgets (detached settings pages, menus, popups) are marked unpolished instead of being
    // restyled now: Qt polishes them with the new style when they are shown, as on a fresh start.
    QList<QWidget*> frozen;
    QList<QWidget*> skipped;
    for (QWidget* top : QApplication::topLevelWidgets())
    {
        if (!top->isVisible())
        {
            defer_polish(top, skipped);
        }
        else if (top->updatesEnabled())
        {
            top->setUpdatesEnabled(false);
            frozen.append(top);
        }
    }
    QApplication::setPalette(make_qt_palette(active_palette()));
    {
        // Dropping the old style sheet is only the way to a fresh style sheet style; Qt would restyle every widget
        // with the plain style in between. Shielding all widgets the same way as the hidden ones skips that pass.
        QList<QWidget*> polished;
        QList<QWidget*> shielded;
        for (QWidget* top : frozen)
        {
            collect_polished(top, polished);
            defer_polish(top, shielded);
        }
        app->setStyleSheet(QString());
        for (QWidget* widget : shielded)
        {
            widget->setAttribute(Qt::WA_SetStyle, false);
        }
        for (QWidget* widget : polished)
        {
            widget->setAttribute(Qt::WA_WState_Polished, true);
        }
    }
    app->setStyleSheet(build_style_sheet());
    // Item colours set with set_themed_foreground() follow the new palette.
    QSet<QAbstractItemModel*> models;
    for (QWidget* widget : QApplication::allWidgets())
    {
        if (auto* view = qobject_cast<QAbstractItemView*>(widget); view && view->model())
        {
            models.insert(view->model());
        }
    }
    for (QAbstractItemModel* model : std::as_const(models))
    {
        refresh_themed_items(*model, QModelIndex());
    }
    // Widgets rebuild their local style sheets, palettes, icons and cached pixmaps (see on_theme_changed()).
    emit c_theme_notifier::instance() -> theme_changed();
    for (QWidget* widget : skipped)
    {
        widget->setAttribute(Qt::WA_SetStyle, false);
    }
    for (QWidget* top : frozen)
    {
        top->setUpdatesEnabled(true);
    }
}

void load_fonts()
{
    for (const char* path : { ":/fonts/Inter-Regular.otf", ":/fonts/Inter-SemiBold.otf",
                              ":/fonts/JetBrainsMono-Regular.ttf", ":/fonts/JetBrainsMono-Bold.ttf" })
    {
        QFontDatabase::addApplicationFont(QString::fromLatin1(path));
    }
}

QFont ui_font()
{
    // Inter 13 px without hinting. The reference uses subpixel anti-aliasing with a contrast gamma on Linux, which
    // draws light text thinner; Qt gets no subpixel layout on Wayland and blends grey-scale glyphs linearly.
    QFont font(QStringLiteral("Inter"));
    font.setPixelSize(13);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setStyleStrategy(QFont::StyleStrategy(QFont::NoSubpixelAntialias | QFont::PreferAntialias));
    return font;
}

QFont editor_font()
{
    QFont font(QStringLiteral("JetBrains Mono"));
    font.setPixelSize(13);
    font.setStyleHint(QFont::Monospace);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setStyleStrategy(QFont::StyleStrategy(QFont::NoSubpixelAntialias | QFont::PreferAntialias));
    // IntelliJ has "Enable ligatures" off by default: "->" stays two characters.
    font.setFeature(QFont::Tag("calt"), 0);
    font.setFeature(QFont::Tag("liga"), 0);
    // Java2D (IntelliJ) lays out the editor with integer glyph advances: JetBrains Mono 13 px is 8 px per
    // character there, 7.8 px in Qt. Letter spacing closes the gap so columns line up exactly.
    const qreal advance = QFontMetricsF(font).horizontalAdvance(QLatin1Char('m'));
    font.setLetterSpacing(QFont::AbsoluteSpacing, qRound(advance) - advance);
    return font;
}

QString build_style_sheet()
{
    const palette_t& p = get_palette();

    // Named tokens ({accent}, {text} …) are replaced below; this avoids QString::arg() numbering pitfalls.
    QString css = QStringLiteral(R"(
QWidget { color: {text}; }
QToolTip { background: {tooltip_bg}; color: {tooltip_text}; border: 1px solid {tooltip_border}; padding: 6px; border-radius: 3px; }

QMenuBar { background: transparent; spacing: 2px; }
QMenuBar::item { padding: 6px 6px; border-radius: 5px; background: transparent; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: {button_hover}; }


QTreeView, QListView { background: {island_bg}; border: none; outline: 0; show-decoration-selected: 1; }
QTreeView::item, QListView::item { height: 24px; border-radius: 4px; }
QTreeView::item { border-radius: 0px; }
QTreeView::item:selected:active, QListView::item:selected:active { background: {selection}; }
QTreeView::item:selected:!active, QListView::item:selected:!active { background: {selection_idle}; }
QListView::item:hover:!selected { background: {row_hover}; }
QTreeView::item:hover:!selected { background: {row_hover}; }
QTreeView::branch { background: transparent; }
QTreeView::branch:selected:active { background: {selection}; }
QTreeView::branch:selected:!active { background: {selection_idle}; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 0px; }
QScrollBar::handle:vertical { background: rgba(128,128,128,89); min-height: 30px; border-radius: 4px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0px; }
QScrollBar::handle:horizontal { background: rgba(128,128,128,89); min-width: 30px; border-radius: 4px; margin: 2px; }
QScrollBar::handle:hover { background: rgba(128,128,128,140); }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QLineEdit { background: {island_bg}; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 8px; min-height: 26px; selection-background-color: {selection}; }
QLineEdit:focus { border: 1px solid {accent}; }

QComboBox { background: {window_bg}; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 8px; min-height: 26px; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 28px; border: none; background: transparent; }
QComboBox::down-arrow { image: url(:/icons/chevron_down{icon_suffix}.svg); width: 16px; height: 16px; }
QComboBox::down-arrow:disabled { image: none; }
QComboBox QAbstractItemView::item { min-height: 26px; padding: 0px 8px; }
QSpinBox { background: {island_bg}; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 4px; min-height: 26px; }
QAbstractSpinBox[buttonSymbols="NoButtons"]::up-button, QAbstractSpinBox[buttonSymbols="NoButtons"]::down-button { subcontrol-origin: border; width: 0px; border: none; }
QComboBox QAbstractItemView { background: {menu_bg}; border: 1px solid {menu_border}; selection-background-color: {selection}; }

/* The check box / radio icons, cells and text gaps are painted by c_ide_style (no indicator rules here). */
QCheckBox:disabled, QRadioButton:disabled { color: {text_disabled}; }
QLineEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled, QLabel:disabled, QPlainTextEdit:disabled { color: {text_disabled}; }
QLineEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled { border-color: {menu_border}; background: transparent; }

QPushButton { background: transparent; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 14px; min-height: 26px; min-width: 72px; }
QPushButton:hover { background: {button_hover}; }
QPushButton:default { background: {accent}; border-color: {accent}; color: white; }
QTabWidget::pane { border: none; border-top: 1px solid {menu_border}; top: -1px; }
QTabBar::tab { background: transparent; border: none; border-bottom: 3px solid transparent; padding: 0px 10px; min-height: 37px; margin: 0px; }
QTabBar::tab:selected { border-bottom: 3px solid {accent}; }
QTabBar::tab:hover { background: {button_hover}; }
QPushButton:disabled { background: transparent; color: {text_disabled}; border-color: {menu_border}; }

QSplitter::handle { background: transparent; }
QPlainTextEdit { selection-background-color: {text_selection}; }
QLabel { background: transparent; }
)");
    const std::pair<const char*, QColor> tokens[] = { { "{window_bg}", p.window_bg },
                                                      { "{island_bg}", p.island_bg },
                                                      { "{text}", p.text },
                                                      { "{menu_bg}", p.menu_bg },
                                                      { "{menu_border}", p.menu_border },
                                                      { "{selection}", p.selection },
                                                      { "{text_disabled}", p.text_disabled },
                                                      { "{separator}", p.separator },
                                                      { "{text_muted}", p.text_muted },
                                                      { "{selection_idle}", p.selection_idle },
                                                      { "{field_border}", p.field_border },
                                                      { "{tooltip_bg}", p.tooltip_bg },
                                                      { "{tab_selected}", p.tab_selected },
                                                      { "{tab_selected_border}", p.tab_selected_border },
                                                      { "{accent}", p.accent },
                                                      { "{button_hover}", p.button_hover },
                                                      { "{row_hover}", p.row_hover },
                                                      { "{text_selection}", p.text_selection },
                                                      { "{tooltip_text}", p.tooltip_text },
                                                      { "{tooltip_border}", p.tooltip_border } };
    for (const auto& [token, color] : tokens)
    {
        css.replace(QLatin1String(token), css_colour(color));
    }
    css.replace(QLatin1String("{icon_suffix}"), p.dark ? QString() : QStringLiteral("_light"));
    // Islands leave 5 px gaps between the tool windows and the editor; the other themes let them touch and split
    // them by 1 px lines (ToolWindow.borderColor / Borders.color).
    css += p.islands ? QStringLiteral("QSplitter[island_gap=\"true\"] { qproperty-handleWidth: 5; }\n")
                     : QStringLiteral("QSplitter[island_gap=\"true\"] { qproperty-handleWidth: 1; }\n"
                                      "QSplitter[island_gap=\"true\"]::handle { background: %1; }\n")
                           .arg(css_colour(p.divider));
    // The main toolbar of the "Light" theme is dark (MainToolbar.background / MainToolbar.foreground).
    css += QStringLiteral("ts_ide--c_title_bar QLabel, ts_ide--c_title_bar QMenuBar::item { color: %1; }\n")
               .arg(css_colour(p.header_text));
    return css;
}

} // namespace ts_ide
