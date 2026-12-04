/**
 * @file dialogs/settings_pages_editor_more.cpp
 * @brief Settings › Editor pages with custom layouts transcribed from reference: Code Completion, Postfix Completion,
 *        Color Scheme (+ font pages), Code Style language pages, Copyright › Formatting, Live Templates › C/C++,
 *        Intentions, TextMate Bundles and the page registration.
 *
 * Only content visible in the reference 2026.3 captures is reproduced; uncaptured parts are marked with TODO.
 */
#include "dialogs/settings_pages_editor.h"

#include "core/theme.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_editor_util.h"
#include "dialogs/settings_spec_page.h"
#include "dialogs/settings_ui.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

QLabel* link_label(const QString& text)
{
    auto* l = new QLabel(
        QStringLiteral("<a href=\"#\" style=\"color:#71A1FE;text-decoration:none\">%1</a>").arg(text.toHtmlEscaped()));
    l->setCursor(Qt::PointingHandCursor);
    return l;
}

QToolButton* flat(const QString& glyph)
{
    auto* b = new QToolButton();
    b->setText(glyph);
    b->setAutoRaise(true);
    b->setFixedSize(24, 24);
    return b;
}

QHBoxLayout* glyph_bar(const QStringList& glyphs)
{
    auto* h = new QHBoxLayout();
    h->setSpacing(2);
    for (const QString& g : glyphs)
    {
        h->addWidget(flat(g));
    }
    h->addStretch();
    return h;
}

QPlainTextEdit* sample(const QString& text)
{
    auto* e = new QPlainTextEdit(text);
    e->setReadOnly(true);
    e->setLineWrapMode(QPlainTextEdit::NoWrap);
    e->setFont(editor_font());
    return e;
}

/** @brief Checkable tree from "Group:item;item|Group:…" ("!" prefix = unchecked, "-" = partially checked group). */
QTreeWidget* check_tree(const QStringList& groups, bool expanded)
{
    auto* tree = new QTreeWidget();
    tree->setHeaderHidden(true);
    for (const QString& g : groups)
    {
        const QString title = g.section(QLatin1Char(':'), 0, 0);
        auto* top = new QTreeWidgetItem(tree, { title.startsWith(QLatin1Char('-')) ? title.mid(1) : title });
        top->setFlags(top->flags() | Qt::ItemIsUserCheckable);
        top->setCheckState(0, title.startsWith(QLatin1Char('-')) ? Qt::PartiallyChecked : Qt::Checked);
        top->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        const QString children = g.section(QLatin1Char(':'), 1);
        for (const QString& c : children.split(QLatin1Char(';'), Qt::SkipEmptyParts))
        {
            auto* item = new QTreeWidgetItem(top, { c.startsWith(QLatin1Char('!')) ? c.mid(1) : c });
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, c.startsWith(QLatin1Char('!')) ? Qt::Unchecked : Qt::Checked);
        }
        top->setExpanded(expanded && !children.isEmpty());
    }
    return tree;
}

/** @brief Right side "You have selected …" description + Before/After samples (Postfix, Intentions). */
QWidget* before_after(const QString& description, const QString& before, const QString& after)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(8, 0, 0, 0);
    auto* d = new QLabel(description);
    d->setWordWrap(true);
    v->addWidget(d);
    v->addStretch();
    v->addWidget(new QLabel(QObject::tr("Before:")));
    v->addWidget(sample(before), 2);
    v->addWidget(new QLabel(QObject::tr("After:")));
    v->addWidget(sample(after), 2);
    return w;
}

} // namespace

QWidget* c_editor_settings_pages::build_spec_page(const QString& path)
{
    return spec_page::build(spec_for(path), QStringLiteral("spec/Editor/") + path,
                            [this](QWidget* w, const QString& key) { bind(w, key); });
}

QWidget* c_editor_settings_pages::build_postfix()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    auto* enable = new QCheckBox(tr("Enable postfix completion"));
    enable->setChecked(true);
    bind(enable, QStringLiteral("postfix_enabled"));
    v->addWidget(enable);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Expand templates with")));
        auto* key = ed::combo({ tr("Tab") }, {}); // TODO: other keys not captured
        bind(key, QStringLiteral("postfix_key"));
        h->addWidget(key);
        h->addStretch();
        v->addLayout(h);
    }
    auto* split = new QSplitter(Qt::Horizontal);
    auto* left = new QWidget();
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->addLayout(glyph_bar({ QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✎"), QStringLiteral("⧉") }));
    // TODO: the JavaScript group continues below the captured viewport; further groups were not captured.
    lv->addWidget(check_tree(
        { QStringLiteral("TypeScript:cast"),
          QStringLiteral("Rust:assert;dbg;dbgr;debug_assert;deref;else;err;for;if;iter;lambda;let;match;not;ok;par;"
                         "println;ref;ref;refm;refm;slice;some;sublist;while;whilenot;wrap"),
          QStringLiteral("JavaScript:!;arg;await;const;destruct;destructAll;dforof;else;fori;forin") },
        true));
    split->addWidget(left);
    split->addWidget(before_after(
        tr("You have selected a postfix completion language group.\nBy clicking the checkbox, you can enable or "
           "disable "
           "all postfix templates for this language.\nTo show the details of a particular postfix template select it "
           "inside the group."),
        tr("Sample code for the selected\ntemplate will be shown here.\nA flashing rectangle shows where\nthe template "
           "can be used."),
        tr("The result of the Postfix completion\nwill be shown here.")));
    split->setSizes({ 380, 400 });
    v->addWidget(split, 1);
    return w;
}

QWidget* c_editor_settings_pages::build_scheme_font(bool console)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    v->addWidget(color_scheme_row());
    auto* use =
        new QCheckBox(console ? tr("Use console font instead of the") : tr("Use color scheme font instead of the"));
    {
        auto* h = new QHBoxLayout();
        h->addWidget(use);
        h->addWidget(link_label(tr("default")));
        h->addWidget(new QLabel(QStringLiteral("(JetBrains Mono,13)")));
        h->addStretch();
        v->addLayout(h);
    }
    bind(use, console ? QStringLiteral("console_font_custom") : QStringLiteral("scheme_font_custom"));
    auto* box = new QWidget();
    auto* g = new QGridLayout(box);
    g->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
    auto* family = ed::combo({ QStringLiteral("JetBrains Mono") }, {});
    auto* fallback = ed::combo({ tr("<None>") }, {});
    g->addWidget(new QLabel(tr("Font:")), 0, 0);
    g->addWidget(family, 0, 1);
    g->addWidget(new QLabel(tr("Fallback font:")), 0, 2);
    g->addWidget(fallback, 0, 3);
    auto* mono = new QCheckBox(tr("Show only monospaced fonts"));
    mono->setChecked(true);
    g->addWidget(mono, 1, 1);
    g->addWidget(settings_ui::comment_label(tr("Used for symbols not supported\nby the main font")), 1, 3);
    auto* size = new QLineEdit(QStringLiteral("13.0"));
    size->setFixedWidth(48);
    auto* height = new QLineEdit(QStringLiteral("1.2"));
    height->setFixedWidth(40);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Size:")));
        h->addWidget(size);
        h->addWidget(new QLabel(tr("Line height:")));
        h->addWidget(height);
        h->addStretch();
        g->addLayout(h, 2, 0, 1, 4);
    }
    auto* lig = new QCheckBox(tr("Enable ligatures"));
    g->addWidget(lig, 3, 0, 1, 4);
    g->addWidget(
        settings_ui::comment_label(tr("See line height and ligatures also in "
                                      "<a href=\"#\" style=\"color:#71A1FE;text-decoration:none\">Reader mode</a>")),
        4, 0, 1, 4);
    g->setColumnStretch(4, 1);
    v->addWidget(box);
    ed::depends(use, { box });
    v->addStretch();
    auto* preview_text =
        sample(tr("TS IDE is an Integrated\nDevelopment Environment (IDE) designed\nto maximize productivity. "
                  "It provides\nclever code completion, static code\nanalysis, and refactorings, and lets\n"
                  "you focus on the bright side of\nsoftware development making\nit an enjoyable experience.\n\n"
                  "Default:\nabcdefghijklmnopqrstuvwxyz\nABCDEFGHIJKLMNOPQRSTUVWXYZ\n0123456789 (){}[]\n"
                  "+ - * / = .,;:!? #&$%@|^\n\nBold:\nabcdefghijklmnopqrstuvwxyz\nABCDEFGHIJKLMNOPQRSTUVWXYZ\n"
                  "0123456789 (){}[]\n+ - * / = .,;:!? #&$%@|^\n"));
    v->addWidget(preview_text, 2);
    v->addWidget(settings_ui::comment_label(tr("Enter any text to preview")));
    return w;
}

/**
 * @brief Code Style page of a non-C++ language: scheme row, Indents Detection note and the language's tabs.
 *
 * @p first is the transcription of the tab open in the capture; other tabs were not captured (TODO).
 */
static QWidget* language_style_page(c_editor_settings_pages* self, const QStringList& tabs, int open_tab,
                                    const QString& first, const QString& key,
                                    const std::function<QWidget*(const QString&, const QString&)>& build)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(QObject::tr("Scheme:")));
        h->addWidget(ed::combo({ QObject::tr("Default  IDE") }, {}));
        h->addWidget(flat(QStringLiteral("⚙")));
        h->addStretch();
        v->addLayout(h);
    }
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(QStringLiteral("⚠ ") + QObject::tr("Settings may be overridden by Indents Detection")));
        h->addWidget(link_label(QObject::tr("Disable")));
        h->addStretch();
        v->addLayout(h);
    }
    if (tabs.isEmpty())
    {
        v->addWidget(build(first, key), 1);
        return w;
    }
    auto* t = new settings_ui::c_wrapping_tab_widget();
    for (int i = 0; i < tabs.size(); ++i)
    {
        // TODO: only the tab open in the capture is transcribed.
        t->addTab(i == open_tab ? build(first, key + QLatin1Char('/') + tabs[i]) : new QWidget(), tabs[i]);
    }
    t->setCurrentIndex(open_tab);
    v->addWidget(t, 1);
    Q_UNUSED(self);
    return w;
}

void c_editor_settings_pages::register_pages(c_settings_dialog* dialog)
{
    const QString e = tr("Editor");
    auto path = [&e](const QString& rest) { return e + QLatin1Char('|') + rest; };
    auto opts = [this](bool project, QStringList words = {})
    {
        settings_page_options_t o;
        o.project_level = project;
        o.keywords = words;
        o.apply = [this]() { apply(); };
        o.apply_group = QStringLiteral("editor");
        return o;
    };
    auto spec = [&](const QString& rest, bool project = false)
    { dialog->register_lazy_page(path(rest), [this, rest]() { return build_spec_page(rest); }, opts(project)); };
    auto group = [&](const QString& rest, const QString& description, bool project = false)
    {
        settings_page_options_t o;
        o.project_level = project;
        o.description = description;
        dialog->register_page(path(rest), nullptr, o);
    };
    auto spec_build = [this](const QString& text, const QString& key)
    {
        return spec_page::build(text, QStringLiteral("spec/Editor/") + key,
                                [this](QWidget* w, const QString& k) { bind(w, k); });
    };

    // 025 — Editor (group page with the reference description).
    dialog->register_page(
        e, nullptr,
        { false,
          {},
          tr("Personalize source code appearance by changing fonts, highlighting styles, indents, etc. "
             "Customize the Editor from line numbers, caret placement and tabs to source code "
             "inspections, setting up templates and file encodings.") });

    // 026–049 — General and its children (tree order as in the reference).
    dialog->register_page(path(tr("General")), build_general(),
                          opts(false, { tr("soft wrap"), tr("trailing spaces") }));
    spec(QStringLiteral("General|Auto Import"), true);
    dialog->register_page(path(QStringLiteral("General|Appearance")), build_appearance(),
                          opts(false, { tr("line numbers"), tr("whitespace"), tr("caret") }));
    spec(QStringLiteral("General|Breadcrumbs"));
    dialog->register_page(path(QStringLiteral("General|Code Completion")),
                          ed::description_page(tr("Provides code suggestions while typing, displayed either in a popup "
                                                  "or inline in the editor")),
                          opts(false));
    spec(QStringLiteral("General|Code Completion|Popup"));
    spec(QStringLiteral("General|Code Completion|Inline"));
    spec(QStringLiteral("General|Code Folding"));
    spec(QStringLiteral("General|Console"));
    dialog->register_page(path(QStringLiteral("General|Editor Tabs")), build_tabs(), opts(false, { tr("tab limit") }));
    spec(QStringLiteral("General|Gutter Icons"));
    dialog->register_page(path(QStringLiteral("General|Postfix Completion")), build_postfix(), opts(false));
    spec(QStringLiteral("General|Smart Keys"));
    for (const QString& lang :
         { QStringLiteral("YAML"), QStringLiteral("JSON"), QStringLiteral("Markdown"), QStringLiteral("Rust"),
           QStringLiteral("HTML/CSS"), QStringLiteral("JavaScript"), QStringLiteral("React"), QStringLiteral("SQL"),
           QStringLiteral("C/C++"), QStringLiteral("Python") })
    {
        spec(QStringLiteral("General|Smart Keys|") + lang);
    }
    spec(QStringLiteral("General|Sticky Lines"));

    // 050–051
    spec(QStringLiteral("Code Editing"));
    dialog->register_page(path(tr("Font")), build_font(),
                          opts(false, { tr("size"), tr("ligatures"), tr("line height") }));

    // 052–101 — Color Scheme.
    const QString cs = path(tr("Color Scheme"));
    dialog->register_page(cs, build_color_scheme(), opts(false, { tr("theme"), tr("colors") }));
    auto scheme_print = []()
    {
        const preview::scheme_t& sc = preview::c_preview_hub::instance().scheme();
        const preview::scheme_t base = preview::scheme_t::named(sc.name);
        QString out;
        for (auto it = sc.attrs.cbegin(); it != sc.attrs.cend(); ++it)
        {
            if (!(base.attrs.value(it.key()) == it.value()))
            {
                const preview::attr_style_t& a = it.value();
                out += QStringLiteral("|%1:%2:%3:%4:%5:%6")
                           .arg(it.key(), a.fg.name(), a.bg.name())
                           .arg(a.bold)
                           .arg(a.italic)
                           .arg(a.effect);
            }
        }
        return out;
    };
    for (const QString& child : color_scheme_children())
    {
        settings_page_options_t o = opts(false);
        o.fingerprint = scheme_print;
        o.revert = [this]()
        {
            preview::c_preview_hub::instance().reset_from_saved();
            publish_font();
        };
        auto page = [this, child]()
        {
            return child == QLatin1String("Color Scheme Font") ? build_scheme_font(false)
                   : child == QLatin1String("Console Font")    ? build_scheme_font(true)
                                                               : build_color_child(child.section(QLatin1Char('|'), -1));
        };
        dialog->register_lazy_page(cs + QLatin1Char('|') + child, page,
                                   child.contains(QLatin1String("Font")) ? opts(false) : o);
    }

    // 102–142 — Code Style.
    const QString style = path(tr("Code Style"));
    dialog->register_page(style, build_code_style(), opts(false, { tr("hard wrap"), tr("line separator") }));
    dialog->register_lazy_page(
        style + QStringLiteral("|C/C++"), [this]() { return build_cpp_style(); },
        opts(false, { tr("indent"), tr("braces"), tr("clang-format") }));
    dialog->register_lazy_page(
        style + QStringLiteral("|Java"), [this]() { return build_java_style(); },
        opts(false, { tr("indent"), tr("braces"), tr("wrapping"), tr("blank lines") }));
    const QString tabs_indents = QStringLiteral(R"([ ] Use tab character
  [ ] Smart tabs
Tab size: ¦ {4}
Indent: ¦ {4}
Continuation indent: ¦ {8}
[ ] Keep indents on empty lines)");
    struct lang_t
    {
        QString name;
        QStringList tabs;
        int open;
        QString first;
    };
    QString ti = tabs_indents;
    const QList<lang_t> langs = {
        { QStringLiteral("CMake"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Wrapping and Braces"), tr("Blank Lines"), tr("Other") },
          0,
          ti },
        { QStringLiteral("Angular HTML template"),
          { tr("Spaces"), tr("Wrapping and Braces"), tr("Arrangement") },
          0,
          QStringLiteral("## Within\n[x] Interpolations") },
        { QStringLiteral("Devicetree"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Wrapping and Braces"), tr("Blank Lines") },
          0,
          QString(ti).replace(QStringLiteral("[ ] Use tab"), QStringLiteral("[x] Use tab")) },
        { QStringLiteral("HTML"),
          { tr("Tabs and Indents"), tr("Other"), tr("Arrangement"), tr("Code Generation") },
          3,
          QStringLiteral("## Comments\n[x] Line comment at first column\n[x] Block comment at first column\n[ ] Add "
                         "spaces around block comments") },
        { QStringLiteral("HTTP Request"),
          { tr("Tabs and Indents"), tr("Wrapping and Braces"), tr("Spaces") },
          0,
          QStringLiteral("Indent: ¦ {4}\nURL parts indent: ¦ {4}") },
        { QStringLiteral("JavaScript"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Wrapping and Braces"), tr("Blank Lines"), tr("Punctuation"),
            tr("Code Generation"), tr("Imports"), tr("Arrangement") },
          0,
          QString(ti).replace(QStringLiteral("{8}"), QStringLiteral("{4}")) +
              QStringLiteral("\n[x] Indent chained methods\n[ ] Indent all chained calls in a group") },
        { QStringLiteral("JSON"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Blank Lines"), tr("Wrapping and Braces") },
          0,
          QString(ti).replace(QStringLiteral("Indent: ¦ {4}"), QStringLiteral("Indent: ¦ {2}")) },
        { QStringLiteral("Makefile"),
          { tr("Tabs and Indents") },
          0,
          QStringLiteral("[x] Use tab character\nTab size: ¦ {4}\nIndent: ¦ {4}") },
        // TODO: Markdown's "Wrapping and Braces" is an option table; only its visible rows are transcribed.
        { QStringLiteral("Markdown"),
          { tr("Wrapping and Braces"), tr("Tabs and Indents"), tr("Blank Lines"), tr("Spaces") },
          0,
          QStringLiteral(
              "Hard wrap at: ¦ ~Default: 120~\nWrap on typing ¦ ~Default: No~\n[x] Wrap long text\n[x] Wrap text "
              "inside block quotes\n"
              "Visual guides ¦ ~Default: None~\n## When reformatting\n[x] Keep line breaks inside text blocks\n"
              "[x] Insert block quote arrows\n[x] Format tables\nTable style ¦ ~Aligned~") },
        { QStringLiteral("Mermaid"), { tr("Tabs and Indents"), tr("Blank Lines"), tr("Spaces") }, 0, ti },
        { QStringLiteral("Python"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Wrapping and Braces"), tr("Blank Lines"), tr("Imports"),
            tr("Other") },
          0,
          ti },
        { QStringLiteral("QML"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Wrapping and Braces"), tr("Blank Lines") },
          0,
          QString(ti).replace(QStringLiteral("{8}"), QStringLiteral("{4}")) +
              QStringLiteral("\n[x] Indent chained methods\n[ ] Indent all chained calls in a group") },
        { QStringLiteral("Rust"),
          { tr("Tabs and Indents"), tr("Spaces"), tr("Wrapping and Braces"), tr("Blank Lines"), tr("Code Generation") },
          0,
          QString(ti).replace(QStringLiteral("{8}"), QStringLiteral("{4}")) },
        { QStringLiteral("Shell Script"),
          {},
          0,
          QStringLiteral(
              "[ ] Allow line breaks after binary operators\n[ ] Indent case statements\n[ ] Add space after redirect "
              "operators\n"
              "[ ] Keep column alignment padding\n[ ] Minify program to reduce its size\n[x] Use Unix line separators "
              "(\\n)\n"
              "## Indent\n[ ] Use tab character\nTab size: ¦ [[2]]\nIndent: ¦ [[2]]\n## Shfmt formatter\nPath: ¦ [[]]\n"
              "-- ⚠ Invalid path. Download missing formatter") },
    };
    for (const lang_t& l : langs)
    {
        dialog->register_lazy_page(
            style + QLatin1Char('|') + l.name,
            [this, l, spec_build]()
            {
                return language_style_page(this, l.tabs, l.open, l.first, QStringLiteral("code_style/") + l.name,
                                           spec_build);
            },
            opts(false));
    }
    // SQL: reference lists "SQL" twice (the first entry is a plain page, captured empty) and a group with dialects.
    group(QStringLiteral("Code Style|SQL"), tr("Set of code styles based on SQL."), false);
    // TODO: "SQL › General" was still loading when captured.
    dialog->register_page(style + QStringLiteral("|SQL|General"), ed::description_page(tr("Loading...")), opts(false));
    const QString sql_case = QStringLiteral(R"([x] Inherit ¦ @General SQL Style@ ¦ [ ] Disable formatting
## Word Case
Keywords ¦ <Do not change>
Identifiers ¦ <Do not change>
Built-in types ¦ <Do not change>
Custom types ¦ <As identifiers>
Aliases ¦ <Do not change>
Built-in functions ¦ <As keywords>
Quoted identifiers ¦ <Do not change>
[ ] Use original case
## Quotation
Identifier quotation ¦ <Do not change>)");
    for (const QString& dialect :
         { QStringLiteral("SQL:2016, Generic"), QStringLiteral("Apache Derby"), QStringLiteral("Db2"),
           QStringLiteral("H2"), QStringLiteral("HSQLDB"), QStringLiteral("MS SQL Server, MS Azure"),
           QStringLiteral("MySQL, MariaDB"), QStringLiteral("Oracle"),
           QStringLiteral("PostgreSQL, Greenplum, Redshift"), QStringLiteral("SQLite"), QStringLiteral("Sybase ASE") })
    {
        const bool quote_char = dialect == QLatin1String("H2") || dialect.startsWith(QLatin1String("MS SQL")) ||
                                dialect.startsWith(QLatin1String("MySQL")) || dialect == QLatin1String("Sybase ASE");
        QString text = sql_case;
        if (quote_char)
        {
            text += QStringLiteral("\nQuotation character ¦ <Auto>");
        }
        dialog->register_lazy_page(
            style + QStringLiteral("|SQL|") + dialect,
            [this, text, dialect, spec_build]()
            {
                return language_style_page(this,
                                           { tr("Case"), tr("Queries"), tr("DDL"), tr("Code"), tr("Expressions"),
                                             tr("Tabs and Indents"), tr("Wrapping"), tr("Code Generation") },
                                           0, text, QStringLiteral("code_style/SQL/") + dialect, spec_build);
            },
            opts(false));
    }
    group(QStringLiteral("Code Style|Style Sheets"), tr("Set of code styles based on Style Sheets."), false);
    // TODO: "Style Sheets › CSS" was still loading when captured.
    dialog->register_page(style + QStringLiteral("|Style Sheets|CSS"), ed::description_page(tr("Loading...")),
                          opts(false));
    const QString ss = QString(ti).replace(QStringLiteral("Indent: ¦ {4}"), QStringLiteral("Indent: ¦ {2}"));
    dialog->register_page(style + QStringLiteral("|Style Sheets|Less"),
                          language_style_page(this, { tr("Tabs and Indents"), tr("Blank Lines"), tr("Other") }, 0, ss,
                                              QStringLiteral("code_style/Less"), spec_build),
                          opts(false));
    dialog->register_page(style + QStringLiteral("|Style Sheets|Sass"),
                          language_style_page(this, { tr("Tabs and Indents"), tr("Blank Lines"), tr("Other") }, 0, ss,
                                              QStringLiteral("code_style/Sass"), spec_build),
                          opts(false));
    dialog->register_page(
        style + QStringLiteral("|Style Sheets|SCSS"),
        language_style_page(this, { tr("Tabs and Indents"), tr("Blank Lines"), tr("Other"), tr("Arrangement") }, 0, ss,
                            QStringLiteral("code_style/SCSS"), spec_build),
        opts(false));
    dialog->register_page(
        style + QStringLiteral("|TOML"),
        language_style_page(this, { tr("Tabs and Indents") }, 0, ti, QStringLiteral("code_style/TOML"), spec_build),
        opts(false));
    // TODO: these pages were still loading when captured.
    for (const QString& name : { QStringLiteral("TypeScript"), QStringLiteral("Vue template"), QStringLiteral("XML"),
                                 QStringLiteral("YAML"), QStringLiteral("Other File Types") })
    {
        dialog->register_page(style + QLatin1Char('|') + name, ed::description_page(tr("Loading...")), opts(false));
    }

    // 143–146
    dialog->register_page(path(tr("Inspections")), build_inspections(), opts(true));
    settings_page_options_t templ = opts(true, { tr("template"), tr("file header") });
    templ.fingerprint = [this]()
    {
        QString f;
        for (auto it = m_templates.begin(); it != m_templates.end(); ++it)
        {
            f += it.key() + QLatin1Char('\x1f') + it.value() + QLatin1Char('\x1e');
        }
        return f;
    };
    templ.revert = [this]()
    {
        for (auto it = m_templates.begin(); it != m_templates.end(); ++it)
        {
            it.value() = file_templates::text(it.key());
        }
        if (m_reload_templates)
        {
            m_reload_templates();
        }
    };
    dialog->register_page(path(tr("File and Code Templates")), build_templates(), templ);
    spec(QStringLiteral("File Encodings"), true);
    dialog->register_page(path(tr("File Types")), build_file_types(),
                          opts(false, { tr("patterns"), tr("ignored files") }));

    // 147–167 — Copyright.
    spec(QStringLiteral("Copyright"), true);
    spec(QStringLiteral("Copyright|Copyright Profiles"), true);
    dialog->register_page(path(QStringLiteral("Copyright|Formatting")), build_copyright_formatting({}), opts(true));
    for (const QString& lang :
         { QStringLiteral("C/C++"), QStringLiteral("CSS"), QStringLiteral("DTD"), QStringLiteral("HTML"),
           QStringLiteral("JavaScript"), QStringLiteral("Less"), QStringLiteral("PostCSS"), QStringLiteral("Python"),
           QStringLiteral("Rust"), QStringLiteral("Sass"), QStringLiteral("SCSS"), QStringLiteral("Shell Script"),
           QStringLiteral("SQL"), QStringLiteral("SVG"), QStringLiteral("TypeScript"), QStringLiteral("Vue template"),
           QStringLiteral("XHTML"), QStringLiteral("XML") })
    {
        dialog->register_page(path(QStringLiteral("Copyright|Formatting|") + lang), build_copyright_formatting(lang),
                              opts(true));
    }

    // 168–174 — Inlay Hints.
    dialog->register_page(path(tr("Inlay Hints")), build_inlay_hints(),
                          opts(false, { tr("parameter names"), tr("types") }));
    spec(QStringLiteral("Inlay Hints|C/C++"), true);
    for (const QString& child :
         { QStringLiteral("Aggregate Initialization"), QStringLiteral("Other"), QStringLiteral("Parameter Name Hints"),
           QStringLiteral("Type Conversion Hints"), QStringLiteral("Type Name Hints") })
    {
        spec(QStringLiteral("Inlay Hints|C/C++|") + child, true);
    }

    // 175–191
    spec(QStringLiteral("Duplicates"));
    spec(QStringLiteral("Emmet"));
    spec(QStringLiteral("Emmet|CSS"));
    spec(QStringLiteral("Emmet|HTML"));
    spec(QStringLiteral("Emmet|JSX"));
    dialog->register_page(path(tr("Intentions")), build_intentions(), opts(false));
    // TODO: "Language Injections" was still loading when captured.
    dialog->register_page(path(tr("Language Injections")), ed::description_page(tr("Loading...")), opts(true));
    group(QStringLiteral("Live Templates"), {}, true);
    dialog->register_page(path(QStringLiteral("Live Templates|C/C++")), build_live_templates_cpp(), opts(true));
    dialog->register_page(path(QStringLiteral("Live Templates|Other Languages")), build_live_templates_other(),
                          opts(true));
    spec(QStringLiteral("Natural Languages"));
    spec(QStringLiteral("Natural Languages|Grammar and Style"));
    spec(QStringLiteral("Natural Languages|Spelling"), true);
    spec(QStringLiteral("Reader Mode"), true);
    dialog->register_page(path(tr("TextMate Bundles")), build_textmate(), opts(false));
    spec(QStringLiteral("TODO"));
}

QStringList c_editor_settings_pages::color_scheme_children()
{
    // Tree order of the reference Color Scheme children (052–101).
    return { QStringLiteral("General"),
             QStringLiteral("Language Defaults"),
             QStringLiteral("Color Scheme Font"),
             QStringLiteral("Console Font"),
             QStringLiteral("Code Review"),
             QStringLiteral("Console Colors"),
             QStringLiteral("Debugger"),
             QStringLiteral("Diff & Merge"),
             QStringLiteral("Next Edit Suggestions"),
             QStringLiteral("Next Edit Suggestions|User-Defined File Types"),
             QStringLiteral("VCS"),
             QStringLiteral("CMake"),
             QStringLiteral("Meson"),
             QStringLiteral("C/C++"),
             QStringLiteral("Angular Template"),
             QStringLiteral("CSS"),
             QStringLiteral("Data Editor and Viewer"),
             QStringLiteral("Database"),
             QStringLiteral("Devicetree"),
             QStringLiteral("Diagrams"),
             QStringLiteral("Dockerfile"),
             QStringLiteral("GitLab CI Expression"),
             QStringLiteral("HTML"),
             QStringLiteral("HTTP Request"),
             QStringLiteral("Ini"),
             QStringLiteral("JavaScript"),
             QStringLiteral("JSON"),
             QStringLiteral("JSONPath"),
             QStringLiteral("Less"),
             QStringLiteral("LinkerScript"),
             QStringLiteral("Makefile"),
             QStringLiteral("Markdown"),
             QStringLiteral("Mermaid"),
             QStringLiteral("PostCSS"),
             QStringLiteral("Python"),
             QStringLiteral("RegExp"),
             QStringLiteral("Rust"),
             QStringLiteral("Sass/SCSS"),
             QStringLiteral("Shell Script"),
             QStringLiteral("SQL"),
             QStringLiteral("Table Diff"),
             QStringLiteral("TOML"),
             QStringLiteral("TypeScript"),
             QStringLiteral("XML"),
             QStringLiteral("XPath"),
             QStringLiteral("XSLT"),
             QStringLiteral("YAML"),
             QStringLiteral("By Scope"),
             QStringLiteral("Images") };
}

QWidget* c_editor_settings_pages::build_color_scheme()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 16);
    v->setAlignment(Qt::AlignTop);
    v->addWidget(color_scheme_row());
    // The scheme combo of this page drives every preview (and Appearance › Editor color scheme).
    v->addWidget(new QLabel(tr("Configure colors and the font for source code and console output:")));
    for (const QString& name : color_scheme_children())
    {
        auto* l = link_label(name.section(QLatin1Char('|'), -1));
        l->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        v->addWidget(l);
    }
    return w;
}

QWidget* c_editor_settings_pages::build_copyright_formatting(const QString& lang)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    const QString key = QStringLiteral("copyright/") + (lang.isEmpty() ? QStringLiteral("default") : lang);
    QList<QWidget*> options;
    QRadioButton* custom = nullptr;
    if (!lang.isEmpty())
    {
        // Captures: C/C++ and Python use custom options, every other language uses the default settings.
        const bool own = lang == QLatin1String("C/C++") || lang == QLatin1String("Python");
        auto* group = new QButtonGroup(w);
        int i = 0;
        for (const QString& t : { tr("No copyright"), tr("Use default settings"), tr("Use custom formatting options") })
        {
            auto* r = new QRadioButton(t);
            r->setChecked(own ? i == 2 : i == 1);
            group->addButton(r);
            v->addWidget(r);
            bind(r, key + QStringLiteral("/mode") + QString::number(i));
            custom = r;
            ++i;
        }
    }
    auto* body = new QWidget();
    auto* g = new QGridLayout(body);
    g->setContentsMargins(0, 0, 0, 0);
    g->setHorizontalSpacing(24);
    const bool line = lang == QLatin1String("C/C++") || lang == QLatin1String("Python");
    auto* left = new QVBoxLayout();
    left->addWidget(settings_ui::titled_separator(tr("Comment Type")));
    auto* block = new QRadioButton(tr("Use block comment"));
    auto* prefix = new QCheckBox(tr("Prefix each line"));
    auto* line_c = new QRadioButton(tr("Use line comment"));
    block->setChecked(!line);
    line_c->setChecked(line);
    // Captures: "Prefix each line" is checked except for the default page, C/C++, HTML, DTD, Vue, XHTML and XML.
    prefix->setChecked(!lang.isEmpty() && lang != QLatin1String("C/C++") && lang != QLatin1String("HTML") &&
                       lang != QLatin1String("DTD") && lang != QLatin1String("Vue template") &&
                       lang != QLatin1String("XHTML") && lang != QLatin1String("XML"));
    if (lang.isEmpty())
    {
        prefix->setChecked(true);
    }
    auto* ct = new QButtonGroup(body);
    ct->addButton(block);
    ct->addButton(line_c);
    left->addWidget(block);
    {
        auto* h = new QHBoxLayout();
        h->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        h->addWidget(prefix);
        h->addStretch();
        left->addLayout(h);
    }
    left->addWidget(line_c);
    left->addWidget(settings_ui::titled_separator(tr("Relative Location")));
    auto* before = new QRadioButton(tr("Before other comments"));
    auto* after = new QRadioButton(tr("After other comments"));
    before->setChecked(true);
    auto* rl = new QButtonGroup(body);
    rl->addButton(before);
    rl->addButton(after);
    left->addWidget(before);
    left->addWidget(after);
    auto* right = new QVBoxLayout();
    right->addWidget(settings_ui::titled_separator(tr("Borders")));
    auto length_row = [&](const QString& text)
    {
        auto* h = new QHBoxLayout();
        auto* c = new QCheckBox(text);
        auto* len = new QLineEdit(QStringLiteral("80"));
        len->setFixedWidth(48);
        h->addWidget(c);
        h->addWidget(new QLabel(tr("Length:")));
        h->addWidget(len);
        h->addStretch();
        right->addLayout(h);
        options << c << len;
    };
    length_row(tr("Separator before"));
    length_row(tr("Separator after"));
    {
        auto* h = new QHBoxLayout();
        h->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        h->addWidget(new QLabel(tr("Separator:")));
        auto* sep = new QLineEdit();
        sep->setFixedWidth(32);
        h->addWidget(sep);
        h->addStretch();
        right->addLayout(h);
    }
    auto* box = new QCheckBox(tr("Box"));
    auto* blank_before = new QCheckBox(tr("Add blank line before"));
    auto* blank_after = new QCheckBox(tr("Add blank line after"));
    blank_after->setChecked(true);
    right->addWidget(box);
    right->addWidget(blank_before);
    right->addWidget(blank_after);
    g->addLayout(left, 0, 0);
    g->addLayout(right, 0, 1);
    v->addWidget(body);
    if (lang == QLatin1String("HTML") || lang == QLatin1String("XML"))
    {
        v->addWidget(settings_ui::titled_separator(tr("Location in File")));
        auto* doctype = new QRadioButton(tr("Before doctype"));
        auto* root = new QRadioButton(tr("Before root tag"));
        doctype->setChecked(true);
        auto* lf = new QButtonGroup(w);
        lf->addButton(doctype);
        lf->addButton(root);
        v->addWidget(doctype);
        v->addWidget(root);
    }
    for (auto [c, k] : { std::pair<QAbstractButton*, const char*> { block, "block" },
                         { prefix, "prefix" },
                         { line_c, "line" },
                         { before, "before" },
                         { after, "after" },
                         { box, "box" },
                         { blank_before, "blank_before" },
                         { blank_after, "blank_after" } })
    {
        bind(c, key + QLatin1Char('/') + QLatin1String(k));
    }
    // Preview: the copyright notice rendered in the language's comment style (texts as captured).
    QString text;
    const QStringList lines = {
        QStringLiteral("Copyright (c) 2026. Lorem ipsum dolor sit amet, consectetur adipiscing elit."),
        QStringLiteral("Morbi non lorem porttitor neque feugiat blandit. Ut vitae ipsum eget quam lacinia accumsan."),
        QStringLiteral("Etiam sed turpis ac ipsum condimentum fringilla. Maecenas magna."),
        QStringLiteral(
            "Proin dapibus sapien vel ante. Aliquam erat volutpat. Pellentesque sagittis ligula eget metus."),
        QStringLiteral("Vestibulum commodo. Ut rhoncus gravida arcu.")
    };
    const bool xml_like = lang == QLatin1String("DTD") || lang == QLatin1String("HTML") ||
                          lang == QLatin1String("SVG") || lang == QLatin1String("Vue template") ||
                          lang == QLatin1String("XHTML") || lang == QLatin1String("XML");
    if (lang.isEmpty())
    {
        text = QStringLiteral("<No comments>");
    }
    else if (lang == QLatin1String("C/C++"))
    {
        for (const QString& l : lines)
        {
            text += QStringLiteral("// ") + l + QLatin1Char('\n');
        }
    }
    else if (lang == QLatin1String("Python"))
    {
        for (const QString& l : lines)
        {
            text += QStringLiteral("#  ") + l + QLatin1Char('\n');
        }
    }
    else if (lang == QLatin1String("Shell Script"))
    {
        text = QStringLiteral("#\n");
        for (const QString& l : lines)
        {
            text += QStringLiteral("# ") + l + QLatin1Char('\n');
        }
        text += QStringLiteral("#\n");
    }
    else if (lang == QLatin1String("Sass"))
    {
        text = QStringLiteral("//\n");
        for (const QString& l : lines)
        {
            text += QStringLiteral(" / ") + l + QLatin1Char('\n');
        }
        text += QStringLiteral(" /\n");
    }
    else if (xml_like)
    {
        const QString mark = lang == QLatin1String("HTML") || lang == QLatin1String("XML") ? QStringLiteral("  ~ ")
                                                                                           : QStringLiteral("  - ");
        text = QStringLiteral("<!--\n");
        for (const QString& l : lines)
        {
            text += mark + l + QLatin1Char('\n');
        }
        text += QStringLiteral("  -->\n");
    }
    else
    {
        text = QStringLiteral("/*\n");
        for (const QString& l : lines)
        {
            text += QStringLiteral(" * ") + l + QLatin1Char('\n');
        }
        text += QStringLiteral(" */\n");
    }
    v->addWidget(sample(text), 1);
    if (custom)
    {
        auto sync = [custom, body]() { body->setEnabled(custom->isChecked()); };
        connect(custom, &QRadioButton::toggled, w, sync);
        sync();
    }
    return w;
}

QWidget* c_editor_settings_pages::build_intentions()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    auto* split = new QSplitter(Qt::Horizontal);
    auto* left = new QWidget();
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(flat(QStringLiteral("↕")));
        h->addWidget(flat(QStringLiteral("↔")));
        auto* search = new QLineEdit();
        search->setPlaceholderText(QStringLiteral("\U0001F50D"));
        h->addWidget(search, 1);
        lv->addLayout(h);
    }
    // TODO: the list continues below the captured viewport (HTTP Client and later groups).
    lv->addWidget(check_tree(
        { QStringLiteral("Air:Add to agent context"),
          QStringLiteral(
              "Angular:Extract Angular component template to a separate file;Inline Angular component template;"
              "Introduce local variable"),
          QStringLiteral(
              "CSS:Apply width and height of background image;Change color;Convert color to #-hex;"
              "Convert color to hsl();Convert color to hwb();Convert color to lch();Convert color to oklch();"
              "Convert color to rgb();Create selector;Expand shorthand property;Extract image;Extract inline CSS;"
              "Extract ruleset;Replace quotes;Replace var() with its fallback value;Replace with color name"),
          QStringLiteral("Database:Run query in console"),
          QStringLiteral("Dev Containers:Add currently modified settings from IDE"),
          QStringLiteral("Docker:Pull Docker image"), QStringLiteral("Flow JS:Specify variable type explicitly"),
          QStringLiteral("GitLab CI:CD"), QStringLiteral("HTML:Update image size"),
          QStringLiteral(
              "HTTP Client:Acquire or refresh Auth token;Add GraphQL JSON variables block;Clear browser cookies;"
              "Convert to cURL and copy to clipboard;Force acquire Auth token;Move HTTP Requests;"
              "Put parameters on one line") },
        true));
    split->addWidget(left);
    split->addWidget(
        before_after(tr("You have selected the Air intention group.\nBy clicking the checkbox, you can enable or "
                        "disable all intentions "
                        "in this group.\nTo show the details of a particular intention, select it inside the group."),
                     tr("Sample code for the selected\nintention will be shown here.\nA flashing rectangle shows "
                        "where\nthe intention "
                        "can be used."),
                     tr("The result of the intention\nwill be shown here.")));
    split->setSizes({ 380, 400 });
    v->addWidget(split, 1);
    return w;
}

QWidget* c_editor_settings_pages::build_live_templates_cpp()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    auto* top = new QHBoxLayout();
    auto* list = new QListWidget();
    const QStringList items = {
        QStringLiteral("()"),
        QStringLiteral("cast (C-like cast expression)"),
        QStringLiteral("cctor (Copy constructor declaration with body)"),
        QStringLiteral("cerr (Write to standard error stream)"),
        QStringLiteral("cin (Read from standard input stream)"),
        QStringLiteral("class (Class declaration)"),
        QStringLiteral("clog (Write to standard log stream)"),
        QStringLiteral("const_cast (const_cast expression)"),
        QStringLiteral("cout (Write to standard output stream)"),
        QStringLiteral("ctor (Default constructor declaration with body)"),
        QStringLiteral("ctx (Current file context)"),
        QStringLiteral("do (do while loop)"),
        QStringLiteral("doc (Documentation template)"),
        QStringLiteral("dtor (Destructor declaration with body)"),
        QStringLiteral("dynamic_cast (dynamic_cast expression)"),
        QStringLiteral("else (else statement)"),
        QStringLiteral("enum (Enum declaration)"),
        QStringLiteral("enum_to_string (Function 'to_string' for enum)"),
        QStringLiteral("enumclass (Enum class declaration)"),
        QStringLiteral("for (Indexed for(;;) loop)"),
        QStringLiteral("for (For loop with integer index)"),
        QStringLiteral("foreach (Range-based for loop)"),
        QStringLiteral("forr (Reverse for loop)"),
        QStringLiteral("if (if statement)"),
        QStringLiteral("if...else (if else statement)"),
        QStringLiteral("incg (Include guard)"),
        QStringLiteral("include_guard (Include guard surround template)"),
        QStringLiteral("iter (Iterate range (C++11))"),
        QStringLiteral("itit (Iterate using begin/end member functions)"),
        QStringLiteral("main (main declaration)"),
        QStringLiteral("mctor (Move constructor declaration with body)"),
        QStringLiteral("namespace (Namespace declaration)"),
        QStringLiteral("namespace () (Anonymous namespace)"),
        QStringLiteral("nguid (Insert new GUID)"),
        QStringLiteral("reinterpret_cast (reinterpret_cast expression)"),
        QStringLiteral("static_cast (static_cast expression)"),
        QStringLiteral("struct (struct declaration)"),
        QStringLiteral("switch (switch statement)"),
        QStringLiteral("try (try catch statement)"),
        QStringLiteral("union (union declaration)"),
        QStringLiteral("vdtor (Virtual destructor declaration with body)"),
        QStringLiteral("wcerr (Write to standard error stream)"),
        QStringLiteral("wcin (Read from standard input stream)"),
        QStringLiteral("wclog (Write to standard log stream)"),
        QStringLiteral("wcout (Write to standard output stream)"),
        QStringLiteral("while (while statement)"),
        QStringLiteral("xmldoc (XML documentation template)"),
    };
    list->addItems(items);
    list->setCurrentRow(0);
    top->addWidget(list, 1);
    auto* side = new QVBoxLayout();
    for (const QString& g : { QStringLiteral("+"), QStringLiteral("⧉"), QStringLiteral("−") })
    {
        side->addWidget(flat(g));
    }
    side->addStretch();
    top->addLayout(side);
    v->addLayout(top, 2);
    auto* bottom = new QHBoxLayout();
    // Details of the selected template (captured for "()").
    bottom->addWidget(sample(QStringLiteral("($SELECTION$$END$)")), 1);
    auto* form = new QFormLayout();
    form->addRow(tr("Shortcut:"), new QLineEdit());
    form->addRow(tr("Description:"), new QLineEdit(QStringLiteral("()")));
    auto* reformat = new QCheckBox(tr("Reformat"));
    reformat->setChecked(true);
    auto* shorten = new QCheckBox(tr("Shorten qualified references"));
    shorten->setChecked(true);
    auto* opt = new QVBoxLayout();
    opt->addWidget(reformat);
    opt->addWidget(shorten);
    form->addRow(tr("Options:"), opt);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QPushButton(tr("Availability:")));
        h->addWidget(new QLabel(tr("C/C++ expressions")));
        h->addStretch();
        form->addRow(h);
    }
    auto* use = new QVBoxLayout();
    auto* uses = new QButtonGroup(w);
    int i = 0;
    for (const QString& t : { tr("Generation"), tr("Surround"), tr("Both") })
    {
        auto* r = new QRadioButton(t);
        r->setChecked(i++ == 1);
        uses->addButton(r);
        use->addWidget(r);
    }
    form->addRow(tr("Use in:"), use);
    form->addRow(tr("Mnemonic:"), new QLineEdit(QStringLiteral("6")));
    auto* context = new QCheckBox(tr("Show in context action"));
    context->setChecked(true);
    form->addRow(context);
    form->addRow(new QPushButton(tr("Edit variables")));
    bottom->addLayout(form, 1);
    v->addLayout(bottom, 2);
    return w;
}

QWidget* c_editor_settings_pages::build_live_templates_other()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("By default expand with")));
        auto* key = ed::combo({ tr("Tab") }, {}); // TODO: other keys not captured
        bind(key, QStringLiteral("live_templates_key"));
        h->addWidget(key);
        h->addStretch();
        v->addLayout(h);
    }
    v->addLayout(glyph_bar({ QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("⧉"), QStringLiteral("↺") }));
    auto* tree = check_tree({ QStringLiteral("Angular"), QStringLiteral("C/C++"), QStringLiteral("CMake"),
                              QStringLiteral("HTML/XML"), QStringLiteral("HTTP Request"), QStringLiteral("JavaScript"),
                              QStringLiteral("JavaScript Testing"), QStringLiteral("Python"), QStringLiteral("React"),
                              QStringLiteral("React hooks"), QStringLiteral("Rust"), QStringLiteral("Shell Script"),
                              QStringLiteral("SQL"), QStringLiteral("Vue"), QStringLiteral("xsl"),
                              QStringLiteral("Zen CSS"), QStringLiteral("Zen HTML"), QStringLiteral("Zen XSL") },
                            false);
    // C/C++ is a leaf with a note in reference (its templates moved to their own page).
    if (QTreeWidgetItem* cpp = tree->topLevelItem(1))
    {
        cpp->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicator);
        cpp->setText(0, QStringLiteral("C/C++  templates have been moved to Editor | Live Templates | C/C++"));
    }
    v->addWidget(tree, 2);
    auto* none = new QLabel(tr("No live templates are selected"));
    none->setAlignment(Qt::AlignCenter);
    v->addWidget(none, 1);
    return w;
}

QWidget* c_editor_settings_pages::build_textmate()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    v->addWidget(new QLabel(
        tr("Use this page to add TextMate bundles for languages that do not have first-class support in TS IDE.")));
    v->addLayout(glyph_bar({ QStringLiteral("+"), QStringLiteral("−") }));
    auto* table = new QTableWidget();
    table->setColumnCount(2);
    table->horizontalHeader()->hide();
    table->verticalHeader()->hide();
    table->setShowGrid(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    // TODO: one row between "hlsl" and "java" was unreadable in the capture.
    const QStringList bundles = {
        QStringLiteral("adoc"),
        QStringLiteral("bat"),
        QStringLiteral("bazel"),
        QStringLiteral("bicep"),
        QStringLiteral("clojure"),
        QStringLiteral("cmake"),
        QStringLiteral("coffeescript"),
        QStringLiteral("cpp"),
        QStringLiteral("csharp"),
        QStringLiteral("css"),
        QStringLiteral("dart"),
        QStringLiteral("diff"),
        QStringLiteral("docker"),
        QStringLiteral("dotenv"),
        QStringLiteral("erlang"),
        QStringLiteral("fsharp"),
        QStringLiteral("git-base"),
        QStringLiteral("go"),
        QStringLiteral("groovy"),
        QStringLiteral("handlebars"),
        QStringLiteral("hcl"),
        QStringLiteral("hlsl"),
        QStringLiteral("html"),
        QStringLiteral("ini"),
        QStringLiteral("java"),
        QStringLiteral("javascript"),
        QStringLiteral("json"),
        QStringLiteral("jsp"),
        QStringLiteral("julia"),
        QStringLiteral("kconfig"),
        QStringLiteral("kotlin"),
        QStringLiteral("latex"),
        QStringLiteral("less"),
        QStringLiteral("log"),
        QStringLiteral("lua"),
        QStringLiteral("make"),
        QStringLiteral("markdown-basics"),
        QStringLiteral("markdown-math"),
        QStringLiteral("mdx"),
        QStringLiteral("objective-c"),
        QStringLiteral("perl"),
        QStringLiteral("php"),
        QStringLiteral("powershell"),
        QStringLiteral("prompt-basics"),
        QStringLiteral("pug"),
        QStringLiteral("python"),
        QStringLiteral("razor"),
        QStringLiteral("restructuredtext"),
        QStringLiteral("ruby"),
        QStringLiteral("rust"),
        QStringLiteral("scss"),
        QStringLiteral("search-result"),
        QStringLiteral("shaderlab"),
        QStringLiteral("shellscript"),
        QStringLiteral("sql"),
        QStringLiteral("swift"),
        QStringLiteral("terraform"),
        QStringLiteral("twig"),
        QStringLiteral("typescript-basics"),
        QStringLiteral("vb"),
        QStringLiteral("viml"),
        QStringLiteral("xml"),
    };
    table->setRowCount(static_cast<int>(bundles.size()));
    for (int r = 0; r < bundles.size(); ++r)
    {
        auto* name = new QTableWidgetItem(bundles[r]);
        name->setFlags(name->flags() | Qt::ItemIsUserCheckable);
        name->setCheckState(Qt::Checked);
        table->setItem(r, 0, name);
        auto* kind = new QTableWidgetItem(tr("Built-in"));
        set_themed_foreground(kind, &palette_t::text_muted);
        table->setItem(r, 1, kind);
    }
    v->addWidget(table, 1);
    return w;
}

} // namespace ts_ide
