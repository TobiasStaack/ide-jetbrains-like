/**
 * @file dialogs/settings_pages_appearance.cpp
 * @brief Implementation of the "Appearance & Behavior" settings pages.
 */
#include "dialogs/settings_pages_appearance.h"
#include "dialogs/settings_preview.h"

#include "core/menu_model.h"
#include "core/theme.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_ui.h"
#include "settings_pages_builder.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_indent = 24; ///< Indent of nested options / section contents (reference: 24 px).

QSettings& store()
{
    static QSettings settings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    return settings;
}

/**
 * @brief Marks a widget as bound to a QSettings key; its value is loaded now and written by save().
 */
template <typename T> T* bind(T* widget, const QString& key, const QVariant& fallback)
{
    widget->setProperty("ts_key", key);
    const QVariant value = store().value(key, fallback);
    if (auto* box = qobject_cast<QCheckBox*>(widget))
    {
        box->setChecked(value.toBool());
    }
    else if (auto* radio = qobject_cast<QRadioButton*>(widget))
    {
        radio->setChecked(value.toBool());
    }
    else if (auto* combo = qobject_cast<QComboBox*>(widget))
    {
        const int at = combo->findText(value.toString());
        if (at >= 0)
        {
            combo->setCurrentIndex(at);
        }
        else if (combo->isEditable())
        {
            combo->setEditText(value.toString());
        }
    }
    else if (auto* spin = qobject_cast<QSpinBox*>(widget))
    {
        spin->setValue(value.toInt());
    }
    else if (auto* edit = qobject_cast<QLineEdit*>(widget))
    {
        edit->setText(value.toString());
    }
    return widget;
}

/** @brief Value of a bound widget for saving. */
QVariant bound_value(QWidget* widget)
{
    if (auto* box = qobject_cast<QCheckBox*>(widget))
    {
        return box->isChecked();
    }
    if (auto* radio = qobject_cast<QRadioButton*>(widget))
    {
        return radio->isChecked();
    }
    if (auto* combo = qobject_cast<QComboBox*>(widget))
    {
        return combo->currentText();
    }
    if (auto* spin = qobject_cast<QSpinBox*>(widget))
    {
        return spin->value();
    }
    if (auto* edit = qobject_cast<QLineEdit*>(widget))
    {
        return edit->text();
    }
    return {};
}

/** @brief Page with a vertical layout (reference spacing). */
QWidget* new_page(QVBoxLayout*& layout)
{
    auto* page = new QWidget();
    layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 4, 8, 8);
    layout->setSpacing(6);
    return page;
}

/** @brief Wraps a widget as one searchable/filterable option row. */
QWidget* row_widget(QWidget* parent, int indent = 0)
{
    auto* row = new QWidget(parent);
    row->setProperty("ts_setting_row", true);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(indent, 0, 0, 0);
    h->setSpacing(8);
    return row;
}

/** @brief "?" context help icon with a tooltip (shown after a label). */
QLabel* context_help(const QString& tip, QWidget* parent)
{
    const qreal dpr = parent ? parent->devicePixelRatioF() : 1.0;
    auto* label = new QLabel(parent);
    on_theme_changed(label,
                     [label, dpr]()
                     {
                         QPixmap pm(QSize(16, 16) * dpr);
                         pm.setDevicePixelRatio(dpr);
                         pm.fill(Qt::transparent);
                         QPainter p(&pm);
                         p.setRenderHint(QPainter::Antialiasing);
                         p.setPen(QPen(get_palette().text_muted, 1.1));
                         p.drawEllipse(QRectF(2, 2, 12, 12));
                         QFont f = p.font();
                         f.setPixelSize(9);
                         f.setBold(true);
                         p.setFont(f);
                         p.drawText(QRectF(2, 2, 12, 12), Qt::AlignCenter, QStringLiteral("?"));
                         p.end();
                         label->setPixmap(pm);
                     });
    label->setToolTip(tip);
    return label;
}

/** @brief Titled separator marked as a section header (hidden by search filtering when empty). */
QWidget* section(QVBoxLayout* layout, QWidget* page, const QString& title)
{
    layout->addSpacing(8);
    QWidget* sep = settings_ui::titled_separator(title, page);
    sep->setProperty("ts_section", true);
    layout->addWidget(sep);
    return sep;
}

/** @brief Check box row with optional comment and context help. */
QCheckBox* check(QVBoxLayout* layout, QWidget* page, const QString& text, const QString& key, bool fallback,
                 int indent = 0, const QString& comment = {}, const QString& help = {})
{
    auto* container = new QWidget(page);
    container->setProperty("ts_setting_row", true);
    auto* v = new QVBoxLayout(container);
    v->setContentsMargins(indent, 0, 0, 0);
    v->setSpacing(1);
    auto* h = new QHBoxLayout();
    h->setSpacing(4);
    auto* box = bind(new QCheckBox(text, container), key, fallback);
    h->addWidget(box);
    if (!help.isEmpty())
    {
        h->addWidget(context_help(help, container));
    }
    h->addStretch(1);
    v->addLayout(h);
    if (!comment.isEmpty())
    {
        v->addWidget(settings_ui::comment_label(comment, container, settings_ui::k_checkbox_indent));
    }
    layout->addWidget(container);
    return box;
}

/** @brief "Label: [combo]" row. */
QComboBox* combo_row(QVBoxLayout* layout, QWidget* page, const QString& label, const QStringList& items,
                     const QString& key, const QString& fallback, int indent = 0, bool editable = false)
{
    QWidget* row = row_widget(page, indent);
    auto* h = static_cast<QHBoxLayout*>(row->layout());
    h->addWidget(new QLabel(label, row));
    auto* combo = new QComboBox(row);
    combo->setEditable(editable);
    combo->addItems(items);
    combo->setMinimumWidth(180);
    bind(combo, key, fallback);
    h->addWidget(combo);
    h->addStretch(1);
    layout->addWidget(row);
    return combo;
}

/** @brief "Label: ◯ a ◯ b ◉ c" row of radio buttons bound to one key. */
void radio_row(QVBoxLayout* layout, QWidget* page, const QString& label, const QStringList& choices, const QString& key,
               const QString& fallback, int indent = 0)
{
    QWidget* row = row_widget(page, indent);
    auto* h = static_cast<QHBoxLayout*>(row->layout());
    h->setSpacing(14);
    h->addWidget(new QLabel(label, row));
    auto* group = new QButtonGroup(row);
    const QString current = store().value(key, fallback).toString();
    for (const QString& choice : choices)
    {
        auto* radio = new QRadioButton(choice, row);
        radio->setChecked(choice == current);
        radio->setProperty("ts_radio_key", key);
        group->addButton(radio);
        h->addWidget(radio);
    }
    h->addStretch(1);
    layout->addWidget(row);
}

/** @brief Bordered list / table placeholder with an empty text. */
QTreeWidget* table(QWidget* page, const QStringList& headers, const QString& empty_text = {})
{
    auto* tree = new QTreeWidget(page);
    tree->setColumnCount(headers.size());
    tree->setHeaderLabels(headers);
    tree->setHeaderHidden(headers.size() <= 1 && headers.value(0).isEmpty());
    tree->setRootIsDecorated(false);
    tree->header()->setStretchLastSection(true);
    on_theme_changed(tree,
                     [=]()
                     {
                         tree->setStyleSheet(QStringLiteral("QTreeWidget { border: 1px solid %1; border-radius: 4px; }")
                                                 .arg(get_palette().separator.lighter(130).name()));
                     });
    if (!empty_text.isEmpty())
    {
        tree->setProperty("ts_empty_text", empty_text);
        tree->setToolTip(QString());
        auto* hint = new QLabel(empty_text, tree->viewport());
        on_theme_changed(hint, [=]()
                         { hint->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
        hint->adjustSize();
        hint->move(12, 10);
        QObject::connect(tree->model(), &QAbstractItemModel::rowsInserted, hint, [hint]() { hint->hide(); });
    }
    return tree;
}

/** @brief Toolbar row of small flat buttons (+ − ✎ ↑ ↓ ...). */
QWidget* list_toolbar(QWidget* page, const QStringList& glyphs, const QStringList& tips)
{
    auto* bar = new QWidget(page);
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    for (int i = 0; i < glyphs.size(); ++i)
    {
        auto* b = new QToolButton(bar);
        b->setText(glyphs[i]);
        b->setToolTip(tips.value(i));
        b->setAutoRaise(true);
        b->setFixedSize(24, 24);
        h->addWidget(b);
    }
    h->addStretch(1);
    return bar;
}

/** @brief Grey label. */
QLabel* muted_label(const QString& text, QWidget* parent)
{
    auto* l = new QLabel(text, parent);
    on_theme_changed(l, [=]() { l->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    return l;
}

QStringList font_families()
{
    QStringList families = QFontDatabase::families();
    families.removeDuplicates();
    return families;
}

} // namespace

QVariant ide_option(const QString& key, const QVariant& fallback)
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")).value(key, fallback);
}

void apply_custom_ui_font()
{
    QFont font = ui_font();
    if (ide_option(QStringLiteral("appearance/use_custom_font"), false).toBool())
    {
        const QString family = ide_option(QStringLiteral("appearance/custom_font")).toString();
        if (!family.isEmpty())
        {
            font.setFamily(family);
        }
        const int size = ide_option(QStringLiteral("appearance/custom_font_size"), 13).toInt();
        font.setPixelSize(qBound(8, size, 32));
    }
    if (QApplication::font() != font)
    {
        QApplication::setFont(font);
    }
}

c_appearance_pages::c_appearance_pages(const ide_settings_t& settings, QObject* parent) : QObject(parent)
{
    // Core check boxes exist before the pages are built so settings() always works.
    m_status_bar = new QCheckBox(tr("Show status bar"));
    m_status_bar->setChecked(settings.status_bar);
    m_tool_strips = new QCheckBox(tr("Show tool window bars"));
    m_tool_strips->setChecked(settings.tool_strips);
    m_autosave = new QCheckBox(tr("Save files when switching to a different application or a built-in terminal"));
    m_autosave->setChecked(settings.autosave);
}

void c_appearance_pages::register_pages(c_settings_dialog& dialog, const options_factory_t& core)
{
    const QString ab = tr("Appearance & Behavior");
    const auto path = [&ab](const QString& title) { return ab + QLatin1Char('|') + title; };
    // Pages registered here persist through save(); the first modified page of the core group runs it.
    const auto options = [this, &core](bool project_level, QStringList keywords)
    {
        settings_page_options_t o = core(project_level, std::move(keywords));
        const auto base = o.apply;
        o.apply = [this, base]()
        {
            save();
            if (base)
            {
                base();
            }
        };
        return o;
    };
    const auto add = [&](const QString& title, QWidget* page, bool project_level, QStringList keywords = {})
    {
        m_pages << page;
        dialog.register_page(path(title), page, options(project_level, std::move(keywords)));
    };

    dialog.register_page(ab, nullptr,
                         { false,
                           {},
                           tr("Customize IDE appearance and behavior: change themes and font size, tune the keymap, "
                              "configure plugins and system settings, such as password policies, HTTP proxy, and "
                              "updates.") });

    QVBoxLayout* v = nullptr;

    // ---------------------------------------------------------------- Appearance
    {
        QWidget* page = new_page(v);
        QWidget* row = row_widget(page);
        auto* h = static_cast<QHBoxLayout*>(row->layout());
        h->addWidget(new QLabel(tr("Theme:"), row));
        auto* theme = new QComboBox(row);
        for (const theme_info_t& info : themes())
        {
            theme->addItem(info.name);
        }
        bind(theme, QStringLiteral("appearance/theme"), themes().front().name);
        theme->setMinimumWidth(180);
        h->addWidget(theme);
        h->addSpacing(8);
        h->addWidget(bind(new QCheckBox(tr("Sync with OS"), row), QStringLiteral("appearance/sync_os"), false));
        h->addStretch(1);
        v->addWidget(row);

        QStringList schemes = preview::scheme_t::names();
        schemes[0] = tr("Islands Dark  (Theme default)");
        QComboBox* scheme = combo_row(v, page, tr("Editor color scheme:"), schemes,
                                      QStringLiteral("appearance/editor_scheme"), QString(), k_indent);
        // Same live scheme as Editor › Color Scheme: both combos and every preview follow each other.
        connect(scheme, &QComboBox::currentTextChanged, scheme,
                [](const QString& text) { preview::c_preview_hub::instance().set_scheme_name(text); });
        const auto sync_scheme = [scheme]()
        {
            const QString name = preview::c_preview_hub::instance().scheme().name;
            for (int i = 0; i < scheme->count(); ++i)
            {
                if (scheme->itemText(i).startsWith(name) && scheme->currentIndex() != i)
                {
                    const QSignalBlocker block(scheme);
                    scheme->setCurrentIndex(i);
                }
            }
        };
        connect(&preview::c_preview_hub::instance(), &preview::c_preview_hub::scheme_changed, scheme, sync_scheme);
        sync_scheme();
        check(v, page, tr("Different tool window background"), QStringLiteral("appearance/tool_window_bg"), false,
              k_indent, tr("Use lighter color in the dark theme and darker color in the light theme as a background"));
        v->addSpacing(8);

        QWidget* font_row = row_widget(page);
        auto* fh = static_cast<QHBoxLayout*>(font_row->layout());
        auto* custom =
            bind(new QCheckBox(tr("Use custom font:"), font_row), QStringLiteral("appearance/use_custom_font"), false);
        fh->addWidget(custom);
        auto* family = new QComboBox(font_row);
        family->addItems(font_families());
        family->setMinimumWidth(220);
        bind(family, QStringLiteral("appearance/custom_font"), ui_font().family());
        fh->addWidget(family);
        fh->addSpacing(8);
        auto* size_label = new QLabel(tr("Size:"), font_row);
        fh->addWidget(size_label);
        auto* size = new QComboBox(font_row);
        size->setEditable(true);
        for (int s : { 10, 11, 12, 13, 14, 15, 16, 18, 20, 24 })
        {
            size->addItem(QString::number(s));
        }
        size->setFixedWidth(80);
        bind(size, QStringLiteral("appearance/custom_font_size"), QStringLiteral("13"));
        fh->addWidget(size);
        fh->addStretch(1);
        v->addWidget(font_row);
        const auto sync_font = [custom, family, size, size_label]()
        {
            family->setEnabled(custom->isChecked());
            size->setEnabled(custom->isChecked());
            size_label->setEnabled(custom->isChecked());
        };
        sync_font();
        connect(custom, &QCheckBox::toggled, page, sync_font);

        section(v, page, tr("UI Options"));
        auto* columns = new QWidget(page);
        columns->setProperty("ts_section_body", true);
        auto* ch = new QHBoxLayout(columns);
        ch->setContentsMargins(k_indent, 0, 0, 0);
        ch->setSpacing(24);
        auto* left = new QVBoxLayout();
        left->setSpacing(6);
        auto* right = new QVBoxLayout();
        right->setSpacing(6);
        check(left, columns, tr("Compact mode"), QStringLiteral("appearance/compact"), true, 0,
              tr("UI elements take up less screen space"));
        check(left, columns, tr("Always show full path in window header"), QStringLiteral("appearance/full_path"),
              false);
        check(left, columns, tr("Use project colors in main toolbar"), QStringLiteral("appearance/project_colors"),
              true, 0, tr("Distinguish projects with different toolbar colors at a glance."));
        check(left, columns, tr("Keep popups open for toggle items"), QStringLiteral("appearance/keep_popups"), true);
        // "Show status bar" is not on the reference Appearance page (View | Appearance); the check box stays hidden so
        // the core setting keeps its value.
        m_status_bar->setParent(columns);
        m_status_bar->hide();
        combo_row(left, columns, tr("Main menu:"),
                  { tr("Merge with Main Toolbar"), tr("Show Under Main Toolbar"), tr("Hamburger Menu") },
                  QStringLiteral("appearance/main_menu"), tr("Merge with Main Toolbar"));
        {
            QWidget* r = row_widget(columns);
            static_cast<QHBoxLayout*>(r->layout())->addWidget(new QPushButton(tr("Background Image..."), r));
            static_cast<QHBoxLayout*>(r->layout())->addStretch(1);
            left->addWidget(r);
        }
        left->addStretch(1);
        check(right, columns, tr("Drag-and-drop with Alt pressed only"), QStringLiteral("appearance/dnd_alt"), false);
        check(right, columns, tr("Smooth scrolling"), QStringLiteral("appearance/smooth_scrolling"), true, 0, {},
              tr("Animate scrolling of editors, trees and lists"));
        check(right, columns, tr("Enable mnemonics in controls"), QStringLiteral("appearance/mnemonics_controls"),
              true);
        check(right, columns, tr("Enable mnemonics in menu"), QStringLiteral("appearance/mnemonics_menu"), true);
        check(right, columns, tr("Display icons in menu items"), QStringLiteral("appearance/menu_icons"), true);
        right->addStretch(1);
        ch->addLayout(left, 1);
        ch->addLayout(right, 1);
        v->addWidget(columns);

        section(v, page, tr("Tree Views"));
        {
            auto* tv = new QWidget(page);
            auto* th = new QHBoxLayout(tv);
            th->setContentsMargins(k_indent, 0, 0, 0);
            th->setSpacing(24);
            auto* l = new QVBoxLayout();
            auto* r = new QVBoxLayout();
            check(l, tv, tr("Show indent guides"), QStringLiteral("appearance/indent_guides"), false);
            check(r, tv, tr("Use smaller indents"), QStringLiteral("appearance/smaller_indents"), false);
            th->addLayout(l, 1);
            th->addLayout(r, 1);
            v->addWidget(tv);
        }

        section(v, page, tr("Tool Windows"));
        {
            auto* tw = new QWidget(page);
            auto* th = new QHBoxLayout(tw);
            th->setContentsMargins(k_indent, 0, 0, 0);
            th->setSpacing(24);
            auto* l = new QVBoxLayout();
            l->setSpacing(6);
            l->addWidget(m_tool_strips);
            m_tool_strips->setParent(tw);
            m_tool_strips->setProperty("ts_setting_row", true);
            QCheckBox* names =
                check(l, tw, tr("Show tool window names"), QStringLiteral("appearance/tool_window_names"), false);
            QCheckBox* side_left =
                check(l, tw, tr("Side-by-side layout on the left"), QStringLiteral("appearance/side_left"), false);
            QCheckBox* side_right =
                check(l, tw, tr("Side-by-side layout on the right"), QStringLiteral("appearance/side_right"), false);
            QCheckBox* widescreen = check(
                l, tw, tr("Widescreen tool window layout"), QStringLiteral("appearance/widescreen"), false, 0, {},
                tr("Maximize the height of vertical tool windows by limiting the width of horizontal tool windows"));
            check(l, tw, tr("Remember size for each tool window"), QStringLiteral("appearance/remember_size"), false);
            l->addStretch(1);
            th->addLayout(l, 1);
            // Live preview of the tool window layout (simplified schematic).
            auto* preview = new QLabel(tw);
            preview->setFixedSize(315, 165);
            // Schematic of the main window: stripes, left/right/bottom tool windows and the editor, redrawn on
            // every toggle so it always shows the current (unapplied) choice, like the reference.
            const auto draw_preview = [preview, this, names, side_left, side_right, widescreen]()
            {
                const palette_t& pal = get_palette();
                const QSize size = preview->size();
                QPixmap pm(size * preview->devicePixelRatioF());
                pm.setDevicePixelRatio(preview->devicePixelRatioF());
                pm.fill(pal.window_bg);
                QPainter p(&pm);
                p.setRenderHint(QPainter::Antialiasing);
                const bool strips = m_tool_strips->isChecked();
                const bool labels = names->isChecked();
                const int stripe = strips ? (labels ? 26 : 16) : 0;
                const QRectF area(stripe + 4, 4, size.width() - 2 * stripe - 8, size.height() - 8);
                const QColor tool = pal.island_bg;
                const QColor editor = pal.editor_bg;
                // Panels that match the frame colour (Darcula, the classic themes) get a divider outline.
                auto island = [&p, &pal](const QRectF& r, const QColor& c)
                {
                    p.setPen(c == pal.window_bg ? QPen(pal.field_border, 1) : QPen(Qt::NoPen));
                    p.setBrush(c);
                    p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 4, 4);
                };
                if (strips)
                {
                    p.setPen(Qt::NoPen);
                    p.setBrush(pal.icon.darker(170));
                    for (int i = 0; i < 4; ++i)
                    {
                        p.drawRoundedRect(QRectF(5, 10 + i * 18, stripe - 10, 10), 2, 2);
                        p.drawRoundedRect(QRectF(size.width() - stripe + 5, 10 + i * 18, stripe - 10, 10), 2, 2);
                    }
                }
                const qreal side_w = area.width() * 0.26;
                const qreal bottom_h = area.height() * 0.32;
                const bool wide = widescreen->isChecked();
                // Left column (one or two tool windows side by side).
                const qreal left_h = wide ? area.height() : area.height() - bottom_h - 4;
                if (side_left->isChecked())
                {
                    island(QRectF(area.left(), area.top(), side_w / 2 - 2, left_h), tool);
                    island(QRectF(area.left() + side_w / 2 + 2, area.top(), side_w / 2 - 2, left_h), tool);
                }
                else
                {
                    island(QRectF(area.left(), area.top(), side_w, left_h), tool);
                }
                const qreal right_x = area.right() - side_w;
                if (side_right->isChecked())
                {
                    island(QRectF(right_x, area.top(), side_w / 2 - 2, left_h), tool);
                    island(QRectF(right_x + side_w / 2 + 2, area.top(), side_w / 2 - 2, left_h), tool);
                }
                const qreal editor_right = side_right->isChecked() ? right_x - 4 : area.right();
                const qreal editor_left = area.left() + side_w + 4;
                island(QRectF(editor_left, area.top(), editor_right - editor_left, area.height() - bottom_h - 4),
                       editor);
                const qreal bottom_left = wide ? editor_left : area.left();
                const qreal bottom_right = wide ? editor_right : area.right();
                island(QRectF(bottom_left, area.bottom() - bottom_h, bottom_right - bottom_left, bottom_h), tool);
                if (labels && strips)
                {
                    p.setPen(pal.text_muted);
                    QFont f = p.font();
                    f.setPixelSize(7);
                    p.setFont(f);
                    p.save();
                    p.translate(stripe / 2.0 + 3, 80);
                    p.rotate(-90);
                    p.drawText(QPointF(0, 0), tr("Project"));
                    p.restore();
                }
                p.end();
                preview->setPixmap(pm);
            };
            draw_preview();
            for (QCheckBox* box : { m_tool_strips, names, side_left, side_right, widescreen })
            {
                connect(box, &QCheckBox::toggled, preview, draw_preview);
            }
            // The pixmap bakes the palette in; redraw it when Apply switches the theme.
            connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, preview, draw_preview);
            th->addWidget(preview, 0, Qt::AlignTop);
            v->addWidget(tw);
        }

        section(v, page, tr("Presentation Mode"));
        combo_row(v, page, tr("Zoom:"),
                  { QStringLiteral("100%"), QStringLiteral("125%"), QStringLiteral("150%"), QStringLiteral("175%"),
                    QStringLiteral("200%"), QStringLiteral("300%") },
                  QStringLiteral("appearance/presentation_zoom"), QStringLiteral("175%"), k_indent, true)
            ->setMinimumWidth(100);

        section(v, page, tr("Antialiasing"));
        {
            QWidget* r = row_widget(page, k_indent);
            auto* h2 = static_cast<QHBoxLayout*>(r->layout());
            const QStringList modes = { tr("Subpixel"), tr("Greyscale"), tr("No antialiasing") };
            h2->addWidget(new QLabel(tr("IDE:"), r));
            auto* ide = new QComboBox(r);
            ide->addItems(modes);
            bind(ide, QStringLiteral("appearance/aa_ide"), tr("Subpixel"));
            h2->addWidget(ide);
            h2->addSpacing(24);
            h2->addWidget(new QLabel(tr("Editor:"), r));
            auto* ed = new QComboBox(r);
            ed->addItems(modes);
            ed->setFont(editor_font());
            bind(ed, QStringLiteral("appearance/aa_editor"), tr("Subpixel"));
            h2->addWidget(ed);
            h2->addStretch(1);
            v->addWidget(r);
        }
        v->addStretch(1);
        add(tr("Appearance"), page, false, { tr("theme"), tr("font"), tr("status bar"), tr("compact") });
    }

    // ---------------------------------------------------------------- Accessibility
    {
        using settings_pages::c_page_builder;
        c_page_builder p(std::make_shared<settings_pages::c_settings_binder>());
        p.layout()->setSpacing(6);
        p.section(tr("Vision"));
        {
            auto* zoom = new QComboBox(p.page());
            zoom->setEditable(true);
            // TODO: zoom items besides the captured "100%" were not captured.
            zoom->addItem(QStringLiteral("100%"));
            p.binder()->combo(zoom, QStringLiteral("accessibility/zoom"), QStringLiteral("100%"));
            auto* hint =
                new QLabel(tr("Change with Alt+Shift+= or Alt+Shift+Minus. Set to 100% with Alt+Shift+0"), p.page());
            on_theme_changed(
                hint,
                [=]() { hint->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
            p.line(tr("Zoom:"), { zoom, hint }, 1);
        }
        p.check(tr("Use contrast scrollbars"), QStringLiteral("accessibility/contrast_scrollbars"), false, 1);
        p.check(tr("Adjust colors for red-green vision deficiency"), QStringLiteral("accessibility/color_blind"), false,
                1, tr("Requires restart. For protanopia and deuteranopia."), {});
        p.section(tr("Screen Reader Mode"));
        {
            auto* restart = new QLabel(tr("Requires restart"), p.page());
            on_theme_changed(
                restart,
                [=]() { restart->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
            QCheckBox* readers =
                p.check(tr("Support screen readers"), QStringLiteral("accessibility/screen_readers"), false, 1,
                        tr("Disables tooltips on mouse hover. Enables sound signals."), { restart });
            QCheckBox* announce = p.check(tr("Announce notifications with screen reader"),
                                          QStringLiteral("accessibility/announce"), true, 2);
            // TODO: other announcement modes were not captured.
            QComboBox* mode = p.combo(tr("Announcement mode:"), { tr("After the current output finishes") },
                                      QStringLiteral("accessibility/announce_mode"), 2);
            const auto sync = [readers, announce, mode]()
            {
                announce->setEnabled(readers->isChecked());
                mode->parentWidget()->setEnabled(readers->isChecked());
            };
            sync();
            connect(readers, &QCheckBox::toggled, p.page(), sync);
        }
        p.section(tr("Sound Signals"));
        {
            const struct
            {
                const char* group;
                std::vector<const char*> items;
            } groups[] = {
                { "Events", { "Breakpoint hit", "Test results" } },
                { "Status bar progress", {} },
                { "Code highlighting",
                  { "Error on current line", "Error under caret", "Warning on current line", "Warning under caret" } },
                { "Diff view", { "Line added", "Line removed above", "Line changed", "Conflict" } },
                { "Editor gutter",
                  { "Breakpoint on current line", "Line added", "Line removed above", "Line changed" } },
                { "Editor code folding", { "Folded code on current line", "Folded code under caret" } },
            };
            const auto speaker = [&p]()
            {
                auto* l = new QLabel(QStringLiteral("🔊"), p.page());
                on_theme_changed(
                    l, [=]() { l->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
                l->setToolTip(tr("Play"));
                return l;
            };
            for (const auto& g : groups)
            {
                const QString base = QStringLiteral("accessibility/sound/") + QString::fromLatin1(g.group);
                if (g.items.empty())
                {
                    p.check(tr(g.group), base, false, 1, {}, { speaker() });
                    continue;
                }
                p.check(tr(g.group), base, false, 1);
                for (const char* item : g.items)
                {
                    p.check(tr(item), base + QLatin1Char('/') + QString::fromLatin1(item), false, 2, {}, { speaker() });
                }
            }
        }
        dialog.register_page(path(tr("Accessibility")), p.finish(),
                             settings_pages::builder_options(p, false, { tr("screen reader"), tr("contrast") }));
    }

    // ---------------------------------------------------------------- Menus and Toolbars
    {
        QWidget* page = new_page(v);
        auto* bar = new QWidget(page);
        auto* bh = new QHBoxLayout(bar);
        bh->setContentsMargins(0, 0, 0, 0);
        bh->setSpacing(4);
        auto* add_button = new QPushButton(tr("Add..."), bar);
        add_button->setEnabled(false);
        bh->addWidget(add_button);
        // TODO: the remaining toolbar icons of this page were not captured.
        bh->addStretch(1);
        v->addWidget(bar);
        QTreeWidget* tree = table(page, { QString() });
        tree->setHeaderHidden(true);
        tree->setRootIsDecorated(true);
        auto* main_menu = new QTreeWidgetItem(tree, { tr("Main Menu") });
        std::function<void(QTreeWidgetItem*, const std::vector<menu_entry_t>&)> fill =
            [&fill](QTreeWidgetItem* parent_item, const std::vector<menu_entry_t>& entries)
        {
            for (const menu_entry_t& entry : entries)
            {
                QString text = entry.text;
                text.remove(QLatin1Char('&'));
                auto* item = new QTreeWidgetItem(parent_item, { text.isEmpty() ? QStringLiteral("―――――") : text });
                fill(item, entry.children);
            }
        };
        for (const top_menu_t& top : main_menus())
        {
            QString title = top.title;
            title.remove(QLatin1Char('&'));
            fill(new QTreeWidgetItem(main_menu, { title }), top.entries);
        }
        // Groups exactly as listed by reference 2026.3; their contents were not captured (TODO).
        for (const char* group : { "Main Toolbar",
                                   "Editor Popup Menu",
                                   "Editor Gutter Popup Menu",
                                   "Editor Tab Popup Menu",
                                   "Project View Popup Menu",
                                   "Scope View Popup Menu",
                                   "Navigation Bar Popup Menu",
                                   "Navigation Bar Toolbar",
                                   "Debug Header More Popup",
                                   "Debug Header Toolbar",
                                   "Debug Watches Toolbar",
                                   "Explain Plan",
                                   "File History Toolbar",
                                   "Floating Code Toolbar",
                                   "Floating Code Toolbar Web",
                                   "Manage Columns Popup",
                                   "Markdown Editor Floating Toolbar",
                                   "Quick Actions Popup Toolbar",
                                   "Run Tool Window Header More Popup",
                                   "Run Tool Window Header Toolbar",
                                   "SQL Floating Toolbar",
                                   "VCS Local Changes Toolbar",
                                   "VCS Log Changes Browser Toolbar",
                                   "VCS Log Toolbar",
                                   "VCS Operations Popup" })
        {
            new QTreeWidgetItem(tree, { tr(group) });
        }
        v->addWidget(tree, 1);
        add(tr("Menus and Toolbars"), page, false, { tr("menu"), tr("toolbar"), tr("customize") });
    }

    // ---------------------------------------------------------------- System Settings
    {
        QWidget* page = new_page(v);
        check(v, page, tr("Confirm before exiting the IDE"), QStringLiteral("system/confirm_exit"), true);
        radio_row(v, page, tr("When closing a tool window with a running process:"),
                  { tr("Terminate process"), tr("Disconnect"), tr("Ask") }, QStringLiteral("system/close_running"),
                  tr("Ask"));
        section(v, page, tr("Project"));
        check(v, page, tr("Reopen projects on startup"), QStringLiteral("system/reopen_projects"), true, k_indent);
        radio_row(v, page, tr("Open project in"), { tr("New window"), tr("Current window"), tr("Ask") },
                  QStringLiteral("system/open_project_in"), tr("Ask"), k_indent);
        {
            QWidget* r = row_widget(page, k_indent);
            auto* h = static_cast<QHBoxLayout*>(r->layout());
            h->addWidget(new QLabel(tr("Default project directory:"), r));
            QLineEdit* edit = nullptr;
            QWidget* field = settings_ui::browse_field(&edit, tr("Default Project Directory"), true, r);
            bind(edit, QStringLiteral("system/default_project_dir"), QString());
            field->setMinimumWidth(280);
            h->addWidget(field);
            h->addStretch(1);
            v->addWidget(r);
            v->addWidget(settings_ui::comment_label(
                tr("This directory is preselected in \"Open...\" and \"New | Project...\" dialogs."), page,
                k_indent + 165));
        }
        section(v, page, tr("Files"));
        check(v, page, tr("Move files to the bin instead of deleting permanently"), QStringLiteral("system/use_trash"),
              true, k_indent);
        {
            QWidget* r = row_widget(page, k_indent);
            auto* h = static_cast<QHBoxLayout*>(r->layout());
            auto* idle = bind(new QCheckBox(tr("Save files if the IDE is idle for"), r),
                              QStringLiteral("system/save_idle"), false);
            h->addWidget(idle);
            auto* seconds = new QSpinBox(r);
            seconds->setRange(1, 3600);
            bind(seconds, QStringLiteral("system/save_idle_seconds"), 15);
            seconds->setEnabled(idle->isChecked());
            connect(idle, &QCheckBox::toggled, seconds, &QWidget::setEnabled);
            h->addWidget(seconds);
            h->addWidget(new QLabel(tr("seconds"), r));
            h->addStretch(1);
            v->addWidget(r);
        }
        {
            QWidget* r = row_widget(page, k_indent);
            m_autosave->setParent(r);
            static_cast<QHBoxLayout*>(r->layout())->addWidget(m_autosave);
            static_cast<QHBoxLayout*>(r->layout())->addStretch(1);
            v->addWidget(r);
        }
        check(v, page, tr("Back up files before saving"), QStringLiteral("system/backup"), true, k_indent);
        {
            QWidget* r = row_widget(page, k_indent);
            static_cast<QHBoxLayout*>(r->layout())->addWidget(new QLabel(tr("Sync external changes:"), r));
            v->addWidget(r);
        }
        check(v, page, tr("When switching to the IDE window or opening an editor tab"),
              QStringLiteral("system/sync_on_activate"), true, 2 * k_indent);
        check(v, page, tr("Periodically when the IDE is inactive (experimental)"),
              QStringLiteral("system/sync_periodic"), true, 2 * k_indent);
        v->addSpacing(8);
        v->addWidget(settings_ui::comment_label(
            tr("Autosave cannot be disabled completely. How it works").arg(get_palette().link.name()), page, k_indent));
        v->addStretch(1);
        add(tr("System Settings"), page, true, { tr("autosave"), tr("exit"), tr("reopen"), tr("bin") });

        const QString sys = path(tr("System Settings")) + QLatin1Char('|');
        using settings_pages::c_page_builder;
        const auto new_builder = []() { return c_page_builder(std::make_shared<settings_pages::c_settings_binder>()); };
        const auto muted = [](const QString& text, QWidget* parent)
        {
            auto* l = new QLabel(text, parent);
            on_theme_changed(l, [=]()
                             { l->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
            return l;
        };

        // Data Sharing
        {
            c_page_builder p = new_builder();
            p.comment(tr("Help shape the future of TS IDE products. By sharing your data and usage statistics, you "
                         "allow us to better understand how you use our tools and how we can improve them. Learn more "
                         "here ↗ ."));
            p.section(tr("Applied to All Installed TS IDE Products"));
            p.check(
                tr("Send error reports to TS IDE automatically"), QStringLiteral("system/send_error_reports"), true, 1,
                tr("These reports may include stack traces, error messages with sensitive data masked where possible, "
                   "and system information.<br><br>I acknowledge that TS IDE may process my personal data "
                   "(if contained in the error reports), and may engage third parties in such processing. More details "
                   "about the processing are in TS IDE Privacy Notice."));
            p.check(
                tr("Send anonymous usage statistics"), QStringLiteral("system/usage_statistics"), false, 1,
                tr("This information includes, but is not limited to, anonymous data about your feature and plugin "
                   "usage, hardware and software configuration, file type statistics, and the number of files per "
                   "project.<br><br>No personal data or sensitive information, such as source code or file names, is "
                   "shared with us. Learn more here ↗ ."));
            p.section(tr("Applied Only to Current IDE"));
            p.check(
                tr("Send detailed code-related data"), QStringLiteral("system/send_code_data"), false, 1,
                tr("This includes an expanded range of IDE data with associated code snippets, such as AI feature "
                   "usage, run configurations, and terminal commands. This data will be used for product improvement "
                   "and model training purposes. Find more details here ↗ ."));
            dialog.register_page(sys + tr("Data Sharing"), p.finish(), settings_pages::builder_options(p, false));
        }
        // Date Formats
        {
            c_page_builder p = new_builder();
            QCheckBox* override_box =
                p.check(tr("Override system date and time format"), QStringLiteral("system/date_override"), false);
            QLineEdit* fmt = p.field(tr("Date format:"), QStringLiteral("system/date_format"), QString(), 1, {}, 176);
            fmt->setPlaceholderText(QStringLiteral("dd MMM yyyy"));
            QCheckBox* h24 = p.check(tr("Use 24-hour time"), QStringLiteral("system/time_24h"), true, 1);
            QLabel* sample = p.comment(QStringLiteral("31 Dec 2100 23:59"), 1);
            const auto sync = [override_box, fmt, h24, sample]()
            {
                fmt->parentWidget()->setEnabled(override_box->isChecked());
                h24->setEnabled(override_box->isChecked());
                sample->setEnabled(override_box->isChecked());
            };
            sync();
            connect(override_box, &QCheckBox::toggled, p.page(), sync);
            p.check(tr("Use pretty formatting"), QStringLiteral("system/date_pretty"), true, 0,
                    tr("Replace numeric date with <i>Today</i>, <i>Yesterday</i>, and <i>10 minutes ago</i>"));
            dialog.register_page(sys + tr("Date Formats"), p.finish(), settings_pages::builder_options(p, false));
        }
        // HTTP Proxy
        {
            c_page_builder p = new_builder();
            std::vector<QRadioButton*> modes = { new QRadioButton(tr("No proxy"), p.page()),
                                                 new QRadioButton(tr("Auto-detect proxy settings"), p.page()),
                                                 new QRadioButton(tr("Manual proxy configuration"), p.page()) };
            p.binder()->radios(modes, QStringLiteral("system/proxy_mode"), 1);
            p.line(QString(), { modes[0] });
            QWidget* auto_row = p.line(QString(), { modes[1] });
            static_cast<QHBoxLayout*>(auto_row->layout())->addWidget(p.link(tr("System proxy settings... ↗")));
            QLineEdit* pac = new QLineEdit(p.page());
            p.binder()->text(pac, QStringLiteral("system/proxy_pac_url"));
            QCheckBox* pac_box = p.binder()->check(new QCheckBox(tr("Automatic proxy configuration URL:"), p.page()),
                                                   QStringLiteral("system/proxy_pac"), false);
            p.line(QString(), { pac_box, pac }, 1, false);
            p.comment(tr("Example: https://example.com/wpad.pac"), 11);
            p.button(tr("Clear Passwords"), 1);
            p.line(QString(), { modes[2] });
            std::vector<QRadioButton*> types = p.radios(QString(), { QStringLiteral("HTTP"), QStringLiteral("SOCKS") },
                                                        QStringLiteral("system/proxy_type"), 0, 1);
            QLineEdit* host = p.field(tr("Host name:"), QStringLiteral("system/proxy_host"), {}, 1);
            QSpinBox* port = p.number(tr("Port number:"), QStringLiteral("system/proxy_port"), 80, {}, 1, 0, 65535);
            QLineEdit* exclude = p.field(tr("No proxy for:"), QStringLiteral("system/proxy_exclude"), {}, 1);
            QLabel* example = p.comment(tr("Example: *.example.com, 192.168.*"), 5);
            QCheckBox* auth = p.check(tr("Proxy authentication"), QStringLiteral("system/proxy_auth"), false, 1);
            QLineEdit* login = p.field(tr("Login:"), QStringLiteral("system/proxy_login"), {}, 2);
            auto* password = new QLineEdit(p.page());
            password->setEchoMode(QLineEdit::Password);
            p.line(tr("Password:"), { password }, 2, false);
            QCheckBox* remember = p.check(tr("Remember"), QStringLiteral("system/proxy_remember"), false, 3);
            p.layout()->addSpacing(4);
            p.button(tr("Check Connection"));
            const auto sync =
                [modes, pac_box, pac, types, host, port, exclude, example, auth, login, password, remember]()
            {
                const bool manual = modes[2]->isChecked();
                pac_box->setEnabled(modes[1]->isChecked());
                pac->setEnabled(modes[1]->isChecked() && pac_box->isChecked());
                types.front()->parentWidget()->setEnabled(manual);
                for (QWidget* w :
                     { static_cast<QWidget*>(host), static_cast<QWidget*>(port), static_cast<QWidget*>(exclude) })
                {
                    w->parentWidget()->setEnabled(manual);
                }
                example->setEnabled(manual);
                auth->setEnabled(manual);
                for (QWidget* w : { static_cast<QWidget*>(login), static_cast<QWidget*>(password) })
                {
                    w->parentWidget()->setEnabled(manual && auth->isChecked());
                }
                remember->setEnabled(manual && auth->isChecked());
            };
            sync();
            for (QAbstractButton* b :
                 { static_cast<QAbstractButton*>(modes[0]), static_cast<QAbstractButton*>(modes[1]),
                   static_cast<QAbstractButton*>(modes[2]), static_cast<QAbstractButton*>(pac_box),
                   static_cast<QAbstractButton*>(auth) })
            {
                connect(b, &QAbstractButton::toggled, p.page(), sync);
            }
            dialog.register_page(sys + tr("HTTP Proxy"), p.finish(),
                                 settings_pages::builder_options(p, false, { tr("proxy") }));
        }
        // Language and Region
        {
            c_page_builder p = new_builder();
            auto* language = new QComboBox(p.page());
            language->addItem(QStringLiteral("English")); // TODO: other languages were not captured.
            p.binder()->combo(language, QStringLiteral("system/language"), QStringLiteral("English"));
            p.line(tr("Language:"), { language, muted(tr("Requires restart"), p.page()) });
            // TODO: other regions were not captured.
            p.combo(tr("Region:"), { tr("Not specified") }, QStringLiteral("system/region"));
            p.comment(tr("Select a region to ensure that licensing, TS IDE Marketplace, and other region-specific "
                         "features and links work correctly. Requires restart. See the "
                         "documentation ↗ for details."),
                      3);
            dialog.register_page(sys + tr("Language and Region"), p.finish(),
                                 settings_pages::builder_options(p, false, { tr("language"), tr("region") }));
        }
        // Passwords
        {
            c_page_builder p = new_builder();
            p.text(tr("Save passwords:"));
            std::vector<QRadioButton*> modes = { new QRadioButton(tr("In KeePass"), p.page()),
                                                 new QRadioButton(tr("Do not save, forget passwords after restart"),
                                                                  p.page()) };
            p.binder()->radios(modes, QStringLiteral("system/passwords"), 0);
            p.line(QString(), { modes[0] }, 1);
            QLineEdit* db = nullptr;
            QWidget* db_field = settings_ui::browse_field(&db, tr("KeePass Database"), false, p.page());
            p.binder()->text(db, QStringLiteral("system/keepass_db"),
                             QDir::toNativeSeparators(QDir::home().filePath(QStringLiteral(".ts-ide/c.kdbx"))));
            p.line(tr("Database:"), { db_field }, 2, false);
            auto* pgp_combo = new QComboBox(p.page());
            pgp_combo->setFixedWidth(272);
            pgp_combo->setEnabled(false);
            QCheckBox* pgp = p.check(tr("Protect master password using PGP key (No keys configured)"),
                                     QStringLiteral("system/keepass_pgp"), false, 2, {}, { pgp_combo });
            p.line(QString(), { modes[1] }, 1);
            const auto sync = [modes, db_field, pgp]()
            {
                db_field->parentWidget()->setEnabled(modes[0]->isChecked());
                pgp->setEnabled(modes[0]->isChecked());
            };
            sync();
            connect(modes[0], &QRadioButton::toggled, p.page(), sync);
            dialog.register_page(sys + tr("Passwords"), p.finish(),
                                 settings_pages::builder_options(p, false, { tr("password"), tr("keepass") }));
        }
        // Process Elevation
        {
            c_page_builder p = new_builder();
            p.text(tr("Running privileged processes requires UAC authorization."));
            p.layout()->addSpacing(6);
            p.text(
                tr("TS IDE utilizes a special service process to do this. For your convenience, you can set it<br>to "
                   "keep running for a certain amount of time so that you don't have to authorize it again<br>each "
                   "time you run or debug."),
                0, true);
            p.layout()->addSpacing(6);
            p.text(tr("<b>Important:</b> Enabling this option grants the IDE and all its components, <b>including<br>"
                      "third-party plugins</b>, unrestricted access to your system."),
                   0, true);
            auto* duration = new QComboBox(p.page());
            duration->addItem(tr("15 min")); // TODO: other durations were not captured.
            p.binder()->combo(duration, QStringLiteral("system/elevation_duration"), tr("15 min"));
            QCheckBox* keep = p.check(tr("Keep UAC authorization for"), QStringLiteral("system/elevation_keep"), false,
                                      0, {}, { duration });
            QCheckBox* extend = p.check(tr("Extend the time limit when starting a new process"),
                                        QStringLiteral("system/elevation_extend"), true, 1,
                                        tr("The timeout will reset each time a new elevated process is launched within "
                                           "the specified time frame."));
            const auto sync = [keep, duration, extend]()
            {
                duration->setEnabled(keep->isChecked());
                extend->setEnabled(keep->isChecked());
            };
            sync();
            connect(keep, &QCheckBox::toggled, p.page(), sync);
            dialog.register_page(sys + tr("Process Elevation"), p.finish(),
                                 settings_pages::builder_options(p, false, { tr("administrator"), tr("UAC") }));
        }
        // Server Certificates
        {
            c_page_builder p = new_builder();
            p.check(tr("Accept non-trusted certificates automatically"), QStringLiteral("system/accept_certs"), false);
            p.text(tr("Accepted certificates:"));
            p.table({}, tr("No certificates"), { QStringLiteral("+"), QStringLiteral("−") }, 0, 230);
            auto* none = muted(tr("No certificate selected"), p.page());
            none->setStyleSheet(QString());
            none->setAlignment(Qt::AlignCenter);
            p.layout()->addWidget(none, 1);
            dialog.register_page(sys + tr("Server Certificates"), p.page(),
                                 settings_pages::builder_options(p, false, { tr("certificate"), tr("ssl") }));
        }
        // Trusted Hosts
        {
            c_page_builder p = new_builder();
            p.text(tr("These hosts are trusted for downloading IDE distributions. No confirmation is required."));
            QTreeWidget* hosts = p.table(
                {}, {}, { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("↑"), QStringLiteral("↓") }, 0, 186);
            Q_UNUSED(hosts);
            dialog.register_page(sys + tr("Trusted Hosts"), p.finish(), settings_pages::builder_options(p, false));
        }
        // Updates
        {
            c_page_builder p = new_builder();
            auto* version = new QLabel(tr("Current version: TS IDE"), p.page());
            p.line(QString(), { version });
            p.layout()->addSpacing(8);
            p.comment(tr("IDE updates are managed externally by Toolbox App"));
            QCheckBox* plugins =
                p.check(tr("Check for plugin updates"), QStringLiteral("system/check_plugin_updates"), true);
            QCheckBox* auto_update =
                p.check(tr("Update plugins automatically"), QStringLiteral("system/auto_update_plugins"), false, 1,
                        tr("Updates will be downloaded in the background and applied after restart "
                           "automatically"));
            connect(plugins, &QCheckBox::toggled, auto_update, &QWidget::setEnabled);
            auto_update->setEnabled(plugins->isChecked());
            p.layout()->addSpacing(8);
            p.button(tr("Check for Updates..."), 0, tr("Last checked: never"))->setEnabled(false);
            dialog.register_page(sys + tr("Updates"), p.finish(),
                                 settings_pages::builder_options(p, false, { tr("update") }));
        }
    }

    using settings_pages::c_page_builder;
    const auto new_builder = []() { return c_page_builder(std::make_shared<settings_pages::c_settings_binder>()); };

    // ---------------------------------------------------------------- File Colors
    {
        c_page_builder p = new_builder();
        auto* enable = p.binder()->check(new QCheckBox(tr("Enable file colors"), p.page()),
                                         QStringLiteral("file_colors/enabled"), true);
        auto* tabs = p.binder()->check(new QCheckBox(tr("Use in editor tabs"), p.page()),
                                       QStringLiteral("file_colors/tabs"), true);
        auto* view = p.binder()->check(new QCheckBox(tr("Use in project view"), p.page()),
                                       QStringLiteral("file_colors/project_view"), true);
        p.line(QString(), { enable, tabs, view });
        QTreeWidget* colors =
            p.table({ tr("Scope"), tr("Color"), tr("Share through VCS") }, {},
                    { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("↑"), QStringLiteral("↓") });
        colors->header()->setSectionResizeMode(QHeaderView::Stretch);
        auto* item = new QTreeWidgetItem(colors, { tr("Non-Project Files"), tr("Yellow"), QString() });
        item->setCheckState(2, Qt::Unchecked);
        p.comment(
            tr("Files can belong to several scopes. If there are two colors for one scope, the color of the first "
               "scope<br>in the list is used."));
        p.layout()->addWidget(p.link(tr("Manage scopes...")));
        dialog.register_page(path(tr("File Colors")), p.page(),
                             settings_pages::builder_options(p, true, { tr("color"), tr("scope") }));
    }

    // ---------------------------------------------------------------- Scopes
    {
        c_page_builder p = new_builder();
        auto* split = new QWidget(p.page());
        auto* sh = new QHBoxLayout(split);
        sh->setContentsMargins(0, 0, 0, 0);
        auto* left = new QWidget(split);
        left->setFixedWidth(300);
        auto* lv = new QVBoxLayout(left);
        lv->setContentsMargins(0, 0, 0, 0);
        lv->addWidget(
            list_toolbar(left,
                         { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("⧉"), QStringLiteral("💾"),
                           QStringLiteral("↑"), QStringLiteral("↓") },
                         { tr("Add Scope"), tr("Remove"), tr("Copy"), tr("Save As"), tr("Move Up"), tr("Move Down") }));
        auto* empty = muted_label(tr("No scopes added."), left);
        empty->setAlignment(Qt::AlignCenter);
        lv->addWidget(empty, 1);
        sh->addWidget(left);
        auto* line_sep = new QFrame(split);
        line_sep->setFrameShape(QFrame::VLine);
        sh->addWidget(line_sep);
        auto* right = new QLabel(tr("Select a scope to view or edit its details here"), split);
        right->setAlignment(Qt::AlignCenter);
        sh->addWidget(right, 1);
        p.layout()->addWidget(split, 1);
        dialog.register_page(path(tr("Scopes")), p.page(), settings_pages::builder_options(p, true, { tr("scope") }));
    }

    // ---------------------------------------------------------------- Notifications
    {
        QWidget* page = new_page(v);
        check(v, page, tr("Display balloon notifications"), QStringLiteral("notifications/balloons"), true);
        check(v, page, tr("Enable system notifications"), QStringLiteral("notifications/system"), true);
        // TODO: other notification locations were not captured.
        combo_row(v, page, tr("Notification location:"), { tr("Bottom Right  default") },
                  QStringLiteral("notifications/location"), tr("Bottom Right  default"));
        auto* body = new QWidget(page);
        auto* bh = new QHBoxLayout(body);
        bh->setContentsMargins(0, 6, 0, 0);
        bh->setSpacing(16);
        auto* groups = new QListWidget(body);
        groups->setFixedSize(390, 196);
        on_theme_changed(groups,
                         [=]()
                         {
                             groups->setStyleSheet(
                                 QStringLiteral("QListWidget { border: 1px solid %1; border-radius: 4px; }")
                                     .arg(get_palette().separator.lighter(130).name()));
                         });
        // Notification groups of this IDE (reference lists its own groups here).
        groups->addItems({ tr("Build"), tr("CMake"), tr("Clangd"), tr("Compiler"), tr("File Watcher"), tr("Git"),
                           tr("IDE and Plugin Updates"), tr("Run"), tr("Terminal"), tr("Version Control") });
        bh->addWidget(groups, 0, Qt::AlignTop);
        auto* detail = new QWidget(body);
        auto* dv = new QVBoxLayout(detail);
        dv->setContentsMargins(0, 0, 0, 0);
        dv->setSpacing(6);
        QWidget* r = row_widget(detail);
        static_cast<QHBoxLayout*>(r->layout())->addWidget(new QLabel(tr("Popup type:"), r));
        auto* popup = new QComboBox(r);
        popup->addItem(tr("Balloon")); // TODO: other popup types were not captured.
        static_cast<QHBoxLayout*>(r->layout())->addWidget(popup);
        static_cast<QHBoxLayout*>(r->layout())->addStretch(1);
        dv->addWidget(r);
        auto* in_tool_window = new QCheckBox(tr("Show in tool window"), detail);
        auto* sound = new QCheckBox(tr("Play sound"), detail);
        dv->addWidget(in_tool_window);
        dv->addWidget(sound);
        dv->addStretch(1);
        bh->addWidget(detail, 1);
        const auto load_group = [popup, in_tool_window, sound](const QString& name)
        {
            const QString base = QStringLiteral("notifications/group/") + name + QLatin1Char('/');
            bind(popup, base + QStringLiteral("popup"), QObject::tr("Balloon"));
            bind(in_tool_window, base + QStringLiteral("tool_window"), false);
            bind(sound, base + QStringLiteral("sound"), false);
        };
        connect(groups, &QListWidget::currentTextChanged, page,
                [load_group, popup, in_tool_window, sound](const QString& name)
                {
                    for (QWidget* w : { static_cast<QWidget*>(popup), static_cast<QWidget*>(in_tool_window),
                                        static_cast<QWidget*>(sound) })
                    {
                        const QString key = w->property("ts_key").toString();
                        if (!key.isEmpty())
                        {
                            store().setValue(key, bound_value(w));
                        }
                    }
                    load_group(name);
                });
        groups->setCurrentRow(0);
        v->addWidget(body);
        v->addSpacing(8);
        v->addWidget(new QLabel(tr("Don't ask again notifications:"), page));
        v->addWidget(table(page, { QString() }), 1);
        add(tr("Notifications"), page, false, { tr("balloon"), tr("notification"), tr("sound") });
    }

    // ---------------------------------------------------------------- Data Editor and Viewer
    {
        c_page_builder p = new_builder();
        QCheckBox* custom = p.check(tr("Use custom font:"), QStringLiteral("data_editor/custom_font"), false);
        auto* family = new QComboBox(p.page());
        family->addItems(font_families());
        family->setFixedWidth(232);
        p.binder()->combo(family, QStringLiteral("data_editor/font"), QStringLiteral("JetBrains Mono"));
        auto* size = new QLineEdit(p.page());
        size->setFixedWidth(44);
        p.binder()->text(size, QStringLiteral("data_editor/font_size"), QStringLiteral("13.0"));
        auto* height = new QLineEdit(p.page());
        height->setFixedWidth(44);
        p.binder()->text(height, QStringLiteral("data_editor/line_height"), QStringLiteral("1.2"));
        QWidget* font_row =
            p.line(QString(), { family, new QLabel(tr("Size:")), size, new QLabel(tr("Line height:")), height }, 1);
        font_row->setEnabled(custom->isChecked());
        connect(custom, &QCheckBox::toggled, font_row, &QWidget::setEnabled);
        p.check(tr("Alternate row colors"), QStringLiteral("data_editor/alternate_rows"), false);
        // TODO: other values of this combo were not captured.
        p.combo(tr("Show boolean values as:"), { tr("Text") }, QStringLiteral("data_editor/boolean_as"));
        // Preview table (sample data as shown by reference).
        QTreeWidget* preview =
            p.table({ QString(), QStringLiteral("customer_id"), QStringLiteral("first_name"),
                      QStringLiteral("last_name"), QStringLiteral("active"), QStringLiteral("create_date") },
                    {}, {}, 0, 392);
        preview->setFont(editor_font());
        const char* rows[][4] = {
            { "MARY", "SMITH", "true" },     { "PATRICIA", "JOHNSON", "true" }, { "LINDA", "WILLIAMS", "true" },
            { "BARBARA", "JONES", "false" }, { "ELIZABETH", "BROWN", "false" }, { "JENNIFER", "DAVIS", "true" },
            { "MARIA", "MILLER", "false" },  { "SUSAN", "WILSON", "true" },     { "MARGARET", "MOORE", "true" },
            { "DOROTHY", "TAYLOR", "true" }, { "LISA", "ANDERSON", "true" },    { "NANCY", "THOMAS", "true" },
            { "KAREN", "JACKSON", "false" }, { "BETTY", "WHITE", "true" },      { "HELEN", "HARRIS", "true" },
            { "SANDRA", "MARTIN", "true" },  { "DONNA", "THOMPSON", "true" },   { "CAROL", "GARCIA", "true" },
            { "RUTH", "MARTINEZ", "false" }, { "SHARON", "ROBINSON", "false" }
        };
        int n = 1;
        for (const auto& row : rows)
        {
            new QTreeWidgetItem(preview, { QString::number(n), QString::number(n), QString::fromLatin1(row[0]),
                                           QString::fromLatin1(row[1]), QString::fromLatin1(row[2]),
                                           QStringLiteral("2006-02-14") });
            ++n;
        }
        dialog.register_page(path(tr("Data Editor and Viewer")), p.finish(), settings_pages::builder_options(p, false));
    }

    // ---------------------------------------------------------------- Quick Lists
    {
        c_page_builder p = new_builder();
        auto* split = new QWidget(p.page());
        auto* sh = new QHBoxLayout(split);
        sh->setContentsMargins(0, 0, 0, 0);
        auto* left = new QWidget(split);
        left->setFixedWidth(444);
        auto* lv = new QVBoxLayout(left);
        lv->setContentsMargins(0, 0, 0, 0);
        lv->addWidget(list_toolbar(left, { QStringLiteral("+"), QStringLiteral("−") }, { tr("Add"), tr("Remove") }));
        auto* lists = new QListWidget(left);
        lists->addItem(tr("Deployment"));
        lists->setCurrentRow(0);
        lv->addWidget(lists, 1);
        sh->addWidget(left);
        auto* right = new QWidget(split);
        auto* rv = new QVBoxLayout(right);
        rv->setContentsMargins(0, 0, 0, 0);
        auto* form = new QFormLayout();
        auto* display = new QLineEdit(right);
        display->setPlaceholderText(tr("Deployment"));
        display->setEnabled(false);
        form->addRow(tr("Display name:"), display);
        form->addRow(tr("Description:"), new QLineEdit(tr("Deployment actions"), right));
        rv->addLayout(form);
        rv->addWidget(list_toolbar(
            right,
            { QStringLiteral("+"), QStringLiteral("┄"), QStringLiteral("−"), QStringLiteral("↑"), QStringLiteral("↓") },
            { tr("Add"), tr("Add Separator"), tr("Remove"), tr("Move Up"), tr("Move Down") }));
        auto* actions = new QListWidget(right);
        actions->addItems({ tr("Upload to Default Server"), tr("Upload To..."), tr("Download from Default Server"),
                            tr("Download From..."), tr("Compare Local File with Deployed Version"),
                            tr("Open in Default Browser"), QStringLiteral("-------------"), tr("Select in Remote Host"),
                            tr("Browse Remote Host"), tr("Directory"), tr("Change Permissions..."),
                            QStringLiteral("-------------"), tr("Configuration...") });
        rv->addWidget(actions, 1);
        sh->addWidget(right, 1);
        p.layout()->addWidget(split, 1);
        dialog.register_page(path(tr("Quick Lists")), p.page(),
                             settings_pages::builder_options(p, false, { tr("quick list") }));
    }

    // ---------------------------------------------------------------- Required Plugins
    {
        c_page_builder p = new_builder();
        p.text(
            tr("Specify a list of plugins required for your project.<br>TS IDE will notify you if a required plugin is "
               "missing or needs an update."),
            0, true);
        p.table({}, tr("Nothing to show"));
        dialog.register_page(path(tr("Required Plugins")), p.page(),
                             settings_pages::builder_options(p, true, { tr("plugin") }));
    }

    // ---------------------------------------------------------------- Trusted Locations
    {
        c_page_builder p = new_builder();
        p.text(tr("Projects and files located under these local directories will be considered as trusted"));
        // TODO: the (empty) location list below the text was not visible in the capture.
        dialog.register_page(path(tr("Trusted Locations")), p.finish(),
                             settings_pages::builder_options(p, false, { tr("trust"), tr("safe mode") }));
    }

    // ---------------------------------------------------------------- Path Variables
    {
        c_page_builder p = new_builder();
        p.table({ tr("Name"), tr("Value") }, tr("No path variables"));
        p.field(tr("Ignored Variables:"), QStringLiteral("path_variables/ignored"), {}, 0,
                tr("Use ; to separate ignored variables"));
        dialog.register_page(path(tr("Path Variables")), p.page(),
                             settings_pages::builder_options(p, true, { tr("macro"), tr("variable") }));
    }

    // ---------------------------------------------------------------- Presentation Assistant
    {
        c_page_builder p = new_builder();
        QCheckBox* enabled =
            p.check(tr("Show action names and shortcuts in popup"), QStringLiteral("presentation/enabled"), false);
        // TODO: combo items besides the captured values were not captured.
        p.combo(tr("Popup size:"), { tr("Medium") }, QStringLiteral("presentation/size"), 1);
        p.number(tr("Display for:"), QStringLiteral("presentation/seconds"), 4, tr("seconds"), 1, 1, 60);
        p.combo(tr("Position:"), { tr("Bottom Center") }, QStringLiteral("presentation/position"), 1);
        p.section(tr("Keymaps"))->setContentsMargins(c_page_builder::k_step, 0, 0, 0);
        auto* main = new QComboBox(p.page());
        main->addItem(QStringLiteral("Windows"));
        p.binder()->combo(main, QStringLiteral("presentation/main_keymap"), QStringLiteral("Windows"));
        auto* main_label = new QLineEdit(p.page());
        main_label->setFixedWidth(196);
        p.binder()->text(main_label, QStringLiteral("presentation/main_label"), QStringLiteral("Win/Linux"));
        p.line(tr("Main:"), { main, new QLabel(tr("Label:")), main_label }, 2);
        auto* extra = new QComboBox(p.page());
        extra->addItem(QStringLiteral("macOS"));
        p.binder()->combo(extra, QStringLiteral("presentation/alt_keymap_name"), QStringLiteral("macOS"));
        auto* extra_label = new QLineEdit(p.page());
        extra_label->setFixedWidth(196);
        p.binder()->text(extra_label, QStringLiteral("presentation/alt_label"), QStringLiteral("macOS"));
        QCheckBox* additional = p.check(tr("Additional:"), QStringLiteral("presentation/alt_keymap"), false, 2, {},
                                        { extra, new QLabel(tr("Label:")), extra_label });
        const auto sync = [additional, extra, extra_label]()
        {
            extra->setEnabled(additional->isChecked());
            extra_label->setEnabled(additional->isChecked());
        };
        sync();
        connect(additional, &QCheckBox::toggled, p.page(), sync);
        Q_UNUSED(enabled);
        dialog.register_page(path(tr("Presentation Assistant")), p.finish(),
                             settings_pages::builder_options(p, false, { tr("presentation"), tr("shortcut") }));
    }
}

void c_appearance_pages::save()
{
    QSettings& s = store();
    for (QWidget* page : m_pages)
    {
        for (QWidget* w : page->findChildren<QWidget*>())
        {
            const QString key = w->property("ts_key").toString();
            if (!key.isEmpty())
            {
                s.setValue(key, bound_value(w));
            }
            const QString radio_key = w->property("ts_radio_key").toString();
            auto* radio = qobject_cast<QRadioButton*>(w);
            if (!radio_key.isEmpty() && radio && radio->isChecked())
            {
                s.setValue(radio_key, radio->text());
            }
        }
    }
    s.sync();
    apply_custom_ui_font();
    // Like the reference, a changed theme is applied on Apply / OK.
    if (stored_theme() != active_theme())
    {
        apply_theme(stored_theme(), false);
    }
}

} // namespace ts_ide
