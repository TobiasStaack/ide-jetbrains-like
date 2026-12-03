/**
 * @file dialogs/settings_pages_appearance.cpp
 * @brief Implementation of the "Appearance & Behavior" settings pages.
 */
#include "dialogs/settings_pages_appearance.h"

#include "core/menu_model.h"
#include "core/theme.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_ui.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_indent = 24; ///< Indent of nested options / section contents (JetBrains: 24 px).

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

/** @brief Page with a vertical layout (JetBrains spacing). */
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
    auto* label = new QLabel(parent);
    label->setPixmap(pm);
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
void radio_row(QVBoxLayout* layout, QWidget* page, const QString& label, const QStringList& choices,
               const QString& key, const QString& fallback, int indent = 0)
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
    tree->setStyleSheet(QStringLiteral("QTreeWidget { border: 1px solid %1; border-radius: 4px; }")
                            .arg(get_palette().separator.lighter(130).name()));
    if (!empty_text.isEmpty())
    {
        tree->setProperty("ts_empty_text", empty_text);
        tree->setToolTip(QString());
        auto* hint = new QLabel(empty_text, tree->viewport());
        hint->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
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
        auto* theme = bind(new QComboBox(row), QStringLiteral("appearance/theme"), QStringLiteral("Islands Dark"));
        theme->addItem(QStringLiteral("Islands Dark"));
        theme->setMinimumWidth(180);
        h->addWidget(theme);
        h->addSpacing(8);
        h->addWidget(bind(new QCheckBox(tr("Sync with OS"), row), QStringLiteral("appearance/sync_os"), false));
        h->addStretch(1);
        v->addWidget(row);

        QComboBox* scheme = combo_row(v, page, tr("Editor color scheme:"), { tr("Islands Dark  (Theme default)") },
                                      QStringLiteral("appearance/editor_scheme"), QString(), k_indent);
        Q_UNUSED(scheme);
        check(v, page, tr("Different tool window background"), QStringLiteral("appearance/tool_window_bg"), false,
              k_indent, tr("Use lighter color in the dark theme and darker color in the light theme as a background"));
        v->addSpacing(8);

        QWidget* font_row = row_widget(page);
        auto* fh = static_cast<QHBoxLayout*>(font_row->layout());
        auto* custom = bind(new QCheckBox(tr("Use custom font:"), font_row), QStringLiteral("appearance/use_custom_font"),
                            false);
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
        left->addWidget(m_status_bar);
        m_status_bar->setParent(columns);
        m_status_bar->setProperty("ts_setting_row", true);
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
            check(l, tw, tr("Show tool window names"), QStringLiteral("appearance/tool_window_names"), false);
            check(l, tw, tr("Side-by-side layout on the left"), QStringLiteral("appearance/side_left"), false);
            check(l, tw, tr("Side-by-side layout on the right"), QStringLiteral("appearance/side_right"), false);
            check(l, tw, tr("Widescreen tool window layout"), QStringLiteral("appearance/widescreen"), false, 0, {},
                  tr("Maximize the height of vertical tool windows by limiting the width of horizontal tool windows"));
            check(l, tw, tr("Remember size for each tool window"), QStringLiteral("appearance/remember_size"), false);
            l->addStretch(1);
            th->addLayout(l, 1);
            // Live preview of the tool window layout (simplified schematic).
            auto* preview = new QLabel(tw);
            preview->setFixedSize(315, 165);
            const auto draw_preview = [preview, this]()
            {
                const palette_t& pal = get_palette();
                QPixmap pm(preview->size() * preview->devicePixelRatioF());
                pm.setDevicePixelRatio(preview->devicePixelRatioF());
                pm.fill(pal.island_bg);
                QPainter p(&pm);
                p.setPen(pal.separator.lighter(140));
                p.drawRect(QRect(0, 0, 314, 164));
                const bool strips = m_tool_strips->isChecked();
                const int strip = strips ? 14 : 0;
                p.fillRect(QRect(1, 1, strip, 163), pal.window_bg);
                p.fillRect(QRect(300 - strip + 14, 1, strip, 163), pal.window_bg);
                p.fillRect(QRect(1 + strip + 4, 5, 80, 110), pal.window_bg.lighter(120));
                p.fillRect(QRect(1 + strip + 90, 5, 300 - 2 * strip - 90, 110), pal.window_bg.lighter(110));
                p.fillRect(QRect(1 + strip + 4, 120, 306 - 2 * strip, 40), pal.window_bg.lighter(120));
                p.end();
                preview->setPixmap(pm);
            };
            draw_preview();
            connect(m_tool_strips, &QCheckBox::toggled, preview, draw_preview);
            th->addWidget(preview, 0, Qt::AlignTop);
            v->addWidget(tw);
        }

        section(v, page, tr("Presentation Mode"));
        combo_row(v, page, tr("Zoom:"), { QStringLiteral("100%"), QStringLiteral("125%"), QStringLiteral("150%"),
                                          QStringLiteral("175%"), QStringLiteral("200%"), QStringLiteral("300%") },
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
        QWidget* page = new_page(v);
        check(v, page, tr("Support screen readers"), QStringLiteral("accessibility/screen_readers"), false, 0,
              tr("Requires restart"));
        check(v, page, tr("Use contrast scrollbars"), QStringLiteral("accessibility/contrast_scrollbars"), false);
        check(v, page, tr("Adjust colors for red-green vision deficiency"), QStringLiteral("accessibility/color_blind"),
              false, 0, tr("Requires restart. For protanopia and deuteranopia."));
        v->addStretch(1);
        add(tr("Accessibility"), page, false, { tr("screen reader"), tr("contrast") });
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
        bh->addWidget(list_toolbar(bar, { QStringLiteral("✎"), QStringLiteral("↑"), QStringLiteral("↓"),
                                          QStringLiteral("🗑"), QStringLiteral("↺") },
                                   { tr("Edit Action Icon..."), tr("Move Up"), tr("Move Down"), tr("Remove"),
                                     tr("Restore All Defaults") }));
        bh->addStretch(1);
        auto* filter = new QLineEdit(bar);
        filter->setFixedWidth(220);
        filter->setClearButtonEnabled(true);
        bh->addWidget(filter);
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
        for (const QString& group : { tr("Main Toolbar"), tr("Editor Popup Menu"), tr("Editor Gutter Popup Menu"),
                                      tr("Editor Tab Popup Menu"), tr("Project View Popup Menu"),
                                      tr("Navigation Bar Toolbar"), tr("Run Tool Window Header Toolbar"),
                                      tr("VCS Local Changes Toolbar"), tr("VCS Log Changes Browser Toolbar") })
        {
            new QTreeWidgetItem(tree, { group });
        }
        connect(filter, &QLineEdit::textChanged, tree,
                [tree](const QString& text)
                {
                    std::function<bool(QTreeWidgetItem*)> visit = [&](QTreeWidgetItem* item) -> bool
                    {
                        bool any = text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive);
                        for (int i = 0; i < item->childCount(); ++i)
                        {
                            any |= visit(item->child(i));
                        }
                        item->setHidden(!any);
                        if (!text.isEmpty() && any)
                        {
                            item->setExpanded(true);
                        }
                        return any;
                    };
                    for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    {
                        visit(tree->topLevelItem(i));
                    }
                });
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
                tr("This directory is preselected in \"Open...\" and \"New | Project...\" dialogs."), page, k_indent + 165));
        }
        section(v, page, tr("Files"));
        check(v, page, tr("Move files to the bin instead of deleting permanently"), QStringLiteral("system/use_trash"),
              true, k_indent);
        {
            QWidget* r = row_widget(page, k_indent);
            auto* h = static_cast<QHBoxLayout*>(r->layout());
            auto* idle = bind(new QCheckBox(tr("Save files if the IDE is idle for"), r), QStringLiteral("system/save_idle"),
                              false);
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
        check(v, page, tr("Periodically when the IDE is inactive (experimental)"), QStringLiteral("system/sync_periodic"),
              true, 2 * k_indent);
        v->addSpacing(8);
        v->addWidget(settings_ui::comment_label(
            tr("Autosave cannot be disabled completely. <a href=\"https://www.jetbrains.com/help/clion/"
               "saving-and-reverting-changes.html\" style=\"color:%1; text-decoration:none;\">How it works</a>")
                .arg(get_palette().link.name()),
            page, k_indent));
        v->addStretch(1);
        add(tr("System Settings"), page, true, { tr("autosave"), tr("exit"), tr("reopen"), tr("bin") });

        const QString sys = tr("System Settings") + QLatin1Char('|');
        // Data Sharing
        {
            QWidget* p = new_page(v);
            check(v, p, tr("Send usage statistics"), QStringLiteral("system/usage_statistics"), false, 0,
                  tr("Help improve the IDE by sending anonymous usage statistics."));
            v->addStretch(1);
            add(sys + tr("Data Sharing"), p, false);
        }
        // Date Formats
        {
            QWidget* p = new_page(v);
            QCheckBox* override_box = check(v, p, tr("Override system date and time format"),
                                            QStringLiteral("system/date_override"), false);
            QComboBox* fmt = combo_row(v, p, tr("Date format:"),
                                       { QStringLiteral("dd/MM/yyyy"), QStringLiteral("MM/dd/yyyy"),
                                         QStringLiteral("yyyy-MM-dd"), QStringLiteral("dd.MM.yyyy") },
                                       QStringLiteral("system/date_format"), QStringLiteral("dd.MM.yyyy"), k_indent, true);
            QCheckBox* h24 = check(v, p, tr("Use 24-hour time"), QStringLiteral("system/time_24h"), true, k_indent);
            const auto sync = [override_box, fmt, h24]()
            {
                fmt->setEnabled(override_box->isChecked());
                h24->setEnabled(override_box->isChecked());
            };
            sync();
            connect(override_box, &QCheckBox::toggled, p, sync);
            check(v, p, tr("Use pretty formatting"), QStringLiteral("system/date_pretty"), true, 0,
                  tr("Show 'Today' and 'Yesterday' instead of a date"));
            v->addStretch(1);
            add(sys + tr("Date Formats"), p, false);
        }
        // HTTP Proxy
        {
            QWidget* p = new_page(v);
            for (const QString& choice : { tr("No proxy"), tr("Auto-detect proxy settings"),
                                           tr("Manual proxy configuration") })
            {
                QWidget* r = row_widget(p);
                auto* radio = new QRadioButton(choice, r);
                radio->setChecked(store().value(QStringLiteral("system/proxy_mode"), tr("No proxy")).toString() == choice);
                radio->setProperty("ts_radio_key", QStringLiteral("system/proxy_mode"));
                static_cast<QHBoxLayout*>(r->layout())->addWidget(radio);
                static_cast<QHBoxLayout*>(r->layout())->addStretch(1);
                v->addWidget(r);
            }
            radio_row(v, p, QString(), { QStringLiteral("HTTP"), QStringLiteral("SOCKS") },
                      QStringLiteral("system/proxy_type"), QStringLiteral("HTTP"), k_indent);
            for (const auto& [label, key] : { std::pair { tr("Host name:"), QStringLiteral("system/proxy_host") },
                                              std::pair { tr("Port number:"), QStringLiteral("system/proxy_port") },
                                              std::pair { tr("No proxy for:"), QStringLiteral("system/proxy_exclude") } })
            {
                QWidget* r = row_widget(p, k_indent);
                auto* h = static_cast<QHBoxLayout*>(r->layout());
                auto* l = new QLabel(label, r);
                l->setFixedWidth(110);
                h->addWidget(l);
                h->addWidget(bind(new QLineEdit(r), key, key.endsWith(QLatin1String("port")) ? QStringLiteral("80") : QString()), 1);
                v->addWidget(r);
            }
            v->addWidget(settings_ui::comment_label(tr("Example: *.domain.com, 192.168.*"), p, k_indent + 118));
            v->addStretch(1);
            add(sys + tr("HTTP Proxy"), p, false, { tr("proxy") });
        }
        // Language and Region
        {
            QWidget* p = new_page(v);
            combo_row(v, p, tr("Language:"), { QStringLiteral("English") }, QStringLiteral("system/language"),
                      QStringLiteral("English"));
            combo_row(v, p, tr("Region:"), { tr("Not specified"), tr("Europe"), tr("United States"), tr("Other") },
                      QStringLiteral("system/region"), tr("Not specified"));
            v->addWidget(settings_ui::comment_label(
                tr("The region setting is used to provide region-specific services and content."), p));
            v->addStretch(1);
            add(sys + tr("Language and Region"), p, false, { tr("language"), tr("region") });
        }
        // Passwords
        {
            QWidget* p = new_page(v);
            for (const QString& choice : { tr("In native Keychain"), tr("In KeePass"),
                                           tr("Do not save, forget passwords after restart") })
            {
                QWidget* r = row_widget(p);
                auto* radio = new QRadioButton(choice, r);
                radio->setChecked(store().value(QStringLiteral("system/passwords"), tr("In native Keychain")).toString() ==
                                  choice);
                radio->setProperty("ts_radio_key", QStringLiteral("system/passwords"));
                static_cast<QHBoxLayout*>(r->layout())->addWidget(radio);
                static_cast<QHBoxLayout*>(r->layout())->addStretch(1);
                v->addWidget(r);
            }
            v->addStretch(1);
            add(sys + tr("Passwords"), p, false, { tr("password"), tr("keychain") });
        }
        // Process Elevation
        {
            QWidget* p = new_page(v);
            v->addWidget(settings_ui::comment_label(
                tr("Processes that require elevated privileges (e.g. \"Run with Administrator privileges\") are "
                   "started through the system's elevation prompt."),
                p));
            check(v, p, tr("Remember elevation for the session"), QStringLiteral("system/elevation_remember"), false);
            v->addStretch(1);
            add(sys + tr("Process Elevation"), p, false, { tr("administrator"), tr("sudo") });
        }
        // Server Certificates
        {
            QWidget* p = new_page(v);
            check(v, p, tr("Accept non-trusted certificates automatically"), QStringLiteral("system/accept_certs"), false);
            v->addWidget(list_toolbar(p, { QStringLiteral("+"), QStringLiteral("−") },
                                      { tr("Add Certificate"), tr("Remove Certificate") }));
            v->addWidget(table(p, { tr("Certificate") }, tr("No certificates")), 1);
            add(sys + tr("Server Certificates"), p, false, { tr("certificate"), tr("ssl") });
        }
        // Trusted Hosts
        {
            QWidget* p = new_page(v);
            v->addWidget(new QLabel(tr("Trusted hosts:"), p));
            v->addWidget(list_toolbar(p, { QStringLiteral("+"), QStringLiteral("−") },
                                      { tr("Add Host"), tr("Remove Host") }));
            v->addWidget(table(p, { tr("Host") }, tr("No hosts")), 1);
            add(sys + tr("Trusted Hosts"), p, false);
        }
        // Updates
        {
            QWidget* p = new_page(v);
            QWidget* r = row_widget(p);
            auto* h = static_cast<QHBoxLayout*>(r->layout());
            h->addWidget(bind(new QCheckBox(tr("Check IDE updates for:"), r), QStringLiteral("system/check_updates"), true));
            auto* channel = new QComboBox(r);
            channel->addItems({ tr("Stable Releases"), tr("Beta Releases or Public Previews"), tr("Early Access Program") });
            bind(channel, QStringLiteral("system/update_channel"), tr("Stable Releases"));
            h->addWidget(channel);
            h->addStretch(1);
            v->addWidget(r);
            check(v, p, tr("Check for plugin updates"), QStringLiteral("system/check_plugin_updates"), true);
            QWidget* r2 = row_widget(p);
            auto* check_now = new QPushButton(tr("Check for Updates"), r2);
            check_now->setEnabled(false);
            static_cast<QHBoxLayout*>(r2->layout())->addWidget(check_now);
            static_cast<QHBoxLayout*>(r2->layout())->addStretch(1);
            v->addWidget(r2);
            v->addWidget(settings_ui::comment_label(tr("Last checked: never"), p));
            v->addWidget(settings_ui::comment_label(tr("Current version: TS IDE"), p));
            check(v, p, tr("Show What's New in the editor after an IDE update"), QStringLiteral("system/whats_new"), true);
            v->addStretch(1);
            add(sys + tr("Updates"), p, false, { tr("update") });
        }
    }

    // ---------------------------------------------------------------- File Colors
    {
        QWidget* page = new_page(v);
        check(v, page, tr("Enable file colors"), QStringLiteral("file_colors/enabled"), true);
        check(v, page, tr("Use in editor tabs"), QStringLiteral("file_colors/tabs"), true, k_indent);
        check(v, page, tr("Use in project view"), QStringLiteral("file_colors/project_view"), true, k_indent);
        v->addWidget(list_toolbar(page, { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✎"),
                                          QStringLiteral("↑"), QStringLiteral("↓") },
                                  { tr("Add"), tr("Remove"), tr("Edit"), tr("Move Up"), tr("Move Down") }));
        QTreeWidget* colors = table(page, { tr("Scope"), tr("Color") });
        new QTreeWidgetItem(colors, { tr("Non-Project Files"), tr("Yellow") });
        new QTreeWidgetItem(colors, { tr("Tests"), tr("Green") });
        v->addWidget(colors, 1);
        v->addWidget(settings_ui::comment_label(
            tr("Scopes are processed from top to bottom. Shared colors are stored in the project."), page));
        add(tr("File Colors"), page, true, { tr("color"), tr("scope") });
    }

    // ---------------------------------------------------------------- Scopes
    {
        QWidget* page = new_page(v);
        v->addWidget(list_toolbar(page, { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("⧉"),
                                          QStringLiteral("↑"), QStringLiteral("↓") },
                                  { tr("Add Scope"), tr("Remove"), tr("Copy"), tr("Move Up"), tr("Move Down") }));
        v->addWidget(table(page, { tr("Scope") }, tr("No scopes defined")), 1);
        v->addWidget(settings_ui::comment_label(
            tr("Scopes define sets of files used by inspections, search and file colors."), page));
        add(tr("Scopes"), page, true, { tr("scope") });
    }

    // ---------------------------------------------------------------- Notifications
    {
        QWidget* page = new_page(v);
        check(v, page, tr("Display balloon notifications"), QStringLiteral("notifications/balloons"), true);
        check(v, page, tr("Enable system notifications"), QStringLiteral("notifications/system"), true);
        combo_row(v, page, tr("Notification location:"), { tr("Bottom Right"), tr("Top Right") },
                  QStringLiteral("notifications/location"), tr("Bottom Right"));
        auto* body = new QWidget(page);
        auto* bh = new QHBoxLayout(body);
        bh->setContentsMargins(0, 6, 0, 0);
        bh->setSpacing(16);
        auto* groups = new QListWidget(body);
        groups->setFixedWidth(390);
        groups->setStyleSheet(QStringLiteral("QListWidget { border: 1px solid %1; border-radius: 4px; }")
                                  .arg(get_palette().separator.lighter(130).name()));
        groups->addItems({ tr("Build"), tr("CMake"), tr("Clangd"), tr("Compiler"), tr("File Watcher"), tr("Git"),
                           tr("IDE and Plugin Updates"), tr("Run"), tr("Terminal"), tr("Version Control") });
        bh->addWidget(groups);
        auto* detail = new QWidget(body);
        auto* dv = new QVBoxLayout(detail);
        dv->setContentsMargins(0, 0, 0, 0);
        dv->setSpacing(6);
        QWidget* r = row_widget(detail);
        static_cast<QHBoxLayout*>(r->layout())->addWidget(new QLabel(tr("Popup type:"), r));
        auto* popup = new QComboBox(r);
        popup->addItems({ tr("Balloon"), tr("Sticky balloon"), tr("Tool window balloon"), tr("No popup") });
        static_cast<QHBoxLayout*>(r->layout())->addWidget(popup);
        static_cast<QHBoxLayout*>(r->layout())->addStretch(1);
        dv->addWidget(r);
        auto* in_tool_window = new QCheckBox(tr("Show in tool window"), detail);
        auto* sound = new QCheckBox(tr("Play sound"), detail);
        dv->addWidget(in_tool_window);
        dv->addWidget(sound);
        dv->addStretch(1);
        bh->addWidget(detail, 1);
        // Per-group values live under notifications/group/<name>/…; edits are written immediately on Apply via
        // the generic widget keys switched with the selection.
        const auto load_group = [popup, in_tool_window, sound](const QString& name)
        {
            const QString base = QStringLiteral("notifications/group/") + name + QLatin1Char('/');
            bind(popup, base + QStringLiteral("popup"), QObject::tr("Balloon"));
            bind(in_tool_window, base + QStringLiteral("tool_window"), false);
            bind(sound, base + QStringLiteral("sound"), false);
        };
        connect(groups, &QListWidget::currentTextChanged, page,
                [this, load_group, popup, in_tool_window, sound](const QString& name)
                {
                    // Keep the previous group's edits before switching.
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
        v->addWidget(body, 1);
        v->addWidget(new QLabel(tr("Don't ask again notifications:"), page));
        v->addWidget(table(page, { QString() }, QStringLiteral("—")));
        add(tr("Notifications"), page, false, { tr("balloon"), tr("notification"), tr("sound") });
    }

    // ---------------------------------------------------------------- Quick Lists
    {
        QWidget* page = new_page(v);
        v->addWidget(list_toolbar(page, { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("⧉") },
                                  { tr("Add Quick List"), tr("Remove"), tr("Copy") }));
        v->addWidget(table(page, { QString() }, tr("No quick lists")), 1);
        add(tr("Quick Lists"), page, false, { tr("quick list") });
    }

    // ---------------------------------------------------------------- Required Plugins
    {
        QWidget* page = new_page(v);
        v->addWidget(list_toolbar(page, { QStringLiteral("+"), QStringLiteral("−") }, { tr("Add"), tr("Remove") }));
        v->addWidget(table(page, { tr("Plugin"), tr("Minimum Version"), tr("Maximum Version") },
                           tr("No required plugins")),
                     1);
        add(tr("Required Plugins"), page, true, { tr("plugin") });
    }

    // ---------------------------------------------------------------- Trusted Locations
    {
        QWidget* page = new_page(v);
        v->addWidget(settings_ui::comment_label(
            tr("Projects in these locations and their subdirectories are opened in normal mode without asking."), page));
        v->addWidget(list_toolbar(page, { QStringLiteral("+"), QStringLiteral("−") },
                                  { tr("Add Location"), tr("Remove Location") }));
        QTreeWidget* list = table(page, { tr("Location") });
        for (const QString& location :
             store().value(QStringLiteral("recent_projects")).toStringList().mid(0, 10))
        {
            new QTreeWidgetItem(list, { location });
        }
        v->addWidget(list, 1);
        check(v, page, tr("Trust all projects"), QStringLiteral("system/trust_all"), false, 0,
              tr("Not recommended: projects can run code on opening (e.g. CMake scripts)."));
        add(tr("Trusted Locations"), page, false, { tr("trust"), tr("safe mode") });
    }

    // ---------------------------------------------------------------- Path Variables
    {
        QWidget* page = new_page(v);
        v->addWidget(list_toolbar(page, { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✎") },
                                  { tr("Add"), tr("Remove"), tr("Edit") }));
        v->addWidget(table(page, { tr("Name"), tr("Value") }, tr("No path variables")), 1);
        v->addWidget(settings_ui::comment_label(
            tr("Path variables let you refer to locations outside the project in a portable way, e.g. $MY_SDK$."),
            page));
        add(tr("Path Variables"), page, true, { tr("macro"), tr("variable") });
    }

    // ---------------------------------------------------------------- Presentation Assistant
    {
        QWidget* page = new_page(v);
        check(v, page, tr("Show action names and shortcuts"), QStringLiteral("presentation/enabled"), false);
        combo_row(v, page, tr("Popup size:"), { tr("Small"), tr("Medium"), tr("Large") },
                  QStringLiteral("presentation/size"), tr("Medium"), k_indent);
        combo_row(v, page, tr("Popup position:"),
                  { tr("Bottom Center"), tr("Bottom Left"), tr("Bottom Right"), tr("Top Center") },
                  QStringLiteral("presentation/position"), tr("Bottom Center"), k_indent);
        check(v, page, tr("Show alternative keymap shortcut"), QStringLiteral("presentation/alt_keymap"), false,
              k_indent);
        v->addStretch(1);
        add(tr("Presentation Assistant"), page, false, { tr("presentation"), tr("shortcut") });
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
}

} // namespace ts_ide
