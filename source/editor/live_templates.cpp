/**
 * @file editor/live_templates.cpp
 * @brief Implementation of the live template groups and their settings page.
 */
#include "editor/live_templates.h"
#include "core/theme.h"
#include "editor/cpp_editor_tools.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QStandardPaths>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Path of the user's template file.
 * @return File path.
 */
QString store_path()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/ts-ide/live_templates.json");
}

/**
 * @brief Key of a template (group and abbreviation).
 * @param entry Template.
 * @return Key.
 */
QString key_of(const live_template_t& entry)
{
    return entry.group + QLatin1Char('\t') + entry.abbreviation;
}

/**
 * @brief Appends templates of one group.
 * @param list  Target.
 * @param group Group.
 * @param items (abbreviation, description, text) triples.
 */
void add_group(QList<live_template_t>& list, const QString& group,
               std::initializer_list<std::tuple<const char*, const char*, const char*>> items)
{
    for (const auto& [abbreviation, description, text] : items)
    {
        list.append(live_template_t { group, QString::fromUtf8(abbreviation), QString::fromUtf8(description),
                                      QString::fromUtf8(text), true });
    }
}

} // namespace

QStringList live_template_groups()
{
    return { QStringLiteral("C/C++"),       QStringLiteral("CMake"),  QStringLiteral("Go"),
             QStringLiteral("HTML/XML"),    QStringLiteral("Java"),   QStringLiteral("JavaScript"),
             QStringLiteral("Kotlin"),      QStringLiteral("Python"), QStringLiteral("Rust"),
             QStringLiteral("Shell Script") };
}

QStringList live_template_context(const QString& group)
{
    if (group == QLatin1String("C/C++"))
    {
        return { "c",   "cc",  "cpp", "cxx", "c++", "h",    "hh",  "hpp",
                 "hxx", "h++", "inl", "ipp", "tpp", "cppm", "ixx", "cu" };
    }
    if (group == QLatin1String("CMake"))
    {
        return { "cmake", "CMakeLists.txt" };
    }
    if (group == QLatin1String("Go"))
    {
        return { "go" };
    }
    if (group == QLatin1String("HTML/XML"))
    {
        return { "html", "htm", "xhtml", "xml", "vue" };
    }
    if (group == QLatin1String("Java"))
    {
        return { "java" };
    }
    if (group == QLatin1String("JavaScript"))
    {
        return { "js", "jsx", "mjs", "cjs", "ts", "tsx", "mts", "cts", "vue" };
    }
    if (group == QLatin1String("Kotlin"))
    {
        return { "kt", "kts" };
    }
    if (group == QLatin1String("Python"))
    {
        return { "py", "pyw", "pyi" };
    }
    if (group == QLatin1String("Rust"))
    {
        return { "rs" };
    }
    if (group == QLatin1String("Shell Script"))
    {
        return { "sh", "bash", "zsh" };
    }
    return {};
}

QList<live_template_t> default_live_templates()
{
    QList<live_template_t> list;
    // C/C++ comes from the engine's own built-in list, including its $SELECTION$ (surround) templates.
    for (const cpp_live_template_t& entry : cpp_live_templates())
    {
        list.append(
            live_template_t { QStringLiteral("C/C++"), entry.abbreviation, entry.description, entry.text, true });
    }
    for (const cpp_live_template_t& entry : cpp_surround_templates())
    {
        list.append(
            live_template_t { QStringLiteral("C/C++"), entry.abbreviation, entry.description, entry.text, true });
    }
    // The other groups follow the reference's bundled templates of each language plugin.
    add_group(
        list, QStringLiteral("Java"),
        { { "psvm", "main() method declaration", "public static void main(String[] args) {\n\t$END$\n}" },
          { "main", "main() method declaration", "public static void main(String[] args) {\n\t$END$\n}" },
          { "sout", "Prints a string to System.out", "System.out.println($END$);" },
          { "souf", "Prints a formatted string to System.out", "System.out.printf(\"$FORMAT:%s$\", $ARGS:$);$END$" },
          { "serr", "Prints a string to System.err", "System.err.println($END$);" },
          { "soutv", "Prints a value to System.out", "System.out.println(\"$EXPR:value$ = \" + $EXPR:value$);$END$" },
          { "fori", "Create iteration loop", "for (int $I:i$ = 0; $I:i$ < $LIMIT:n$; $I:i$++) {\n\t$END$\n}" },
          { "iter", "Iterate Iterable or array", "for ($TYPE:var$ $ITEM:item$ : $ITERABLE:items$) {\n\t$END$\n}" },
          { "itar", "Iterate elements of array",
            "for (int $I:i$ = 0; $I:i$ < $ARRAY:array$.length; $I:i$++) {\n\t$TYPE:var$ $ITEM:item$ = "
            "$ARRAY:array$[$I:i$];\n\t$END$\n}" },
          { "ifn", "Inserts 'if null' statement", "if ($VAR:value$ == null) {\n\t$END$\n}" },
          { "inn", "Inserts 'if not null' statement", "if ($VAR:value$ != null) {\n\t$END$\n}" },
          { "thr", "throw new", "throw new $END$" },
          { "psf", "public static final", "public static final $END$" },
          { "psfs", "public static final String", "public static final String $END$" },
          { "psfi", "public static final int", "public static final int $END$" },
          { "St", "String", "String $END$" },
          { "C", "Surround with Callable",
            "java.util.concurrent.Callable<$RET:Object$> callable = new java.util.concurrent.Callable<>() {\n\tpublic "
            "$RET:Object$ call() throws Exception {\n\t\t$SELECTION$\n\t}\n};$END$" } });
    add_group(list, QStringLiteral("Kotlin"),
              { { "main", "main() function", "fun main() {\n\t$END$\n}" },
                { "maina", "main(args) function", "fun main(args: Array<String>) {\n\t$END$\n}" },
                { "sout", "Prints a value to System.out", "println($END$)" },
                { "soutv", "Prints a value to System.out", "println(\"$EXPR:value$ = $$$EXPR:value$\")$END$" },
                { "fun0", "Function with no parameters", "fun $NAME:name$(): $RET:Unit$ {\n\t$END$\n}" },
                { "fun1", "Function with one parameter",
                  "fun $NAME:name$($PARAM:value$: $TYPE:Any$): $RET:Unit$ {\n\t$END$\n}" },
                { "ifn", "Inserts 'if null' expression", "if ($VAR:value$ == null) {\n\t$END$\n}" },
                { "inn", "Inserts 'if not null' expression", "if ($VAR:value$ != null) {\n\t$END$\n}" },
                { "iter", "Iterate over elements of iterable", "for ($ITEM:item$ in $ITERABLE:items$) {\n\t$END$\n}" },
                { "void", "Function returning nothing", "fun $NAME:name$() {\n\t$END$\n}" } });
    add_group(list, QStringLiteral("JavaScript"),
              { { "iter", "Iterate (for..of)", "for (const $ITEM:item$ of $ITERABLE:items$) {\n\t$END$\n}" },
                { "itar", "Iterate elements of array",
                  "for (let $I:i$ = 0; $I:i$ < $ARRAY:array$.length; $I:i$++) {\n\tconst $ITEM:item$ = "
                  "$ARRAY:array$[$I:i$];\n\t$END$\n}" },
                { "ritar", "Iterate elements of array in reverse order",
                  "for (let $I:i$ = $ARRAY:array$.length - 1; $I:i$ >= 0; $I:i$--) {\n\tconst $ITEM:item$ = "
                  "$ARRAY:array$[$I:i$];\n\t$END$\n}" },
                { "forin", "Iterate (for..in)", "for (const $KEY:key$ in $OBJECT:object$) {\n\t$END$\n}" },
                { "itin", "Iterate (for..in) with own property check",
                  "for (const $KEY:key$ in $OBJECT:object$) {\n\tif ($OBJECT:object$.hasOwnProperty($KEY:key$)) "
                  "{\n\t\t$END$\n\t}\n}" },
                { "log", "console.log()", "console.log($END$);" },
                { "clog", "console.log()", "console.log($END$);" },
                { "fun", "Function", "function $NAME:name$($PARAMS:$) {\n\t$END$\n}" },
                { "arf", "Arrow function", "($PARAMS:$) => {\n\t$END$\n}" } });
    add_group(
        list, QStringLiteral("Python"),
        { { "main", "if __name__ == '__main__'", "if __name__ == '__main__':\n\t$END$" },
          { "iter", "Iterate (for ... in ...)", "for $ITEM:item$ in $ITERABLE:items$:\n\t$END$" },
          { "itere", "Iterate (for ... in enumerate)",
            "for $I:i$, $ITEM:item$ in enumerate($ITERABLE:items$):\n\t$END$" },
          { "compl", "List comprehension", "[$EXPR:x$ for $VAR:x$ in $ITERABLE:items$]$END$" },
          { "compli", "List comprehension with if", "[$EXPR:x$ for $VAR:x$ in $ITERABLE:items$ if $COND:True$]$END$" },
          { "compd", "Dict comprehension", "{$KEY:k$: $VALUE:v$ for $KEY:k$, $VALUE:v$ in $ITERABLE:items$}$END$" },
          { "super", "'super(...)' call", "super().$METHOD:__init__$($END$)" },
          { "prop", "New property", "@property\ndef $NAME:name$(self):\n\treturn self._$NAME:name$$END$" } });
    add_group(list, QStringLiteral("Go"),
              { { "main", "main() function", "func main() {\n\t$END$\n}" },
                { "for", "for loop", "for $I:i$ := 0; $I:i$ < $N:n$; $I:i$++ {\n\t$END$\n}" },
                { "forr", "for range loop", "for $KEY:_$, $VALUE:v$ := range $COLLECTION:items$ {\n\t$END$\n}" },
                { "err", "if err != nil", "if err != nil {\n\treturn $END$err\n}" },
                { "func", "Function", "func $NAME:name$($PARAMS:$) {\n\t$END$\n}" },
                { "meth", "Method", "func ($RECV:r$ *$TYPE:Type$) $NAME:name$($PARAMS:$) {\n\t$END$\n}" } });
    add_group(list, QStringLiteral("Rust"),
              { { "main", "main() function", "fn main() {\n\t$END$\n}" },
                { "p", "println!", "println!(\"$FORMAT:{}$\", $ARGS:$);$END$" },
                { "fn", "Function", "fn $NAME:name$($PARAMS:$) {\n\t$END$\n}" },
                { "tfn", "Test function", "#[test]\nfn $NAME:test$() {\n\t$END$\n}" },
                { "for", "for loop", "for $ITEM:item$ in $ITERABLE:items$ {\n\t$END$\n}" } });
    add_group(list, QStringLiteral("Shell Script"),
              { { "shebang", "#!/usr/bin/env bash", "#!/usr/bin/env bash\n$END$" },
                { "if", "if statement", "if [ $CONDITION:condition$ ]; then\n\t$END$\nfi" },
                { "for", "for loop", "for $VAR:item$ in $LIST:items$; do\n\t$END$\ndone" },
                { "while", "while loop", "while [ $CONDITION:condition$ ]; do\n\t$END$\ndone" },
                { "case", "case statement", "case $VAR:value$ in\n\t$PATTERN:pattern$)\n\t\t$END$\n\t\t;;\nesac" } });
    add_group(list, QStringLiteral("CMake"),
              { { "cmr", "cmake_minimum_required", "cmake_minimum_required(VERSION $VERSION:3.20$)$END$" },
                { "proj", "project()", "project($NAME:name$ LANGUAGES $LANG:CXX$)$END$" },
                { "exe", "add_executable()", "add_executable($TARGET:target$ $SOURCES:main.cpp$)$END$" },
                { "lib", "add_library()", "add_library($TARGET:target$ $SOURCES:$)$END$" },
                { "tll", "target_link_libraries()", "target_link_libraries($TARGET:target$ PRIVATE $LIBS:$)$END$" },
                { "foreach", "foreach() loop", "foreach($VAR:item$ $ITEMS:$)\n\t$END$\nendforeach()" },
                { "if", "if() block", "if($CONDITION:condition$)\n\t$END$\nendif()" } });
    add_group(list, QStringLiteral("HTML/XML"),
              { { "T", "Surround with <tag></tag>", "<$TAG:div$>$SELECTION$</$TAG:div$>$END$" },
                { "CD", "Surround with CDATA section", "<![CDATA[$SELECTION$]]>$END$" },
                { "html5", "HTML5 document",
                  "<!DOCTYPE html>\n<html lang=\"$LANG:en$\">\n<head>\n\t<meta "
                  "charset=\"UTF-8\">\n\t<title>$TITLE:Title$</title>\n</head>\n<body>\n$END$\n</body>\n</html>" } });
    return list;
}

QList<live_template_t> live_templates()
{
    QList<live_template_t> defaults = default_live_templates();
    QFile file(store_path());
    if (!file.open(QIODevice::ReadOnly))
    {
        return defaults;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    QStringList removed;
    for (const QJsonValue& value : root.value(QStringLiteral("removed")).toArray())
    {
        removed << value.toString();
    }
    QList<live_template_t> user;
    for (const QJsonValue& value : root.value(QStringLiteral("templates")).toArray())
    {
        const QJsonObject o = value.toObject();
        user.append(live_template_t { o.value("group").toString(), o.value("abbreviation").toString(),
                                      o.value("description").toString(), o.value("text").toString(),
                                      o.value("enabled").toBool(true) });
    }
    QList<live_template_t> result;
    for (const live_template_t& entry : defaults)
    {
        if (removed.contains(key_of(entry)))
        {
            continue;
        }
        const auto changed = std::find_if(user.begin(), user.end(),
                                          [&entry](const live_template_t& u) { return key_of(u) == key_of(entry); });
        if (changed != user.end())
        {
            result << *changed;
            user.erase(changed);
        }
        else
        {
            result << entry;
        }
    }
    result << user;
    return result;
}

void save_live_templates(const QList<live_template_t>& templates)
{
    const QList<live_template_t> defaults = default_live_templates();
    QJsonArray changed;
    QJsonArray removed;
    for (const live_template_t& entry : defaults)
    {
        const bool kept = std::any_of(templates.begin(), templates.end(),
                                      [&entry](const live_template_t& t) { return key_of(t) == key_of(entry); });
        if (!kept)
        {
            removed.append(key_of(entry));
        }
    }
    for (const live_template_t& entry : templates)
    {
        const auto original = std::find_if(defaults.begin(), defaults.end(),
                                           [&entry](const live_template_t& d) { return key_of(d) == key_of(entry); });
        const bool same = original != defaults.end() && original->description == entry.description &&
                          original->text == entry.text && original->enabled == entry.enabled;
        if (!same)
        {
            changed.append(QJsonObject { { "group", entry.group },
                                         { "abbreviation", entry.abbreviation },
                                         { "description", entry.description },
                                         { "text", entry.text },
                                         { "enabled", entry.enabled } });
        }
    }
    QDir().mkpath(QFileInfo(store_path()).absolutePath());
    QSaveFile file(store_path());
    if (file.open(QIODevice::WriteOnly))
    {
        file.write(QJsonDocument(QJsonObject { { "templates", changed }, { "removed", removed } }).toJson());
        file.commit();
    }
}

QList<live_template_t> live_templates_for_file(const QString& path, bool surround)
{
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    QStringList groups;
    for (const QString& group : live_template_groups())
    {
        const QStringList context = live_template_context(group);
        if (context.contains(suffix) || context.contains(info.fileName()))
        {
            groups << group;
        }
    }
    QList<live_template_t> result;
    for (const live_template_t& entry : live_templates())
    {
        if (entry.enabled && groups.contains(entry.group) &&
            entry.text.contains(QLatin1String("$SELECTION$")) == surround)
        {
            result << entry;
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const live_template_t& a, const live_template_t& b)
                     { return a.abbreviation < b.abbreviation; });
    return result;
}

QWidget* create_live_templates_page(const QString& only_group)
{
    auto* page = new QWidget();
    page->setObjectName(QStringLiteral("live_templates_page"));
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 8, 16, 8);

    // Toolbar: Add (+), Remove (-), Duplicate, Restore defaults, like the reference's ToolbarDecorator.
    auto* toolbar = new QHBoxLayout();
    const auto tool = [page, toolbar](const QString& text, const QString& tip)
    {
        auto* button = new QToolButton(page);
        button->setText(text);
        button->setToolTip(tip);
        button->setAutoRaise(true);
        toolbar->addWidget(button);
        return button;
    };
    QToolButton* add = tool(QStringLiteral("+"), QObject::tr("Live Template"));
    QToolButton* remove = tool(QStringLiteral("−"), QObject::tr("Remove"));
    QToolButton* copy = tool(QStringLiteral("⧉"), QObject::tr("Duplicate"));
    QToolButton* restore = tool(QStringLiteral("↺"), QObject::tr("Restore deleted defaults"));
    toolbar->addStretch(1);
    layout->addLayout(toolbar);

    auto* tree = new QTreeWidget(page);
    tree->setHeaderHidden(true);
    tree->setObjectName(QStringLiteral("live_templates_tree"));
    layout->addWidget(tree, 3);

    auto* editor_box = new QWidget(page);
    auto* form = new QFormLayout(editor_box);
    form->setContentsMargins(0, 8, 0, 0);
    auto* abbreviation = new QLineEdit(editor_box);
    auto* description = new QLineEdit(editor_box);
    auto* text = new QPlainTextEdit(editor_box);
    text->setFont(editor_font());
    text->setMinimumHeight(120);
    auto* context = new QLabel(editor_box);
    auto* hint = new QLabel(QObject::tr("Variables: $NAME:default$ (repeated names mirror the first), $END$ is the "
                                        "final caret, $SELECTION$ makes a Surround template."),
                            editor_box);
    hint->setWordWrap(true);
    form->addRow(QObject::tr("Abbreviation:"), abbreviation);
    form->addRow(QObject::tr("Description:"), description);
    form->addRow(QObject::tr("Template text:"), text);
    form->addRow(QObject::tr("Applicable in:"), context);
    form->addRow(hint);
    layout->addWidget(editor_box, 2);
    on_theme_changed(hint,
                     [hint, context]()
                     {
                         hint->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
                         context->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
                     });

    // The page edits a shared list; every change is written right away.
    auto templates = std::make_shared<QList<live_template_t>>(live_templates());
    auto updating = std::make_shared<bool>(false);
    const QStringList groups = only_group.isEmpty() ? live_template_groups() : QStringList { only_group };

    const auto fill = [tree, templates, groups, updating, only_group]()
    {
        *updating = true;
        tree->clear();
        for (const QString& group : groups)
        {
            QTreeWidgetItem* parent = nullptr;
            if (only_group.isEmpty())
            {
                parent = new QTreeWidgetItem(tree, { group });
                parent->setFlags(parent->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
                parent->setData(0, Qt::UserRole, -1);
            }
            for (int i = 0; i < templates->size(); ++i)
            {
                const live_template_t& entry = templates->at(i);
                if (entry.group != group)
                {
                    continue;
                }
                auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree);
                item->setText(0, QStringLiteral("%1 (%2)").arg(entry.abbreviation, entry.description));
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(0, entry.enabled ? Qt::Checked : Qt::Unchecked);
                item->setData(0, Qt::UserRole, i);
            }
        }
        tree->collapseAll();
        *updating = false;
    };
    fill();

    const auto current_index = [tree]()
    {
        QTreeWidgetItem* item = tree->currentItem();
        return item ? item->data(0, Qt::UserRole).toInt() : -1;
    };
    const auto load = [=]()
    {
        const int index = current_index();
        const bool valid = index >= 0 && index < templates->size();
        *updating = true;
        editor_box->setEnabled(valid);
        abbreviation->setText(valid ? templates->at(index).abbreviation : QString());
        description->setText(valid ? templates->at(index).description : QString());
        text->setPlainText(valid ? QString(templates->at(index).text).replace(QLatin1Char('\t'), QStringLiteral("    "))
                                 : QString());
        context->setText(valid ? live_template_context(templates->at(index).group).join(QStringLiteral(", "))
                               : QString());
        *updating = false;
    };
    QObject::connect(tree, &QTreeWidget::currentItemChanged, page, load);
    load();

    const auto store = [=]()
    {
        const int index = current_index();
        if (*updating || index < 0 || index >= templates->size())
        {
            return;
        }
        live_template_t& entry = (*templates)[index];
        entry.abbreviation = abbreviation->text().trimmed();
        entry.description = description->text();
        entry.text = text->toPlainText().replace(QStringLiteral("    "), QStringLiteral("\t"));
        tree->currentItem()->setText(0, QStringLiteral("%1 (%2)").arg(entry.abbreviation, entry.description));
        save_live_templates(*templates);
    };
    QObject::connect(abbreviation, &QLineEdit::textEdited, page, store);
    QObject::connect(description, &QLineEdit::textEdited, page, store);
    QObject::connect(text, &QPlainTextEdit::textChanged, page, store);
    QObject::connect(tree, &QTreeWidget::itemChanged, page,
                     [=](QTreeWidgetItem* item)
                     {
                         const int index = item->data(0, Qt::UserRole).toInt();
                         if (*updating || index < 0 || index >= templates->size())
                         {
                             return;
                         }
                         (*templates)[index].enabled = item->checkState(0) == Qt::Checked;
                         save_live_templates(*templates);
                     });
    const auto select_index = [tree](int index)
    {
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
        {
            if ((*it)->data(0, Qt::UserRole).toInt() == index)
            {
                tree->setCurrentItem(*it);
                return;
            }
        }
    };
    QObject::connect(add, &QToolButton::clicked, page,
                     [=]()
                     {
                         QString group = groups.first();
                         if (QTreeWidgetItem* item = tree->currentItem())
                         {
                             const int index = item->data(0, Qt::UserRole).toInt();
                             group = index >= 0 ? templates->at(index).group : item->text(0);
                         }
                         templates->append(live_template_t { group, QStringLiteral("abbr"), QString(),
                                                             QStringLiteral("$END$"), true });
                         save_live_templates(*templates);
                         fill();
                         select_index(static_cast<int>(templates->size()) - 1);
                         abbreviation->setFocus();
                         abbreviation->selectAll();
                     });
    QObject::connect(copy, &QToolButton::clicked, page,
                     [=]()
                     {
                         const int index = current_index();
                         if (index < 0)
                         {
                             return;
                         }
                         live_template_t duplicate = templates->at(index);
                         duplicate.abbreviation += QStringLiteral("1");
                         templates->append(duplicate);
                         save_live_templates(*templates);
                         fill();
                         select_index(static_cast<int>(templates->size()) - 1);
                     });
    QObject::connect(remove, &QToolButton::clicked, page,
                     [=]()
                     {
                         const int index = current_index();
                         if (index < 0)
                         {
                             return;
                         }
                         templates->removeAt(index);
                         save_live_templates(*templates);
                         fill();
                     });
    QObject::connect(restore, &QToolButton::clicked, page,
                     [=]()
                     {
                         for (const live_template_t& entry : default_live_templates())
                         {
                             const bool present = std::any_of(
                                 templates->begin(), templates->end(), [&entry](const live_template_t& t)
                                 { return t.group == entry.group && t.abbreviation == entry.abbreviation; });
                             if (!present)
                             {
                                 templates->append(entry);
                             }
                         }
                         save_live_templates(*templates);
                         fill();
                     });
    return page;
}

} // namespace ts_ide
