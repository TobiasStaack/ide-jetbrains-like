/**
 * @file dialogs/settings_pages_editor.cpp
 * @brief Settings › Editor: General, Appearance, Editor Tabs, Code Completion, Smart Keys, Font + registration.
 */
#include "dialogs/settings_pages_editor.h"

#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_editor_util.h"
#include "dialogs/settings_ui.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

namespace ts_ide
{

namespace ed
{

/** @brief Vertical page with reference paddings. */
QWidget* page(QVBoxLayout** layout)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 16);
    v->setSpacing(6);
    v->setAlignment(Qt::AlignTop); // rows stay at the top; sections nest their rows (see section())
    v->setProperty("ts_root", QVariant::fromValue<QObject*>(v));
    *layout = v;
    return w;
}

/**
 * @brief Section title ("Mouse Control") with a horizontal line.
 *
 * reference indents the rows of a titled section by one level; the rows that follow go into an indented
 * sub-layout, so @p v is switched to it.
 */
void section(QVBoxLayout*& v, const QString& title)
{
    auto* root = qobject_cast<QVBoxLayout*>(v->property("ts_root").value<QObject*>());
    if (!root)
    {
        if (v->count() > 0)
        {
            v->addSpacing(8);
        }
        v->addWidget(settings_ui::titled_separator(title));
        return;
    }
    const int at = root->count();
    root->insertWidget(at, settings_ui::titled_separator(title));
    auto* inner = new QVBoxLayout();
    inner->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
    inner->setSpacing(root->spacing());
    inner->setProperty("ts_root", QVariant::fromValue<QObject*>(root));
    root->insertLayout(at + 1, inner);
    v = inner;
}

/** @brief Checkbox row, optionally indented. */
QCheckBox* check(QVBoxLayout* v, const QString& text, bool on, int indent)
{
    auto* c = new QCheckBox(text);
    c->setChecked(on);
    if (indent == 0)
    {
        v->addWidget(c);
    }
    else
    {
        auto* row = new QHBoxLayout();
        row->setContentsMargins(indent, 0, 0, 0);
        row->addWidget(c);
        row->addStretch();
        v->addLayout(row);
    }
    return c;
}

/** @brief "Label: [widget] suffix" row. */
QHBoxLayout* row(QVBoxLayout* v, const QString& label, QWidget* widget, const QString& suffix, int indent)
{
    auto* h = new QHBoxLayout();
    h->setContentsMargins(indent, 0, 0, 0);
    h->setSpacing(8);
    if (!label.isEmpty())
    {
        h->addWidget(new QLabel(label));
    }
    h->addWidget(widget);
    if (!suffix.isEmpty())
    {
        h->addWidget(new QLabel(suffix));
    }
    h->addStretch();
    v->addLayout(h);
    return h;
}

/** @brief Grey inline comment after a widget. */
QLabel* inline_comment(const QString& text)
{
    return settings_ui::comment_label(text);
}

QComboBox* combo(const QStringList& items, const QString& current)
{
    auto* c = new settings_ui::c_menu_combo();
    c->addItems(items);
    const int i = c->findText(current);
    c->setCurrentIndex(i >= 0 ? i : 0);
    return c;
}

QSpinBox* spin(int min, int max, int value, int width)
{
    auto* s = new QSpinBox();
    s->setRange(min, max);
    s->setValue(value);
    s->setFixedWidth(width);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    return s;
}

/** @brief Radio group laid out vertically (indented) or horizontally. */
QList<QRadioButton*> radios(QVBoxLayout* v, const QString& label, const QStringList& items, int checked,
                            bool horizontal, int indent)
{
    QList<QRadioButton*> list;
    auto* group = new QButtonGroup(v);
    auto* h = new QHBoxLayout();
    h->setContentsMargins(indent, 0, 0, 0);
    h->setSpacing(12);
    if (!label.isEmpty())
    {
        h->addWidget(new QLabel(label));
    }
    QVBoxLayout* col = nullptr;
    if (!horizontal)
    {
        if (!label.isEmpty())
        {
            h->addStretch();
            v->addLayout(h);
        }
        col = new QVBoxLayout();
        col->setContentsMargins(indent + settings_ui::k_checkbox_indent, 0, 0, 0);
        v->addLayout(col);
    }
    for (int i = 0; i < items.size(); ++i)
    {
        auto* r = new QRadioButton(items[i]);
        r->setChecked(i == checked);
        group->addButton(r, i);
        (horizontal ? static_cast<QBoxLayout*>(h) : col)->addWidget(r);
        list << r;
    }
    if (horizontal)
    {
        h->addStretch();
        v->addLayout(h);
    }
    return list;
}

/** @brief Enables dependants while a checkbox is checked. */
void depends(QCheckBox* master, const QList<QWidget*>& children)
{
    auto update = [master, children]()
    {
        for (QWidget* w : children)
        {
            w->setEnabled(master->isChecked());
        }
    };
    QObject::connect(master, &QCheckBox::toggled, master, update);
    update();
}

/** @brief Description-only parent page (e.g. Code Completion). */
QWidget* description_page(const QString& text)
{
    QVBoxLayout* v = nullptr;
    QWidget* w = page(&v);
    auto* l = new QLabel(text);
    l->setWordWrap(true);
    v->addWidget(l);
    v->addStretch();
    return w;
}

} // namespace ed

c_editor_settings_pages::c_editor_settings_pages(const QString& project_root, QObject* parent)
    : QObject(parent), m_root(project_root), m_options(editor_options_t::load())
{
    // A new Settings dialog starts from the saved font/scheme, not from a cancelled dialog's edits.
    preview::c_preview_hub::instance().reset_from_saved();
}

void c_editor_settings_pages::bind(QWidget* widget, const QString& key)
{
    QSettings s;
    const QString full = QStringLiteral("editor_stored/") + key;
    if (s.contains(full))
    {
        const QVariant v = s.value(full);
        if (auto* c = qobject_cast<QCheckBox*>(widget))
        {
            c->setChecked(v.toBool());
        }
        else if (auto* r = qobject_cast<QRadioButton*>(widget))
        {
            r->setChecked(v.toBool());
        }
        else if (auto* cb = qobject_cast<QComboBox*>(widget))
        {
            const int i = cb->findText(v.toString());
            if (i >= 0)
            {
                cb->setCurrentIndex(i);
            }
            else if (cb->isEditable())
            {
                cb->setEditText(v.toString());
            }
        }
        else if (auto* sp = qobject_cast<QSpinBox*>(widget))
        {
            sp->setValue(v.toInt());
        }
        else if (auto* d = qobject_cast<QDoubleSpinBox*>(widget))
        {
            d->setValue(v.toDouble());
        }
        else if (auto* e = qobject_cast<QLineEdit*>(widget))
        {
            e->setText(v.toString());
        }
    }
    m_bound.append({ widget, full });
}

QWidget* c_editor_settings_pages::build_general()
{
    using namespace ed;
    QVBoxLayout* v = nullptr;
    QWidget* w = page(&v);

    section(v, tr("Mouse Control"));
    m_ctrl_wheel = check(v, tr("Change font size with Ctrl+Mouse Wheel in:"), m_options.ctrl_wheel_zoom);
    const auto zoom_scope =
        radios(v, {}, { tr("Active editor"), tr("All editors") }, 0, true, settings_ui::k_checkbox_indent);
    depends(m_ctrl_wheel, { zoom_scope[0], zoom_scope[1] });
    bind(zoom_scope[1], QStringLiteral("zoom_all_editors"));
    {
        auto* dnd = new QCheckBox(tr("Move code fragments with drag-and-drop"));
        dnd->setChecked(true);
        auto* h = new QHBoxLayout();
        h->addWidget(dnd);
        h->addWidget(inline_comment(tr("To copy, hold Ctrl while dragging")));
        h->addStretch();
        v->addLayout(h);
        bind(dnd, QStringLiteral("drag_and_drop"));
    }

    section(v, tr("Soft Wraps"));
    m_soft_wrap = new QCheckBox(tr("Soft-wrap these files:"));
    m_soft_wrap->setChecked(m_options.soft_wrap);
    m_soft_wrap_patterns = new QLineEdit(m_options.soft_wrap_patterns);
    m_soft_wrap_patterns->setMinimumWidth(240);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(m_soft_wrap);
        h->addWidget(m_soft_wrap_patterns, 1);
        v->addLayout(h);
    }
    v->addWidget(settings_ui::comment_label(tr("Use * and ? as wildcards and ; to separate patterns"), nullptr,
                                            settings_ui::k_checkbox_indent));
    depends(m_soft_wrap, { m_soft_wrap_patterns });
    auto* orig_indent = check(v, tr("Use the original line's indent for wrapped fragments"), true);
    bind(orig_indent, QStringLiteral("soft_wrap_original_indent"));
    auto* extra = spin(0, 20, 0, 48);
    row(v, tr("Add additional indent:"), extra, tr("symbols"), settings_ui::k_checkbox_indent);
    bind(extra, QStringLiteral("soft_wrap_extra_indent"));
    depends(orig_indent, { extra });
    bind(check(v, tr("Only show soft-wrap indicators for the current line"), true),
         QStringLiteral("soft_wrap_indicator_current"));

    section(v, tr("Virtual Space"));
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Allow caret placement:")));
        auto* eol = new QCheckBox(tr("After the end of line"));
        auto* tabs = new QCheckBox(tr("Inside tabs"));
        h->addWidget(eol);
        h->addWidget(tabs);
        h->addStretch();
        v->addLayout(h);
        bind(eol, QStringLiteral("virtual_after_eol"));
        bind(tabs, QStringLiteral("virtual_inside_tabs"));
    }
    bind(check(v, tr("Show virtual space at the bottom of the file"), false), QStringLiteral("virtual_bottom"));

    section(v, tr("Scroll Offset"));
    m_v_offset = spin(0, 50, m_options.vertical_scroll_offset);
    row(v, tr("Vertical scroll offset:"), m_v_offset);
    auto* vjump = spin(0, 50, 0);
    row(v, tr("Vertical scroll jump:"), vjump);
    bind(vjump, QStringLiteral("vertical_scroll_jump"));
    auto* hoff = spin(0, 50, 3);
    row(v, tr("Horizontal scroll offset:"), hoff);
    bind(hoff, QStringLiteral("horizontal_scroll_offset"));
    auto* hjump = spin(0, 50, 0);
    row(v, tr("Horizontal scroll jump:"), hjump);
    bind(hjump, QStringLiteral("horizontal_scroll_jump"));

    section(v, tr("Caret Movement"));
    // TODO: only the selected value is visible in the captures.
    auto* words = combo({ tr("Jump to the current word boundaries  TS IDE default") }, {});
    row(v, tr("When moving by words:"), words);
    bind(words, QStringLiteral("caret_words"));
    auto* breaks = combo({ tr("Jump to the next/previous line boundaries  TS IDE default") }, {});
    row(v, tr("Upon line break:"), breaks);
    bind(breaks, QStringLiteral("caret_line_break"));

    section(v, tr("Scrolling"));
    m_smooth = check(v, tr("Enable smooth scrolling"), m_options.smooth_scrolling);
    const auto caret = radios(
        v, tr("Caret behavior:"),
        { tr("Keep the caret in place, scroll editor canvas"), tr("Move caret, minimize editor scrolling") }, 0, false);
    bind(caret[1], QStringLiteral("scroll_move_caret"));

    section(v, tr("Rich-Text Copy"));
    {
        auto* rich = new QCheckBox(tr("Copy (Ctrl+C) as rich text"));
        rich->setChecked(true);
        auto* h = new QHBoxLayout();
        h->addWidget(rich);
        h->addWidget(inline_comment(tr("All formatting will be copied, including font, colors and so on")));
        h->addStretch();
        v->addLayout(h);
        bind(rich, QStringLiteral("rich_copy"));
        auto* scheme = combo({ tr("Active scheme") }, {}); // TODO: other entries not captured
        row(v, tr("Color scheme for copied fragment:"), scheme, {}, settings_ui::k_checkbox_indent);
        bind(scheme, QStringLiteral("rich_copy_scheme"));
        ed::depends(rich, { scheme });
    }

    section(v, tr("On Save"));
    m_strip_enabled = new QCheckBox(tr("Remove trailing spaces on:"));
    m_strip_enabled->setChecked(m_options.strip_trailing_enabled);
    m_strip = combo({ tr("Modified lines"), tr("All") }, m_options.strip_trailing);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(m_strip_enabled);
        h->addWidget(m_strip);
        h->addStretch();
        v->addLayout(h);
    }
    m_keep_caret = check(v, tr("Keep trailing spaces on caret line"), m_options.keep_caret_line_spaces,
                         settings_ui::k_checkbox_indent);
    depends(m_strip_enabled, { m_strip, m_keep_caret });
    m_remove_blank =
        check(v, tr("Remove trailing blank lines at the end of saved files"), m_options.remove_trailing_blank_lines);
    m_ensure_newline = check(v, tr("Ensure every saved file ends with a line break"), m_options.ensure_newline_at_eof);

    section(v, tr("Go to Declaration or Usages"));
    const auto go = radios(v, tr("When invoked on a symbol with predeclaration:"),
                           { tr("Show usages popup"), tr("Jump to predeclaration") }, 0, false);
    bind(go[1], QStringLiteral("goto_jump_predeclaration"));
    v->addStretch();
    return w;
}

QWidget* c_editor_settings_pages::build_appearance()
{
    using namespace ed;
    QVBoxLayout* v = nullptr;
    QWidget* w = page(&v);

    section(v, tr("Caret"));
    m_blink = new QCheckBox(tr("Caret blinking (ms):"));
    m_blink->setChecked(m_options.caret_blinking);
    m_blink_ms = spin(100, 2000, m_options.caret_blink_ms);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(m_blink);
        h->addWidget(m_blink_ms);
        h->addStretch();
        v->addLayout(h);
    }
    depends(m_blink, { m_blink_ms });
    bind(check(v, tr("Use smooth caret blinking"), false), QStringLiteral("smooth_blink"));
    m_block_caret = check(v, tr("Use block caret"), m_options.block_caret);
    bind(check(v, tr("Use full line height caret"), false), QStringLiteral("full_height_caret"));
    {
        auto* smooth = new QCheckBox(tr("Use smooth caret movement"));
        auto* mode = combo({ tr("Snappy") }, {}); // TODO: other modes not captured
        auto* h = new QHBoxLayout();
        h->addWidget(smooth);
        h->addWidget(mode);
        h->addStretch();
        v->addLayout(h);
        bind(smooth, QStringLiteral("smooth_caret"));
        bind(mode, QStringLiteral("smooth_caret_mode"));
        depends(smooth, { mode });
    }

    section(v, tr("Code Structure"));
    m_hard_wrap_guide =
        check(v, tr("Show hard wrap and visual guides (configured in Code Style options)"), m_options.hard_wrap_guide);
    m_line_numbers = new QCheckBox(tr("Show line numbers:"));
    m_line_numbers->setChecked(m_options.line_numbers);
    {
        auto* mode = combo({ tr("Absolute") }, {}); // TODO: other modes not captured
        auto* h = new QHBoxLayout();
        h->addWidget(m_line_numbers);
        h->addWidget(mode);
        h->addStretch();
        v->addLayout(h);
        bind(mode, QStringLiteral("line_numbers_mode"));
        depends(m_line_numbers, { mode });
    }
    bind(check(v, tr("Show method separators"), false), QStringLiteral("method_separators"));
    m_indent_guides = check(v, tr("Show indent guides"), m_options.indent_guides);

    section(v, tr("Presentation"));
    {
        auto* brackets = new QCheckBox(tr("Enable bracket colorization"));
        auto* badge = new QLabel(tr("New"));
        badge->setStyleSheet(QStringLiteral("QLabel { background:#2E4D89; color:#DFE1E5; border-radius:7px;"
                                            " padding:0px 6px; font-size:11px; }"));
        auto* h = new QHBoxLayout();
        h->addWidget(brackets);
        h->addWidget(badge);
        h->addStretch();
        v->addLayout(h);
        bind(brackets, QStringLiteral("bracket_colorization"));
    }
    bind(check(v, tr("Highlight occurrences of selected text"), true), QStringLiteral("highlight_selection"));
    m_whitespace = check(v, tr("Show whitespaces"), m_options.show_whitespaces);
    {
        auto* h = new QVBoxLayout();
        h->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        QList<QWidget*> kids;
        for (const QString& kind : { tr("Leading"), tr("Inner"), tr("Trailing"), tr("Selection") })
        {
            auto* c = new QCheckBox(kind);
            c->setChecked(true);
            h->addWidget(c);
            bind(c, QStringLiteral("whitespace_") + kind.toLower());
            kids << c;
        }
        v->addLayout(h);
        depends(m_whitespace, kids);
    }
    {
        auto* render = new QCheckBox(tr("Render documentation comments"));
        auto* h = new QHBoxLayout();
        h->addWidget(render);
        h->addWidget(
            inline_comment(tr("Also in <a href=\"#\" style=\"color:#71A1FE;text-decoration:none\">Reader mode</a>")));
        h->addStretch();
        v->addLayout(h);
        bind(render, QStringLiteral("render_doc"));
    }
    bind(check(v, tr("Calculate rendered doc comments in non-reader mode"), false), QStringLiteral("render_doc_calc"));
    bind(check(v, tr("Use editor font for inlay hints"), false), QStringLiteral("inlay_editor_font"));
    {
        auto* tags = check(v, tr("Enable HTML/XML tag tree highlighting"), true);
        bind(tags, QStringLiteral("tag_tree"));
        auto* levels = spin(1, 20, 6, 48);
        auto* opacity = new QDoubleSpinBox();
        opacity->setRange(0.0, 1.0);
        opacity->setSingleStep(0.1);
        opacity->setValue(0.1);
        opacity->setFixedWidth(56);
        row(v, tr("Levels to highlight:"), levels, {}, settings_ui::k_checkbox_indent);
        row(v, tr("Opacity:"), opacity, {}, settings_ui::k_checkbox_indent);
        bind(levels, QStringLiteral("tag_tree_levels"));
        bind(opacity, QStringLiteral("tag_tree_opacity"));
        depends(tags, { levels, opacity });
    }
    bind(check(v, tr("Show CSS color preview as background"), false), QStringLiteral("css_color_bg"));

    section(v, tr("Code Assistance"));
    bind(check(v, tr("Show intention bulb"), true), QStringLiteral("intention_bulb"));
    bind(check(v, tr("Show preview for intention actions when available"), true), QStringLiteral("intention_preview"));
    bind(check(v, tr("Show code lens on scrollbar hover"), true), QStringLiteral("code_lens_hover"));
    v->addStretch();
    return w;
}

QWidget* c_editor_settings_pages::build_tabs()
{
    using namespace ed;
    QVBoxLayout* v = nullptr;
    QWidget* w = page(&v);

    section(v, tr("Appearance"));
    m_tab_placement = combo({ tr("Top"), tr("Bottom"), tr("Left"), tr("Right"), tr("None") }, m_options.tab_placement);
    row(v, tr("Tab placement:"), m_tab_placement);
    const auto rows = radios(v, tr("Show tabs in:"), { tr("One row, and if tabs don't fit:") }, 0, true);
    const auto fit =
        radios(v, {}, { tr("Scroll the tabs panel"), tr("Squeeze tabs") }, 0, false, settings_ui::k_checkbox_indent);
    auto* multi = new QRadioButton(tr("Multiple rows"));
    {
        auto* h = new QHBoxLayout();
        h->setContentsMargins(96, 0, 0, 0);
        h->addWidget(multi);
        h->addStretch();
        v->addLayout(h);
        // Same exclusive group as "One row".
        if (auto* group = rows[0]->group())
        {
            group->addButton(multi);
        }
    }
    bind(multi, QStringLiteral("tabs_multiple_rows"));
    bind(fit[1], QStringLiteral("tabs_squeeze"));
    bind(check(v, tr("Show pinned tabs in a separate row"), false), QStringLiteral("tabs_pinned_row"));
    m_tab_icon = check(v, tr("Show file icon"), m_options.tab_show_icon);
    m_tab_ext = check(v, tr("Show file extension"), m_options.tab_show_extension);
    bind(check(v, tr("Show directory for non-unique file names"), true), QStringLiteral("tabs_unique_dir"));
    m_tab_modified = check(v, tr("Mark modified"), m_options.tab_mark_modified);
    bind(check(v, tr("Show full path on mouse hover"), true), QStringLiteral("tabs_full_path_hover"));
    auto* close = combo({ tr("Right") }, {}); // TODO: other positions not captured
    row(v, tr("Close button position:"), close);
    bind(close, QStringLiteral("tabs_close_position"));

    section(v, tr("Tab Order"));
    bind(check(v, tr("Sort tabs alphabetically"), false), QStringLiteral("tabs_sort"));
    bind(check(v, tr("Open new tabs at the end"), false), QStringLiteral("tabs_open_at_end"));

    section(v, tr("Opening Policy"));
    auto* preview = check(v, tr("Enable preview tab"), false);
    bind(preview, QStringLiteral("tabs_preview"));
    v->addWidget(settings_ui::comment_label(
        tr("The preview tab is reused to show files selected with a single click in the Project tool window, "
           "and files opened during debugging."),
        nullptr, settings_ui::k_checkbox_indent));

    section(v, tr("Closing Policy"));
    m_tab_limit = spin(1, 200, m_options.tab_limit);
    row(v, tr("Tab limit:"), m_tab_limit);
    const auto exceed =
        radios(v, tr("When tabs exceed the limit:"), { tr("Close unchanged"), tr("Close unused") }, 1, false);
    bind(exceed[0], QStringLiteral("tabs_close_unchanged"));
    const auto activate =
        radios(v, tr("When the current tab is closed, activate:"),
               { tr("The tab on the left"), tr("The tab on the right"), tr("Most recently opened tab") }, 0, false);
    bind(activate[1], QStringLiteral("tabs_activate_right"));
    bind(activate[2], QStringLiteral("tabs_activate_recent"));

    section(v, tr("Database"));
    bind(check(v, tr("Always show qualified names for database objects in tab titles"), false),
         QStringLiteral("tabs_db_qualified"));
    bind(check(v, tr("Shorten datasource and object names in tab titles"), true), QStringLiteral("tabs_db_shorten"));
    v->addStretch();
    return w;
}

QWidget* c_editor_settings_pages::build_font()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* outer = new QHBoxLayout(w);
    outer->setContentsMargins(16, 8, 0, 0);
    outer->setSpacing(0);

    auto* left = new QWidget();
    left->setFixedWidth(340);
    auto* v = new QVBoxLayout(left);
    v->setContentsMargins(0, 0, 16, 0);
    v->setSpacing(8);

    m_font_family = new QComboBox();
    const QStringList families = QFontDatabase::families();
    for (const QString& f : families)
    {
        if (QFontDatabase::isFixedPitch(f) || f == m_options.font_family)
        {
            m_font_family->addItem(f);
        }
    }
    if (m_font_family->findText(QStringLiteral("JetBrains Mono")) < 0)
    {
        m_font_family->insertItem(0, QStringLiteral("JetBrains Mono"));
    }
    m_font_family->setCurrentIndex(qMax(0, m_font_family->findText(m_options.font_family)));
    m_font_family->setMinimumWidth(220);
    row(v, tr("Font:"), m_font_family);

    m_font_size = new QDoubleSpinBox();
    m_font_size->setRange(6.0, 72.0);
    m_font_size->setDecimals(1);
    m_font_size->setValue(m_options.font_size);
    m_font_size->setFixedWidth(64);
    m_font_size->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_line_height = new QDoubleSpinBox();
    m_line_height->setRange(0.6, 3.0);
    m_line_height->setSingleStep(0.1);
    m_line_height->setDecimals(1);
    m_line_height->setValue(m_options.line_height);
    m_line_height->setFixedWidth(56);
    m_line_height->setButtonSymbols(QAbstractSpinBox::NoButtons);
    {
        auto* h = new QHBoxLayout();
        h->setSpacing(8);
        h->addWidget(new QLabel(tr("Size:")));
        h->addWidget(m_font_size);
        h->addSpacing(12);
        h->addWidget(new QLabel(tr("Line height:")));
        h->addWidget(m_line_height);
        h->addStretch();
        v->addLayout(h);
    }
    m_ligatures = new QCheckBox(tr("Enable ligatures"));
    m_ligatures->setChecked(m_options.ligatures);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(m_ligatures);
        auto* help = new QLabel(QStringLiteral("ⓘ"));
        help->setToolTip(tr("Combine character sequences like -> or != into a single glyph if the font supports it"));
        h->addWidget(help);
        h->addStretch();
        v->addLayout(h);
    }
    v->addWidget(settings_ui::comment_label(tr("See line height and ligatures also in <a href=\"#\" "
                                               "style=\"color:#71A1FE;text-decoration:none\">Reader mode</a>")));

    // Collapsible "Typography Settings".
    auto* toggle = new QToolButton();
    toggle->setText(tr("Typography Settings"));
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setArrowType(Qt::RightArrow);
    toggle->setCheckable(true);
    toggle->setAutoRaise(true);
    auto* typo = new QWidget();
    auto* tv = new QVBoxLayout(typo);
    tv->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
    // TODO: the expanded "Typography Settings" section was not captured; these fields drive the live preview.
    auto* main_weight = combo({ tr("Regular"), tr("Light"), tr("Medium"), tr("Thin"), tr("ExtraLight") }, {});
    row(tv, tr("Main weight:"), main_weight);
    auto* bold_weight = combo({ tr("Bold"), tr("SemiBold"), tr("ExtraBold") }, {});
    row(tv, tr("Bold weight:"), bold_weight);
    auto* fallback = combo(QStringList { tr("<None>") } + families.mid(0, 40), {});
    row(tv, tr("Fallback font:"), fallback);
    bind(main_weight, QStringLiteral("font_main_weight"));
    bind(bold_weight, QStringLiteral("font_bold_weight"));
    bind(fallback, QStringLiteral("font_fallback"));
    m_font_main_weight = main_weight;
    m_font_bold_weight = bold_weight;
    m_font_fallback = fallback;
    typo->setVisible(false);
    connect(toggle, &QToolButton::toggled, typo,
            [toggle, typo](bool on)
            {
                typo->setVisible(on);
                toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
            });
    v->addWidget(toggle);
    v->addWidget(typo);
    v->addStretch();
    outer->addWidget(left);

    auto* line = new QFrame();
    line->setFrameShape(QFrame::VLine);
    line->setStyleSheet(QStringLiteral("color:#33353B;"));
    outer->addWidget(line);

    auto* right = new QWidget();
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    m_font_preview = new preview::c_code_preview(preview::e_preview_language::text);
    m_font_preview->setPlainText(tr("TS IDE is an Integrated Development Environment (IDE) designed\n"
                                    "to maximize productivity. It provides clever code completion,\n"
                                    "static code analysis, and refactorings, and lets\n"
                                    "you focus on the bright side of software development,\n"
                                    "making it an enjoyable experience.\n\n"
                                    "Default:\n"
                                    "abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ\n"
                                    " 0123456789 (){}[]\n"
                                    " +-*/= .,;:!? #&$%@|^\n\n"
                                    "Bold:\n"
                                    "abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ\n"
                                    " 0123456789 (){}[]\n"
                                    " +-*/= .,;:!? #&$%@|^\n\n"
                                    "<!-- -- != := === >= >- >=> |-> -> <$> </> #[ |||> |= ~@\n"));
    rv->addWidget(m_font_preview, 1);
    auto* hint = settings_ui::comment_label(tr("Enter any text to preview"));
    hint->setContentsMargins(8, 4, 0, 4);
    rv->addWidget(hint);
    outer->addWidget(right, 1);

    m_font_preview->set_bold_section(true);
    // Every control updates the preview immediately (reference shows the unapplied font).
    connect(m_font_family, &QComboBox::currentTextChanged, this, [this]() { publish_font(); });
    connect(m_font_size, &QDoubleSpinBox::valueChanged, this, [this]() { publish_font(); });
    connect(m_line_height, &QDoubleSpinBox::valueChanged, this, [this]() { publish_font(); });
    connect(m_ligatures, &QCheckBox::toggled, this, [this]() { publish_font(); });
    for (QComboBox* c : { m_font_main_weight, m_font_bold_weight, m_font_fallback })
    {
        connect(c, &QComboBox::currentTextChanged, this, [this]() { publish_font(); });
    }
    publish_font();
    return w;
}

void c_editor_settings_pages::publish_font()
{
    if (!m_font_family)
    {
        return;
    }
    preview::font_t f;
    f.family = m_font_family->currentText();
    f.size = m_font_size->value();
    f.line_height = m_line_height->value();
    f.ligatures = m_ligatures->isChecked();
    f.main_weight = preview::weight_from_name(m_font_main_weight->currentText());
    f.bold_weight = preview::weight_from_name(m_font_bold_weight->currentText());
    f.fallback = m_font_fallback->currentIndex() > 0 ? m_font_fallback->currentText() : QString();
    preview::c_preview_hub::instance().set_font(f);
}

int c_editor_settings_pages::font_size() const
{
    return m_font_size ? qRound(m_font_size->value()) : qRound(m_options.font_size);
}

bool c_editor_settings_pages::line_numbers() const
{
    return m_line_numbers ? m_line_numbers->isChecked() : m_options.line_numbers;
}

void c_editor_settings_pages::apply()
{
    preview::c_preview_hub::instance().save_scheme();
    for (preview::c_code_preview* p : m_style_previews + m_java_previews)
    {
        p->mark_applied();
    }
    editor_options_t o = m_options;
    if (m_font_family)
    {
        o.font_family = m_font_family->currentText();
        o.font_size = m_font_size->value();
        o.line_height = m_line_height->value();
        o.ligatures = m_ligatures->isChecked();
    }
    if (m_ctrl_wheel)
    {
        o.ctrl_wheel_zoom = m_ctrl_wheel->isChecked();
        o.soft_wrap = m_soft_wrap->isChecked();
        o.soft_wrap_patterns = m_soft_wrap_patterns->text();
        o.smooth_scrolling = m_smooth->isChecked();
        o.vertical_scroll_offset = m_v_offset->value();
        o.strip_trailing_enabled = m_strip_enabled->isChecked();
        o.strip_trailing = m_strip->currentText();
        o.keep_caret_line_spaces = m_keep_caret->isChecked();
        o.remove_trailing_blank_lines = m_remove_blank->isChecked();
        o.ensure_newline_at_eof = m_ensure_newline->isChecked();
    }
    if (m_blink)
    {
        o.caret_blinking = m_blink->isChecked();
        o.caret_blink_ms = m_blink_ms->value();
        o.block_caret = m_block_caret->isChecked();
        o.line_numbers = m_line_numbers->isChecked();
        o.show_whitespaces = m_whitespace->isChecked();
        o.indent_guides = m_indent_guides->isChecked();
        o.hard_wrap_guide = m_hard_wrap_guide->isChecked();
    }
    if (m_tab_placement)
    {
        o.tab_placement = m_tab_placement->currentText();
        o.tab_show_icon = m_tab_icon->isChecked();
        o.tab_show_extension = m_tab_ext->isChecked();
        o.tab_mark_modified = m_tab_modified->isChecked();
        o.tab_limit = m_tab_limit->value();
    }
    if (m_line_separator)
    {
        o.line_separator = m_line_separator->currentText();
        o.hard_wrap_at = m_hard_wrap->value();
    }
    if (m_indent_style)
    {
        o.use_tabs = m_indent_style->isChecked();
        o.indent_size = m_indent_size->value();
        o.tab_width = m_tab_width->value();
        o.clang_format = m_engine_clangformat->isChecked();
    }
    o.save();
    m_options = o;

    QSettings s;
    for (const auto& [widget, key] : m_bound)
    {
        if (auto* c = qobject_cast<QCheckBox*>(widget))
        {
            s.setValue(key, c->isChecked());
        }
        else if (auto* r = qobject_cast<QRadioButton*>(widget))
        {
            s.setValue(key, r->isChecked());
        }
        else if (auto* cb = qobject_cast<QComboBox*>(widget))
        {
            s.setValue(key, cb->currentText());
        }
        else if (auto* sp = qobject_cast<QSpinBox*>(widget))
        {
            s.setValue(key, sp->value());
        }
        else if (auto* d = qobject_cast<QDoubleSpinBox*>(widget))
        {
            s.setValue(key, d->value());
        }
        else if (auto* e = qobject_cast<QLineEdit*>(widget))
        {
            s.setValue(key, e->text());
        }
    }
    file_templates::save(m_templates);
}

} // namespace ts_ide
