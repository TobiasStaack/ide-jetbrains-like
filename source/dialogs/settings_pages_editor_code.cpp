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
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/** @brief Flat toolbar button (+ − ⧉ …) used above JetBrains lists. */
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

/** @brief Read-only code preview with syntax highlighting. */
QPlainTextEdit* code_preview(const QString& text, const QString& file_name)
{
    auto* e = new QPlainTextEdit();
    e->setReadOnly(true);
    e->setFont(editor_options_t::current().font());
    e->setLineWrapMode(QPlainTextEdit::NoWrap);
    e->setPlainText(text);
    new c_syntax_highlighter(e->document(), c_syntax_highlighter::detect_language(file_name));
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

QWidget* c_editor_settings_pages::build_color_scheme()
{
    using namespace ed;
    QVBoxLayout* v = nullptr;
    QWidget* w = page(&v);
    {
        auto* scheme = combo({ QStringLiteral("Islands Dark"), QStringLiteral("Classic Light"), QStringLiteral("Darcula"),
                               QStringLiteral("High contrast"), QStringLiteral("Light") },
                             {});
        scheme->setItemText(0, tr("Islands Dark  (Theme default)"));
        bind(scheme, QStringLiteral("color_scheme"));
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Scheme:")));
        h->addWidget(scheme);
        h->addWidget(tool(QStringLiteral("⚙"), tr("Show Scheme Actions")));
        h->addStretch();
        h->addWidget(link(tr("Change IDE Theme...")));
        v->addLayout(h);
    }
    auto* sep = new QFrame();
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(QStringLiteral("color:#393B40;"));
    v->addWidget(sep);
    v->addWidget(new QLabel(tr("Configure colors and the font for source code and console output:")));
    for (const QString& name : { tr("General"), tr("Language Defaults"), tr("Color Scheme Font"), tr("Console Font"),
                                 tr("Console Colors"), tr("Debugger"), tr("Diff & Merge"), tr("VCS"), QStringLiteral("CMake"),
                                 QStringLiteral("C/C++") })
    {
        auto* l = link(name);
        l->setContentsMargins(settings_ui::k_checkbox_indent, 0, 0, 0);
        v->addWidget(l);
    }
    v->addStretch();
    return w;
}

QWidget* c_editor_settings_pages::build_color_child(const QString& name)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 16);
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Scheme:")));
        auto* scheme = new QLabel(QStringLiteral("<b>Islands Dark</b>"));
        h->addWidget(scheme);
        h->addStretch();
        v->addLayout(h);
    }
    auto* split = new QSplitter(Qt::Vertical);
    auto* top = new QWidget();
    auto* th = new QHBoxLayout(top);
    th->setContentsMargins(0, 0, 0, 0);

    auto* tree = new QTreeWidget();
    tree->setHeaderHidden(true);
    tree->setMinimumWidth(260);
    const palette_t& pal = get_palette();
    struct attr_t
    {
        const char* group;
        const char* name;
        QColor color;
    };
    const QList<attr_t> attrs = {
        { "Comments", "Line comment", QColor(0x7A, 0x7E, 0x85) },
        { "Comments", "Block comment", QColor(0x7A, 0x7E, 0x85) },
        { "Comments", "Doc comment", QColor(0x5F, 0x82, 0x6B) },
        { "Keywords", "Keyword", QColor(0xCF, 0x8E, 0x6D) },
        { "Identifiers", "Local variable", pal.editor_text },
        { "Identifiers", "Function declaration", QColor(0x56, 0xA8, 0xF5) },
        { "Identifiers", "Class / struct", QColor(0xB5, 0xB6, 0xE3) },
        { "Literals", "Number", QColor(0x2A, 0xAC, 0xB8) },
        { "Literals", "String", QColor(0x6A, 0xAB, 0x73) },
        { "Preprocessor", "Directive", QColor(0xB3, 0xAE, 0x60) },
        { "Preprocessor", "Macro name", QColor(0x90, 0x8B, 0x25) },
        { "Braces and Operators", "Operator sign", pal.editor_text },
    };
    QMap<QString, QTreeWidgetItem*> groups;
    for (const attr_t& a : attrs)
    {
        QTreeWidgetItem*& g = groups[QLatin1String(a.group)];
        if (!g)
        {
            g = new QTreeWidgetItem(tree, { QLatin1String(a.group) });
            g->setExpanded(true);
        }
        auto* item = new QTreeWidgetItem(g, { QLatin1String(a.name) });
        item->setForeground(0, a.color);
        item->setData(0, Qt::UserRole, a.color);
    }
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
    auto* effects = new QCheckBox(tr("Effects"));
    auto* effect = ed::combo({ tr("Bordered"), tr("Underscored"), tr("Bold Underscored"), tr("Underwaved"),
                               tr("Strikeout"), tr("Dotted line") },
                             {});
    auto* stripe = new QCheckBox(tr("Error stripe mark"));
    for (auto [c, e] : { std::pair<QWidget*, QWidget*> { fg, fg_value }, { bg, bg_value }, { effects, effect } })
    {
        auto* h = new QHBoxLayout();
        h->addWidget(c);
        h->addStretch();
        h->addWidget(e);
        pv->addLayout(h);
    }
    pv->addWidget(stripe);
    pv->addWidget(new QCheckBox(tr("Inherit values from:")));
    pv->addStretch();
    th->addWidget(props);
    connect(tree, &QTreeWidget::currentItemChanged, props, [fg, fg_value](QTreeWidgetItem* item) {
        const QColor c = item ? item->data(0, Qt::UserRole).value<QColor>() : QColor();
        fg->setChecked(c.isValid());
        fg_value->setText(c.isValid() ? c.name().mid(1).toUpper() : QString());
    });
    split->addWidget(top);

    const bool cpp = name == QLatin1String("C/C++") || name == tr("Language Defaults") || name == tr("General");
    split->addWidget(code_preview(cpp ? QString::fromUtf8(k_cpp_sample)
                                      : QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(demo CXX)\n"
                                                       "add_executable(demo main.cpp) # comment\n"),
                                  cpp ? QStringLiteral("a.cpp") : QStringLiteral("CMakeLists.txt")));
    split->setSizes({ 260, 240 });
    v->addWidget(split, 1);
    return w;
}

QWidget* c_editor_settings_pages::build_code_style()
{
    using namespace ed;
    QVBoxLayout* v = nullptr;
    QWidget* w = page(&v);
    {
        auto* scheme = combo({ tr("Default  (IDE)"), tr("Project") }, {});
        bind(scheme, QStringLiteral("code_style_scheme"));
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Scheme:")));
        h->addWidget(scheme);
        h->addWidget(tool(QStringLiteral("⚙"), tr("Show Scheme Actions")));
        h->addStretch();
        v->addLayout(h);
    }
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(QStringLiteral("⚠ ") + tr("Settings may be overridden by Indents Detection")));
        h->addWidget(link(tr("Disable")));
        h->addStretch();
        v->addLayout(h);
    }
    auto* tabs = new QTabWidget();
    auto* general = new QWidget();
    auto* gv = new QVBoxLayout(general);
    gv->setContentsMargins(8, 12, 8, 8);
    m_line_separator = combo({ tr("System-Dependent"), tr("Unix and macOS (\\n)"), tr("Windows (\\r\\n)"),
                               tr("Classic Mac OS (\\r)") },
                             m_options.line_separator);
    {
        auto* h = row(gv, tr("Line separator:"), m_line_separator);
        h->insertWidget(2, settings_ui::comment_label(tr("Applied to new files")));
    }
    m_hard_wrap = spin(10, 1000, m_options.hard_wrap_at);
    {
        auto* h = row(gv, tr("Hard wrap at:"), m_hard_wrap, tr("columns"));
        auto* on_typing = new QCheckBox(tr("Wrap on typing"));
        h->insertWidget(3, on_typing);
        bind(on_typing, QStringLiteral("wrap_on_typing"));
    }
    {
        auto* guides = new QLineEdit();
        guides->setPlaceholderText(tr("Optional"));
        guides->setFixedWidth(120);
        row(gv, tr("Visual guides:"), guides, tr("columns"));
        gv->addWidget(settings_ui::comment_label(tr("Specify one guide (80) or several (80, 120)"), nullptr, 96));
        bind(guides, QStringLiteral("visual_guides"));
    }
    bind(check(gv, tr("Detect and use existing file indents for editing"), true), QStringLiteral("detect_indents"));
    gv->addStretch();
    tabs->addTab(general, tr("General"));

    auto* formatter = new QWidget();
    auto* fv = new QVBoxLayout(formatter);
    fv->setContentsMargins(8, 12, 8, 8);
    bind(check(fv, tr("Turn formatter on/off with markers in code comments"), false), QStringLiteral("formatter_markers"));
    {
        auto* off = new QLineEdit(QStringLiteral("@formatter:off"));
        auto* on = new QLineEdit(QStringLiteral("@formatter:on"));
        row(fv, tr("Formatter off:"), off, {}, settings_ui::k_checkbox_indent);
        row(fv, tr("Formatter on:"), on, {}, settings_ui::k_checkbox_indent);
        bind(off, QStringLiteral("formatter_off"));
        bind(on, QStringLiteral("formatter_on"));
    }
    {
        auto* excluded = new QLineEdit();
        row(fv, tr("Do not format:"), excluded);
        bind(excluded, QStringLiteral("formatter_excluded"));
    }
    fv->addStretch();
    tabs->addTab(formatter, tr("Formatter"));
    v->addWidget(tabs, 1);
    return w;
}

QWidget* c_editor_settings_pages::build_cpp_style()
{
    using namespace ed;
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 8);
    {
        auto* scheme = combo({ tr("Default  (IDE)"), tr("Project") }, {});
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(tr("Scheme:")));
        h->addWidget(scheme);
        h->addWidget(tool(QStringLiteral("⚙"), tr("Show Scheme Actions")));
        h->addStretch();
        auto* set_from = link(tr("Set from..."));
        h->addWidget(set_from);
        v->addLayout(h);
        bind(scheme, QStringLiteral("cpp_style_scheme"));
        connect(set_from, &QLabel::linkActivated, w, [this, w]() {
            QMenu menu(w);
            menu.addSection(tr("Predefined Style"));
            const QList<QPair<QString, int>> styles = { { QStringLiteral("Google"), 2 }, { QStringLiteral("LLVM"), 2 },
                                                        { QStringLiteral("Qt"), 4 }, { QStringLiteral("GNU"), 2 },
                                                        { QStringLiteral("Stroustrup"), 4 } };
            for (const auto& [name, size] : styles)
            {
                connect(menu.addAction(name), &QAction::triggered, w, [this, size = size]() {
                    m_indent_size->setValue(size);
                    m_tab_width->setValue(size);
                    m_indent_style->setCurrentIndex(0);
                });
            }
            menu.exec(QCursor::pos());
        });
    }
    {
        auto* h = new QHBoxLayout();
        h->addWidget(new QLabel(QStringLiteral("⚠ ") + tr("Settings may be overridden by Indents Detection")));
        h->addWidget(link(tr("Disable")));
        h->addStretch();
        v->addLayout(h);
    }

    auto* tabs = new QTabWidget();
    // General: formatting engine.
    {
        auto* general = new QWidget();
        QVBoxLayout* gv = new QVBoxLayout(general);
        gv->setContentsMargins(8, 12, 8, 8);
        section(gv, tr("C/C++ formatting engine"));
        auto* own = new QRadioButton(tr("CLion formatter"));
        m_engine_clangformat = new QRadioButton(tr("Clang-Format"));
        own->setChecked(!m_options.clang_format);
        m_engine_clangformat->setChecked(m_options.clang_format);
        gv->addWidget(own);
        gv->addWidget(settings_ui::comment_label(
            tr("Use CLion formatter to format code and run formatting inspections. It can be configured manually or via "
               "autodetection. It can also read formatting settings from .clang-format configuration files."),
            nullptr, settings_ui::k_checkbox_indent));
        auto* read_cf = check(gv, tr("Read code style from .clang-format files"), false, settings_ui::k_checkbox_indent);
        bind(read_cf, QStringLiteral("read_clang_format"));
        gv->addWidget(m_engine_clangformat);
        gv->addWidget(settings_ui::comment_label(
            tr("Use bundled or external clang-format to format code. CLion formatting options will not take effect and "
               "formatting inspections will be disabled."),
            nullptr, settings_ui::k_checkbox_indent));
        auto* external = check(gv, tr("Use external clang-format instead of the bundled one"), false,
                               settings_ui::k_checkbox_indent);
        bind(external, QStringLiteral("external_clang_format"));
        QLineEdit* path = nullptr;
        QWidget* browse = settings_ui::browse_field(&path, tr("Select clang-format"));
        browse->setContentsMargins(settings_ui::k_checkbox_indent * 2, 0, 0, 0);
        gv->addWidget(browse);
        bind(path, QStringLiteral("external_clang_format_path"));
        depends(external, { browse });
        auto sync = [own, read_cf, external]() {
            read_cf->setEnabled(own->isChecked());
            external->setEnabled(!own->isChecked());
        };
        connect(own, &QRadioButton::toggled, w, sync);
        sync();

        section(gv, tr("Export CLion code style options"));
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
            o.use_tabs = m_indent_style->currentIndex() == 1;
            o.indent_size = m_indent_size->value();
            o.tab_width = m_tab_width->value();
            o.hard_wrap_at = m_hard_wrap ? m_hard_wrap->value() : o.hard_wrap_at;
            QFile f(target);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            {
                f.write(o.clang_format_yaml().toUtf8());
            }
        });
        gv->addStretch();
        tabs->addTab(general, tr("General"));
    }

    // Option tables with preview (Tabs and Indents is functional, the rest stored).
    auto table_tab = [this, tabs](const QString& title, const QList<QPair<QString, QStringList>>& groups) {
        auto* tab = new QWidget();
        auto* tv = new QVBoxLayout(tab);
        tv->setContentsMargins(0, 4, 0, 0);
        auto* tree = new QTreeWidget();
        tree->setColumnCount(2);
        tree->setHeaderHidden(true);
        tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        tree->header()->setStretchLastSection(false);
        tree->header()->resizeSection(1, 220);
        for (const auto& [group, options] : groups)
        {
            QTreeWidgetItem* parent = nullptr;
            if (!group.isEmpty())
            {
                parent = new QTreeWidgetItem(tree, { group });
                parent->setExpanded(true);
            }
            for (const QString& spec : options)
            {
                // "name=value": value "on"/"off" → checkbox, number → spin, "a|b|c" → combo (first = default).
                const QString name = spec.section(QLatin1Char('='), 0, 0);
                const QString value = spec.section(QLatin1Char('='), 1);
                auto* item = parent ? new QTreeWidgetItem(parent, { name }) : new QTreeWidgetItem(tree, { name });
                const QString key = QStringLiteral("cpp_style/") + title + QLatin1Char('/') + name;
                QWidget* editor = nullptr;
                if (value == QLatin1String("on") || value == QLatin1String("off"))
                {
                    auto* c = new QCheckBox();
                    c->setChecked(value == QLatin1String("on"));
                    editor = c;
                }
                else if (value.contains(QLatin1Char('|')))
                {
                    editor = ed::combo(value.split(QLatin1Char('|')), {});
                }
                else
                {
                    editor = ed::spin(0, 400, value.toInt(), 56);
                }
                tree->setItemWidget(item, 1, editor);
                bind(editor, key);
            }
        }
        auto* split = new QSplitter(Qt::Vertical);
        split->addWidget(tree);
        split->addWidget(code_preview(QString::fromUtf8(k_cpp_sample), QStringLiteral("a.cpp")));
        split->setSizes({ 260, 220 });
        tv->addWidget(split);
        tabs->addTab(tab, title);
        return tree;
    };

    // Tabs and Indents: real controls bound to editor_options_t.
    {
        auto* tab = new QWidget();
        auto* tv = new QVBoxLayout(tab);
        tv->setContentsMargins(8, 12, 8, 8);
        m_indent_style = ed::combo({ tr("Spaces"), tr("Tabs") }, {});
        m_indent_style->setCurrentIndex(m_options.use_tabs ? 1 : 0);
        ed::row(tv, tr("Indent style:"), m_indent_style);
        m_indent_size = ed::spin(1, 16, m_options.indent_size);
        ed::row(tv, tr("Indent size:"), m_indent_size);
        m_tab_width = ed::spin(1, 16, m_options.tab_width);
        ed::row(tv, tr("Tab width:"), m_tab_width);
        auto* align = ed::combo({ tr("Use spaces (looks aligned with any tab size)"), tr("Use tabs (smart tabs off)") }, {});
        ed::row(tv, tr("How to align when tabs are used for indents:"), align);
        bind(align, QStringLiteral("cpp_style/align_tabs"));
        bind(ed::check(tv, tr("Align even if the resulting indentation is too large"), false),
             QStringLiteral("cpp_style/align_large"));
        auto* cont = ed::spin(0, 32, 8);
        ed::row(tv, tr("Continuation indent:"), cont);
        bind(cont, QStringLiteral("cpp_style/continuation_indent"));
        auto* member = ed::spin(-16, 16, 4);
        ed::row(tv, tr("Indent members of namespace:"), member);
        bind(member, QStringLiteral("cpp_style/namespace_indent"));
        auto* access = ed::spin(-16, 16, -4);
        ed::row(tv, tr("Indent visibility keywords in class/structure:"), access);
        bind(access, QStringLiteral("cpp_style/access_indent"));
        m_style_preview = code_preview(QString::fromUtf8(k_cpp_sample), QStringLiteral("a.cpp"));
        tv->addWidget(m_style_preview, 1);
        tabs->addTab(tab, tr("Tabs and Indents"));
        connect(m_indent_style, &QComboBox::currentIndexChanged, this, [this]() { update_style_preview(); });
        connect(m_indent_size, &QSpinBox::valueChanged, this, [this]() { update_style_preview(); });
        connect(m_tab_width, &QSpinBox::valueChanged, this, [this]() { update_style_preview(); });
        update_style_preview();
    }

    table_tab(tr("Naming"), {
        { tr("Naming Convention"),
          { tr("Classes=PascalCase|camelCase|snake_case|SCREAMING_SNAKE_CASE"),
            tr("Functions=camelCase|PascalCase|snake_case"),
            tr("Local variables=camelCase|PascalCase|snake_case"),
            tr("Member fields=camelCase|PascalCase|snake_case"),
            tr("Macros=SCREAMING_SNAKE_CASE|PascalCase|snake_case") } },
        { tr("Header Guard"), { tr("Style=${PROJECT_NAME}_${FILE_NAME}_${EXT}|${FILE_NAME}_${EXT}") } },
    });
    table_tab(tr("Syntax Style"), {
        { tr("Include directives"),
          { tr("Sort include directives=on"), tr("Type of slashes=Use forward slashes|Use backslashes"),
            tr("Prefer to use forward declarations if possible=on"),
            tr("Use paths relative to the source file=Only paths without ..|Always|Never"),
            tr("Use angle brackets instead of quotes=For files outside the source tree|Always|Never") } },
        { tr("Initialization"),
          { tr("Default pointer initializer=0|nullptr|NULL"), tr("Use uniform initialization in member initializers=off"),
            tr("Prefer uniform initialization in non-static data member initializers=off"),
            tr("Sort member initializers by the order of initialization=on") } },
    });
    table_tab(tr("Braces Layout"), {
        { {},
          { tr("In namespace declaration=End of line|Next line|Next line shifted"),
            tr("In class declaration=End of line|Next line|Next line shifted"),
            tr("In function declaration=End of line|Next line|Next line shifted"),
            tr("In lambda declaration=End of line|Next line|Next line shifted"),
            tr("Other=End of line|Next line|Next line shifted") } },
    });
    table_tab(tr("Blank Lines"), {
        { tr("Keep maximum blank lines"),
          { tr("In declarations=2"), tr("In code=2"), tr("Before '}'=2") } },
        { tr("Minimum blank lines"),
          { tr("Before includes=1"), tr("After includes=1"), tr("Around class=1"), tr("Around field=0"),
            tr("Around method=1"), tr("Around namespace=1") } },
    });
    table_tab(tr("Spaces"), {
        { tr("Before parentheses"),
          { tr("Function declaration parentheses=off"), tr("Function call parentheses=off"), tr("'if' parentheses=on"),
            tr("'for' parentheses=on"), tr("'while' parentheses=on"), tr("'switch' parentheses=on") } },
        { tr("Around operators"),
          { tr("Assignment operators (=, +=, ...)=on"), tr("Logical operators (&&, ||)=on"),
            tr("Equality operators (==, !=)=on"), tr("Additive operators (+, -)=on") } },
    });
    table_tab(tr("Wrapping and Braces"), {
        { {}, { tr("Hard wrap at=120"), tr("Wrap on typing=off") } },
        { tr("Keep when reformatting"),
          { tr("Line breaks=on"), tr("Comment at first column=on"), tr("Simple blocks in one line=off"),
            tr("Simple functions in one line=on") } },
        { tr("'if()' statement"), { tr("Force braces=Do not force|When multiline|Always"), tr("'else' on new line=off") } },
    });
    table_tab(tr("Code Generation"), {
        { tr("General"),
          { tr("Line comment at first column=on"), tr("Add a space at line comment start=on"),
            tr("Block comment at first column=on") } },
        { tr("Generated code"),
          { tr("Default visibility=private|public|protected"), tr("Insert 'override' keyword=on"),
            tr("Add 'virtual' keyword to overriding functions=off"), tr("Generate in-class definitions=off") } },
    });
    v->addWidget(tabs, 1);
    return w;
}

void c_editor_settings_pages::update_style_preview()
{
    if (!m_style_preview)
    {
        return;
    }
    const QString unit = m_indent_style->currentIndex() == 1 ? QStringLiteral("\t")
                                                             : QString(m_indent_size->value(), QLatin1Char(' '));
    QString text = QString::fromUtf8(k_cpp_sample);
    QStringList lines = text.split(QLatin1Char('\n'));
    for (QString& line : lines)
    {
        int spaces = 0;
        while (spaces < line.size() && line[spaces] == QLatin1Char(' '))
        {
            ++spaces;
        }
        line = unit.repeated(spaces / 4) + line.mid(spaces);
    }
    m_style_preview->setTabStopDistance(m_style_preview->fontMetrics().horizontalAdvance(QLatin1Char(' ')) *
                                        m_tab_width->value());
    m_style_preview->setPlainText(lines.join(QLatin1Char('\n')));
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
    const QList<QPair<QString, QStringList>> groups = {
        { QStringLiteral("C/C++"),
          { tr("Clang-Tidy"), tr("Clazy"), tr("Unused code"), tr("Unused include directive"), tr("Data flow analysis"),
            tr("Simplifiable statement"), tr("Virtual call from constructor or destructor"),
            tr("Inconsistent naming"), tr("Missing switch case") } },
        { QStringLiteral("CMake"), { tr("Deprecated command"), tr("Unknown target"), tr("Incorrect path") } },
        { tr("General"), { tr("Duplicated code fragment"), tr("Problematic whitespace"), tr("Non-ASCII characters") } },
        { tr("Proofreading"), { tr("Grammar"), tr("Typo") } },
        { tr("Version control"), { tr("Commit message body") } },
    };
    QSettings s;
    for (const auto& [group, items] : groups)
    {
        auto* g = new QTreeWidgetItem(tree, { group });
        g->setFlags(g->flags() | Qt::ItemIsAutoTristate | Qt::ItemIsUserCheckable);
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
    editor->setFont(editor_options_t::current().font());
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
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
        lv->addWidget(new QLabel(tr("Recognized File Types:")));
        lv->addLayout(toolbar({ tool(QStringLiteral("+"), tr("Add")), tool(QStringLiteral("−"), tr("Remove")),
                                tool(QStringLiteral("✎"), tr("Edit")) }));
        auto* types = new QListWidget();
        const QList<QPair<QString, QString>> known = {
            { QStringLiteral("C/C++"), QStringLiteral("*.c; *.cc; *.cpp; *.cxx; *.c++; *.h; *.hh; *.hpp; *.hxx; *.inl; *.ipp; *.tpp") },
            { QStringLiteral("CMake"), QStringLiteral("CMakeLists.txt; *.cmake") },
            { QStringLiteral("CUDA"), QStringLiteral("*.cu; *.cuh") },
            { QStringLiteral("JSON"), QStringLiteral("*.json") },
            { QStringLiteral("Markdown"), QStringLiteral("*.md; *.markdown") },
            { QStringLiteral("Objective-C"), QStringLiteral("*.m; *.mm") },
            { QStringLiteral("Python"), QStringLiteral("*.py; *.pyw") },
            { QStringLiteral("Shell Script"), QStringLiteral("*.sh; *.bash; *.zsh") },
            { tr("Text"), QStringLiteral("*.txt; *.log") },
            { QStringLiteral("YAML"), QStringLiteral("*.yaml; *.yml; .clang-format; .clang-tidy") },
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
    auto* associate = new QPushButton(tr("Associate File Types with CLion..."));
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
    auto* preview = code_preview(QStringLiteral("auto x = compute(/*value:*/ 42, /*scale:*/ 2.0);\n"), QStringLiteral("a.cpp"));
    rv->addWidget(preview, 1);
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
