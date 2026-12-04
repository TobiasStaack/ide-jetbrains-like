/**
 * @file app/cpp_actions.cpp
 * @brief Implementation of the IDE-style C/C++ helper actions.
 */
#include "app/cpp_actions.h"
#include "dialogs/cpp_settings_pages.h"

#include "editor/code_editor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>

namespace ts_ide
{

namespace
{

const QStringList k_source_suffixes = { QStringLiteral("cpp"), QStringLiteral("cc"), QStringLiteral("cxx"),
                                        QStringLiteral("c++"), QStringLiteral("c"),  QStringLiteral("m"),
                                        QStringLiteral("mm"),  QStringLiteral("cu") };
const QStringList k_header_suffixes = { QStringLiteral("h"),   QStringLiteral("hpp"), QStringLiteral("hh"),
                                        QStringLiteral("hxx"), QStringLiteral("h++"), QStringLiteral("inl"),
                                        QStringLiteral("cuh") };

/**
 * @brief Normalises a path for comparisons (absolute, clean, case-folded on Windows).
 */
QString normalized(const QString& path)
{
    QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef _WIN32
    clean = clean.toLower();
#endif
    return clean;
}

/**
 * @brief A data member parsed from a class body.
 */
struct member_t
{
    QString type; ///< Declared type.
    QString name; ///< Member name.
};

/**
 * @brief Location of the class around the caret.
 */
struct class_range_t
{
    QString name;   ///< Class name (empty if none).
    int open = -1;  ///< Index of the opening '{'.
    int close = -1; ///< Index of the matching '}' (or text end).
};

/**
 * @brief Finds the innermost class/struct whose body contains a position.
 */
class_range_t find_class(const QString& text, int position)
{
    static const QRegularExpression head(QStringLiteral(
        R"((?:^|[\s;}])(?:class|struct)\s+(?:alignas\s*\([^)]*\)\s*)?(?:\[\[[^\]]*\]\]\s*)?(\w+)\s*(?:final\s*)?(?::[^{;]*)?$)"));
    struct frame_t
    {
        QString name;
        int open;
    };
    std::vector<frame_t> stack;
    int statement_start = 0;
    bool in_line_comment = false;
    bool in_block_comment = false;
    bool in_string = false;
    QChar quote;
    for (int i = 0; i < position && i < text.size(); ++i)
    {
        const QChar c = text[i];
        const QChar next = i + 1 < text.size() ? text[i + 1] : QChar();
        if (in_line_comment)
        {
            in_line_comment = c != QLatin1Char('\n');
            continue;
        }
        if (in_block_comment)
        {
            if (c == QLatin1Char('*') && next == QLatin1Char('/'))
            {
                in_block_comment = false;
                ++i;
            }
            continue;
        }
        if (in_string)
        {
            if (c == QLatin1Char('\\'))
            {
                ++i;
            }
            else if (c == quote)
            {
                in_string = false;
            }
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('/'))
        {
            in_line_comment = true;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('*'))
        {
            in_block_comment = true;
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\''))
        {
            in_string = true;
            quote = c;
            continue;
        }
        if (c == QLatin1Char('{'))
        {
            const QString before = text.mid(statement_start, i - statement_start);
            const QRegularExpressionMatch m = head.match(before.trimmed().prepend(QLatin1Char(' ')));
            stack.push_back({ m.hasMatch() ? m.captured(1) : QString(), i });
            statement_start = i + 1;
        }
        else if (c == QLatin1Char('}'))
        {
            if (!stack.empty())
            {
                stack.pop_back();
            }
            statement_start = i + 1;
        }
        else if (c == QLatin1Char(';'))
        {
            statement_start = i + 1;
        }
    }
    class_range_t range;
    for (auto it = stack.rbegin(); it != stack.rend(); ++it)
    {
        if (!it->name.isEmpty())
        {
            range.name = it->name;
            range.open = it->open;
            break;
        }
    }
    if (range.open < 0)
    {
        return range;
    }
    int depth = 0;
    for (int i = range.open; i < text.size(); ++i)
    {
        if (text[i] == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (text[i] == QLatin1Char('}') && --depth == 0)
        {
            range.close = i;
            break;
        }
    }
    if (range.close < 0)
    {
        range.close = static_cast<int>(text.size());
    }
    return range;
}

/**
 * @brief Collects the non-static data members declared directly in a class body.
 */
std::vector<member_t> class_members(const QString& text, const class_range_t& range)
{
    static const QRegularExpression decl(QStringLiteral(
        R"(^\s*(?:mutable\s+)?([\w:<>,\s\*&\[\]]+?[\s\*&>])(\w+)\s*(?:\[[^\]]*\])?\s*(?:=[^;]*|\{[^;]*\})?$)"));
    static const QRegularExpression skip(QStringLiteral(
        R"(^\s*(?:using|typedef|friend|static|return|template|enum|class|struct|public|private|protected|virtual|explicit|inline|constexpr\s+static)\b)"));
    std::vector<member_t> members;
    int depth = 0;
    int start = range.open + 1;
    for (int i = range.open + 1; i < range.close; ++i)
    {
        const QChar c = text[i];
        if (c == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (c == QLatin1Char('}'))
        {
            --depth;
            if (depth == 0)
            {
                start = i + 1;
            }
        }
        else if (c == QLatin1Char(':') && depth == 0 && i + 1 < range.close && text[i + 1] != QLatin1Char(':') &&
                 i > 0 && text[i - 1] != QLatin1Char(':'))
        {
            start = i + 1; // access specifier
        }
        else if (c == QLatin1Char(';') && depth == 0)
        {
            QString statement = text.mid(start, i - start);
            statement.remove(QRegularExpression(QStringLiteral(R"(//[^\n]*)")));
            statement.remove(
                QRegularExpression(QStringLiteral(R"(/\*.*?\*/)"), QRegularExpression::DotMatchesEverythingOption));
            statement = statement.simplified();
            start = i + 1;
            if (statement.isEmpty() || statement.contains(QLatin1Char('(')) || skip.match(statement).hasMatch())
            {
                continue;
            }
            const QRegularExpressionMatch m = decl.match(statement);
            if (m.hasMatch())
            {
                members.push_back({ m.captured(1).trimmed(), m.captured(2) });
            }
        }
    }
    return members;
}

/**
 * @brief Strips member prefixes/suffixes ("m_value", "value_", "mValue") to the property name.
 */
QString property_name(const QString& member)
{
    QString name = member;
    if (name.startsWith(QLatin1String("m_")))
    {
        name = name.mid(2);
    }
    else if (name.size() > 1 && name.startsWith(QLatin1Char('m')) && name[1].isUpper())
    {
        name = name.mid(1);
        name[0] = name[0].toLower();
    }
    while (name.endsWith(QLatin1Char('_')))
    {
        name.chop(1);
    }
    while (name.startsWith(QLatin1Char('_')))
    {
        name = name.mid(1);
    }
    return name.isEmpty() ? member : name;
}

/**
 * @brief Capitalises the first letter (getValue / setValue).
 */
QString capitalized(const QString& text)
{
    return text.isEmpty() ? text : text.left(1).toUpper() + text.mid(1);
}

/**
 * @brief Accessor name from Settings › C/C++ › Code Generation: prefix + property ("getValue", "get_value", "value").
 */
QString accessor_name(const QString& prefix, const QString& property, bool snake_case)
{
    if (prefix.isEmpty())
    {
        return property;
    }
    return snake_case ? prefix + QLatin1Char('_') + property : prefix + capitalized(property);
}

/**
 * @brief Whether a type is cheap to copy (built-ins, pointers, enums are guessed by name).
 */
bool is_trivial_type(const QString& type)
{
    static const QRegularExpression builtin(QStringLiteral(
        R"(^(?:const\s+)?(?:unsigned\s+|signed\s+)?(?:bool|char|wchar_t|char8_t|char16_t|char32_t|short|int|long|long long|float|double|long double|size_t|std::size_t|ptrdiff_t|std::ptrdiff_t|u?int(?:8|16|32|64)_t|std::u?int(?:8|16|32|64)_t|qint\d+|quint\d+|qreal)$)"));
    return type.endsWith(QLatin1Char('*')) || type.endsWith(QLatin1Char('&')) || builtin.match(type).hasMatch();
}

/**
 * @brief Inserts lines at the caret, indented like the caret line (or one level inside the class).
 */
void insert_block(c_code_editor* editor, const QStringList& lines)
{
    QTextCursor cursor = editor->textCursor();
    const QString line = cursor.block().text();
    QString indent = line.left(
        static_cast<int>(line.size() - QString(line).remove(QRegularExpression(QStringLiteral("^\\s+"))).size()));
    if (indent.isEmpty())
    {
        indent = QStringLiteral("    ");
    }
    QString text;
    for (const QString& l : lines)
    {
        text += l.isEmpty() ? QStringLiteral("\n") : indent + l + QLatin1Char('\n');
    }
    cursor.beginEditBlock();
    if (!line.trimmed().isEmpty())
    {
        cursor.movePosition(QTextCursor::EndOfBlock);
        cursor.insertText(QStringLiteral("\n"));
    }
    else
    {
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    }
    if (text.endsWith(QLatin1Char('\n')))
    {
        text.chop(1);
    }
    cursor.insertText(text);
    cursor.endEditBlock();
    editor->setTextCursor(cursor);
}

} // namespace

bool cpp_is_source(const QString& path)
{
    return k_source_suffixes.contains(QFileInfo(path).suffix().toLower());
}

bool cpp_is_header(const QString& path)
{
    return k_header_suffixes.contains(QFileInfo(path).suffix().toLower());
}

QString cpp_counterpart_file(const QString& path, const QString& project_root)
{
    const QFileInfo info(path);
    const QStringList& wanted = cpp_is_header(path) ? k_source_suffixes : k_header_suffixes;
    if (!cpp_is_header(path) && !cpp_is_source(path))
    {
        return {};
    }
    const QString base = info.completeBaseName();
    // 1. Same directory.
    for (const QString& suffix : wanted)
    {
        const QString candidate = info.dir().filePath(base + QLatin1Char('.') + suffix);
        if (QFileInfo::exists(candidate))
        {
            return candidate;
        }
    }
    // 2. Mirrored trees: include/<x>/a.h <-> source|src/<x>/a.cpp.
    if (!project_root.isEmpty())
    {
        const QString relative = QDir(project_root).relativeFilePath(info.absolutePath());
        const QString first = relative.section(QLatin1Char('/'), 0, 0);
        const QString rest = relative.section(QLatin1Char('/'), 1);
        const QStringList header_roots = { QStringLiteral("include"), QStringLiteral("inc") };
        const QStringList source_roots = { QStringLiteral("source"), QStringLiteral("src"), QStringLiteral("lib") };
        const QStringList& other_roots = cpp_is_header(path) ? source_roots : header_roots;
        if ((cpp_is_header(path) ? header_roots : source_roots).contains(first))
        {
            for (const QString& root : other_roots)
            {
                for (const QString& suffix : wanted)
                {
                    const QString candidate =
                        QDir(project_root)
                            .filePath(root + (rest.isEmpty() ? QString() : QLatin1Char('/') + rest) + QLatin1Char('/') +
                                      base + QLatin1Char('.') + suffix);
                    if (QFileInfo::exists(candidate))
                    {
                        return candidate;
                    }
                }
            }
        }
        // 3. Anywhere in the project with the same base name (first match, build dirs skipped).
        QStringList filters;
        for (const QString& suffix : wanted)
        {
            filters << base + QLatin1Char('.') + suffix;
        }
        QStringList pending = { project_root };
        int visited = 0;
        while (!pending.isEmpty() && visited < 4000)
        {
            const QDir dir(pending.takeFirst());
            ++visited;
            const QStringList hits = dir.entryList(filters, QDir::Files);
            if (!hits.isEmpty())
            {
                return dir.filePath(hits.first());
            }
            for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            {
                if (sub.startsWith(QLatin1Char('.')) || sub.startsWith(QLatin1String("cmake-build")) ||
                    sub == QLatin1String("build") || sub == QLatin1String("node_modules"))
                {
                    continue;
                }
                pending << dir.filePath(sub);
            }
        }
    }
    return {};
}

/**
 * @brief Loads compile_commands.json of a build directory (empty array if missing).
 */
static QJsonArray compile_database(const QString& build_dir)
{
    QFile file(QDir(build_dir).filePath(QStringLiteral("compile_commands.json")));
    if (build_dir.isEmpty() || !file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).array();
}

int cpp_in_compile_database(const QString& path, const QString& build_dir)
{
    const QJsonArray entries = compile_database(build_dir);
    if (entries.isEmpty())
    {
        return -1;
    }
    const QString wanted = normalized(path);
    for (const QJsonValue& value : entries)
    {
        const QJsonObject entry = value.toObject();
        QString file = entry.value(QStringLiteral("file")).toString();
        if (QFileInfo(file).isRelative())
        {
            file = QDir(entry.value(QStringLiteral("directory")).toString()).filePath(file);
        }
        if (normalized(file) == wanted)
        {
            return 1;
        }
    }
    return 0;
}

bool cpp_assembly_command(const QString& path, const QString& build_dir, const QString& output, QString& program,
                          QStringList& arguments, QString& directory)
{
    const QString wanted = normalized(path);
    for (const QJsonValue& value : compile_database(build_dir))
    {
        const QJsonObject entry = value.toObject();
        directory = entry.value(QStringLiteral("directory")).toString();
        QString file = entry.value(QStringLiteral("file")).toString();
        if (QFileInfo(file).isRelative())
        {
            file = QDir(directory).filePath(file);
        }
        if (normalized(file) != wanted)
        {
            continue;
        }
        QStringList args;
        if (entry.contains(QStringLiteral("arguments")))
        {
            for (const QJsonValue& a : entry.value(QStringLiteral("arguments")).toArray())
            {
                args << a.toString();
            }
        }
        else
        {
            args = QProcess::splitCommand(entry.value(QStringLiteral("command")).toString());
        }
        if (args.isEmpty())
        {
            return false;
        }
        program = args.takeFirst();
        const QString compiler = QFileInfo(program).completeBaseName().toLower();
        const bool msvc = compiler == QLatin1String("cl") || compiler == QLatin1String("clang-cl");
        QStringList cleaned;
        for (qsizetype i = 0; i < args.size(); ++i)
        {
            const QString& a = args[i];
            if (a == QLatin1String("-o") || a == QLatin1String("-MF") || a == QLatin1String("-MT") ||
                a == QLatin1String("-MQ"))
            {
                ++i;
                continue;
            }
            if (a == QLatin1String("-c") || a == QLatin1String("/c") || a == QLatin1String("-MD") ||
                a == QLatin1String("-MMD") || a.startsWith(QLatin1String("/Fo")) ||
                a.startsWith(QLatin1String("-Fo")) || a.startsWith(QLatin1String("/Fd")) ||
                a.startsWith(QLatin1String("/FS")) || a.startsWith(QLatin1String("/showIncludes")))
            {
                continue;
            }
            cleaned << a;
        }
        if (msvc)
        {
            const QString object = output + QStringLiteral(".obj");
            cleaned << QStringLiteral("/c") << QStringLiteral("/FAs")
                    << QStringLiteral("/Fa") + QDir::toNativeSeparators(output)
                    << QStringLiteral("/Fo") + QDir::toNativeSeparators(object);
        }
        else
        {
            cleaned << QStringLiteral("-S") << QStringLiteral("-fverbose-asm") << QStringLiteral("-o") << output;
        }
        arguments = cleaned;
        return true;
    }
    return false;
}

QString cpp_enclosing_class(c_code_editor* editor)
{
    return find_class(editor->toPlainText(), editor->textCursor().position()).name;
}

void cpp_document(c_code_editor* editor)
{
    QTextCursor cursor = editor->textCursor();
    QTextBlock block = cursor.block();
    // Skip empty lines to reach the declaration below the caret.
    while (block.isValid() && block.text().trimmed().isEmpty())
    {
        block = block.next();
    }
    if (!block.isValid())
    {
        return;
    }
    // Collect the declaration up to '{' or ';'.
    QString declaration;
    for (QTextBlock b = block; b.isValid() && declaration.size() < 2000; b = b.next())
    {
        declaration += b.text() + QLatin1Char(' ');
        if (b.text().contains(QLatin1Char('{')) || b.text().contains(QLatin1Char(';')))
        {
            break;
        }
    }
    const QString line = block.text();
    const QString indent = line.left(
        static_cast<int>(line.size() - QString(line).remove(QRegularExpression(QStringLiteral("^\\s+"))).size()));
    const cpp_codegen_t codegen = cpp_codegen_t::load();
    const QChar tag = codegen.tag_prefix.startsWith(QLatin1Char('\\')) ? QLatin1Char('\\') : QLatin1Char('@');
    const bool line_style = codegen.comment_style.startsWith(QLatin1String("//"));
    const QString lead = line_style ? codegen.comment_style + QLatin1Char(' ') : QStringLiteral(" * ");
    QStringList doc;
    if (!line_style)
    {
        doc << codegen.comment_style;
    }
    doc << (codegen.add_brief ? lead + tag + QStringLiteral("brief ") : lead);
    const qsizetype open = declaration.indexOf(QLatin1Char('('));
    if (open > 0)
    {
        // Parameters.
        int depth = 0;
        qsizetype close = -1;
        for (qsizetype i = open; i < declaration.size(); ++i)
        {
            if (declaration[i] == QLatin1Char('(') || declaration[i] == QLatin1Char('<'))
            {
                ++depth;
            }
            else if ((declaration[i] == QLatin1Char(')') || declaration[i] == QLatin1Char('>')) && --depth == 0)
            {
                close = i;
                break;
            }
        }
        const QString params = close > open ? declaration.mid(open + 1, close - open - 1) : QString();
        QStringList parts;
        depth = 0;
        QString current;
        for (QChar c : params)
        {
            if (c == QLatin1Char('<') || c == QLatin1Char('(') || c == QLatin1Char('['))
            {
                ++depth;
            }
            else if (c == QLatin1Char('>') || c == QLatin1Char(')') || c == QLatin1Char(']'))
            {
                --depth;
            }
            if (c == QLatin1Char(',') && depth == 0)
            {
                parts << current;
                current.clear();
                continue;
            }
            current += c;
        }
        if (!current.trimmed().isEmpty())
        {
            parts << current;
        }
        static const QRegularExpression param_name(QStringLiteral(R"((\w+)\s*(?:\[[^\]]*\])?\s*(?:=.*)?$)"));
        for (const QString& p : parts)
        {
            const QString trimmed = p.trimmed();
            if (trimmed == QLatin1String("void") || trimmed == QLatin1String("..."))
            {
                continue;
            }
            const QRegularExpressionMatch m = param_name.match(trimmed);
            if (m.hasMatch() && trimmed.contains(QLatin1Char(' ')))
            {
                doc << lead + tag + QStringLiteral("param ") + m.captured(1) + QLatin1Char(' ');
            }
        }
        // Return value (not for void, constructors or destructors).
        const QString head = declaration.left(open).simplified();
        const QString name = head.section(QLatin1Char(' '), -1);
        const QString return_type = head.left(head.size() - name.size()).trimmed();
        static const QRegularExpression specifiers(QStringLiteral(
            R"(\b(?:static|inline|virtual|explicit|constexpr|consteval|friend|extern|\[\[nodiscard\]\])\b)"));
        QString type = return_type;
        type.remove(specifiers);
        type = type.simplified();
        if (!type.isEmpty() && type != QLatin1String("void") && !name.startsWith(QLatin1Char('~')) &&
            !name.contains(QLatin1String("::~")))
        {
            doc << lead + tag + QStringLiteral("return ");
        }
    }
    if (!line_style)
    {
        doc << QStringLiteral(" */");
    }
    const int first_block = block.blockNumber();
    QTextCursor insert(block);
    insert.movePosition(QTextCursor::StartOfBlock);
    insert.beginEditBlock();
    for (const QString& l : doc)
    {
        insert.insertText(indent + l + QLatin1Char('\n'));
    }
    insert.endEditBlock();
    // Caret at the end of the summary line.
    QTextCursor caret(editor->document()->findBlockByNumber(first_block + (line_style ? 0 : 1)));
    caret.movePosition(QTextCursor::EndOfBlock);
    editor->setTextCursor(caret);
}

bool cpp_generate(c_code_editor* editor, e_cpp_generate kind, QString& error)
{
    const QString text = editor->toPlainText();
    const class_range_t range = find_class(text, editor->textCursor().position());
    if (range.name.isEmpty())
    {
        error = QObject::tr("Place the caret inside a class or struct");
        return false;
    }
    const QString& cls = range.name;
    const std::vector<member_t> members = class_members(text, range);
    QStringList lines;
    switch (kind)
    {
    case e_cpp_generate::constructor:
    {
        QStringList params;
        QStringList inits;
        for (const member_t& m : members)
        {
            const QString p = property_name(m.name);
            params << (is_trivial_type(m.type) ? m.type + QLatin1Char(' ') + p
                                               : QStringLiteral("const %1& %2").arg(m.type, p));
            inits << QStringLiteral("%1(%2)").arg(m.name, p);
        }
        if (members.empty())
        {
            const int body = cpp_codegen_t::load().special_body;
            lines << (body == 0   ? QStringLiteral("%1() = default;").arg(cls)
                      : body == 1 ? QStringLiteral("%1() {}").arg(cls)
                                  : QStringLiteral("%1();").arg(cls));
        }
        else
        {
            lines << QStringLiteral("%1(%2)").arg(cls, params.join(QStringLiteral(", ")));
            lines << QStringLiteral("    : %1").arg(inits.join(QStringLiteral(", ")));
            lines << QStringLiteral("{") << QStringLiteral("}");
        }
        break;
    }
    case e_cpp_generate::destructor:
    {
        const int body = cpp_codegen_t::load().special_body;
        lines << (body == 0   ? QStringLiteral("~%1() = default;").arg(cls)
                  : body == 1 ? QStringLiteral("~%1() {}").arg(cls)
                              : QStringLiteral("~%1();").arg(cls));
    }
    break;
    case e_cpp_generate::copy_move:
        lines << QStringLiteral("%1(const %1& other) = default;").arg(cls)
              << QStringLiteral("%1(%1&& other) noexcept = default;").arg(cls)
              << QStringLiteral("%1& operator=(const %1& other) = default;").arg(cls)
              << QStringLiteral("%1& operator=(%1&& other) noexcept = default;").arg(cls);
        break;
    case e_cpp_generate::getters_setters:
    {
        if (members.empty())
        {
            error = QObject::tr("No fields to generate getters and setters for");
            return false;
        }
        const cpp_codegen_t codegen = cpp_codegen_t::load();
        for (const member_t& m : members)
        {
            const QString property = property_name(m.name);
            const QString getter = accessor_name(codegen.getter_prefix, property, codegen.snake_case_accessors);
            const QString p =
                accessor_name(codegen.setter_prefix.isEmpty() ? QStringLiteral("set") : codegen.setter_prefix, property,
                              codegen.snake_case_accessors);
            const bool trivial = is_trivial_type(m.type);
            lines << (trivial ? QStringLiteral("[[nodiscard]] %1 %2() const").arg(m.type, getter)
                              : QStringLiteral("[[nodiscard]] const %1& %2() const").arg(m.type, getter))
                  << QStringLiteral("{") << QStringLiteral("    return %1;").arg(m.name) << QStringLiteral("}")
                  << QString();
            lines << (trivial ? QStringLiteral("void %1(%2 %3)").arg(p, m.type, property_name(m.name))
                              : QStringLiteral("void %1(const %2& %3)").arg(p, m.type, property_name(m.name)))
                  << QStringLiteral("{") << QStringLiteral("    %1 = %2;").arg(m.name, property_name(m.name))
                  << QStringLiteral("}") << QString();
        }
        lines.removeLast();
        break;
    }
    case e_cpp_generate::equality:
    {
        QStringList cmp;
        for (const member_t& m : members)
        {
            cmp << QStringLiteral("%1 == other.%1").arg(m.name);
        }
        lines << QStringLiteral("bool operator==(const %1& other) const").arg(cls) << QStringLiteral("{")
              << QStringLiteral("    return %1;")
                     .arg(cmp.isEmpty() ? QStringLiteral("true") : cmp.join(QStringLiteral("\n        && ")))
              << QStringLiteral("}") << QString() << QStringLiteral("bool operator!=(const %1& other) const").arg(cls)
              << QStringLiteral("{") << QStringLiteral("    return !(*this == other);") << QStringLiteral("}");
        break;
    }
    case e_cpp_generate::relational:
    {
        QStringList mine;
        QStringList theirs;
        for (const member_t& m : members)
        {
            mine << m.name;
            theirs << QStringLiteral("other.") + m.name;
        }
        lines << QStringLiteral("bool operator<(const %1& other) const").arg(cls) << QStringLiteral("{")
              << QStringLiteral("    return std::tie(%1) < std::tie(%2);")
                     .arg(mine.join(QStringLiteral(", ")), theirs.join(QStringLiteral(", ")))
              << QStringLiteral("}") << QString()
              << QStringLiteral("bool operator>(const %1& other) const { return other < *this; }").arg(cls)
              << QStringLiteral("bool operator<=(const %1& other) const { return !(other < *this); }").arg(cls)
              << QStringLiteral("bool operator>=(const %1& other) const { return !(*this < other); }").arg(cls);
        break;
    }
    case e_cpp_generate::stream:
    {
        QStringList parts;
        bool first = true;
        for (const member_t& m : members)
        {
            parts << QStringLiteral("<< \"%1%2: \" << obj.%3")
                         .arg(first ? QString() : QStringLiteral(" "), m.name, m.name);
            first = false;
        }
        lines << QStringLiteral("friend std::ostream& operator<<(std::ostream& os, const %1& obj)").arg(cls)
              << QStringLiteral("{")
              << QStringLiteral("    return os%1;")
                     .arg(parts.isEmpty() ? QString()
                                          : QLatin1Char('\n') + QStringLiteral("        ") +
                                                parts.join(QStringLiteral("\n        ")))
              << QStringLiteral("}");
        break;
    }
    case e_cpp_generate::swap:
    {
        lines << QStringLiteral("void swap(%1& other) noexcept").arg(cls) << QStringLiteral("{")
              << QStringLiteral("    using std::swap;");
        for (const member_t& m : members)
        {
            lines << QStringLiteral("    swap(%1, other.%1);").arg(m.name);
        }
        lines << QStringLiteral("}") << QString()
              << QStringLiteral("friend void swap(%1& lhs, %1& rhs) noexcept { lhs.swap(rhs); }").arg(cls);
        break;
    }
    case e_cpp_generate::hash:
    {
        // A std::hash specialisation goes after the class.
        QStringList body = { QString(),
                             QStringLiteral("template <>"),
                             QStringLiteral("struct std::hash<%1>").arg(cls),
                             QStringLiteral("{"),
                             QStringLiteral("    std::size_t operator()(const %1& value) const noexcept").arg(cls),
                             QStringLiteral("    {"),
                             QStringLiteral("        std::size_t seed = 0;") };
        for (const member_t& m : members)
        {
            body << QStringLiteral(
                        "        seed ^= std::hash<%1>{}(value.%2) + 0x9e3779b9 + (seed << 6) + (seed >> 2);")
                        .arg(m.type, m.name);
        }
        body << QStringLiteral("        return seed;") << QStringLiteral("    }") << QStringLiteral("};");
        int end = range.close;
        const int semicolon = static_cast<int>(text.indexOf(QLatin1Char(';'), end));
        if (semicolon >= 0)
        {
            end = semicolon;
        }
        QTextCursor cursor(editor->document());
        cursor.setPosition(qMin(end + 1, static_cast<int>(text.size())));
        cursor.movePosition(QTextCursor::EndOfBlock);
        cursor.insertText(body.join(QLatin1Char('\n')));
        editor->setTextCursor(cursor);
        return true;
    }
    case e_cpp_generate::definitions:
    case e_cpp_generate::missing_members:
    case e_cpp_generate::overriding:
        error = QObject::tr("Requires clangd");
        return false;
    }
    insert_block(editor, lines);
    return true;
}

} // namespace ts_ide
