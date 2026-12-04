/**
 * @file dialogs/settings_pages_editor_code.cpp
 * @brief Settings › Editor: Color Scheme, Code Style (+ C/C++), Inspections, File and Code Templates, File Types,
 *        Inlay Hints.
 */
#include "analysis/inspect_code.h"
#include "dialogs/settings_pages_editor.h"

#include "core/theme.h"
#include "dialogs/settings_pages_editor_util.h"
#include "dialogs/settings_ui.h"
#include "editor/syntax_highlighter.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <QVBoxLayout>
#include <memory>

namespace ts_ide
{

namespace
{

/** @brief Flat toolbar button (+ − ⧉ …) used above reference lists. */
QToolButton* tool(const QString& text, const QString& tip)
{
    auto* b = new QToolButton();
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFixedSize(24, 24);
    return b;
}

QHBoxLayout* toolbar(const QList<QToolButton*>& buttons)
{
    auto* h = new QHBoxLayout();
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    for (QToolButton* b : buttons)
    {
        h->addWidget(b);
    }
    h->addStretch();
    return h;
}

/** @brief Read-only code preview that always uses the selected (unapplied) font and colour scheme. */
preview::c_code_preview* code_preview(const QString& text, const QString& file_name)
{
    const bool cmake =
        file_name.endsWith(QLatin1String("CMakeLists.txt")) || file_name.endsWith(QLatin1String(".cmake"));
    auto* e =
        new preview::c_code_preview(cmake ? preview::e_preview_language::cmake : preview::e_preview_language::cpp);
    e->set_code(text);
    return e;
}

/** @brief Link-style label. */
QLabel* link(const QString& text)
{
    auto* l = new QLabel(QStringLiteral("<a href=\"#\" style=\"color:#71A1FE;text-decoration:none\">%1</a>").arg(text));
    l->setCursor(Qt::PointingHandCursor);
    return l;
}

const char* k_cpp_sample = "#include <vector>\n"
                           "\n"
                           "namespace demo {\n"
                           "class Shape {\n"
                           "public:\n"
                           "    virtual ~Shape() = default;\n"
                           "    virtual double area() const = 0;\n"
                           "};\n"
                           "\n"
                           "int sum(const std::vector<int>& values) {\n"
                           "    int total = 0;\n"
                           "    for (int v : values) {\n"
                           "        if (v > 0)\n"
                           "            total += v;\n"
                           "    }\n"
                           "    switch (total) {\n"
                           "    case 0:\n"
                           "        return -1;\n"
                           "    default:\n"
                           "        break;\n"
                           "    }\n"
                           "    return total;\n"
                           "}\n"
                           "}\n";

} // namespace

namespace
{

/**
 * @brief Top-level attribute entries of each Color Scheme child page, as captured from reference.
 *
 * ">" marks a group (reference shows an expand arrow). The children of collapsed groups were not captured; groups only
 * contain the attributes our previews highlight (kept for the existing live-preview wiring, not verified against
 * reference), written as ">Group/Child=key". "..." marks lists that continue beyond the captured viewport (TODO).
 */
const QHash<QString, QString>& color_entries()
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("General"), QStringLiteral(">Code;>Editor;>Hyperlinks;>Line Coverage;>Live Templates;>Popups "
                                                    "and Hints;>Preview;>Search Results;>Text") },
        { QStringLiteral("Language Defaults"),
          QStringLiteral("Bad character;>Braces and Operators;>Classes;>Comments;>Identifiers;>Inline "
                         "hints;Keyword;>Markup;Metadata;Number;Semantic highlighting;>String;Template language") },
        { QStringLiteral("Code Review"), QStringLiteral(">Editor Gutter") },
        { QStringLiteral("Console Colors"),
          QStringLiteral(">ANSI colors;>Console;>Log console;>Reworked terminal;>Terminal") },
        { QStringLiteral("Debugger"),
          QStringLiteral("Breakpoint line;Evaluated expression text;Evaluated expression text for execution "
                         "line;Execution point;Inline stack frames;Inlined modified values;Inlined values;Inlined "
                         "values for execution line;Not top frame;Smart step into selection;Smart step into target") },
        { QStringLiteral("Diff & Merge"),
          QStringLiteral(">Changed lines/Changed;>Changed lines/Conflict;>Changed lines/Deleted;>Changed "
                         "lines/Inserted;>Folded unchanged fragments") },
        { QStringLiteral("Next Edit Suggestions"),
          QStringLiteral("Comparison panel border;Comparison view background;Gutter indicator background;Suggested "
                         "addition background;Suggested deletion background;Suggested refactoring highlight "
                         "background;Suggestion area background;Suggestion hint background") },
        { QStringLiteral("User-Defined File Types"),
          QStringLiteral("Block comment;Invalid string escape;Keyword1;Keyword2;Keyword3;Keyword4;Line "
                         "comment;Number;String;Valid string escape") },
        { QStringLiteral("VCS"), QStringLiteral(">Editor Gutter;>VCS Annotations") },
        { QStringLiteral("CMake"),
          QStringLiteral(
              ">Arguments/Variable reference=cmake_variable;>Braces and Operators;Command=cmake_command;>Comments/Line "
              "comment=line_comment;Keywords=keyword;Semantic highlighting;>String/String=string") },
        { QStringLiteral("Meson"),
          QStringLiteral(">Braces and Operators;>Call;Comment;Identifier;Key;Keyword;>Literal;>String") },
        { QStringLiteral("C/C++"),
          QStringLiteral("Bad character;>Braces and Operators/Operator sign=operator;>Braces and "
                         "Operators/Braces=brace;Class/struct/enum/union=class;>Comments/Line "
                         "comment=line_comment;>Comments/Block comment=block_comment;>Comments/Doc "
                         "comment=doc_comment;>Comments/Doc comment tag=doc_tag;Conditionally non-compiled code;Enum "
                         "constant;>Function/Function declaration=function_decl;>Function/Function "
                         "call=function_call;>Keywords/Keyword=keyword;Macro "
                         "name=macro;Namespace;Number=number;>Parameters;>Preprocessor/Directive=directive;Semantic "
                         "highlighting;>String/String=string;Struct field;>Templates;Typedef;>Variables/Local "
                         "variable=local_variable") },
        { QStringLiteral("Angular Template"),
          QStringLiteral("Block braces;Block name;Braces in interpolation;Braces in plural expression;Comma in plural "
                         "expression;Event binding '(event)';Plural expression;Property binding '[property]';Pseudo "
                         "selector '::ng-deep';Semantic highlighting;Signal;Structural directive '*directive';Template "
                         "expression;Template variable;Two way data binding '[(...)]'") },
        { QStringLiteral("CSS"),
          QStringLiteral("Ampersand selector;At-keyword;Attribute name;Bad character;Braces;Brackets;Class "
                         "name;Colon;Comma;Comment;Dot;Function;Hex color;Id "
                         "selector;Identifier;Important;Number;Operation sign;Parenthesis;Property name;...") },
        { QStringLiteral("Data Editor and Viewer"), QStringLiteral(">Data Grid") },
        { QStringLiteral("Database"), QStringLiteral(">Console;>Parameters") },
        { QStringLiteral("Devicetree"), QStringLiteral("Bad Character;>Braces and Operators;Comment;Compiler "
                                                       "Directive;Inactive;Inactive;Label;>Node;Number;>String") },
        { QStringLiteral("Diagrams"),
          QStringLiteral(
              ">Bends;Coarse grid;>Edges;Fine grid;Hot spots;>Nodes;>Notes;Port;>Selection Box;Snapping lines") },
        { QStringLiteral("Dockerfile"),
          QStringLiteral("Brackets;Comma;Comments;Dot;Keyword;Number;Parenthesis;String;Variable") },
        { QStringLiteral("GitLab CI Expression"),
          QStringLiteral("Bad character;Comparison operator (==, !=, =~, !~);Identifier;Logical operator (&&, "
                         "||);Parentheses;Regular expression;String;Variable prefix ($)") },
        { QStringLiteral("HTML"),
          QStringLiteral("Attribute name;Attribute value;Comment;Custom Tag Name;Entity reference;HTML code;Injected "
                         "Language Fragment;Tag;Tag name;Tag tree (level 1);Tag tree (level 2);Tag tree (level 3);Tag "
                         "tree (level 4);Tag tree (level 5);Tag tree (level 6)") },
        { QStringLiteral("HTTP Request"),
          QStringLiteral("Comment;Comment tag;>Dynamic Variable;Environment Variable;Escaped Value;Header Field "
                         "Key;Header Field Value;HTTP protocol;Import;>In-Place Variable;Input File Path;Input File "
                         "Sign;Method Type;Multipart Boundary;Request Body;Request Name;Request Parameter Name;Request "
                         "Parameter Value;Request Port;Requests Separator;...") },
        { QStringLiteral("Ini"), QStringLiteral("Comment;Equal;Property key;Property value;Section") },
        { QStringLiteral("JavaScript"),
          QStringLiteral("Bad character;>Braces and Operators;>Classes;>Comments;Decorator;>Identifiers;Injected "
                         "Language Fragment;JSX client component;Keyword;Number;>Object;Regular expression;Semantic "
                         "highlighting;>String;>Template literal") },
        { QStringLiteral("JSON"),
          QStringLiteral("Block comment;Braces;Brackets;Colon;Comma;Invalid escape sequence;Keyword;Line "
                         "comment;Number;Parameter;Property key;Semantic highlighting;String;Valid escape sequence") },
        { QStringLiteral("JSONPath"),
          QStringLiteral(
              "Boolean;>Braces and Operators;Context variable;Function call;Identifier;Keyword;Number;String") },
        { QStringLiteral("Less"),
          QStringLiteral("At-keyword;Attribute name;Bad character;Braces;Brackets;Class "
                         "name;Colon;Comma;Comment;Dot;Function;Hex color;Id selector;Identifier;Important;JS code "
                         "delimiter;JS code injection;Number;Operation sign;Parent selector;...") },
        { QStringLiteral("LinkerScript"),
          QStringLiteral(">Braces and Operators;>Comments;>Keywords;>Literals;>Symbols") },
        { QStringLiteral("Makefile"),
          QStringLiteral("Braces;Comment;Documentation Comment;Function;Function Param;Keyword;Line "
                         "Split;Prerequisite;Separator;Special Target;Tab;Target;Variable Name;Variable Value") },
        { QStringLiteral("Markdown"),
          QStringLiteral(">Alerts;>Blockquote;>Code;>Definition list;>Footnotes;>Header;Horizontal "
                         "rule;>HTML;>Links;>Lists;>Style;Table separator;Text") },
        { QStringLiteral("Mermaid"), QStringLiteral("Arrow;Comment;Constant;Diagram name;Frontmatter delimiter;Generic "
                                                    "type;Identifier;Keyword;Note;Operator;String;Title value") },
        { QStringLiteral("PostCSS"),
          QStringLiteral("Ampersand;At-keyword;Attribute name;Bad character;Braces;Brackets;Class "
                         "name;Colon;Comma;Comment;Dot;Function;Hex color;Id "
                         "selector;Identifier;Important;Number;Operators;Parenthesis;Property name;...") },
        { QStringLiteral("Python"),
          QStringLiteral(">Braces and Operators;Built-in name;Class definition;Decorator;>Docstring;>Errors and "
                         "Warnings;>Functions;>Identifiers;Keyword;Keyword argument;Line comment;Local "
                         "variables;Number;>Parameters;Semantic highlighting;>Special names;>String;Type "
                         "annotation;Type parameters") },
        { QStringLiteral("RegExp"),
          QStringLiteral("Bad character;Brace;Bracket;Character class;Comma;Comment;Dot;Escaped character;Inline "
                         "option;Invalid escape sequence;Matched groups;Name;Operator character;Parenthesis;Plain "
                         "character;Quantifier;Quote escape;Redundant escape sequence") },
        { QStringLiteral("Rust"),
          QStringLiteral("Attribute;>Braces and Operators;>Comments;Conditionally disabled code;>Functions;Inline "
                         "error messages;Inline explanations;Inline warning messages;Items generated by "
                         "macros;>Keywords;>Literals;>Parameters;>Rustdoc;>Types;Unsafe code;>Variables") },
        { QStringLiteral("Sass/SCSS"),
          QStringLiteral("At-keyword;Attribute name;Bad character;Braces;Brackets;Class "
                         "name;Colon;Comma;Comment;Default;Dot;Extend;Function;Global;Hex color;Id "
                         "selector;Identifier;Important;Interpolation;Mixin;...") },
        { QStringLiteral("Shell Script"),
          QStringLiteral("Backquotes;>Braces;>Commands;Conditional operators;Function declaration;Here documents;Here "
                         "documents end;Here documents start;Keyword;Line comment;Number;Raw "
                         "string;Redirection;Shebang comment;String;>Variables") },
        { QStringLiteral("SQL"),
          QStringLiteral("Bad token;Braces;Brackets;Column;Comma;Comment;Database object;Dot;External "
                         "command;Keyword;Label;Number token;Outer query column;Parameter;Parentheses;Procedure or "
                         "function;Schema;Semicolon;String token;Synthetic entity;...") },
        { QStringLiteral("Table Diff"),
          QStringLiteral("Excluded from diff;Fuzzy match - matched;Fuzzy match - mismatched") },
        { QStringLiteral("TOML"), QStringLiteral("Boolean;Comments;Date;Keys;Number;>String") },
        { QStringLiteral("TypeScript"),
          QStringLiteral("Bad character;>Braces and Operators;>Classes;>Comments;Decorator;>Enum;>Identifiers;Injected "
                         "Language Fragment;Interface;Keyword;Module name;Number;>Object;Regular expression;Semantic "
                         "highlighting;>String;>Template literal;>Types") },
        { QStringLiteral("XML"),
          QStringLiteral("Attribute Name;Attribute Value;Comment;Custom Tag Name;Entity Reference;Injected Language "
                         "Fragment;Matched Tag;Namespace Prefix;Prologue;Tag;Tag Data;Tag Name") },
        { QStringLiteral("XPath"),
          QStringLiteral(
              "Brackets;Extension Prefix;Function;Keyword;Name;Number;Operator;Other;Parentheses;String;Variable") },
        { QStringLiteral("XSLT"), QStringLiteral("XSLT Directive") },
        { QStringLiteral("YAML"), QStringLiteral("'>' block;'|' block;Anchor/Alias;Comment;Double quoted "
                                                 "string;Key;Sign: brace, comma, etc;String;Text") },
        { QStringLiteral("By Scope"),
          QStringLiteral(
              "All;All Changed Files;Markdown;Non-Project Files;Open Files;Project Files;Scratches and Consoles") },
        { QStringLiteral("Images"), QStringLiteral("'Black' cell;'White' cell;Background;Grid line") },
    };
    return map;
}

} // namespace

QWidget* c_editor_settings_pages::color_scheme_row()
{
    using preview::c_preview_hub;
    auto* row_widget = new QWidget();
    auto* h = new QHBoxLayout(row_widget);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    // TODO: only "Islands Dark (Theme default)" is visible in the captures; the others are our bundled schemes.
    auto* scheme = ed::combo({ tr("Islands Dark  Theme default"), QStringLiteral("Classic Light"),
                               QStringLiteral("Darcula"), QStringLiteral("High contrast"), QStringLiteral("Light") },
                             {});
    connect(scheme, &QComboBox::currentIndexChanged, this,
            [scheme](int i)
            {
                preview::c_preview_hub::instance().set_scheme_name(i == 0 ? QStringLiteral("Islands Dark")
                                                                          : scheme->itemText(i));
            });
    auto sync = [scheme]()
    {
        const QString name = c_preview_hub::instance().scheme().name;
        const QSignalBlocker block(scheme);
        for (int i = 0; i < scheme->count(); ++i)
        {
            if (scheme->itemText(i).startsWith(name))
            {
                scheme->setCurrentIndex(i);
            }
        }
    };
    connect(&c_preview_hub::instance(), &c_preview_hub::scheme_changed, scheme, sync);
    sync();
    h->addWidget(new QLabel(tr("Scheme:")));
    h->addWidget(scheme);
    h->addWidget(tool(QStringLiteral("⚙"), tr("Show Scheme Actions")));
    h->addWidget(link(tr("Change IDE Theme...")));
    auto* help = new QLabel(QStringLiteral("ⓘ"));
    help->setStyleSheet(QStringLiteral("color:#73767C;"));
    h->addWidget(help);
    h->addStretch();
    return row_widget;
}

QWidget* c_editor_settings_pages::build_color_child(const QString& name)
{
    using preview::c_preview_hub;
    c_preview_hub& hub = c_preview_hub::instance();
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 16);
    v->addWidget(color_scheme_row());
    auto* split = new QSplitter(Qt::Vertical);
    auto* top = new QWidget();
    auto* th = new QHBoxLayout(top);
    th->setContentsMargins(0, 0, 0, 0);

    auto* tree = new QTreeWidget();
    tree->setHeaderHidden(true);
    tree->setMinimumWidth(260);
    const bool cmake = name == QLatin1String("CMake");
    const bool cpp = name == QLatin1String("C/C++");
    QMap<QString, QTreeWidgetItem*> groups;
    for (const QString& raw : color_entries().value(name).split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        if (raw == QLatin1String("..."))
        {
            continue; // TODO: the list continues beyond the captured viewport.
        }
        QString entry = raw;
        QString key;
        const int eq = entry.indexOf(QLatin1Char('='));
        if (eq > 0)
        {
            key = entry.mid(eq + 1);
            entry = entry.left(eq);
        }
        if (entry.startsWith(QLatin1Char('>')))
        {
            const QString group = entry.mid(1).section(QLatin1Char('/'), 0, 0);
            const QString child = entry.mid(1).section(QLatin1Char('/'), 1);
            QTreeWidgetItem*& g = groups[group];
            if (!g)
            {
                g = new QTreeWidgetItem(tree, { group });
                g->setFlags(g->flags() & ~Qt::ItemIsSelectable);
                g->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
            }
            if (!child.isEmpty())
            {
                auto* item = new QTreeWidgetItem(g, { child });
                item->setData(0, Qt::UserRole, key);
            }
            continue;
        }
        auto* item = new QTreeWidgetItem(tree, { entry });
        item->setData(0, Qt::UserRole, key);
    }
    // Tree entries are drawn in their own scheme colour, like the reference.
    auto colour_tree = [tree]()
    {
        const preview::scheme_t& s = c_preview_hub::instance().scheme();
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
        {
            const QString key = (*it)->data(0, Qt::UserRole).toString();
            if (!key.isEmpty())
            {
                const preview::attr_style_t a = s.attrs.value(key);
                (*it)->setForeground(0, a.fg.isValid() ? a.fg : s.fg);
                QFont f = (*it)->font(0);
                f.setBold(a.bold);
                f.setItalic(a.italic);
                (*it)->setFont(0, f);
            }
        }
    };
    connect(&hub, &c_preview_hub::scheme_changed, tree, colour_tree);
    colour_tree();
    th->addWidget(tree, 1);

    auto* props = new QWidget();
    auto* pv = new QVBoxLayout(props);
    pv->setContentsMargins(12, 0, 0, 0);
    auto* bold = new QCheckBox(tr("Bold"));
    auto* italic = new QCheckBox(tr("Italic"));
    {
        auto* h = new QHBoxLayout();
        h->addWidget(bold);
        h->addWidget(italic);
        h->addStretch();
        pv->addLayout(h);
    }
    auto* fg = new QCheckBox(tr("Foreground"));
    auto* fg_value = new QLineEdit();
    fg_value->setFixedWidth(80);
    auto* bg = new QCheckBox(tr("Background"));
    auto* bg_value = new QLineEdit();
    bg_value->setFixedWidth(80);
    auto* stripe = new QCheckBox(tr("Error stripe mark"));
    auto* stripe_value = new QLineEdit();
    stripe_value->setFixedWidth(80);
    auto* effects = new QCheckBox(tr("Effects"));
    auto* effect_value = new QLineEdit();
    effect_value->setFixedWidth(80);
    // TODO: only "Underscored" is visible in the captures; the other effect names are kept for the preview wiring.
    auto* effect = ed::combo({ tr("Bordered"), tr("Underscored"), tr("Bold Underscored"), tr("Underwaved"),
                               tr("Strikeout"), tr("Dotted line") },
                             tr("Underscored"));
    for (auto [c, e] : { std::pair<QWidget*, QWidget*> { fg, fg_value },
                         { bg, bg_value },
                         { stripe, stripe_value },
                         { effects, effect_value } })
    {
        auto* h = new QHBoxLayout();
        h->addWidget(c);
        h->addStretch();
        h->addWidget(e);
        pv->addLayout(h);
    }
    {
        auto* h = new QHBoxLayout();
        h->addStretch();
        h->addWidget(effect);
        pv->addLayout(h);
    }
    pv->addStretch();
    th->addWidget(props);
    props->setEnabled(false);

    auto current = std::make_shared<QString>();
    auto loading = std::make_shared<bool>(false);
    auto fill = [=]()
    {
        const preview::scheme_t& s = c_preview_hub::instance().scheme();
        const preview::attr_style_t a = s.attrs.value(*current);
        *loading = true;
        props->setEnabled(!current->isEmpty());
        bold->setChecked(a.bold);
        italic->setChecked(a.italic);
        fg->setChecked(a.fg.isValid());
        fg_value->setText(a.fg.isValid() ? a.fg.name().mid(1).toUpper() : QString());
        fg_value->setEnabled(a.fg.isValid());
        bg->setChecked(a.bg.isValid());
        bg_value->setText(a.bg.isValid() ? a.bg.name().mid(1).toUpper() : QString());
        bg_value->setEnabled(a.bg.isValid());
        effects->setChecked(a.effect >= 0);
        effect->setCurrentIndex(qMax(0, a.effect));
        effect->setEnabled(a.effect >= 0);
        *loading = false;
    };
    // Any property edit goes straight into the hub, so every preview re-highlights at once.
    auto push = [=]()
    {
        if (*loading || current->isEmpty())
        {
            return;
        }
        const preview::scheme_t& s = c_preview_hub::instance().scheme();
        preview::attr_style_t a = s.attrs.value(*current);
        a.bold = bold->isChecked();
        a.italic = italic->isChecked();
        const QColor f(QLatin1Char('#') + fg_value->text().trimmed());
        a.fg = fg->isChecked() ? (f.isValid() ? f : s.fg) : QColor();
        const QColor b(QLatin1Char('#') + bg_value->text().trimmed());
        a.bg = bg->isChecked() ? (b.isValid() ? b : s.caret_line) : QColor();
        a.effect = effects->isChecked() ? effect->currentIndex() : -1;
        fg_value->setEnabled(fg->isChecked());
        bg_value->setEnabled(bg->isChecked());
        effect->setEnabled(effects->isChecked());
        if (fg->isChecked() && fg_value->text().isEmpty())
        {
            fg_value->setText(a.fg.name().mid(1).toUpper());
        }
        if (bg->isChecked() && bg_value->text().isEmpty())
        {
            bg_value->setText(a.bg.name().mid(1).toUpper());
        }
        c_preview_hub::instance().set_attr(*current, a);
    };
    for (QCheckBox* c : { bold, italic, fg, bg, effects })
    {
        connect(c, &QCheckBox::toggled, w, push);
    }
    connect(fg_value, &QLineEdit::textEdited, w, push);
    connect(bg_value, &QLineEdit::textEdited, w, push);
    connect(effect, &QComboBox::currentIndexChanged, w, push);
    connect(tree, &QTreeWidget::currentItemChanged, w,
            [=](QTreeWidgetItem* item)
            {
                *current = item ? item->data(0, Qt::UserRole).toString() : QString();
                fill();
                // reference marks the occurrences of the selected attribute in the preview.
                c_preview_hub::instance().set_focus_attr(*current);
            });
    connect(&hub, &c_preview_hub::scheme_changed, w,
            [=]()
            {
                if (!*loading)
                {
                    fill();
                }
            });
    split->addWidget(top);

    // Preview: the beginning of the reference sample (as captured; the rest of the sample is below the captured
    // viewport).
    QWidget* code = nullptr;
    if (cmake || cpp)
    {
        auto* p =
            new preview::c_code_preview(cmake ? preview::e_preview_language::cmake : preview::e_preview_language::cpp);
        p->set_code(
            cmake
                ? QStringLiteral(
                      "cmake_minimum_required(VERSION 3.23)\n"
                      "# set the project name\n"
                      "project(Tutorial)\n"
                      "message([=[     This is the first line in a bracket argument with bracket length 1.      ]=])\n"
                      "# specify the C++ standard\n"
                      "if(ENABLE_CXX_20)\n"
                      "  set(CMAKE_CXX_STANDARD 20)\n"
                      "else()\n"
                      "  set(CMAKE_CXX_STANDARD 17)\n"
                      "endif()\n"
                      "# add the MathFunctions library\n"
                      "add_subdirectory(MathFunctions)\n"
                      "\n"
                      "#  Semantic highlighting:\n"
                      "#  Generated spectrum to pick colors for local variables and parameters:\n"
                      "#   Color#1 SC1.1 SC1.2 SC1.3 SC1.4 Color#2 SC2.1 SC2.2 SC2.3 SC2.4 Color#3\n"
                      "#   Color#3 SC3.1 SC3.2 SC3.3 SC3.4 Color#4 SC4.1 SC4.2 SC4.3 SC4.4 Color#5\n"
                      "# add the executable\n"
                      "add_executable(Tutorial tutorial.cxx)\n"
                      "set_target_properties(Tutorial PROPERTIES\n"
                      "    CXX_STANDARD 11\n"
                      "    CXX_EXTENSIONS OFF\n")
                : QStringLiteral("/*\n"
                                 " * Block comment\n"
                                 " */\n"
                                 "#include <cstdio>\n"
                                 "#include <vector>\n"
                                 "#include <iostream>\n"
                                 "\n"
                                 "#define STRINGIFY(x) #x\n"
                                 "\n"
                                 "using namespace std;  // line comment\n"
                                 "namespace foo {\n"
                                 "\n"
                                 "  typedef struct Struct {\n"
                                 "    int field;\n"
                                 "  } Typedef;\n"
                                 "  enum Enum {Foo = 1, Bar = 2};\n"
                                 "\n"
                                 "  Typedef *globalVar;\n"
                                 "  extern Typedef *externVar;\n"
                                 "  constexpr int globalConstant = 123;\n"
                                 "\n"
                                 "  template<typename T, int N>\n"));
        code = p;
    }
    else if (name == QLatin1String("By Scope"))
    {
        auto* holder = new QWidget();
        auto* hv = new QVBoxLayout(holder);
        hv->addWidget(new QPushButton(tr("Manage Scopes...")), 0, Qt::AlignLeft | Qt::AlignTop);
        code = holder;
    }
    else
    {
        // TODO: the language samples of the other pages were not transcribed.
        code = new preview::c_code_preview(preview::e_preview_language::text);
    }
    split->addWidget(code);
    split->setSizes({ 260, 240 });
    v->addWidget(split, 1);
    return w;
}

namespace
{

/**
 * @brief Option tables of Editor › Code Style › C/C++, transcribed from reference.
 *
 * ">Group" starts a group; "Name=value" adds an option. Values: "on"/"off" check box, digits number field,
 * "~text" text field, otherwise a combo box ("A|B", "*" marks the current item). Only the values visible in the
 * captures are listed; where the reference table continues below the captured viewport the list ends with a TODO.
 */
const char* k_tab_tabs = R"([ ] Use tab character
  [ ] Smart tabs
Tab size:=4
Indent:=4
Continuation indent:=8
[ ] Keep indents on empty lines
Indent in lambdas:=4
Indent members of plain structures:=2)";

const char* k_tab_syntax = R"(>Include directives
Sort include directives=on
Type of slashes to use in include directives=Use forward slashes
Prefer to use forward declarations if possible=on
Use paths relative to the source file=Only paths without ..
Use angle brackets instead of quotes=For files outside the solution
>Initialization
Default pointer initializer=0
Use uniform initialization in member initializers=off
Prefer uniform initialization in non-static data member initializers=off
Sort member initializers by the order of initialization=on
>Suggest using 'auto' in variable types
For numeric types (int, bool, char, ...)=Never
Elsewhere=When type is evident
>Position of cv-qualifiers
Placement of cv-qualifiers=Before type
Order of cv-qualifiers=const volatile
>Declarations
Function declaration syntax=Use regular return types
Prefer typedefs or type aliases=Use type aliases
Nested namespaces=Use nested namespaces
Sort definitions by the order of declaration=on
>Overriding functions
Specifiers to use on overriding functions=Use 'override'
Specifiers to use on overriding destructors=Use 'override'
>Braces
In 'if' statement=Enforce always
In 'for' statement=Enforce always
In 'while' statement=Enforce always
In 'do-while' statement=Enforce always
Remove redundant braces=on)";

const char* k_tab_braces = R"(>Braces layout
Namespace declaration=*At the end of line (K&R style)|At next line (BSD style)
Linkage specifications=*At the end of line (K&R style)|At next line (BSD style)
Export declarations=At the end of line (K&R style)|*At next line (BSD style)
Type declaration=*At the end of line (K&R style)|At next line (BSD style)
Place namespace definitions on the same line=off
Function definition=*At the end of line (K&R style)|At next line (BSD style)
Lambda expression=*At the end of line (K&R style)|At next line (BSD style)
Block under 'case' label=*At the end of line (K&R style)|At next line (BSD style)
Requires expressions=At the end of line (K&R style)|*At next line (BSD style)
Other statements and blocks=*At the end of line (K&R style)|At next line (BSD style)
Other braces=Inside parenthesis (BSD/K&R style)
Empty braces formatting=On different lines
Keep simple compound statements in one line=Force line breaks
Regular expression for macros starting a block=~
Regular expression for macros ending a block=~
Allow comment after '{'=off)";

const char* k_tab_blank = R"(>Preserve existing formatting
Keep max blank lines in declarations=2
Keep max blank lines in code=2
Remove blank lines after '{' and before '}' in declarations=on
Remove blank lines after '{' and before '}' in code=on
>Blank lines
Around class/struct/enum definition=1
Around function declarations=1
Around function definitions=1
Around single line function definitions=0
Around namespaces=1
Around other definitions and declarations=0
Before access specifier=1
After access specifier=0)";

// TODO: the table continues below the captured viewport.
const char* k_tab_wrapping = R"(>General
Line feed at end of file=on
>Place on new line
Place 'else' on a new line after a compound statement=off
Place 'while' on a new line after a compound statement=off
Place 'catch' on a new line after a compound statement=off
Break line in single embedded statement=Force line breaks
Break line in simple 'case' statement=Force line breaks
Break line after goto labels=Force line breaks
Break line after member function definition return type=Do not change
Break line after top-level function definition return type=Do not change
Break line after member function declaration return type=Do not change
Break line after top-level function declaration return type=Do not change
Break line after the template<...> of a template declaration=Force line breaks
Break line after init-statement=Do not change
Break line before the requires-clause=Do not change
Break line before colon in member initializer lists=Do not change
Break line after colon in member initializer lists=Force put on single line
Break line before '->' in trailing return types=Do not change
Break line after '->' in trailing return types=Do not change
Break line before function try block=Do not change
Break line before comma in member initializer lists=off
Break line after comma in member initializer lists=off
>Line wrapping
Keep existing line breaks=off
Wrap long lines=off
Hard wrap at=120
Prefer to wrap before ','=off
Prefer to wrap before ',' in base clause=off
Wrap ternary expression=Chop if long or multiline
Prefer to wrap before '?' and ':' in ternary expressions=on
Prefer to wrap before ':'=off
Wrap braced initializer list=Chop always
Wrap base classes list=Simple wrap
Wrap constructor initializer=Simple wrap
Wrap formal parameters=Simple wrap
Prefer to wrap before '(' in declaration=off
Prefer to wrap after '(' in declaration=off)";

// TODO: the table continues below the captured viewport.
const char* k_tab_spaces = R"(>In declarations
Before ptr in declaration of variable=on
After ptr in declaration of variable=off
Before ptr in declaration of multiple variables=on
After ptr in declaration of multiple variables=off
Before ptr in return type of function=on
After ptr in return type of function=off
After ptr in nested declarator=off
Before ptr in abstract declaration=on
Before ref in declaration of variable=on
After ref in declaration of variable=off
Before ref in declaration of multiple variables=on
After ref in declaration of multiple variables=off
Before ref in return type of function=on
After ref in return type of function=off
Before ref in abstract declaration=on
After comma in declaration of multiple variables=on
Before comma in declaration of multiple variables=off
After comma in function parameters=on
Before comma in function parameters=off
After comma in enum=on
Before comma in enum=off
After comma in base clause=on
Before comma in base clause=off
Before parentheses in function parameters=off
Before parentheses in lambda parameters=off
Within parentheses=off
Within parentheses in function parameters=off
Within empty parentheses in function parameters=off
Before angle brackets in template parameters=off
Within angle brackets in template parameters=off
Within empty angle brackets in template parameters=off
After comma in template parameters=on
Before comma in template parameters=off
Before angle brackets in template arguments=off
Within angle brackets in template arguments=off
After comma in template arguments=on
Before comma in template arguments=off
Between closing angle brackets in template arguments=on)";

// TODO: the table continues below the captured viewport.
const char* k_tab_indentation = R"(>Indentation
Continuous line indent=Double
Use continuous line indent in function declaration and invocation parentheses=off
Use continuous line indent in initializer lists=off
Indent namespace members=Indent all
Indent linkage specification block members=Do not indent
Indent export declaration block members=on
Indent access specifier from class=off
Indent class member from access specifier=on
Indent member initializer list=on
Indent if a function definition or declaration is wrapped after the type=off
Indent 'case' from 'switch'=on
Indent goto labels=on
Indent function declarations' parentheses=Inside parenthesis (BSD/K&R style)
Indent method calls' parentheses=Inside parenthesis (BSD/K&R style)
Indent statement (if, while, for, etc) parentheses=Inside parenthesis (BSD/K&R style)
Preprocessor directives indenting=No indent
Indent comments started at the first column=on
Place comments at the first column when commenting out code=off
>Align multiline construct
Declarators in declaration=off
Function parameters=on
Call arguments=on
First call argument by '('=off
Initializer list arguments=off
Template parameters in template declaration=off
Template arguments=off
Base classes in class base clause=on
Member initializers in member initializer lists=on
Outdent commas=off
?: operator=Align
Indent aligned ?: operator=on
Chained method calls=off
Outdent '.' and '->' in chained method calls=off
Chained binary expressions=on
>Align similar code in columns
Fix column alignment in adjacent lines=on
Assignments=off)";

/** @brief Code Style › Java options, transcribed from the reference. */
const char* k_java_tabs = R"([ ] Use tab character
  [ ] Smart tabs
Tab size:=4
Indent:=4
Continuation indent:=8
[ ] Keep indents on empty lines
Label indent:=0
  [ ] Absolute label indent
[ ] Do not indent top level class members
[ ] Use indents relative to expression start)";

const char* k_java_spaces = R"(>Before parentheses
Method declaration parentheses=off
Method call parentheses=off
'if' parentheses=on
'for' parentheses=on
'while' parentheses=on
'switch' parentheses=on
'try' parentheses=on
'catch' parentheses=on
'synchronized' parentheses=on
Annotation parameters=off
Deconstruction list=off
>Around operators
Assignment operators (=, +=, ...)=on
Logical operators (&&, ||)=on
Equality operators (==, !=)=on
Relational operators (<, >, <=, >=)=on
Bitwise operators (&, |, ^)=on
Additive operators (+, -)=on
Multiplicative operators (*, /, %)=on
Shift operators (<<, >>, >>>)=on
Unary operators (!, -, +, ++, --)=off
Lambda arrow=on
Method reference double colon=off
>Before left brace
Class left brace=on
Method left brace=on
'if' left brace=on
'else' left brace=on
'for' left brace=on
'while' left brace=on
'do' left brace=on
'switch' left brace=on
'try' left brace=on
'catch' left brace=on
'finally' left brace=on
'synchronized' left brace=on
Array initializer left brace=off
Annotation array initializer left brace=off
>Before keywords
'else' keyword=on
'while' keyword=on
'catch' keyword=on
'finally' keyword=on
>Within
Code braces=off
Brackets=off
Array initializer braces=off
Empty array initializer braces=off
Grouping parentheses=off
Method declaration parentheses=off
Method call parentheses=off
'if' parentheses=off
'for' parentheses=off
'while' parentheses=off
'switch' parentheses=off
'try' parentheses=off
'catch' parentheses=off
'synchronized' parentheses=off
Type cast parentheses=off
Annotation parentheses=off
Angle brackets=off
Record header=off
>In ternary operator (?:)
Before '?'=on
After '?'=on
Before ':'=on
After ':'=on
>Type arguments
After comma=on
>Other
Before comma=off
After comma=on
Before 'for' semicolon=off
After 'for' semicolon=on
After type cast=on)";

const char* k_java_wrapping = R"(Hard wrap at:=~Default: 120
Wrap on typing=~Default: No
Visual guides=~Default: None
>Keep when reformatting
Line breaks=on
Comment at first column=on
Control statement in one line=on
Multiple expressions in one line=off
Simple blocks in one line=off
Simple methods in one line=off
Simple lambdas in one line=off
Simple classes in one line=off
Ensure right margin is not exceeded=off
>Braces placement
In class declaration=*End of line|Next line if wrapped|Next line|Next line shifted|Next line, each shifted
In method declaration=*End of line|Next line if wrapped|Next line|Next line shifted|Next line, each shifted
In lambda declaration=*End of line|Next line if wrapped|Next line|Next line shifted|Next line, each shifted
Other=*End of line|Next line if wrapped|Next line|Next line shifted|Next line, each shifted
>Extends/implements/permits list
<Do not wrap|Wrap if long|Chop down if long|Wrap always
Align when multiline=off
Extends/implements/permits keyword=*Do not wrap|Wrap if long|Wrap always
>Throws list
<Do not wrap|Wrap if long|Chop down if long|Wrap always
Align when multiline=off
Align 'throws' to method start=off
Throws keyword=*Do not wrap|Wrap if long|Wrap always
>Method declaration parameters
<Do not wrap|Wrap if long|Chop down if long|Wrap always
Align when multiline=on
New line after '('=off
Place ')' on new line=off)";

const char* k_java_blank = R"(## Keep maximum blank lines
  In declarations:=2
  In code:=2
  Before '}':=2
  Between header and package:=2
## Minimum blank lines
  Before package statement:=0
  After package statement:=1
  Before imports:=1
  After imports:=1
  Around class:=1
  After class header:=0
  Before class end:=0
  After anonymous class header:=0
  Before field in interface:=0
  Before field without annotations:=0
  Before field with annotations:=0
  Around method in interface:=1
  Around method:=1
  Before method body:=0
  Around initializer:=1
  Between record components:=0)";

const char* k_java_sample_tabs = R"(public class Foo {
    public int[] X = new int[]{1, 3, 5, 7, 9, 11};

    public void foo(boolean a, int x, int y, int z) {
        label1:
        do {
            try {
                if (x > 0) {
                    int someVariable = a ? x : y;
                    int anotherVariable = a ? x : y;
                } else if (x < 0) {
                    int someVariable = (y + z);
                    someVariable = x = x + y;
                } else {
                    label2:
                    for (int i = 0; i < 5; i++) doSomething(i);
                }
                switch (a) {
                    case 0:
                        doCase0();
                        break;
                    default:
                        doDefault();
                }
            } catch (Exception e) {
                processException(e.getMessage(), x + y, z, a);
            } finally {
                processFinally();
            }
        }
        while (true);

        if (2 < 3) return;
        if (3 < 4) return;
        do {
            x++;
        }
        while (x < 10000);
        while (x < 50000) x++;
        for (int i = 0; i < 5; i++) System.out.println(i);
    }

    private class InnerClass implements I1, I2 {
        public void bar() throws E1, E2 {
        }
    }
}
)";

const char* k_java_sample_wrapping = R"(/*
 * This is a sample file.
 */
public class ThisIsASampleClass extends C1 implements I1, I2, I3, I4, I5 {
    private int f1 = 1;
    private String field2 = """
            text
            block
            """;

    public void foo1(int i1, int i2, int i3, int i4, int i5, int i6, int i7) {
    }

    public void fooNonEmptyBody() {
        int x = 1;
    }

    public static void longerMethod() throws Exception1, Exception2, Exception3 {
// todo something
        int i = 0;
        int[] a = new int[]{1, 2, 0x0052, 0x0053, 0x0054};
        int[] empty = new int[]{};
        int var1 = 1;
        int var2 = 2;
        foo1(0x0051, 0x0052, 0x0053, 0x0054, 0x0055, 0x0056, 0x0057);
        int x = (3 + 4 + 5 + 6) * (7 + 8 + 9 + 10) * (11 + 12 + 13 + 14 + 0xFFFFFFFF);
        String s1, s2, s3;
        s1 = s2 = s3 = "012345678901456";
        assert i + j + k + l + n + m <= 2 : "assert description";
    }
}
)";

const char* k_java_sample_spaces = R"(@Annotation(param1 = "value1", param2 = "value2")
@SuppressWarnings({"ALL"})
public class Foo<T extends Bar & Abba, U> {
    int[] X = new int[]{1, 3, 5, 6, 7, 87, 1213, 2};
    int[] empty = new int[]{};

    public void foo(int x, int y) {
        Runnable r = () -> {
        };
        Runnable r1 = this::bar;
        for (int i = 0; i < x; i++) {
            y += (y ^ 0x123) << 2;
        }
        for (int a : X) {
            System.out.print(a);
        }
        do {
            try (MyResource r1 = getResource(); MyResource r2 = null) {
                if (0 < x && x < 10) {
                    while (x != y) {
                        x = f(x * 3 + 5);
                    }
                } else {
                    synchronized (this) {
                        switch (e.getCode()) {
                            //...
                        }
                    }
                }
            } catch (MyException e) {
            } finally {
                int[] arr = (int[]) g(y);
                x = y >= 0 ? arr[y] : -1;
                Map<String, String> sMap = new HashMap<String, String>();
                Bar.<String, Integer>mess(null);
            }
        }
        while (true);
    }

    void bar() {
        {
        }
    }
}
)";

const char* k_java_sample_blank = R"(/*
 * This is a sample file.
 */
package com.intellij.samples;

import com.intellij.idea.Main;

import javax.swing.*;
import java.util.Vector;

import org.junit.Test;

public class Foo {
    private int field1;
    private int field2;

    {
        field1 = 2;
    }

    public void foo1() {
        new Runnable() {
            public void run() {
            }
        };
    }

    public void foo2() {
    }
}

class AnotherClass {
}
)";

/** @brief Scheme row shared by Code Style pages ("Scheme: [Default IDE] ⚙"). */
QHBoxLayout* code_style_scheme_row(QWidget* right = nullptr)
{
    auto* h = new QHBoxLayout();
    h->setSpacing(8);
    auto* scheme = new settings_ui::c_menu_combo();
    scheme->addItems({ QObject::tr("Project"), QObject::tr("Default") });
    scheme->add_section(0, QObject::tr("Stored in Project"));
    scheme->add_section(1, QObject::tr("Stored in IDE"));
    scheme->set_suffix(0, QObject::tr("Project"));
    scheme->set_suffix(1, QObject::tr("IDE"));
    scheme->setItemText(0, QObject::tr("Project"));
    scheme->setCurrentIndex(1);
    scheme->setMinimumWidth(194);
    h->setContentsMargins(0, 0, 0, 10);
    h->addWidget(new QLabel(QObject::tr("Scheme:")));
    h->addWidget(scheme);
    h->addWidget(tool(QStringLiteral("⚙"), QObject::tr("Show Scheme Actions")));
    h->addStretch();
    if (right)
    {
        h->addWidget(right);
    }
    return h;
}

/** @brief "⚠ Settings may be overridden by Indents Detection  Disable". */
QHBoxLayout* indents_detection_row()
{
    auto* h = new QHBoxLayout();
    h->addWidget(new QLabel(QStringLiteral("⚠ ") + QObject::tr("Settings may be overridden by Indents Detection")));
    h->addWidget(link(QObject::tr("Disable")));
    h->addStretch();
    return h;
}

} // namespace

QWidget* c_editor_settings_pages::build_code_style()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    v->addLayout(code_style_scheme_row());
    v->addLayout(indents_detection_row());
    auto* tabs = new settings_ui::c_wrapping_tab_widget();

    auto* general = new QWidget();
    auto* gv = new QVBoxLayout(general);
    gv->setContentsMargins(8, 12, 8, 8);
    gv->setAlignment(Qt::AlignTop);
    // TODO: only "System-Dependent" is visible in the captures; the other separators are kept for the wiring.
    m_line_separator = combo(
        { tr("System-Dependent"), tr("Unix and macOS (\\n)"), tr("Windows (\\r\\n)"), tr("Classic Mac OS (\\r)") },
        m_options.line_separator);
    row(gv, tr("Line separator:"), m_line_separator);
    gv->addWidget(settings_ui::comment_label(tr("Applied to new files"), nullptr, 96));
    m_hard_wrap = spin(10, 1000, m_options.hard_wrap_at, 96);
    {
        auto* h = row(gv, tr("Hard wrap at:"), m_hard_wrap, tr("columns"));
        auto* on_typing = new QCheckBox(tr("Wrap on typing"));
        h->insertWidget(3, on_typing);
        bind(on_typing, QStringLiteral("wrap_on_typing"));
    }
    {
        auto* guides = new QLineEdit();
        guides->setPlaceholderText(tr("Optional"));
        guides->setFixedWidth(96);
        row(gv, tr("Visual guides:"), guides, tr("columns"));
        gv->addWidget(settings_ui::comment_label(tr("Specify one guide (80) or several (80, 120)"), nullptr, 96));
        bind(guides, QStringLiteral("visual_guides"));
    }
    bind(check(gv, tr("Detect and use existing file indents for editing"), true), QStringLiteral("detect_indents"));
    tabs->addTab(general, tr("General"));

    auto* formatter = new QWidget();
    auto* fv = new QVBoxLayout(formatter);
    fv->setContentsMargins(8, 12, 8, 8);
    fv->setAlignment(Qt::AlignTop);
    {
        QLineEdit* excluded = nullptr;
        QWidget* field = settings_ui::expandable_field(&excluded, tr("Do not format"));
        row(fv, tr("Do not format:"), field);
        fv->addWidget(settings_ui::comment_label(tr("Specify file name patterns and directories with a <a href=\"#\" "
                                                    "style=\"color:#71A1FE;text-decoration:none\">"
                                                    "glob pattern ↗</a>"),
                                                 nullptr, 96));
        bind(excluded, QStringLiteral("formatter_excluded"));
    }
    auto* markers = check(fv, tr("Turn formatter on/off with markers in code comments"), true);
    bind(markers, QStringLiteral("formatter_markers"));
    {
        auto* off = new QLineEdit(QStringLiteral("@formatter:off"));
        auto* on = new QLineEdit(QStringLiteral("@formatter:on"));
        off->setFixedWidth(150);
        on->setFixedWidth(150);
        row(fv, tr("Off:"), off, {}, settings_ui::k_checkbox_indent);
        row(fv, tr("On:"), on, {}, settings_ui::k_checkbox_indent);
        bind(off, QStringLiteral("formatter_off"));
        bind(on, QStringLiteral("formatter_on"));
        auto* regex =
            check(fv, tr("Enable regular expressions in formatter markers"), false, settings_ui::k_checkbox_indent);
        bind(regex, QStringLiteral("formatter_regex"));
        depends(markers, { off, on, regex });
    }
    tabs->addTab(formatter, tr("Formatter"));
    v->addWidget(tabs, 1);
    return w;
}

QWidget* c_editor_settings_pages::style_split(QWidget* options, const QString& prefix, const QString& sample)
{
    // C/C++ previews are rendered from the options (update_style_preview); start empty so the first render is not
    // highlighted as a change.
    auto* code = code_preview(prefix == QLatin1String("cpp_style/") ? QString() : sample, QStringLiteral("a.cpp"));
    code->set_show_whitespace(true);
    code->set_right_margin(120);
    code->setProperty("sample", sample);
    (prefix == QLatin1String("java_style/") ? m_java_previews : m_style_previews) << code;
    auto* split = new QSplitter(Qt::Horizontal);
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    options->setMinimumWidth(300);
    split->addWidget(options);
    split->addWidget(code);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    int options_width = 440;
    if (auto* tree = qobject_cast<QTreeWidget*>(options))
    {
        // Wide enough for the whole title and value columns, as the reference sizes its option table.
        tree->ensurePolished();
        const QAbstractItemView* view = tree; // sizeHintForColumn() is only public on the base class.
        options_width = qMax(options->minimumWidth(), view->sizeHintForColumn(0) + view->sizeHintForColumn(1) + 10 +
                                                          2 * tree->frameWidth() +
                                                          tree->style()->pixelMetric(QStyle::PM_ScrollBarExtent));
    }
    split->setSizes({ options_width, 600 });
    auto* tab = new QWidget();
    auto* tv = new QVBoxLayout(tab);
    tv->setContentsMargins(0, 4, 0, 0);
    tv->addWidget(split);
    return tab;
}

QWidget* c_editor_settings_pages::style_option_tab(const QString& prefix, const QString& title, const QString& spec,
                                                   const QString& sample, bool checks_first)
{
    auto* tree = new QTreeWidget();
    tree->setColumnCount(2);
    tree->setHeaderHidden(true);
    tree->setIndentation(20);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    // The reference fixes the title column to the widest title (plus 10 px) and never elides it; a narrow pane
    // scrolls horizontally instead.
    tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tree->header()->setStretchLastSection(true);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // Full-width rows like the reference: the selection covers the branch area too and has no rounded corners.
    on_theme_changed(tree,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         tree->setStyleSheet(
                             QStringLiteral("QTreeView::item { height: 24px; border-radius: 0px; }"
                                            "QTreeView::item:selected, QTreeView::branch:selected { background: %1; }")
                                 .arg(pal.selection.name()));
                     });
    QFont group_font = tree->font();
    group_font.setWeight(QFont::DemiBold);
    QTreeWidgetItem* parent = nullptr;
    for (const QString& line : spec.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (line.startsWith(QLatin1Char('>')))
        {
            parent = new QTreeWidgetItem(tree, { line.mid(1) });
            parent->setFont(0, group_font);
            parent->setExpanded(true);
            continue;
        }
        QTreeWidgetItem* item = nullptr;
        QString name;
        QString value;
        if (line.startsWith(QLatin1Char('<')))
        {
            // A value on the group row itself ("Extends/implements/permits list   Do not wrap").
            item = parent;
            name = parent ? parent->text(0) : QString();
            value = line.mid(1);
            if (!value.contains(QLatin1Char('*')))
            {
                value.prepend(QLatin1Char('*'));
            }
        }
        else
        {
            const int eq = line.lastIndexOf(QLatin1Char('='));
            name = line.left(eq);
            value = line.mid(eq + 1);
            item = parent ? new QTreeWidgetItem(parent, { name }) : new QTreeWidgetItem(tree, { name });
            if (!parent)
            {
                item->setFont(0, group_font);
            }
        }
        if (!item)
        {
            continue;
        }
        // C/C++ keys predate the groups (and are unique); other languages repeat names across groups.
        const QString group = parent && item != parent && prefix != QLatin1String("cpp_style/")
                                  ? parent->text(0) + QLatin1Char('/')
                                  : QString();
        const QString key = prefix + title + QLatin1Char('/') + group + name;
        QWidget* editor = nullptr;
        int column = 1;
        bool digits = !value.isEmpty();
        for (QChar c : value)
        {
            digits &= c.isDigit();
        }
        if (value == QLatin1String("on") || value == QLatin1String("off"))
        {
            auto* c = new QCheckBox(checks_first ? name : QString());
            c->setChecked(value == QLatin1String("on"));
            editor = c;
            if (checks_first)
            {
                item->setText(0, QString());
                column = 0;
            }
        }
        else if (digits)
        {
            auto* sp = ed::spin(0, 400, value.toInt(), 56);
            sp->setFixedHeight(20);
            editor = sp;
        }
        else if (value.startsWith(QLatin1Char('~')))
        {
            // Inline default values ("Default: 120") are grey text until edited in the reference.
            auto* l = new QLabel(value.mid(1));
            QFont f = l->font();
            f.setPixelSize(qMax(10, (f.pixelSize() > 0 ? f.pixelSize() : 13) - 2));
            l->setFont(f);
            item->setData(1, Qt::UserRole, true);
            tree->setItemWidget(item, 1, l);
            continue;
        }
        else
        {
            QStringList items = value.split(QLatin1Char('|'));
            QString current = items.value(0);
            for (QString& it : items)
            {
                if (it.startsWith(QLatin1Char('*')))
                {
                    it = it.mid(1);
                    current = it;
                }
            }
            auto* cb = static_cast<settings_ui::c_menu_combo*>(ed::combo(items, current));
            cb->set_flat(true);
            // The global combo minimum height (26 px) would make value rows taller than the 24 px check box rows.
            cb->setStyleSheet(QStringLiteral("QComboBox { min-height: 0px; }"));
            cb->setFixedHeight(20);
            editor = cb;
        }
        // Editing a value selects its row, as clicking the row text does.
        if (auto* c = qobject_cast<QCheckBox*>(editor))
        {
            connect(c, &QCheckBox::pressed, tree, [tree, item]() { tree->setCurrentItem(item); });
        }
        else if (auto* cb = qobject_cast<QComboBox*>(editor))
        {
            connect(cb, &QComboBox::currentIndexChanged, tree, [tree, item]() { tree->setCurrentItem(item); });
        }
        auto* cell = new QWidget();
        cell->setAttribute(Qt::WA_TranslucentBackground);
        auto* h = new QHBoxLayout(cell);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(editor);
        h->addStretch();
        tree->setItemWidget(item, column, cell);
        bind(editor, key);
        if (prefix == QLatin1String("cpp_style/"))
        {
            track_style(editor, key);
        }
        else
        {
            m_style_widgets.insert(key, editor);
        }
    }
    return style_split(tree, prefix, sample);
}

QWidget* c_editor_settings_pages::style_form_tab(const QString& prefix, const QString& title, const QString& spec,
                                                 const QString& sample)
{
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(4, 4, 12, 8);
    v->setSpacing(4);
    QCheckBox* last_top_check = nullptr;
    QList<QPair<QLabel*, int>> labels; // Number field labels with their indent.
    for (const QString& raw : spec.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const bool nested = raw.startsWith(QLatin1String("  "));
        const QString line = raw.trimmed();
        const int indent = nested ? settings_ui::k_checkbox_indent : 0;
        if (line.startsWith(QLatin1String("## ")))
        {
            auto* sep = settings_ui::titled_separator(line.mid(3));
            sep->layout()->setContentsMargins(0, v->count() ? 12 : 0, 0, 4);
            v->addWidget(sep);
            continue;
        }
        QWidget* editor = nullptr;
        QString name;
        if (line.startsWith(QLatin1Char('[')))
        {
            name = line.mid(4);
            auto* c = new QCheckBox(name);
            c->setChecked(line.at(1) == QLatin1Char('x'));
            auto* h = new QHBoxLayout();
            h->setContentsMargins(indent, 0, 0, 0);
            h->addWidget(c);
            h->addStretch();
            v->addLayout(h);
            editor = c;
            if (!nested)
            {
                last_top_check = c;
            }
            else if (last_top_check && name == QLatin1String("Smart tabs"))
            {
                c->setEnabled(last_top_check->isChecked());
                connect(last_top_check, &QCheckBox::toggled, c, &QWidget::setEnabled);
            }
        }
        else
        {
            const int eq = line.lastIndexOf(QLatin1Char('='));
            name = line.left(eq);
            auto* sp = ed::spin(0, 400, line.mid(eq + 1).toInt(), 66);
            sp->setFixedHeight(28);
            auto* h = new QHBoxLayout();
            h->setContentsMargins(indent, 0, 0, 0);
            auto* label = new QLabel(name);
            labels.append({ label, indent });
            h->addWidget(label);
            h->addWidget(sp);
            h->addStretch();
            v->addLayout(h);
            editor = sp;
            name.chop(name.endsWith(QLatin1Char(':')) ? 1 : 0);
        }
        const QString key = prefix + title + QLatin1Char('/') + name;
        bind(editor, key);
        if (prefix == QLatin1String("cpp_style/"))
        {
            track_style(editor, key);
        }
        else
        {
            m_style_widgets.insert(key, editor);
        }
    }
    v->addStretch(1);
    // The reference aligns all number fields of a form in one column, right of the longest label.
    int column = 0;
    for (const auto& [label, indent] : labels)
    {
        column = qMax(column, label->sizeHint().width() + indent + 16);
    }
    for (const auto& [label, indent] : labels)
    {
        label->setFixedWidth(column - indent);
    }
    auto* scroll = new QScrollArea();
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMaximumWidth(qMax(380, column + 100));
    return style_split(scroll, prefix, sample);
}

QWidget* c_editor_settings_pages::build_cpp_style()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    // TODO: the "Set from..." popup was not captured.
    v->addLayout(code_style_scheme_row(link(tr("Set from..."))));
    v->addLayout(indents_detection_row());

    auto* tabs = new settings_ui::c_wrapping_tab_widget();
    // General: formatting engine.
    {
        auto* general = new QWidget();
        QVBoxLayout* gv = new QVBoxLayout(general);
        gv->setContentsMargins(8, 4, 8, 8);
        gv->setAlignment(Qt::AlignTop);
        gv->addWidget(settings_ui::titled_separator(tr("C/C++ formatting engine")));
        auto* own = new QRadioButton(tr("TS IDE formatter"));
        m_engine_clangformat = new QRadioButton(tr("Clang-Format"));
        own->setChecked(!m_options.clang_format);
        m_engine_clangformat->setChecked(m_options.clang_format);
        gv->addWidget(own);
        gv->addWidget(settings_ui::comment_label(
            tr("Use TS IDE formatter to format code and run formatting inspections. It can be configured manually or "
               "via "
               "autodetection. It can also read formatting settings from .clang-format configuration files."),
            nullptr, settings_ui::k_checkbox_indent));
        auto* read_cf =
            check(gv, tr("Read code style from .clang-format files"), false, settings_ui::k_checkbox_indent);
        bind(read_cf, QStringLiteral("read_clang_format"));
        gv->addWidget(m_engine_clangformat);
        gv->addWidget(settings_ui::comment_label(
            tr("Use bundled (from LLVM 24.0.0.2407) or external clang-format to format code. TS IDE formatting options "
               "will not take effect and formatting inspections will be disabled."),
            nullptr, settings_ui::k_checkbox_indent));
        auto* external = check(gv, tr("Use external clang-format instead of the bundled one"), false,
                               settings_ui::k_checkbox_indent);
        bind(external, QStringLiteral("external_clang_format"));
        auto* path = new QLineEdit();
        auto* browse = new QPushButton(tr("Browse"));
        {
            auto* h = new QHBoxLayout();
            h->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
            h->addWidget(path, 1);
            h->addWidget(browse);
            gv->addLayout(h);
        }
        connect(browse, &QPushButton::clicked, w,
                [w, path]()
                {
                    const QString f = QFileDialog::getOpenFileName(w, tr("Select clang-format"));
                    if (!f.isEmpty())
                    {
                        path->setText(f);
                    }
                });
        bind(path, QStringLiteral("external_clang_format_path"));
        auto sync = [own, read_cf, external, path, browse]()
        {
            read_cf->setEnabled(own->isChecked());
            external->setEnabled(!own->isChecked());
            path->setEnabled(!own->isChecked() && external->isChecked());
            browse->setEnabled(!own->isChecked() && external->isChecked());
        };
        connect(own, &QRadioButton::toggled, w, sync);
        connect(external, &QCheckBox::toggled, w, sync);
        sync();

        gv->addWidget(settings_ui::titled_separator(tr("Export TS IDE code style options")));
        auto* write = new QPushButton(tr("Write current style to .clang-format..."));
        write->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        gv->addWidget(write);
        connect(write, &QPushButton::clicked, w,
                [this, w]()
                {
                    const QString target = QFileDialog::getSaveFileName(
                        w, tr("Write .clang-format"),
                        QDir(m_root.isEmpty() ? QDir::homePath() : m_root).filePath(QStringLiteral(".clang-format")));
                    if (target.isEmpty())
                    {
                        return;
                    }
                    editor_options_t o = m_options;
                    o.use_tabs = m_indent_style && m_indent_style->isChecked();
                    o.indent_size = m_indent_size ? m_indent_size->value() : o.indent_size;
                    o.tab_width = m_tab_width ? m_tab_width->value() : o.tab_width;
                    o.hard_wrap_at = m_hard_wrap ? m_hard_wrap->value() : o.hard_wrap_at;
                    QFile f(target);
                    if (f.open(QIODevice::WriteOnly | QIODevice::Text))
                    {
                        f.write(o.clang_format_yaml().toUtf8());
                    }
                });
        tabs->addTab(general, tr("General"));
    }

    tabs->addTab(style_form_tab(QStringLiteral("cpp_style/"), tr("Tabs and Indents"), QString::fromUtf8(k_tab_tabs),
                                QString::fromUtf8(k_cpp_sample)),
                 tr("Tabs and Indents"));
    // Tabs and Indents drives the editor (editor_options_t) besides the preview.
    m_indent_style =
        qobject_cast<QCheckBox*>(m_style_widgets.value(QStringLiteral("cpp_style/Tabs and Indents/Use tab character")));
    m_indent_size = qobject_cast<QSpinBox*>(m_style_widgets.value(QStringLiteral("cpp_style/Tabs and Indents/Indent")));
    m_tab_width = qobject_cast<QSpinBox*>(m_style_widgets.value(QStringLiteral("cpp_style/Tabs and Indents/Tab size")));
    if (m_indent_style && m_indent_size && m_tab_width)
    {
        m_indent_style->setChecked(m_options.use_tabs);
        m_indent_size->setRange(1, 16);
        m_indent_size->setValue(m_options.indent_size);
        m_tab_width->setRange(1, 16);
        m_tab_width->setValue(m_options.tab_width);
    }

    // Naming: inspection switch, header guard, rule table.
    {
        auto* tab = new QWidget();
        auto* nv = new QVBoxLayout(tab);
        nv->setContentsMargins(0, 4, 0, 0);
        auto* inspect = new QCheckBox(tr("Enable 'Inconsistent Naming' inspection"));
        inspect->setChecked(true);
        bind(inspect, QStringLiteral("cpp_style/Naming/inspection"));
        nv->addWidget(inspect);
        auto* guard = new QLineEdit(QStringLiteral("${PROJECT_NAME}_${FILE_NAME}_${EXT}"));
        {
            auto* h = new QHBoxLayout();
            h->addWidget(new QLabel(tr("Header guard style")));
            h->addWidget(guard, 1);
            nv->addLayout(h);
        }
        bind(guard, QStringLiteral("cpp_style/Naming/header_guard"));
        auto* reset = link(tr("Reset to Scheme ⌄"));
        reset->setAlignment(Qt::AlignCenter);
        nv->addWidget(reset);
        auto* body = new QHBoxLayout();
        auto* table = new QTreeWidget();
        table->setColumnCount(2);
        table->setHeaderLabels({ tr("Rule name"), tr("Preview") });
        table->setRootIsDecorated(false);
        table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        const QList<QPair<QString, QString>> rules = {
            { tr("Classes and structs"), QStringLiteral("all_lower") },
            { tr("Concepts"), QStringLiteral("all_lower") },
            { tr("Enums"), QStringLiteral("all_lower") },
            { tr("Unions"), QStringLiteral("all_lower") },
            { tr("Template parameters"), QStringLiteral("UpperCamelCase") },
            { tr("Parameters"), QStringLiteral("all_lower") },
            { tr("Local variables"), QStringLiteral("all_lower") },
            { tr("Global variables"), QStringLiteral("all_lower") },
            { tr("Lambdas"), QStringLiteral("all_lower") },
            { tr("Global functions"), QStringLiteral("all_lower") },
            { tr("Class and struct methods"), QStringLiteral("all_lower") },
            { tr("Class and struct fields"), QStringLiteral("all_lower_") },
            { tr("Class and struct public fields"), QStringLiteral("all_lower") },
            { tr("Union members"), QStringLiteral("all_lower") },
            { tr("Enumerators"), QStringLiteral("all_lower") },
            { tr("Other constants"), QStringLiteral("all_lower") },
            { tr("Global constants"), QStringLiteral("all_lower") },
            { tr("Namespaces"), QStringLiteral("all_lower") },
            { tr("Typedefs"), QStringLiteral("all_lower") },
            { tr("Macros"), QStringLiteral("ALL_UPPER") },
            { tr("Properties"), QStringLiteral("UpperCamelCase") },
            { tr("Events"), QStringLiteral("UpperCamelCase") },
        };
        QSettings s;
        for (const auto& [rule, style] : rules)
        {
            const QString key = QStringLiteral("editor_stored/cpp_style/Naming/") + rule;
            new QTreeWidgetItem(table, { rule, s.value(key, style).toString() });
        }
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        body->addWidget(table, 1);
        auto* side = new QVBoxLayout();
        for (const QString& glyph : { QStringLiteral("+"), QStringLiteral("✎"), QStringLiteral("−"),
                                      QStringLiteral("↑"), QStringLiteral("↓") })
        {
            side->addWidget(tool(glyph, {}));
        }
        side->addStretch();
        body->addLayout(side);
        nv->addLayout(body, 1);
        m_naming_table = table;
        nv->addWidget(new QLabel(tr("Abbreviations:")));
        auto* abbreviations = new QLineEdit();
        bind(abbreviations, QStringLiteral("cpp_style/Naming/abbreviations"));
        nv->addWidget(abbreviations);
        tabs->addTab(tab, tr("Naming"));
    }

    tabs->addTab(style_option_tab(QStringLiteral("cpp_style/"), tr("Syntax Style"), QString::fromUtf8(k_tab_syntax),
                                  QString::fromUtf8(k_cpp_sample)),
                 tr("Syntax Style"));
    tabs->addTab(style_option_tab(QStringLiteral("cpp_style/"), tr("Braces Layout"), QString::fromUtf8(k_tab_braces),
                                  QString::fromUtf8(k_cpp_sample)),
                 tr("Braces Layout"));
    tabs->addTab(style_option_tab(QStringLiteral("cpp_style/"), tr("Blank Lines"), QString::fromUtf8(k_tab_blank),
                                  QString::fromUtf8(k_cpp_sample)),
                 tr("Blank Lines"));
    tabs->addTab(style_option_tab(QStringLiteral("cpp_style/"), tr("Line Breaks and Wrapping"),
                                  QString::fromUtf8(k_tab_wrapping), QString::fromUtf8(k_cpp_sample)),
                 tr("Line Breaks and Wrapping"));
    tabs->addTab(style_option_tab(QStringLiteral("cpp_style/"), tr("Spaces"), QString::fromUtf8(k_tab_spaces),
                                  QString::fromUtf8(k_cpp_sample), true),
                 tr("Spaces"));
    tabs->addTab(style_option_tab(QStringLiteral("cpp_style/"), tr("Indentation and Alignment"),
                                  QString::fromUtf8(k_tab_indentation), QString::fromUtf8(k_cpp_sample)),
                 tr("Indentation and Alignment"));

    // New File Extensions: extension pairs list + editor.
    {
        auto* tab = new QWidget();
        auto* h = new QHBoxLayout(tab);
        h->setContentsMargins(0, 4, 0, 0);
        auto* left = new QVBoxLayout();
        auto* bar = new QHBoxLayout();
        for (const QString& glyph :
             { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("↑"), QStringLiteral("↓") })
        {
            bar->addWidget(tool(glyph, {}));
        }
        bar->addStretch();
        left->addLayout(bar);
        auto* list = new QListWidget();
        list->addItems({ QStringLiteral(".cpp / .h (<none>)"), QStringLiteral(".c / .h (<none>)"),
                         QStringLiteral(".cu / .cuh (<none>)"), QStringLiteral(".ixx"), QStringLiteral(".mxx"),
                         QStringLiteral(".cppm"), QStringLiteral(".ccm"), QStringLiteral(".cxxm"),
                         QStringLiteral(".c++m") });
        list->setCurrentRow(0);
        list->setFixedWidth(200);
        left->addWidget(list, 1);
        h->addLayout(left);
        auto* form = new QFormLayout();
        form->setContentsMargins(12, 0, 0, 0);
        form->addRow(tr("Source Extension:"), ed::combo({ QStringLiteral("cpp") }, {}));
        form->addRow(tr("Header Extension:"), ed::combo({ QStringLiteral("h") }, {}));
        form->addRow(tr("File Naming Convention:"), ed::combo({ tr("<none>") }, {}));
        h->addLayout(form, 1);
        tabs->addTab(tab, tr("New File Extensions"));
    }
    v->addWidget(tabs, 1);
    if (m_hard_wrap)
    {
        connect(m_hard_wrap, &QSpinBox::valueChanged, this, [this]() { update_style_preview(); });
    }
    update_style_preview();
    return w;
}

QWidget* c_editor_settings_pages::build_java_style()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    v->addLayout(code_style_scheme_row(link(tr("Set from..."))));
    v->addLayout(indents_detection_row());
    auto* tabs = new settings_ui::c_wrapping_tab_widget();
    const QString prefix = QStringLiteral("java_style/");
    tabs->addTab(style_form_tab(prefix, tr("Tabs and Indents"), QString::fromUtf8(k_java_tabs),
                                QString::fromUtf8(k_java_sample_tabs)),
                 tr("Tabs and Indents"));
    tabs->addTab(style_option_tab(prefix, tr("Spaces"), QString::fromUtf8(k_java_spaces),
                                  QString::fromUtf8(k_java_sample_spaces), true),
                 tr("Spaces"));
    tabs->addTab(style_option_tab(prefix, tr("Wrapping and Braces"), QString::fromUtf8(k_java_wrapping),
                                  QString::fromUtf8(k_java_sample_wrapping)),
                 tr("Wrapping and Braces"));
    tabs->addTab(style_form_tab(prefix, tr("Blank Lines"), QString::fromUtf8(k_java_blank),
                                QString::fromUtf8(k_java_sample_blank)),
                 tr("Blank Lines"));
    // TODO: JavaDoc, Imports, Arrangement, Code Generation and Java EE Names were not transcribed yet.
    for (const QString& name :
         { tr("JavaDoc"), tr("Imports"), tr("Arrangement"), tr("Code Generation"), tr("Java EE Names") })
    {
        tabs->addTab(new QWidget(), name);
    }
    v->addWidget(tabs, 1);
    for (const QString& name :
         { QStringLiteral("Use tab character"), QStringLiteral("Tab size"), QStringLiteral("Indent") })
    {
        QWidget* editor = m_style_widgets.value(prefix + tr("Tabs and Indents") + QLatin1Char('/') + name);
        if (auto* c = qobject_cast<QCheckBox*>(editor))
        {
            connect(c, &QCheckBox::toggled, this, [this]() { update_java_preview(); });
        }
        else if (auto* sp = qobject_cast<QSpinBox*>(editor))
        {
            connect(sp, &QSpinBox::valueChanged, this, [this]() { update_java_preview(); });
        }
    }
    update_java_preview();
    return w;
}

void c_editor_settings_pages::update_java_preview()
{
    const QString base = QStringLiteral("java_style/") + tr("Tabs and Indents") + QLatin1Char('/');
    auto* tabs = qobject_cast<QCheckBox*>(m_style_widgets.value(base + QStringLiteral("Use tab character")));
    auto* tab_size = qobject_cast<QSpinBox*>(m_style_widgets.value(base + QStringLiteral("Tab size")));
    auto* indent = qobject_cast<QSpinBox*>(m_style_widgets.value(base + QStringLiteral("Indent")));
    const bool use_tabs = tabs && tabs->isChecked();
    const int tab_width = tab_size ? qMax(1, tab_size->value()) : 4;
    const int step = indent ? indent->value() : 4;
    for (preview::c_code_preview* p : m_java_previews)
    {
        // The samples are written with 4-column indents; scale each level to the configured indent.
        QStringList lines = p->property("sample").toString().split(QLatin1Char('\n'));
        for (QString& line : lines)
        {
            int n = 0;
            while (n < line.size() && line.at(n) == QLatin1Char(' '))
            {
                ++n;
            }
            const int columns = (n / 4) * step + n % 4;
            const QString lead = use_tabs ? QString(columns / tab_width, QLatin1Char('\t')) +
                                                QString(columns % tab_width, QLatin1Char(' '))
                                          : QString(columns, QLatin1Char(' '));
            line = lead + line.mid(n);
        }
        p->set_tab_width(tab_width);
        p->set_code(lines.join(QLatin1Char('\n')), true);
    }
}

void c_editor_settings_pages::track_style(QWidget* editor, const QString& key)
{
    m_style_widgets.insert(key, editor);
    if (auto* c = qobject_cast<QCheckBox*>(editor))
    {
        connect(c, &QCheckBox::toggled, this, [this]() { update_style_preview(); });
    }
    else if (auto* cb = qobject_cast<QComboBox*>(editor))
    {
        connect(cb, &QComboBox::currentIndexChanged, this, [this]() { update_style_preview(); });
    }
    else if (auto* sp = qobject_cast<QSpinBox*>(editor))
    {
        connect(sp, &QSpinBox::valueChanged, this, [this]() { update_style_preview(); });
    }
}

preview::cpp_style_t c_editor_settings_pages::current_cpp_style() const
{
    preview::cpp_style_t st;
    auto widget = [this](const QString& tab, const QString& name) -> QWidget*
    { return m_style_widgets.value(QStringLiteral("cpp_style/") + tab + QLatin1Char('/') + name); };
    auto on = [&](const QString& tab, const QString& name, bool fallback)
    {
        auto* c = qobject_cast<QCheckBox*>(widget(tab, name));
        return c ? c->isChecked() : fallback;
    };
    auto num = [&](const QString& tab, const QString& name, int fallback)
    {
        auto* sp = qobject_cast<QSpinBox*>(widget(tab, name));
        return sp ? sp->value() : fallback;
    };
    auto text = [&](const QString& tab, const QString& name, const QString& fallback)
    {
        auto* cb = qobject_cast<QComboBox*>(widget(tab, name));
        return cb ? cb->currentText() : fallback;
    };
    // "At the end of line (K&R style)" → 0, "At next line (BSD style)" → 1.
    auto brace = [&](const QString& name)
    { return text(tr("Braces Layout"), name, {}).startsWith(QLatin1String("At next line")) ? 1 : 0; };
    if (m_indent_style)
    {
        st.use_tabs = m_indent_style->isChecked();
        st.indent_size = m_indent_size->value();
        st.tab_width = m_tab_width->value();
    }
    const QString indentation = tr("Indentation and Alignment");
    st.namespace_indent =
        text(indentation, tr("Indent namespace members"), {}) == QLatin1String("Indent all") ? st.indent_size : 0;
    st.access_indent = on(indentation, tr("Indent access specifier from class"), false) ? 0 : -st.indent_size;
    st.continuation = text(indentation, tr("Continuous line indent"), {}) == QLatin1String("Double")
                          ? 2 * st.indent_size
                          : st.indent_size;
    // reference naming styles → the preview renderer's conventions.
    auto convention = [this](const QString& rule, const QString& fallback)
    {
        if (!m_naming_table)
        {
            return fallback;
        }
        const auto items = m_naming_table->findItems(rule, Qt::MatchExactly, 0);
        const QString style = items.isEmpty() ? QString() : items.first()->text(1);
        if (style.startsWith(QLatin1String("ALL_UPPER")))
        {
            return QStringLiteral("SCREAMING_SNAKE_CASE");
        }
        if (style.startsWith(QLatin1String("all_lower")))
        {
            return QStringLiteral("snake_case");
        }
        if (style == QLatin1String("UpperCamelCase"))
        {
            return QStringLiteral("PascalCase");
        }
        if (style == QLatin1String("lowerCamelCase"))
        {
            return QStringLiteral("camelCase");
        }
        return fallback;
    };
    st.class_case = convention(tr("Classes and structs"), st.class_case);
    st.function_case = convention(tr("Class and struct methods"), st.function_case);
    st.local_case = convention(tr("Local variables"), st.local_case);
    st.member_case = convention(tr("Class and struct fields"), st.member_case);
    st.macro_case = convention(tr("Macros"), st.macro_case);
    const QString syntax = tr("Syntax Style");
    st.pointer_init = text(syntax, tr("Default pointer initializer"), st.pointer_init);
    st.force_braces_if = text(syntax, tr("In 'if' statement"), {}) == QLatin1String("Enforce always") ? 2 : 0;
    st.insert_override =
        text(syntax, tr("Specifiers to use on overriding functions"), {}).contains(QLatin1String("override"));
    st.brace_namespace = brace(tr("Namespace declaration"));
    st.brace_class = brace(tr("Type declaration"));
    st.brace_function = brace(tr("Function definition"));
    st.brace_lambda = brace(tr("Lambda expression"));
    st.brace_other = brace(tr("Other statements and blocks"));
    const QString blank = tr("Blank Lines");
    st.keep_blank_decl = num(blank, tr("Keep max blank lines in declarations"), 2);
    st.keep_blank_code = num(blank, tr("Keep max blank lines in code"), 2);
    st.blank_around_class = num(blank, tr("Around class/struct/enum definition"), 1);
    st.blank_around_field = num(blank, tr("Around other definitions and declarations"), 0);
    st.blank_around_method = num(blank, tr("Around function definitions"), 1);
    st.blank_around_namespace = num(blank, tr("Around namespaces"), 1);
    st.space_fn_decl = on(tr("Spaces"), tr("Before parentheses in function parameters"), false);
    st.else_new_line =
        on(tr("Line Breaks and Wrapping"), tr("Place 'else' on a new line after a compound statement"), false);
    return st;
}

void c_editor_settings_pages::update_style_preview()
{
    if (m_style_previews.isEmpty())
    {
        return;
    }
    const preview::cpp_style_t st = current_cpp_style();
    const QString text = preview::render_cpp_sample(st);
    for (preview::c_code_preview* p : m_style_previews)
    {
        p->set_tab_width(st.tab_width);
        p->set_code(text, true);
    }
}

QWidget* c_editor_settings_pages::build_inspections()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    {
        auto* profile = combo({ tr("Project Default  (Project)"), tr("Default  (IDE)") }, {});
        bind(profile, QStringLiteral("inspection_profile"));
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Profile:")));
        h->addWidget(profile);
        h->addWidget(tool(QStringLiteral("⚙"), tr("Show Scheme Actions")));
        h->addStretch();
        v->addLayout(h);
    }
    auto* split = new QSplitter(Qt::Horizontal);
    auto* left = new QWidget();
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    auto* filter = new QLineEdit();
    filter->setPlaceholderText(tr("Search"));
    auto* expand = tool(QStringLiteral("⇲"), tr("Expand All"));
    auto* collapse = tool(QStringLiteral("⇱"), tr("Collapse All"));
    auto* reset = tool(QStringLiteral("↺"), tr("Restore Defaults"));
    {
        auto* h = new QHBoxLayout();
        h->addWidget(filter, 1);
        h->addWidget(tool(QStringLiteral("▽"), tr("Filter Inspections")));
        h->addWidget(expand);
        h->addWidget(collapse);
        h->addWidget(reset);
        h->addWidget(tool(QStringLiteral("+"), tr("Add")));
        h->addWidget(tool(QStringLiteral("−"), tr("Remove")));
        lv->addLayout(h);
    }
    auto* tree = new QTreeWidget();
    tree->setColumnCount(1);
    tree->setHeaderHidden(true);
    // Top-level groups as captured (043_1); the list continues below the viewport and the groups' children were
    // not captured (TODO).
    const QList<QPair<QString, QStringList>> groups = {
        { tr("User defined"), {} },
        { tr("AI Agent Specifications"), {} },
        { tr("Air workflows"), {} },
        { QStringLiteral("Angular"), {} },
        { QStringLiteral("C/C++"), { tr("Clang-Tidy") } },
        { QStringLiteral("CMake"), {} },
        { QStringLiteral("CSS"), {} },
        { tr("Dependencies"), {} },
        { tr("Dev Container"), {} },
        { QStringLiteral("Devicetree"), {} },
        { tr("Directive isn't supported"), {} },
        { QStringLiteral("Docker-compose"), {} },
        { QStringLiteral("Dockerfile"), {} },
        { tr("General"), {} },
        { tr("Generic won't be rendered"), {} },
        { tr("Git Graph inspection"), {} },
        { tr("GitHub actions"), {} },
        { QStringLiteral("GitLab CI/CD"), {} },
        { QStringLiteral("HTML"), {} },
        { QStringLiteral("HTTP Client"), {} },
        { tr("Ini files"), {} },
        { tr("Internationalization"), {} },
        { tr("JavaScript and TypeScript"), {} },
        { tr("JSON and JSON5"), {} },
        { QStringLiteral("JSONPath"), {} },
        { QStringLiteral("Less"), {} },
        { QStringLiteral("Makefile"), {} },
        { QStringLiteral("Markdown"), {} },
        { QStringLiteral("MongoJS"), {} },
        { QStringLiteral("MySQL"), {} },
        { QStringLiteral("Oracle"), {} },
        { QStringLiteral("Pandas"), {} },
        { QStringLiteral("PostCSS"), {} },
        { QStringLiteral("PostgreSQL"), {} },
        { tr("Proofreading"), {} },
        { QStringLiteral("Python"), {} },
        { QStringLiteral("RegExp"), {} },
        { QStringLiteral("RELAX NG"), {} },
        { QStringLiteral("Rust"), {} },
        { QStringLiteral("Sass/SCSS"), {} },
        { tr("Security"), {} },
        { tr("Shell script"), {} },
        { QStringLiteral("SQL"), {} },
    };
    QSettings s;
    for (const auto& [group, items] : groups)
    {
        auto* g = new QTreeWidgetItem(tree, { group });
        g->setFlags(g->flags() | Qt::ItemIsAutoTristate | Qt::ItemIsUserCheckable);
        g->setCheckState(0, Qt::Checked);
        g->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        for (const QString& name : items)
        {
            auto* item = new QTreeWidgetItem(g, { name });
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            const bool on =
                s.value(QStringLiteral("editor_stored/inspection/") + group + QLatin1Char('/') + name, true).toBool();
            item->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        }
    }
    lv->addWidget(tree, 1);
    auto* disable_new = new QCheckBox(tr("Disable new inspections by default"));
    lv->addWidget(disable_new);
    bind(disable_new, QStringLiteral("inspections_disable_new"));
    split->addWidget(left);

    auto* right = new QWidget();
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(12, 0, 0, 0);
    auto* desc = new QLabel(tr("Use the + button in the toolbar to create a new inspection."));
    desc->setWordWrap(true);
    desc->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    rv->addWidget(desc, 1);
    auto* severity = combo({ tr("Error"), tr("Warning"), tr("Weak Warning"), tr("Server Problem"), tr("Typo"),
                             tr("Consideration"), tr("No highlighting (fix available)") },
                           tr("Warning"));
    auto* scope = combo({ tr("In All Scopes") }, {});
    auto* sev_row = new QWidget();
    auto* sh = new QHBoxLayout(sev_row);
    sh->setContentsMargins(0, 0, 0, 0);
    sh->addWidget(new QLabel(tr("Severity:")));
    sh->addWidget(severity);
    sh->addWidget(scope);
    sh->addStretch();
    rv->addWidget(sev_row);
    sev_row->setVisible(false);
    // C/C++ › Clang-Tidy options as in the reference: the checks used without a .clang-tidy file.
    auto* tidy_options = new QWidget();
    {
        auto* tv = new QVBoxLayout(tidy_options);
        tv->setContentsMargins(0, 8, 0, 0);
        auto* prefer = new QCheckBox(tr("Prefer .clang-tidy files over IDE settings"));
        prefer->setChecked(true);
        bind(prefer, QStringLiteral("inspections/clang_tidy_prefer_config"));
        tv->addWidget(prefer);
        tv->addWidget(new QLabel(tr("Clang-Tidy checks (Code › Inspect Code…):")));
        auto* checks = new QLineEdit(clang_tidy_default_checks());
        checks->setToolTip(tr("Comma-separated globs, as in clang-tidy --checks"));
        bind(checks, QStringLiteral("inspections/clang_tidy_checks"));
        tv->addWidget(checks);
    }
    rv->addWidget(tidy_options);
    tidy_options->setVisible(false);
    split->addWidget(right);
    split->setSizes({ 380, 300 });
    v->addWidget(split, 1);

    connect(tree, &QTreeWidget::currentItemChanged, w,
            [desc, sev_row, tidy_options](QTreeWidgetItem* item)
            {
                const bool leaf = item && item->parent();
                sev_row->setVisible(leaf);
                tidy_options->setVisible(leaf && item->parent()->text(0) == QLatin1String("C/C++") &&
                                         item->text(0) == tr("Clang-Tidy"));
                desc->setText(
                    leaf ? tr("Reports %1 problems in %2 code.").arg(item->text(0).toLower(), item->parent()->text(0))
                         : tr("Use the + button in the toolbar to create a new inspection."));
            });
    connect(expand, &QToolButton::clicked, tree, &QTreeWidget::expandAll);
    connect(collapse, &QToolButton::clicked, tree, &QTreeWidget::collapseAll);
    connect(reset, &QToolButton::clicked, tree,
            [tree]()
            {
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                {
                    for (int j = 0; j < tree->topLevelItem(i)->childCount(); ++j)
                    {
                        tree->topLevelItem(i)->child(j)->setCheckState(0, Qt::Checked);
                    }
                }
            });
    connect(filter, &QLineEdit::textChanged, tree,
            [tree](const QString& text)
            {
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                {
                    QTreeWidgetItem* g = tree->topLevelItem(i);
                    bool any = false;
                    for (int j = 0; j < g->childCount(); ++j)
                    {
                        const bool match = g->child(j)->text(0).contains(text, Qt::CaseInsensitive);
                        g->child(j)->setHidden(!match);
                        any = any || match;
                    }
                    g->setHidden(!any && !g->text(0).contains(text, Qt::CaseInsensitive));
                    g->setExpanded(!text.isEmpty());
                }
            });
    // Persist check states through the stored-option mechanism: mirror into hidden checkboxes.
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* g = tree->topLevelItem(i);
        for (int j = 0; j < g->childCount(); ++j)
        {
            QTreeWidgetItem* item = g->child(j);
            auto* mirror = new QCheckBox(w);
            mirror->hide();
            mirror->setChecked(item->checkState(0) == Qt::Checked);
            bind(mirror, QStringLiteral("inspection/") + g->text(0) + QLatin1Char('/') + item->text(0));
            connect(tree, &QTreeWidget::itemChanged, mirror,
                    [item, mirror](QTreeWidgetItem* changed)
                    {
                        if (changed == item)
                        {
                            mirror->setChecked(item->checkState(0) == Qt::Checked);
                        }
                    });
        }
    }
    return w;
}

QWidget* c_editor_settings_pages::build_templates()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    {
        auto* scheme = combo({ tr("Default"), tr("Project") }, {});
        bind(scheme, QStringLiteral("templates_scheme"));
        row(v, tr("Scheme:"), scheme);
    }
    for (auto kind : { file_templates::e_kind::files, file_templates::e_kind::includes, file_templates::e_kind::code })
    {
        for (const QString& name : file_templates::names(kind))
        {
            m_templates.insert(name, file_templates::text(name));
        }
    }

    auto* tabs = new settings_ui::c_wrapping_tab_widget();
    struct tab_state_t
    {
        QListWidget* list = nullptr;
    };
    auto* split = new QSplitter(Qt::Horizontal);
    auto* editor_side = new QWidget();
    auto* ev = new QVBoxLayout(editor_side);
    ev->setContentsMargins(12, 0, 0, 0);
    auto* name_row = new QHBoxLayout();
    auto* name = new QLineEdit();
    name->setReadOnly(true);
    auto* ext = new QLineEdit();
    ext->setReadOnly(true);
    ext->setFixedWidth(60);
    name_row->addWidget(new QLabel(tr("Name:")));
    name_row->addWidget(name, 1);
    name_row->addWidget(new QLabel(tr("Extension:")));
    name_row->addWidget(ext);
    ev->addLayout(name_row);
    auto* editor = new QPlainTextEdit();
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    preview::follow_hub(editor, true);
    ev->addWidget(editor, 2);
    {
        auto* h = new QHBoxLayout();
        auto* reformat = new QCheckBox(tr("Reformat according to style"));
        reformat->setChecked(true);
        auto* live = new QCheckBox(tr("Enable Live Templates"));
        h->addWidget(reformat);
        h->addWidget(live);
        h->addStretch();
        ev->addLayout(h);
        bind(reformat, QStringLiteral("templates_reformat"));
        bind(live, QStringLiteral("templates_live"));
    }
    ev->addWidget(new QLabel(tr("Description:")));
    auto* help = new QLabel(
        tr("<p>This is a built-in template used each time you create a new file of this kind.</p>"
           "<p>The template is editable. Along with static text, code and comments, you can also use predefined "
           "variables that will then be expanded like macros into the corresponding values.</p>"
           "<p><b>${USER_NAME}</b> current user · <b>${DATE}</b> current date · <b>${NAME}</b> name entered in the "
           "dialog · <b>${INCLUDE_GUARD}</b> include guard · <b>${HEADER_FILENAME}</b> associated header · "
           "<b>${NAMESPACES_OPEN}</b>/<b>${NAMESPACES_CLOSE}</b> namespace blocks.</p>"));
    help->setWordWrap(true);
    help->setAlignment(Qt::AlignTop);
    help->setStyleSheet(QStringLiteral("QLabel { border:1px solid #33353B; padding:8px; }"));
    ev->addWidget(help, 1);

    auto current = std::make_shared<QString>();
    auto lists = std::make_shared<QList<QListWidget*>>();
    auto show = [this, name, ext, editor, current](const QString& t)
    {
        *current = t;
        name->setText(t);
        ext->setText(file_templates::extension(t));
        QSignalBlocker block(editor);
        editor->setPlainText(m_templates.value(t));
    };
    connect(editor, &QPlainTextEdit::textChanged, this,
            [this, editor, current]()
            {
                if (!current->isEmpty())
                {
                    m_templates[*current] = editor->toPlainText();
                }
            });

    auto* list_side = new QWidget();
    auto* lv = new QVBoxLayout(list_side);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->addWidget(tabs);
    for (auto [kind, title] : { std::pair { file_templates::e_kind::files, tr("Files") },
                                { file_templates::e_kind::includes, tr("Includes") },
                                { file_templates::e_kind::code, tr("Code") } })
    {
        auto* tab = new QWidget();
        auto* tv = new QVBoxLayout(tab);
        tv->setContentsMargins(0, 4, 0, 0);
        auto* add = tool(QStringLiteral("+"), tr("Create Template"));
        auto* remove = tool(QStringLiteral("−"), tr("Remove Template"));
        auto* copy = tool(QStringLiteral("⧉"), tr("Copy Template"));
        auto* reset = tool(QStringLiteral("↺"), tr("Reset to Default"));
        add->setEnabled(false);
        remove->setEnabled(false);
        copy->setEnabled(false);
        tv->addLayout(toolbar({ add, remove, copy, reset }));
        auto* list = new QListWidget();
        for (const QString& t : file_templates::names(kind))
        {
            list->addItem(t);
        }
        tv->addWidget(list, 1);
        tabs->addTab(tab, title);
        lists->append(list);
        connect(list, &QListWidget::currentTextChanged, this,
                [show](const QString& t)
                {
                    if (!t.isEmpty())
                    {
                        show(t);
                    }
                });
        connect(reset, &QToolButton::clicked, this,
                [this, list, show]()
                {
                    if (QListWidgetItem* item = list->currentItem())
                    {
                        m_templates[item->text()] = file_templates::default_text(item->text());
                        show(item->text());
                    }
                });
    }
    tabs->addTab(new QWidget(), tr("Other"));
    connect(tabs, &QTabWidget::currentChanged, this,
            [lists](int index)
            {
                if (index >= 0 && index < lists->size() && lists->at(index)->count() > 0)
                {
                    QListWidget* list = lists->at(index);
                    list->setCurrentRow(qMax(0, list->currentRow()));
                    emit list->currentTextChanged(list->currentItem()->text());
                }
            });
    lists->first()->setCurrentRow(0);
    m_reload_templates = [current, show]()
    {
        if (!current->isEmpty())
        {
            show(*current);
        }
    };

    split->addWidget(list_side);
    split->addWidget(editor_side);
    split->setSizes({ 260, 480 });
    v->addWidget(split, 1);
    return w;
}

QWidget* c_editor_settings_pages::build_file_types()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    auto* tabs = new settings_ui::c_wrapping_tab_widget();

    // Recognized File Types.
    {
        auto* tab = new QWidget();
        auto* th = new QHBoxLayout(tab);
        th->setContentsMargins(0, 8, 0, 0);
        auto* left = new QWidget();
        auto* lv = new QVBoxLayout(left);
        lv->setContentsMargins(0, 0, 0, 0);
        lv->addLayout(toolbar({ tool(QStringLiteral("+"), tr("Add")), tool(QStringLiteral("−"), tr("Remove")),
                                tool(QStringLiteral("✎"), tr("Edit")) }));
        auto* types = new QListWidget();
        // Captured list (146_0); it continues below the viewport (TODO). Patterns were captured only for the
        // selected .dockerignore entry.
        const QList<QPair<QString, QString>> known = {
            { QStringLiteral(".dockerignore (DockerIgnore)"), QStringLiteral("*.dockerignore") },
            { QStringLiteral(".gitignore (GitIgnore)"), {} },
            { QStringLiteral(".ignore (IgnoreLang)"), {} },
            { tr("Air session archive"), {} },
            { tr("Analysis ignore"), {} },
            { tr("Angular HTML Template"), {} },
            { tr("Angular HTML Template (17+)"), {} },
            { tr("Angular HTML Template (18.1+)"), {} },
            { tr("Angular HTML Template (20+)"), {} },
            { tr("Angular HTML Template (22+)"), {} },
            { tr("Angular SVG Template"), {} },
            { tr("Angular SVG Template (17+)"), {} },
            { tr("Angular SVG Template (18.1+)"), {} },
            { tr("Angular SVG Template (20+)"), {} },
            { tr("Angular SVG Template (22+)"), {} },
            { tr("Archive"), {} },
            { tr("Assembly language file"), {} },
            { tr("C/C++ files"), {} },
            { tr("C/C++ header files"), {} },
            { tr("Cascading style sheet"), {} },
            { QStringLiteral("CassandraQL"), {} },
            { QStringLiteral("CMake"), {} },
            { tr("CMake cache"), {} },
            { tr("Cookie storage file"), {} },
            { tr("CSV/TSV data"), {} },
            { QStringLiteral("Devicetree"), {} },
            { tr("Diagram"), {} },
            { tr("Docker Compose configuration"), {} },
            { QStringLiteral("Dockerfile"), {} },
            { QStringLiteral("exclude (GitExclude)"), {} },
            { tr("File type auto-detected by file content"), {} },
            { tr("Files opened in associated applications"), {} },
            { QStringLiteral("Flow JS"), {} },
            { tr("GitHub actions expression language"), {} },
            { tr("GitLab CI Expression language"), {} },
            { tr("GNU Makefile"), {} },
            { QStringLiteral("HiveQL"), {} },
            { QStringLiteral("HTML"), {} },
            { tr("HTTP requests"), {} },
            { tr("Image"), {} },
        };
        for (const auto& [name, patterns] : known)
        {
            auto* item = new QListWidgetItem(name, types);
            item->setData(Qt::UserRole, patterns);
        }
        lv->addWidget(types, 1);
        th->addWidget(left, 1);

        auto* right = new QWidget();
        auto* rv = new QVBoxLayout(right);
        rv->setContentsMargins(12, 0, 0, 0);
        rv->addWidget(new QLabel(tr("File name patterns:")));
        rv->addLayout(toolbar({ tool(QStringLiteral("+"), tr("Add")), tool(QStringLiteral("−"), tr("Remove")),
                                tool(QStringLiteral("✎"), tr("Edit")) }));
        auto* patterns = new QListWidget();
        rv->addWidget(patterns, 2);
        rv->addWidget(new QLabel(tr("HashBang patterns:")));
        rv->addLayout(toolbar({ tool(QStringLiteral("+"), tr("Add")), tool(QStringLiteral("−"), tr("Remove")),
                                tool(QStringLiteral("✎"), tr("Edit")) }));
        auto* hashbang = new QListWidget();
        auto* empty = new QListWidgetItem(tr("No registered file patterns"), hashbang);
        empty->setFlags(Qt::NoItemFlags);
        rv->addWidget(hashbang, 1);
        th->addWidget(right, 1);
        connect(types, &QListWidget::currentItemChanged, patterns,
                [patterns](QListWidgetItem* item)
                {
                    patterns->clear();
                    if (item)
                    {
                        for (const QString& p : item->data(Qt::UserRole).toString().split(QStringLiteral("; ")))
                        {
                            patterns->addItem(p);
                        }
                    }
                });
        types->setCurrentRow(0);
        tabs->addTab(tab, tr("Recognized File Types"));
    }
    // Ignored Files and Folders.
    {
        auto* tab = new QWidget();
        auto* tv = new QVBoxLayout(tab);
        tv->setContentsMargins(0, 8, 0, 0);
        auto* ignored = new QLineEdit(QStringLiteral(
            "*.pyc;*.pyo;*.rbc;*.yarb;*~;.DS_Store;.git;.hg;.svn;CVS;__pycache__;_svn;vssver.scc;vssver2.scc;"));
        tv->addWidget(new QLabel(tr("Ignore files and folders:")));
        tv->addWidget(ignored);
        tv->addWidget(settings_ui::comment_label(tr("Use * and ? as wildcards and ; to separate patterns")));
        tv->addStretch();
        bind(ignored, QStringLiteral("ignored_files"));
        tabs->addTab(tab, tr("Ignored Files and Folders"));
    }
    v->addWidget(tabs, 1);
    auto* associate = new QPushButton(tr("Associate File Types with TS IDE..."));
    associate->setEnabled(false);
    associate->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    v->addWidget(associate);
    return w;
}

QWidget* c_editor_settings_pages::build_inlay_hints()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    auto* split = new QSplitter(Qt::Horizontal);
    auto* tree = new QTreeWidget();
    tree->setHeaderHidden(true);
    tree->setStyleSheet(QStringLiteral("QTreeWidget { border:1px solid #33353B; }"));
    const QList<QPair<QString, QStringList>> groups = {
        { tr("Code vision"), { tr("Usages"), tr("Inheritors"), tr("Related problems") } },
        { tr("Parameter names"), { QStringLiteral("C/C++"), QStringLiteral("CMake") } },
        { tr("Types"), { tr("C/C++ auto"), tr("C/C++ structured bindings"), tr("C/C++ lambda return type") } },
        { tr("Values"), { tr("C/C++ enum values"), tr("C/C++ macro expansion") } },
        { tr("Method chains"), {} },
        { tr("URL path"), {} },
        { tr("Other"), { tr("C/C++ closing brace hints") } },
    };
    for (const auto& [group, items] : groups)
    {
        auto* g = new QTreeWidgetItem(tree, { group });
        g->setFlags(g->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
        if (items.isEmpty())
        {
            g->setCheckState(0, Qt::Checked);
        }
        for (const QString& name : items)
        {
            auto* item = new QTreeWidgetItem(g, { name });
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            const bool on = QSettings()
                                .value(QStringLiteral("editor_stored/inlay/") + group + QLatin1Char('/') + name,
                                       group != tr("Values"))
                                .toBool();
            item->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
            auto* mirror = new QCheckBox(w);
            mirror->hide();
            mirror->setChecked(on);
            bind(mirror, QStringLiteral("inlay/") + group + QLatin1Char('/') + name);
            connect(tree, &QTreeWidget::itemChanged, mirror,
                    [item, mirror](QTreeWidgetItem* changed)
                    {
                        if (changed == item)
                        {
                            mirror->setChecked(item->checkState(0) == Qt::Checked);
                        }
                    });
        }
    }
    split->addWidget(tree);
    auto* right = new QWidget();
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(12, 0, 0, 0);
    auto* desc = new QLabel(tr("Select a hint to see its description and preview."));
    desc->setWordWrap(true);
    rv->addWidget(desc);
    auto* hint_view = new preview::c_code_preview(preview::e_preview_language::cpp);
    rv->addWidget(hint_view, 1);
    // The preview shows exactly the hints that are currently checked (unapplied), drawn as inlays.
    auto render = [tree, hint_view]()
    {
        auto checked = [tree](const QString& group, const QString& name)
        {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
            {
                QTreeWidgetItem* item = *it;
                const bool match = name.isEmpty()
                                       ? (!item->parent() && item->text(0) == group)
                                       : (item->parent() && item->parent()->text(0) == group && item->text(0) == name);
                if (match)
                {
                    return item->checkState(0) != Qt::Unchecked;
                }
            }
            return false;
        };
        QString text;
        QList<preview::inlay_t> hints;
        auto plain = [&](const QString& t) { text += t; };
        auto hint = [&](const QString& t)
        {
            hints.push_back({ static_cast<int>(text.size()), static_cast<int>(t.size()) });
            text += t;
        };
        plain(QStringLiteral("namespace demo {\n"));
        if (checked(tr("Code vision"), tr("Usages")))
        {
            hint(QStringLiteral("2 usages"));
            plain(QStringLiteral("\n"));
        }
        plain(QStringLiteral("double compute(int value, double scale) { return value * scale; }\n\n"));
        plain(QStringLiteral("enum class Color { Red"));
        if (checked(tr("Values"), tr("C/C++ enum values")))
        {
            hint(QStringLiteral(" = 0"));
        }
        plain(QStringLiteral(", Green"));
        if (checked(tr("Values"), tr("C/C++ enum values")))
        {
            hint(QStringLiteral(" = 1"));
        }
        plain(QStringLiteral(" };\n\nvoid run() {\n    auto total"));
        if (checked(tr("Types"), tr("C/C++ auto")))
        {
            hint(QStringLiteral(": double"));
        }
        plain(QStringLiteral(" = compute("));
        const bool params = checked(tr("Parameter names"), QStringLiteral("C/C++"));
        if (params)
        {
            hint(QStringLiteral("value: "));
        }
        plain(QStringLiteral("42, "));
        if (params)
        {
            hint(QStringLiteral("scale: "));
        }
        plain(QStringLiteral("2.0);\n    auto [a"));
        if (checked(tr("Types"), tr("C/C++ structured bindings")))
        {
            hint(QStringLiteral(": int"));
        }
        plain(QStringLiteral(", b"));
        if (checked(tr("Types"), tr("C/C++ structured bindings")))
        {
            hint(QStringLiteral(": int"));
        }
        plain(QStringLiteral("] = std::pair(1, 2);\n    auto twice = [](int x)"));
        if (checked(tr("Types"), tr("C/C++ lambda return type")))
        {
            hint(QStringLiteral(" -> int"));
        }
        plain(QStringLiteral(" { return x * 2; };\n}\n}"));
        if (checked(tr("Other"), tr("C/C++ closing brace hints")))
        {
            hint(QStringLiteral(" namespace demo"));
        }
        plain(QStringLiteral("\n"));
        hint_view->set_code(text);
        hint_view->set_inlays(hints);
    };
    connect(tree, &QTreeWidget::itemChanged, hint_view, render);
    render();
    split->addWidget(right);
    split->setSizes({ 300, 400 });
    v->addWidget(split, 1);
    connect(tree, &QTreeWidget::currentItemChanged, desc,
            [desc](QTreeWidgetItem* item)
            {
                if (item)
                {
                    desc->setText(item->parent()
                                      ? tr("Shows %1 hints (%2).").arg(item->parent()->text(0).toLower(), item->text(0))
                                      : tr("Shows %1 hints in the editor.").arg(item->text(0).toLower()));
                }
            });
    return w;
}

} // namespace ts_ide
