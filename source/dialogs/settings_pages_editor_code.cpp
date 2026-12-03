/**
 * @file dialogs/settings_pages_editor_code.cpp
 * @brief Settings › Editor: Color Scheme, Code Style (+ C/C++), Inspections, File and Code Templates, File Types,
 *        Inlay Hints.
 */
#include "dialogs/settings_pages_editor.h"

#include "core/theme.h"
#include "dialogs/settings_pages_editor_util.h"
#include "dialogs/settings_ui.h"
#include "editor/syntax_highlighter.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QCursor>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QFormLayout>
#include <QStackedWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QSignalBlocker>

#include <memory>
#include <QVBoxLayout>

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
    const bool cmake = file_name.endsWith(QLatin1String("CMakeLists.txt")) || file_name.endsWith(QLatin1String(".cmake"));
    auto* e = new preview::c_code_preview(cmake ? preview::e_preview_language::cmake : preview::e_preview_language::cpp);
    e->set_code(text);
    return e;
}

/** @brief Link-style label. */
QLabel* link(const QString& text)
{
    auto* l = new QLabel(QStringLiteral("<a href=\"#\" style=\"color:#548AF7;text-decoration:none\">%1</a>").arg(text));
    l->setCursor(Qt::PointingHandCursor);
    return l;
}

const char* k_cpp_sample =
    "#include <vector>\n"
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
        { QStringLiteral("General"), QStringLiteral(">Code;>Editor;>Hyperlinks;>Line Coverage;>Live Templates;>Popups and Hints;>Preview;>Search Results;>Text") },
        { QStringLiteral("Language Defaults"), QStringLiteral("Bad character;>Braces and Operators;>Classes;>Comments;>Identifiers;>Inline hints;Keyword;>Markup;Metadata;Number;Semantic highlighting;>String;Template language") },
        { QStringLiteral("Code Review"), QStringLiteral(">Editor Gutter") },
        { QStringLiteral("Console Colors"), QStringLiteral(">ANSI colors;>Console;>Log console;>Reworked terminal;>Terminal") },
        { QStringLiteral("Debugger"), QStringLiteral("Breakpoint line;Evaluated expression text;Evaluated expression text for execution line;Execution point;Inline stack frames;Inlined modified values;Inlined values;Inlined values for execution line;Not top frame;Smart step into selection;Smart step into target") },
        { QStringLiteral("Diff & Merge"), QStringLiteral(">Changed lines/Changed;>Changed lines/Conflict;>Changed lines/Deleted;>Changed lines/Inserted;>Folded unchanged fragments") },
        { QStringLiteral("Next Edit Suggestions"), QStringLiteral("Comparison panel border;Comparison view background;Gutter indicator background;Suggested addition background;Suggested deletion background;Suggested refactoring highlight background;Suggestion area background;Suggestion hint background") },
        { QStringLiteral("User-Defined File Types"), QStringLiteral("Block comment;Invalid string escape;Keyword1;Keyword2;Keyword3;Keyword4;Line comment;Number;String;Valid string escape") },
        { QStringLiteral("VCS"), QStringLiteral(">Editor Gutter;>VCS Annotations") },
        { QStringLiteral("CMake"), QStringLiteral(">Arguments/Variable reference=cmake_variable;>Braces and Operators;Command=cmake_command;>Comments/Line comment=line_comment;Keywords=keyword;Semantic highlighting;>String/String=string") },
        { QStringLiteral("Meson"), QStringLiteral(">Braces and Operators;>Call;Comment;Identifier;Key;Keyword;>Literal;>String") },
        { QStringLiteral("C/C++"), QStringLiteral("Bad character;>Braces and Operators/Operator sign=operator;>Braces and Operators/Braces=brace;Class/struct/enum/union=class;>Comments/Line comment=line_comment;>Comments/Block comment=block_comment;>Comments/Doc comment=doc_comment;>Comments/Doc comment tag=doc_tag;Conditionally non-compiled code;Enum constant;>Function/Function declaration=function_decl;>Function/Function call=function_call;>Keywords/Keyword=keyword;Macro name=macro;Namespace;Number=number;>Parameters;>Preprocessor/Directive=directive;Semantic highlighting;>String/String=string;Struct field;>Templates;Typedef;>Variables/Local variable=local_variable") },
        { QStringLiteral("Angular Template"), QStringLiteral("Block braces;Block name;Braces in interpolation;Braces in plural expression;Comma in plural expression;Event binding '(event)';Plural expression;Property binding '[property]';Pseudo selector '::ng-deep';Semantic highlighting;Signal;Structural directive '*directive';Template expression;Template variable;Two way data binding '[(...)]'") },
        { QStringLiteral("CSS"), QStringLiteral("Ampersand selector;At-keyword;Attribute name;Bad character;Braces;Brackets;Class name;Colon;Comma;Comment;Dot;Function;Hex color;Id selector;Identifier;Important;Number;Operation sign;Parenthesis;Property name;...") },
        { QStringLiteral("Data Editor and Viewer"), QStringLiteral(">Data Grid") },
        { QStringLiteral("Database"), QStringLiteral(">Console;>Parameters") },
        { QStringLiteral("Devicetree"), QStringLiteral("Bad Character;>Braces and Operators;Comment;Compiler Directive;Inactive;Inactive;Label;>Node;Number;>String") },
        { QStringLiteral("Diagrams"), QStringLiteral(">Bends;Coarse grid;>Edges;Fine grid;Hot spots;>Nodes;>Notes;Port;>Selection Box;Snapping lines") },
        { QStringLiteral("Dockerfile"), QStringLiteral("Brackets;Comma;Comments;Dot;Keyword;Number;Parenthesis;String;Variable") },
        { QStringLiteral("GitLab CI Expression"), QStringLiteral("Bad character;Comparison operator (==, !=, =~, !~);Identifier;Logical operator (&&, ||);Parentheses;Regular expression;String;Variable prefix ($)") },
        { QStringLiteral("HTML"), QStringLiteral("Attribute name;Attribute value;Comment;Custom Tag Name;Entity reference;HTML code;Injected Language Fragment;Tag;Tag name;Tag tree (level 1);Tag tree (level 2);Tag tree (level 3);Tag tree (level 4);Tag tree (level 5);Tag tree (level 6)") },
        { QStringLiteral("HTTP Request"), QStringLiteral("Comment;Comment tag;>Dynamic Variable;Environment Variable;Escaped Value;Header Field Key;Header Field Value;HTTP protocol;Import;>In-Place Variable;Input File Path;Input File Sign;Method Type;Multipart Boundary;Request Body;Request Name;Request Parameter Name;Request Parameter Value;Request Port;Requests Separator;...") },
        { QStringLiteral("Ini"), QStringLiteral("Comment;Equal;Property key;Property value;Section") },
        { QStringLiteral("JavaScript"), QStringLiteral("Bad character;>Braces and Operators;>Classes;>Comments;Decorator;>Identifiers;Injected Language Fragment;JSX client component;Keyword;Number;>Object;Regular expression;Semantic highlighting;>String;>Template literal") },
        { QStringLiteral("JSON"), QStringLiteral("Block comment;Braces;Brackets;Colon;Comma;Invalid escape sequence;Keyword;Line comment;Number;Parameter;Property key;Semantic highlighting;String;Valid escape sequence") },
        { QStringLiteral("JSONPath"), QStringLiteral("Boolean;>Braces and Operators;Context variable;Function call;Identifier;Keyword;Number;String") },
        { QStringLiteral("Less"), QStringLiteral("At-keyword;Attribute name;Bad character;Braces;Brackets;Class name;Colon;Comma;Comment;Dot;Function;Hex color;Id selector;Identifier;Important;JS code delimiter;JS code injection;Number;Operation sign;Parent selector;...") },
        { QStringLiteral("LinkerScript"), QStringLiteral(">Braces and Operators;>Comments;>Keywords;>Literals;>Symbols") },
        { QStringLiteral("Makefile"), QStringLiteral("Braces;Comment;Documentation Comment;Function;Function Param;Keyword;Line Split;Prerequisite;Separator;Special Target;Tab;Target;Variable Name;Variable Value") },
        { QStringLiteral("Markdown"), QStringLiteral(">Alerts;>Blockquote;>Code;>Definition list;>Footnotes;>Header;Horizontal rule;>HTML;>Links;>Lists;>Style;Table separator;Text") },
        { QStringLiteral("Mermaid"), QStringLiteral("Arrow;Comment;Constant;Diagram name;Frontmatter delimiter;Generic type;Identifier;Keyword;Note;Operator;String;Title value") },
        { QStringLiteral("PostCSS"), QStringLiteral("Ampersand;At-keyword;Attribute name;Bad character;Braces;Brackets;Class name;Colon;Comma;Comment;Dot;Function;Hex color;Id selector;Identifier;Important;Number;Operators;Parenthesis;Property name;...") },
        { QStringLiteral("Python"), QStringLiteral(">Braces and Operators;Built-in name;Class definition;Decorator;>Docstring;>Errors and Warnings;>Functions;>Identifiers;Keyword;Keyword argument;Line comment;Local variables;Number;>Parameters;Semantic highlighting;>Special names;>String;Type annotation;Type parameters") },
        { QStringLiteral("RegExp"), QStringLiteral("Bad character;Brace;Bracket;Character class;Comma;Comment;Dot;Escaped character;Inline option;Invalid escape sequence;Matched groups;Name;Operator character;Parenthesis;Plain character;Quantifier;Quote escape;Redundant escape sequence") },
        { QStringLiteral("Rust"), QStringLiteral("Attribute;>Braces and Operators;>Comments;Conditionally disabled code;>Functions;Inline error messages;Inline explanations;Inline warning messages;Items generated by macros;>Keywords;>Literals;>Parameters;>Rustdoc;>Types;Unsafe code;>Variables") },
        { QStringLiteral("Sass/SCSS"), QStringLiteral("At-keyword;Attribute name;Bad character;Braces;Brackets;Class name;Colon;Comma;Comment;Default;Dot;Extend;Function;Global;Hex color;Id selector;Identifier;Important;Interpolation;Mixin;...") },
        { QStringLiteral("Shell Script"), QStringLiteral("Backquotes;>Braces;>Commands;Conditional operators;Function declaration;Here documents;Here documents end;Here documents start;Keyword;Line comment;Number;Raw string;Redirection;Shebang comment;String;>Variables") },
        { QStringLiteral("SQL"), QStringLiteral("Bad token;Braces;Brackets;Column;Comma;Comment;Database object;Dot;External command;Keyword;Label;Number token;Outer query column;Parameter;Parentheses;Procedure or function;Schema;Semicolon;String token;Synthetic entity;...") },
        { QStringLiteral("Table Diff"), QStringLiteral("Excluded from diff;Fuzzy match - matched;Fuzzy match - mismatched") },
        { QStringLiteral("TOML"), QStringLiteral("Boolean;Comments;Date;Keys;Number;>String") },
        { QStringLiteral("TypeScript"), QStringLiteral("Bad character;>Braces and Operators;>Classes;>Comments;Decorator;>Enum;>Identifiers;Injected Language Fragment;Interface;Keyword;Module name;Number;>Object;Regular expression;Semantic highlighting;>String;>Template literal;>Types") },
        { QStringLiteral("XML"), QStringLiteral("Attribute Name;Attribute Value;Comment;Custom Tag Name;Entity Reference;Injected Language Fragment;Matched Tag;Namespace Prefix;Prologue;Tag;Tag Data;Tag Name") },
        { QStringLiteral("XPath"), QStringLiteral("Brackets;Extension Prefix;Function;Keyword;Name;Number;Operator;Other;Parentheses;String;Variable") },
        { QStringLiteral("XSLT"), QStringLiteral("XSLT Directive") },
        { QStringLiteral("YAML"), QStringLiteral("'>' block;'|' block;Anchor/Alias;Comment;Double quoted string;Key;Sign: brace, comma, etc;String;Text") },
        { QStringLiteral("By Scope"), QStringLiteral("All;All Changed Files;Markdown;Non-Project Files;Open Files;Project Files;Scratches and Consoles") },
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
    auto* scheme = ed::combo({ tr("Islands Dark  Theme default"), QStringLiteral("Classic Light"), QStringLiteral("Darcula"),
                               QStringLiteral("High contrast"), QStringLiteral("Light") },
                             {});
    connect(scheme, &QComboBox::currentIndexChanged, this, [scheme](int i) {
        preview::c_preview_hub::instance().set_scheme_name(i == 0 ? QStringLiteral("Islands Dark") : scheme->itemText(i));
    });
    auto sync = [scheme]() {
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
    help->setStyleSheet(QStringLiteral("color:#6F737A;"));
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
    auto colour_tree = [tree]() {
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
    for (auto [c, e] : { std::pair<QWidget*, QWidget*> { fg, fg_value }, { bg, bg_value }, { stripe, stripe_value },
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
    auto fill = [=]() {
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
    auto push = [=]() {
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
    connect(tree, &QTreeWidget::currentItemChanged, w, [=](QTreeWidgetItem* item) {
        *current = item ? item->data(0, Qt::UserRole).toString() : QString();
        fill();
        // reference marks the occurrences of the selected attribute in the preview.
        c_preview_hub::instance().set_focus_attr(*current);
    });
    connect(&hub, &c_preview_hub::scheme_changed, w, [=]() {
        if (!*loading)
        {
            fill();
        }
    });
    split->addWidget(top);

    // Preview: the beginning of the reference sample (as captured; the rest of the sample is below the captured viewport).
    QWidget* code = nullptr;
    if (cmake || cpp)
    {
        auto* p = new preview::c_code_preview(cmake ? preview::e_preview_language::cmake : preview::e_preview_language::cpp);
        p->set_code(cmake ? QStringLiteral("cmake_minimum_required(VERSION 3.23)\n"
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
const char* k_tab_tabs = R"(>Tabs and indents
Indent style=*Spaces|Tabs
Indent size=4
Tab width=4
How to align when tabs are used for indents=Use spaces (looks aligned on any tab size)
Align even if the resulting indentation is too large=off)";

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

/** @brief Scheme row shared by Code Style pages ("Scheme: [Default IDE] ⚙"). */
QHBoxLayout* code_style_scheme_row(QWidget* right = nullptr)
{
    auto* h = new QHBoxLayout();
    h->setSpacing(8);
    auto* scheme = ed::combo({ QObject::tr("Default  IDE") }, {}); // TODO: other schemes not captured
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
    auto* tabs = new QTabWidget();

    auto* general = new QWidget();
    auto* gv = new QVBoxLayout(general);
    gv->setContentsMargins(8, 12, 8, 8);
    gv->setAlignment(Qt::AlignTop);
    // TODO: only "System-Dependent" is visible in the captures; the other separators are kept for the wiring.
    m_line_separator = combo({ tr("System-Dependent"), tr("Unix and macOS (\\n)"), tr("Windows (\\r\\n)"),
                               tr("Classic Mac OS (\\r)") },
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
        fv->addWidget(settings_ui::comment_label(
            tr("Specify file name patterns and directories with a <a href=\"#\" style=\"color:#548AF7;text-decoration:none\">"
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
        auto* regex = check(fv, tr("Enable regular expressions in formatter markers"), false, settings_ui::k_checkbox_indent);
        bind(regex, QStringLiteral("formatter_regex"));
        depends(markers, { off, on, regex });
    }
    tabs->addTab(formatter, tr("Formatter"));
    v->addWidget(tabs, 1);
    return w;
}

QWidget* c_editor_settings_pages::style_option_tab(const QString& title, const QString& spec)
{
    auto* tab = new QWidget();
    auto* tv = new QVBoxLayout(tab);
    tv->setContentsMargins(0, 4, 0, 0);
    auto* tree = new QTreeWidget();
    tree->setColumnCount(2);
    tree->setHeaderHidden(true);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setStretchLastSection(false);
    tree->header()->resizeSection(1, 230);
    QTreeWidgetItem* parent = nullptr;
    for (const QString& line : spec.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (line.startsWith(QLatin1Char('>')))
        {
            parent = new QTreeWidgetItem(tree, { line.mid(1) });
            parent->setExpanded(true);
            continue;
        }
        const int eq = line.lastIndexOf(QLatin1Char('='));
        const QString name = line.left(eq);
        const QString value = line.mid(eq + 1);
        auto* item = parent ? new QTreeWidgetItem(parent, { name }) : new QTreeWidgetItem(tree, { name });
        const QString key = QStringLiteral("cpp_style/") + title + QLatin1Char('/') + name;
        QWidget* editor = nullptr;
        bool digits = !value.isEmpty();
        for (QChar c : value)
        {
            digits &= c.isDigit();
        }
        if (value == QLatin1String("on") || value == QLatin1String("off"))
        {
            auto* c = new QCheckBox();
            c->setChecked(value == QLatin1String("on"));
            editor = c;
        }
        else if (digits)
        {
            editor = ed::spin(0, 400, value.toInt(), 56);
        }
        else if (value.startsWith(QLatin1Char('~')))
        {
            editor = new QLineEdit(value.mid(1));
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
            editor = ed::combo(items, current);
        }
        tree->setItemWidget(item, 1, editor);
        bind(editor, key);
        track_style(editor, key);
    }
    // reference shows the preview only after an option was clicked.
    auto* bottom = new QStackedWidget();
    auto* hint = new QLabel(tr("Click an option to see preview"));
    hint->setAlignment(Qt::AlignCenter);
    bottom->addWidget(hint);
    auto* code = code_preview(QString::fromUtf8(k_cpp_sample), QStringLiteral("a.cpp"));
    m_style_previews << code;
    bottom->addWidget(code);
    connect(tree, &QTreeWidget::currentItemChanged, bottom,
            [bottom](QTreeWidgetItem* item) { bottom->setCurrentIndex(item ? 1 : 0); });
    auto* split = new QSplitter(Qt::Vertical);
    split->addWidget(tree);
    split->addWidget(bottom);
    split->setSizes({ 260, 240 });
    tv->addWidget(split);
    return tab;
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

    auto* tabs = new QTabWidget();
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
            tr("Use TS IDE formatter to format code and run formatting inspections. It can be configured manually or via "
               "autodetection. It can also read formatting settings from .clang-format configuration files."),
            nullptr, settings_ui::k_checkbox_indent));
        auto* read_cf = check(gv, tr("Read code style from .clang-format files"), false, settings_ui::k_checkbox_indent);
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
        connect(browse, &QPushButton::clicked, w, [w, path]() {
            const QString f = QFileDialog::getOpenFileName(w, tr("Select clang-format"));
            if (!f.isEmpty())
            {
                path->setText(f);
            }
        });
        bind(path, QStringLiteral("external_clang_format_path"));
        auto sync = [own, read_cf, external, path, browse]() {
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
        connect(write, &QPushButton::clicked, w, [this, w]() {
            const QString target = QFileDialog::getSaveFileName(
                w, tr("Write .clang-format"),
                QDir(m_root.isEmpty() ? QDir::homePath() : m_root).filePath(QStringLiteral(".clang-format")));
            if (target.isEmpty())
            {
                return;
            }
            editor_options_t o = m_options;
            o.use_tabs = m_indent_style && m_indent_style->currentIndex() == 1;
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

    tabs->addTab(style_option_tab(tr("Tabs and Indents"), QString::fromUtf8(k_tab_tabs)), tr("Tabs and Indents"));
    // Tabs and Indents drives the editor (editor_options_t) besides the preview.
    m_indent_style = qobject_cast<QComboBox*>(m_style_widgets.value(QStringLiteral("cpp_style/Tabs and Indents/Indent style")));
    m_indent_size = qobject_cast<QSpinBox*>(m_style_widgets.value(QStringLiteral("cpp_style/Tabs and Indents/Indent size")));
    m_tab_width = qobject_cast<QSpinBox*>(m_style_widgets.value(QStringLiteral("cpp_style/Tabs and Indents/Tab width")));
    if (m_indent_style && m_indent_size && m_tab_width)
    {
        m_indent_style->setCurrentIndex(m_options.use_tabs ? 1 : 0);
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

    tabs->addTab(style_option_tab(tr("Syntax Style"), QString::fromUtf8(k_tab_syntax)), tr("Syntax Style"));
    tabs->addTab(style_option_tab(tr("Braces Layout"), QString::fromUtf8(k_tab_braces)), tr("Braces Layout"));
    tabs->addTab(style_option_tab(tr("Blank Lines"), QString::fromUtf8(k_tab_blank)), tr("Blank Lines"));
    tabs->addTab(style_option_tab(tr("Line Breaks and Wrapping"), QString::fromUtf8(k_tab_wrapping)),
                 tr("Line Breaks and Wrapping"));
    tabs->addTab(style_option_tab(tr("Spaces"), QString::fromUtf8(k_tab_spaces)), tr("Spaces"));
    tabs->addTab(style_option_tab(tr("Indentation and Alignment"), QString::fromUtf8(k_tab_indentation)),
                 tr("Indentation and Alignment"));

    // New File Extensions: extension pairs list + editor.
    {
        auto* tab = new QWidget();
        auto* h = new QHBoxLayout(tab);
        h->setContentsMargins(0, 4, 0, 0);
        auto* left = new QVBoxLayout();
        auto* bar = new QHBoxLayout();
        for (const QString& glyph : { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("↑"),
                                      QStringLiteral("↓") })
        {
            bar->addWidget(tool(glyph, {}));
        }
        bar->addStretch();
        left->addLayout(bar);
        auto* list = new QListWidget();
        list->addItems({ QStringLiteral(".cpp / .h (<none>)"), QStringLiteral(".c / .h (<none>)"),
                         QStringLiteral(".cu / .cuh (<none>)"), QStringLiteral(".ixx"), QStringLiteral(".mxx"),
                         QStringLiteral(".cppm"), QStringLiteral(".ccm"), QStringLiteral(".cxxm"), QStringLiteral(".c++m") });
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
    auto widget = [this](const QString& tab, const QString& name) -> QWidget* {
        return m_style_widgets.value(QStringLiteral("cpp_style/") + tab + QLatin1Char('/') + name);
    };
    auto on = [&](const QString& tab, const QString& name, bool fallback) {
        auto* c = qobject_cast<QCheckBox*>(widget(tab, name));
        return c ? c->isChecked() : fallback;
    };
    auto num = [&](const QString& tab, const QString& name, int fallback) {
        auto* sp = qobject_cast<QSpinBox*>(widget(tab, name));
        return sp ? sp->value() : fallback;
    };
    auto text = [&](const QString& tab, const QString& name, const QString& fallback) {
        auto* cb = qobject_cast<QComboBox*>(widget(tab, name));
        return cb ? cb->currentText() : fallback;
    };
    // "At the end of line (K&R style)" → 0, "At next line (BSD style)" → 1.
    auto brace = [&](const QString& name) {
        return text(tr("Braces Layout"), name, {}).startsWith(QLatin1String("At next line")) ? 1 : 0;
    };
    if (m_indent_style)
    {
        st.use_tabs = m_indent_style->currentIndex() == 1;
        st.indent_size = m_indent_size->value();
        st.tab_width = m_tab_width->value();
    }
    const QString indentation = tr("Indentation and Alignment");
    st.namespace_indent = text(indentation, tr("Indent namespace members"), {}) == QLatin1String("Indent all") ? st.indent_size : 0;
    st.access_indent = on(indentation, tr("Indent access specifier from class"), false) ? 0 : -st.indent_size;
    st.continuation = text(indentation, tr("Continuous line indent"), {}) == QLatin1String("Double") ? 2 * st.indent_size
                                                                                                     : st.indent_size;
    // reference naming styles → the preview renderer's conventions.
    auto convention = [this](const QString& rule, const QString& fallback) {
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
    st.insert_override = text(syntax, tr("Specifiers to use on overriding functions"), {}).contains(QLatin1String("override"));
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
    st.else_new_line = on(tr("Line Breaks and Wrapping"), tr("Place 'else' on a new line after a compound statement"), false);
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
        { tr("User defined"), {} }, { tr("AI Agent Specifications"), {} }, { tr("Air workflows"), {} },
        { QStringLiteral("Angular"), {} }, { QStringLiteral("C/C++"), {} }, { QStringLiteral("CMake"), {} },
        { QStringLiteral("CSS"), {} }, { tr("Dependencies"), {} }, { tr("Dev Container"), {} },
        { QStringLiteral("Devicetree"), {} }, { tr("Directive isn't supported"), {} }, { QStringLiteral("Docker-compose"), {} },
        { QStringLiteral("Dockerfile"), {} }, { tr("General"), {} }, { tr("Generic won't be rendered"), {} },
        { tr("Git Graph inspection"), {} }, { tr("GitHub actions"), {} }, { QStringLiteral("GitLab CI/CD"), {} },
        { QStringLiteral("HTML"), {} }, { QStringLiteral("HTTP Client"), {} }, { tr("Ini files"), {} },
        { tr("Internationalization"), {} }, { tr("JavaScript and TypeScript"), {} }, { tr("JSON and JSON5"), {} },
        { QStringLiteral("JSONPath"), {} }, { QStringLiteral("Less"), {} }, { QStringLiteral("Makefile"), {} },
        { QStringLiteral("Markdown"), {} }, { QStringLiteral("MongoJS"), {} }, { QStringLiteral("MySQL"), {} },
        { QStringLiteral("Oracle"), {} }, { QStringLiteral("Pandas"), {} }, { QStringLiteral("PostCSS"), {} },
        { QStringLiteral("PostgreSQL"), {} }, { tr("Proofreading"), {} }, { QStringLiteral("Python"), {} },
        { QStringLiteral("RegExp"), {} }, { QStringLiteral("RELAX NG"), {} }, { QStringLiteral("Rust"), {} },
        { QStringLiteral("Sass/SCSS"), {} }, { tr("Security"), {} }, { tr("Shell script"), {} },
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
            const bool on = s.value(QStringLiteral("editor_stored/inspection/") + group + QLatin1Char('/') + name, true).toBool();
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
    split->addWidget(right);
    split->setSizes({ 380, 300 });
    v->addWidget(split, 1);

    connect(tree, &QTreeWidget::currentItemChanged, w, [desc, sev_row](QTreeWidgetItem* item) {
        const bool leaf = item && item->parent();
        sev_row->setVisible(leaf);
        desc->setText(leaf ? tr("Reports %1 problems in %2 code.").arg(item->text(0).toLower(), item->parent()->text(0))
                           : tr("Use the + button in the toolbar to create a new inspection."));
    });
    connect(expand, &QToolButton::clicked, tree, &QTreeWidget::expandAll);
    connect(collapse, &QToolButton::clicked, tree, &QTreeWidget::collapseAll);
    connect(reset, &QToolButton::clicked, tree, [tree]() {
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            for (int j = 0; j < tree->topLevelItem(i)->childCount(); ++j)
            {
                tree->topLevelItem(i)->child(j)->setCheckState(0, Qt::Checked);
            }
        }
    });
    connect(filter, &QLineEdit::textChanged, tree, [tree](const QString& text) {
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
            connect(tree, &QTreeWidget::itemChanged, mirror, [item, mirror](QTreeWidgetItem* changed) {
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

    auto* tabs = new QTabWidget();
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
    help->setStyleSheet(QStringLiteral("QLabel { border:1px solid #393B40; padding:8px; }"));
    ev->addWidget(help, 1);

    auto current = std::make_shared<QString>();
    auto lists = std::make_shared<QList<QListWidget*>>();
    auto show = [this, name, ext, editor, current](const QString& t) {
        *current = t;
        name->setText(t);
        ext->setText(file_templates::extension(t));
        QSignalBlocker block(editor);
        editor->setPlainText(m_templates.value(t));
    };
    connect(editor, &QPlainTextEdit::textChanged, this, [this, editor, current]() {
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
        connect(list, &QListWidget::currentTextChanged, this, [show](const QString& t) {
            if (!t.isEmpty())
            {
                show(t);
            }
        });
        connect(reset, &QToolButton::clicked, this, [this, list, show]() {
            if (QListWidgetItem* item = list->currentItem())
            {
                m_templates[item->text()] = file_templates::default_text(item->text());
                show(item->text());
            }
        });
    }
    tabs->addTab(new QWidget(), tr("Other"));
    connect(tabs, &QTabWidget::currentChanged, this, [lists](int index) {
        if (index >= 0 && index < lists->size() && lists->at(index)->count() > 0)
        {
            QListWidget* list = lists->at(index);
            list->setCurrentRow(qMax(0, list->currentRow()));
            emit list->currentTextChanged(list->currentItem()->text());
        }
    });
    lists->first()->setCurrentRow(0);
    m_reload_templates = [current, show]() {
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
    auto* tabs = new QTabWidget();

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
            { QStringLiteral(".gitignore (GitIgnore)"), {} }, { QStringLiteral(".ignore (IgnoreLang)"), {} },
            { tr("Air session archive"), {} }, { tr("Analysis ignore"), {} }, { tr("Angular HTML Template"), {} },
            { tr("Angular HTML Template (17+)"), {} }, { tr("Angular HTML Template (18.1+)"), {} },
            { tr("Angular HTML Template (20+)"), {} }, { tr("Angular HTML Template (22+)"), {} },
            { tr("Angular SVG Template"), {} }, { tr("Angular SVG Template (17+)"), {} },
            { tr("Angular SVG Template (18.1+)"), {} }, { tr("Angular SVG Template (20+)"), {} },
            { tr("Angular SVG Template (22+)"), {} }, { tr("Archive"), {} }, { tr("Assembly language file"), {} },
            { tr("C/C++ files"), {} }, { tr("C/C++ header files"), {} }, { tr("Cascading style sheet"), {} },
            { QStringLiteral("CassandraQL"), {} }, { QStringLiteral("CMake"), {} }, { tr("CMake cache"), {} },
            { tr("Cookie storage file"), {} }, { tr("CSV/TSV data"), {} }, { QStringLiteral("Devicetree"), {} },
            { tr("Diagram"), {} }, { tr("Docker Compose configuration"), {} }, { QStringLiteral("Dockerfile"), {} },
            { QStringLiteral("exclude (GitExclude)"), {} }, { tr("File type auto-detected by file content"), {} },
            { tr("Files opened in associated applications"), {} }, { QStringLiteral("Flow JS"), {} },
            { tr("GitHub actions expression language"), {} }, { tr("GitLab CI Expression language"), {} },
            { tr("GNU Makefile"), {} }, { QStringLiteral("HiveQL"), {} }, { QStringLiteral("HTML"), {} },
            { tr("HTTP requests"), {} }, { tr("Image"), {} },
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
        connect(types, &QListWidget::currentItemChanged, patterns, [patterns](QListWidgetItem* item) {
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
    tree->setStyleSheet(QStringLiteral("QTreeWidget { border:1px solid #393B40; }"));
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
            const bool on = QSettings().value(QStringLiteral("editor_stored/inlay/") + group + QLatin1Char('/') + name,
                                              group != tr("Values")).toBool();
            item->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
            auto* mirror = new QCheckBox(w);
            mirror->hide();
            mirror->setChecked(on);
            bind(mirror, QStringLiteral("inlay/") + group + QLatin1Char('/') + name);
            connect(tree, &QTreeWidget::itemChanged, mirror, [item, mirror](QTreeWidgetItem* changed) {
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
    auto render = [tree, hint_view]() {
        auto checked = [tree](const QString& group, const QString& name) {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
            {
                QTreeWidgetItem* item = *it;
                const bool match = name.isEmpty() ? (!item->parent() && item->text(0) == group)
                                                  : (item->parent() && item->parent()->text(0) == group &&
                                                     item->text(0) == name);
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
        auto hint = [&](const QString& t) {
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
    connect(tree, &QTreeWidget::currentItemChanged, desc, [desc](QTreeWidgetItem* item) {
        if (item)
        {
            desc->setText(item->parent() ? tr("Shows %1 hints (%2).").arg(item->parent()->text(0).toLower(), item->text(0))
                                         : tr("Shows %1 hints in the editor.").arg(item->text(0).toLower()));
        }
    });
    return w;
}

} // namespace ts_ide
