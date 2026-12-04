/**
 * @file app/java_actions.cpp
 * @brief Text-based Java fallbacks: class and field detection, Generate code and class file lookup.
 */
#include "app/java_actions.h"

#include <algorithm>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextDocument>

namespace ts_ide
{

namespace
{

/**
 * @brief Replaces comments, string and character literals by spaces so that offsets stay valid.
 * @param text Source text.
 * @return Masked text of the same length.
 */
QString mask_java(const QString& text)
{
    QString out = text;
    const int n = text.size();
    int i = 0;
    while (i < n)
    {
        const QChar c = text[i];
        const QChar next = i + 1 < n ? text[i + 1] : QChar();
        if (c == QLatin1Char('/') && next == QLatin1Char('/'))
        {
            while (i < n && text[i] != QLatin1Char('\n'))
            {
                out[i++] = QLatin1Char(' ');
            }
        }
        else if (c == QLatin1Char('/') && next == QLatin1Char('*'))
        {
            while (i < n && !(text[i] == QLatin1Char('*') && i + 1 < n && text[i + 1] == QLatin1Char('/')))
            {
                if (text[i] != QLatin1Char('\n'))
                {
                    out[i] = QLatin1Char(' ');
                }
                ++i;
            }
            for (int k = 0; k < 2 && i < n; ++k)
            {
                out[i++] = QLatin1Char(' ');
            }
        }
        else if (c == QLatin1Char('"') || c == QLatin1Char('\''))
        {
            const bool block = c == QLatin1Char('"') && text.mid(i, 3) == QLatin1String("\"\"\"");
            const int open_len = block ? 3 : 1;
            for (int k = 0; k < open_len; ++k)
            {
                out[i++] = QLatin1Char(' ');
            }
            while (i < n)
            {
                if (text[i] == QLatin1Char('\\'))
                {
                    out[i++] = QLatin1Char(' ');
                    if (i < n)
                    {
                        out[i++] = QLatin1Char(' ');
                    }
                    continue;
                }
                if (block ? text.mid(i, 3) == QLatin1String("\"\"\"") : text[i] == c || text[i] == QLatin1Char('\n'))
                {
                    for (int k = 0; k < open_len && i < n; ++k)
                    {
                        out[i++] = QLatin1Char(' ');
                    }
                    break;
                }
                if (text[i] != QLatin1Char('\n'))
                {
                    out[i] = QLatin1Char(' ');
                }
                ++i;
            }
        }
        else
        {
            ++i;
        }
    }
    return out;
}

/**
 * @brief Returns the offset of the brace that closes the one at an offset, or -1.
 * @param masked Masked text.
 * @param open   Offset of an opening brace.
 * @return Offset of the matching closing brace.
 */
int match_brace(const QString& masked, int open)
{
    int depth = 0;
    for (int i = open; i < masked.size(); ++i)
    {
        if (masked[i] == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (masked[i] == QLatin1Char('}') && --depth == 0)
        {
            return i;
        }
    }
    return -1;
}

/**
 * @brief Splits a string on commas that are not nested in <>, () or [].
 * @param text Text.
 * @return Parts.
 */
QStringList split_top_level(const QString& text)
{
    QStringList parts;
    int depth = 0;
    int start = 0;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar c = text[i];
        if (c == QLatin1Char('<') || c == QLatin1Char('(') || c == QLatin1Char('['))
        {
            ++depth;
        }
        else if (c == QLatin1Char('>') || c == QLatin1Char(')') || c == QLatin1Char(']'))
        {
            --depth;
        }
        else if (c == QLatin1Char(',') && depth == 0)
        {
            parts << text.mid(start, i - start);
            start = i + 1;
        }
    }
    parts << text.mid(start);
    return parts;
}

/**
 * @brief Parses one field declaration statement ("private final int a = 1, b;") into fields.
 * @param statement Statement text without the semicolon, annotations removed.
 * @param out       Receives the fields.
 */
void parse_field_statement(const QString& statement, std::vector<java_field_t>& out)
{
    static const QSet<QString> modifiers = { "public",    "protected", "private",  "static", "final",
                                             "transient", "volatile",  "abstract", "sealed", "non-sealed" };
    QStringList declarators = split_top_level(statement);
    if (declarators.isEmpty())
    {
        return;
    }
    // The first declarator carries the modifiers and the type.
    QString first = declarators.first();
    const int eq = first.indexOf(QLatin1Char('='));
    if (eq >= 0)
    {
        first = first.left(eq);
    }
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    QStringList tokens = first.simplified().split(ws, Qt::SkipEmptyParts);
    java_field_t base;
    while (!tokens.isEmpty() && modifiers.contains(tokens.first()))
    {
        const QString m = tokens.takeFirst();
        base.is_static |= m == QLatin1String("static");
        base.is_final |= m == QLatin1String("final");
    }
    if (tokens.size() < 2)
    {
        return;
    }
    base.name = tokens.takeLast();
    base.type = tokens.join(QLatin1Char(' '));
    static const QRegularExpression ident(QStringLiteral("^[A-Za-z_$][\\w$]*$"));
    if (!ident.match(base.name).hasMatch())
    {
        return;
    }
    out.push_back(base);
    for (int k = 1; k < declarators.size(); ++k)
    {
        QString d = declarators[k];
        const int e = d.indexOf(QLatin1Char('='));
        d = (e >= 0 ? d.left(e) : d).trimmed();
        if (ident.match(d).hasMatch())
        {
            java_field_t f = base;
            f.name = d;
            out.push_back(f);
        }
    }
}

/**
 * @brief One member of a type body: a field statement, a method, an initializer, a nested type or enum constants.
 */
struct member_t
{
    int start = 0;               ///< Offset of the first character (annotations included).
    int end = 0;                 ///< Offset of the terminating ';' or '}'.
    QString head;                ///< Masked text before the body brace or the semicolon, annotations removed.
    bool body = false;           ///< Ends with a { } body.
    bool enum_constants = false; ///< The enum constant list.
};

/// Annotations, removed before members are classified.
const QRegularExpression& annotation_rx()
{
    static const QRegularExpression rx(QStringLiteral("@(?!interface\\b)[\\w.]+(\\s*\\([^)]*\\))?"));
    return rx;
}

/**
 * @brief Splits a type body into its direct members.
 * @param masked  Masked text.
 * @param open    Offset of the body's opening brace.
 * @param close   Offset of the body's closing brace.
 * @param is_enum The body belongs to an enum (it starts with the constants).
 * @return Members in source order.
 */
std::vector<member_t> split_members(const QString& masked, int open, int close, bool is_enum)
{
    std::vector<member_t> members;
    int start = open + 1;
    bool constants = is_enum;
    int paren = 0;
    auto first_char = [&masked](int from, int to)
    {
        while (from < to && masked[from].isSpace())
        {
            ++from;
        }
        return from;
    };
    for (int i = start; i < close; ++i)
    {
        const QChar c = masked[i];
        if (c == QLatin1Char('('))
        {
            ++paren;
        }
        else if (c == QLatin1Char(')'))
        {
            --paren;
        }
        else if (c == QLatin1Char('{') && paren == 0 && !constants)
        {
            const QString head = masked.mid(start, i - start);
            const int brace_close = match_brace(masked, i);
            if (brace_close < 0)
            {
                return members;
            }
            i = brace_close;
            // An array initializer like "int[] a = {1, 2};" continues up to the semicolon.
            if (head.contains(QLatin1Char('=')))
            {
                continue;
            }
            member_t m;
            m.start = first_char(start, i);
            m.end = brace_close;
            m.head = QString(head).remove(annotation_rx());
            m.body = true;
            members.push_back(m);
            start = i + 1;
        }
        else if (c == QLatin1Char('{') && constants)
        {
            // An enum constant with a body.
            const int brace_close = match_brace(masked, i);
            if (brace_close < 0)
            {
                return members;
            }
            i = brace_close;
        }
        else if ((c == QLatin1Char(';') || (constants && i + 1 == close)) && paren == 0)
        {
            const int end = c == QLatin1Char(';') ? i : i + 1;
            member_t m;
            m.start = first_char(start, end);
            m.end = i;
            m.head = masked.mid(start, end - start).remove(annotation_rx());
            m.enum_constants = constants;
            constants = false;
            start = i + 1;
            if (!m.head.trimmed().isEmpty())
            {
                members.push_back(m);
            }
        }
    }
    return members;
}

/**
 * @brief Collects fields and methods declared directly in a type body.
 * @param masked Masked text.
 * @param cls    Type whose body offsets are set; fields and methods are filled.
 */
void scan_members(const QString& masked, java_class_t& cls)
{
    static const QRegularExpression method_name(QStringLiteral("([A-Za-z_$][\\w$]*)\\s*\\($"));
    static const QRegularExpression type_decl(QStringLiteral("\\b(class|interface|enum|record)\\s+[A-Za-z_$]"));
    for (const member_t& m : split_members(masked, cls.body_open, cls.body_close, cls.kind == QLatin1String("enum")))
    {
        cls.member_spans.push_back({ m.start, m.end });
        if (m.enum_constants || type_decl.match(m.head).hasMatch())
        {
            continue;
        }
        const int eq = m.head.indexOf(QLatin1Char('='));
        const QString before_eq = eq >= 0 ? m.head.left(eq) : m.head;
        const int paren = before_eq.indexOf(QLatin1Char('('));
        if (paren >= 0)
        {
            const QRegularExpressionMatch match = method_name.match(before_eq.left(paren + 1).trimmed());
            if (match.hasMatch())
            {
                cls.methods << match.captured(1);
            }
            continue;
        }
        if (!m.body)
        {
            parse_field_statement(m.head.simplified(), cls.fields);
        }
    }
}

/**
 * @brief Returns whether a type is a Java primitive.
 * @param type Type text.
 * @return True for int, long, boolean ...
 */
bool is_primitive(const QString& type)
{
    static const QSet<QString> primitives = { "int", "long", "short", "byte", "char", "boolean", "float", "double" };
    return primitives.contains(type);
}

/**
 * @brief Upper-cases the first letter of a name.
 * @param name Name.
 * @return Capitalised name.
 */
QString capitalised(const QString& name)
{
    return name.isEmpty() ? name : name.left(1).toUpper() + name.mid(1);
}

/**
 * @brief Returns the indentation of the line that contains an offset.
 * @param text   Source text.
 * @param offset Offset.
 * @return Leading whitespace of that line.
 */
QString line_indent(const QString& text, int offset)
{
    const int line_start = text.lastIndexOf(QLatin1Char('\n'), offset - 1) + 1;
    int i = line_start;
    while (i < text.size() && (text[i] == QLatin1Char(' ') || text[i] == QLatin1Char('\t')))
    {
        ++i;
    }
    return text.mid(line_start, i - line_start);
}

} // namespace

bool java_enclosing_class(const QString& text, int offset, java_class_t& out)
{
    const QString masked = mask_java(text);
    static const QRegularExpression decl(QStringLiteral("\\b(class|interface|enum|record)\\s+([A-Za-z_$][\\w$]*)"));
    bool found = false;
    QRegularExpressionMatchIterator it = decl.globalMatch(masked);
    while (it.hasNext())
    {
        const QRegularExpressionMatch m = it.next();
        // Skip "Foo.class" literals.
        if (m.capturedStart(1) > 0 && masked[m.capturedStart(1) - 1] == QLatin1Char('.'))
        {
            continue;
        }
        const int open = masked.indexOf(QLatin1Char('{'), m.capturedEnd(2));
        if (open < 0)
        {
            continue;
        }
        const int close = match_brace(masked, open);
        if (close < 0 || offset <= open || offset > close)
        {
            continue;
        }
        // Later matches that still contain the offset are nested deeper.
        out = java_class_t();
        out.kind = m.captured(1);
        out.name = m.captured(2);
        out.body_open = open;
        out.body_close = close;
        found = true;
        if (out.kind == QLatin1String("record"))
        {
            const int p_open = masked.indexOf(QLatin1Char('('), m.capturedEnd(2));
            const int p_close = masked.indexOf(QLatin1Char(')'), p_open);
            if (p_open >= 0 && p_open < open && p_close > p_open)
            {
                for (const QString& component : split_top_level(masked.mid(p_open + 1, p_close - p_open - 1)))
                {
                    std::vector<java_field_t> fields;
                    parse_field_statement(QStringLiteral("final ") + component.simplified(), fields);
                    out.fields.insert(out.fields.end(), fields.begin(), fields.end());
                }
            }
        }
    }
    if (found)
    {
        scan_members(masked, out);
    }
    return found;
}

QString java_package(const QString& text)
{
    static const QRegularExpression package(QStringLiteral("^\\s*package\\s+([\\w.]+)\\s*;"),
                                            QRegularExpression::MultilineOption);
    return package.match(mask_java(text)).captured(1);
}

bool java_generate(QString& text, int offset, e_java_generate kind, QString& error, int& caret)
{
    java_class_t cls;
    if (!java_enclosing_class(text, offset, cls))
    {
        error = QObject::tr("Caret is not inside a Java class");
        return false;
    }
    std::vector<java_field_t> fields;
    for (const java_field_t& f : cls.fields)
    {
        if (!f.is_static)
        {
            fields.push_back(f);
        }
    }
    const QString outer = line_indent(text, cls.body_close);
    const QString in = outer + QStringLiteral("    ");
    const QString in2 = in + QStringLiteral("    ");
    QString code;
    auto has_method = [&cls](const QString& name) { return cls.methods.contains(name); };
    switch (kind)
    {
    case e_java_generate::constructor:
    {
        QStringList params;
        QString body;
        for (const java_field_t& f : fields)
        {
            params << f.type + QLatin1Char(' ') + f.name;
            body += in2 + QStringLiteral("this.%1 = %1;\n").arg(f.name);
        }
        code = in + QStringLiteral("public %1(%2) {\n").arg(cls.name, params.join(QStringLiteral(", "))) + body + in +
               QStringLiteral("}\n");
        break;
    }
    case e_java_generate::getter:
    case e_java_generate::setter:
    case e_java_generate::getter_and_setter:
    {
        const bool getters = kind != e_java_generate::setter;
        const bool setters = kind != e_java_generate::getter;
        for (const java_field_t& f : fields)
        {
            const QString prefix = f.type == QLatin1String("boolean") ? QStringLiteral("is") : QStringLiteral("get");
            const QString getter = prefix + capitalised(f.name);
            const QString setter = QStringLiteral("set") + capitalised(f.name);
            if (getters && !has_method(getter))
            {
                code += (code.isEmpty() ? QString() : QStringLiteral("\n")) + in +
                        QStringLiteral("public %1 %2() {\n").arg(f.type, getter) + in2 +
                        QStringLiteral("return %1;\n").arg(f.name) + in + QStringLiteral("}\n");
            }
            if (setters && !f.is_final && !has_method(setter))
            {
                code += (code.isEmpty() ? QString() : QStringLiteral("\n")) + in +
                        QStringLiteral("public void %1(%2 %3) {\n").arg(setter, f.type, f.name) + in2 +
                        QStringLiteral("this.%1 = %1;\n").arg(f.name) + in + QStringLiteral("}\n");
            }
        }
        if (code.isEmpty())
        {
            error = QObject::tr("No fields without getter/setter were found");
            return false;
        }
        break;
    }
    case e_java_generate::equals_hash_code:
    {
        if (has_method(QStringLiteral("equals")) || has_method(QStringLiteral("hashCode")))
        {
            error = QObject::tr("Methods \"boolean equals(Object)\" or \"int hashCode()\" are already defined for "
                                "class %1")
                        .arg(cls.name);
            return false;
        }
        const QString other = cls.name.left(1).toLower() + cls.name.mid(1);
        QStringList compares;
        QStringList hashed;
        for (const java_field_t& f : fields)
        {
            if (f.type == QLatin1String("float") || f.type == QLatin1String("double"))
            {
                compares << QStringLiteral("%1.compare(%2, %3.%2) == 0")
                                .arg(f.type == QLatin1String("float") ? QStringLiteral("Float")
                                                                      : QStringLiteral("Double"),
                                     f.name, other);
            }
            else if (is_primitive(f.type))
            {
                compares << QStringLiteral("%1 == %2.%1").arg(f.name, other);
            }
            else if (f.type.endsWith(QLatin1String("[]")))
            {
                compares << QStringLiteral("Arrays.equals(%1, %2.%1)").arg(f.name, other);
            }
            else
            {
                compares << QStringLiteral("Objects.equals(%1, %2.%1)").arg(f.name, other);
            }
            hashed << f.name;
        }
        code = in + QStringLiteral("@Override\n") + in + QStringLiteral("public boolean equals(Object o) {\n") + in2 +
               QStringLiteral("if (o == null || getClass() != o.getClass()) return false;\n");
        if (compares.isEmpty())
        {
            code += in2 + QStringLiteral("return true;\n");
        }
        else
        {
            code += in2 + QStringLiteral("%1 %2 = (%1) o;\n").arg(cls.name, other) + in2 + QStringLiteral("return ") +
                    compares.join(QStringLiteral(" && ")) + QStringLiteral(";\n");
        }
        code += in + QStringLiteral("}\n\n") + in + QStringLiteral("@Override\n") + in +
                QStringLiteral("public int hashCode() {\n") + in2 +
                QStringLiteral("return Objects.hash(%1);\n").arg(hashed.join(QStringLiteral(", "))) + in +
                QStringLiteral("}\n");
        break;
    }
    case e_java_generate::to_string:
    {
        if (has_method(QStringLiteral("toString")))
        {
            error = QObject::tr("Method \"String toString()\" is already defined for class %1").arg(cls.name);
            return false;
        }
        // The reference default template "String concat (+)".
        QString body = in2 + QStringLiteral("return \"%1{\" +\n").arg(cls.name);
        for (size_t k = 0; k < fields.size(); ++k)
        {
            const java_field_t& f = fields[k];
            const QString sep = k == 0 ? QString() : QStringLiteral(", ");
            if (f.type == QLatin1String("String"))
            {
                body += in2 + QStringLiteral("        \"%1%2='\" + %2 + '\\'' +\n").arg(sep, f.name);
            }
            else if (f.type.endsWith(QLatin1String("[]")))
            {
                body += in2 + QStringLiteral("        \"%1%2=\" + Arrays.toString(%2) +\n").arg(sep, f.name);
            }
            else
            {
                body += in2 + QStringLiteral("        \"%1%2=\" + %2 +\n").arg(sep, f.name);
            }
        }
        body += in2 + QStringLiteral("        '}';\n");
        code = in + QStringLiteral("@Override\n") + in + QStringLiteral("public String toString() {\n") + body + in +
               QStringLiteral("}\n");
        break;
    }
    }

    // The reference GenerateMembersUtil: code goes into the whitespace at the caret when the caret is between
    // members, otherwise after the member that contains the caret. It always starts on a line of its own.
    int anchor_end = cls.body_open;
    for (const std::pair<int, int>& span : cls.member_spans)
    {
        if (span.first < offset)
        {
            anchor_end = span.second;
        }
    }
    const bool inside_member =
        std::any_of(cls.member_spans.begin(), cls.member_spans.end(),
                    [offset](const std::pair<int, int>& s) { return offset > s.first && offset <= s.second; });
    int insert_at;
    if (!inside_member && offset > anchor_end && offset < cls.body_close &&
        text.mid(anchor_end + 1, offset - anchor_end - 1).trimmed().isEmpty() &&
        text.mid(offset, text.indexOf(QLatin1Char('\n'), offset) - offset).trimmed().isEmpty())
    {
        // Between members: use the caret's line.
        insert_at = text.lastIndexOf(QLatin1Char('\n'), offset - 1) + 1;
        if (insert_at <= anchor_end)
        {
            insert_at = offset;
        }
    }
    else
    {
        // Inside a member (or on a line that holds code): after the end of that member's line.
        const int line_end = text.indexOf(QLatin1Char('\n'), anchor_end);
        insert_at = line_end < 0 ? text.size() : line_end + 1;
        if (insert_at > cls.body_close)
        {
            insert_at = cls.body_close;
        }
    }
    QString insertion = code;
    if (insert_at > 0 && text[insert_at - 1] != QLatin1Char('\n'))
    {
        insertion = QStringLiteral("\n") + insertion;
    }
    // One blank line separates the code from the previous member, and from the next member if there is one.
    const QString before = text.left(insert_at);
    const bool after_open = before.trimmed().endsWith(QLatin1Char('{'));
    const bool blank_before = before.endsWith(QLatin1String("\n\n")) || before.trimmed().isEmpty();
    if (!after_open && !blank_before)
    {
        insertion = QStringLiteral("\n") + insertion;
    }
    const int next_line_end = text.indexOf(QLatin1Char('\n'), insert_at);
    const QString next_line = text.mid(insert_at, (next_line_end < 0 ? text.size() : next_line_end) - insert_at);
    const bool closes_class = insert_at == cls.body_close || next_line.trimmed().startsWith(QLatin1Char('}'));
    if (!closes_class && !next_line.trimmed().isEmpty())
    {
        insertion += QStringLiteral("\n");
    }
    if (insert_at == cls.body_close)
    {
        insertion += outer;
    }
    text.insert(insert_at, insertion);
    caret = insert_at + insertion.indexOf(code.trimmed());

    // Add the imports the generated code refers to.
    auto ensure_import = [&text, &caret](const QString& qualified)
    {
        if (text.contains(QStringLiteral("import ") + qualified + QLatin1Char(';')) ||
            text.contains(QStringLiteral("import ") + qualified.section(QLatin1Char('.'), 0, -2) +
                          QStringLiteral(".*;")))
        {
            return;
        }
        static const QRegularExpression anchor(QStringLiteral("^(import [^;]+;|package [^;]+;)[^\\n]*\\n"),
                                               QRegularExpression::MultilineOption);
        int at = 0;
        QRegularExpressionMatchIterator it = anchor.globalMatch(text);
        bool after_package_only = false;
        while (it.hasNext())
        {
            const QRegularExpressionMatch m = it.next();
            if (m.capturedStart() > caret)
            {
                break;
            }
            at = m.capturedEnd();
            after_package_only = m.captured(1).startsWith(QLatin1String("package"));
        }
        const QString line = (after_package_only ? QStringLiteral("\n") : QString()) + QStringLiteral("import ") +
                             qualified + QStringLiteral(";\n") + (at == 0 ? QStringLiteral("\n") : QString());
        text.insert(at, line);
        caret += line.size();
    };
    if (code.contains(QLatin1String("Objects.")))
    {
        ensure_import(QStringLiteral("java.util.Objects"));
    }
    if (code.contains(QLatin1String("Arrays.")))
    {
        ensure_import(QStringLiteral("java.util.Arrays"));
    }
    return true;
}

QString java_find_class_file(const QString& project_dir, const QString& qualified, qint64 newer_than_ms)
{
    const QString relative = QString(qualified).replace(QLatin1Char('.'), QLatin1Char('/')) + QStringLiteral(".class");
    const QStringList roots = { QStringLiteral("out/production"),
                                QStringLiteral("target/classes"),
                                QStringLiteral("target/test-classes"),
                                QStringLiteral("build/classes"),
                                QStringLiteral("out"),
                                QStringLiteral("bin") };
    for (const QString& root : roots)
    {
        const QString base = QDir(project_dir).filePath(root);
        if (!QFileInfo(base).isDir())
        {
            continue;
        }
        // Output folders nest per module or source set (out/production/<module>, build/classes/java/main).
        QDirIterator it(base, { QFileInfo(relative).fileName() }, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            const QString path = it.next();
            if (path.endsWith(QLatin1Char('/') + relative) &&
                (newer_than_ms == 0 || QFileInfo(path).lastModified().toMSecsSinceEpoch() >= newer_than_ms))
            {
                return path;
            }
        }
    }
    return {};
}

namespace
{

/**
 * @brief Converts an offset into a 0-based line and column.
 * @param text   Text.
 * @param offset Offset.
 * @param line   Receives the line.
 * @param column Receives the column.
 */
void line_column(const QString& text, int offset, int& line, int& column)
{
    line = static_cast<int>(text.left(offset).count(QLatin1Char('\n')));
    column = offset - (text.lastIndexOf(QLatin1Char('\n'), offset - 1) + 1);
}

/**
 * @brief Visibility from the modifiers of a declaration head.
 * @param head         Declaration text.
 * @param in_interface The member belongs to an interface (public by default).
 * @return Visibility.
 */
e_member_visibility visibility_of(const QString& head, bool in_interface)
{
    static const QRegularExpression pub(QStringLiteral("\\bpublic\\b"));
    static const QRegularExpression prot(QStringLiteral("\\bprotected\\b"));
    static const QRegularExpression priv(QStringLiteral("\\bprivate\\b"));
    if (pub.match(head).hasMatch() || in_interface)
    {
        return e_member_visibility::public_access;
    }
    if (prot.match(head).hasMatch())
    {
        return e_member_visibility::protected_access;
    }
    if (priv.match(head).hasMatch())
    {
        return e_member_visibility::private_access;
    }
    return e_member_visibility::package_access;
}

/**
 * @brief Builds the outline node of a type declaration and its members.
 * @param text      Source text.
 * @param masked    Masked text.
 * @param kind      "class", "interface", "enum", "record" or "@interface".
 * @param name      Type name.
 * @param name_at   Offset of the name.
 * @param head      Declaration head text (modifiers).
 * @param in_interface The type is nested in an interface.
 * @param open      Offset of the body brace.
 * @param close     Offset of the closing brace.
 * @return Node.
 */
structure_symbol_t outline_type(const QString& text, const QString& masked, const QString& kind, const QString& name,
                                int name_at, const QString& head, bool in_interface, int open, int close)
{
    static const QRegularExpression type_decl(
        QStringLiteral("\\b(@interface|class|interface|enum|record)\\s+([A-Za-z_$][\\w$]*)"));
    static const QRegularExpression method_name(QStringLiteral("([A-Za-z_$][\\w$]*)\\s*$"));
    structure_symbol_t node;
    node.name = name;
    node.kind = kind == QLatin1String("interface") || kind == QLatin1String("@interface") ? 11
                : kind == QLatin1String("enum")                                           ? 10
                                                                                          : 5;
    node.visibility = visibility_of(head, in_interface);
    line_column(text, name_at, node.line, node.column);
    node.start_line = node.line;
    int end_column = 0;
    line_column(text, close, node.end_line, end_column);
    const bool interface_body = node.kind == 11;
    for (const member_t& m : split_members(masked, open, close, kind == QLatin1String("enum")))
    {
        int start_line = 0;
        int start_column = 0;
        int end_line = 0;
        line_column(text, m.start, start_line, start_column);
        line_column(text, m.end, end_line, end_column);
        if (m.enum_constants)
        {
            int from = m.start;
            for (const QString& part : split_top_level(m.head))
            {
                static const QRegularExpression constant(QStringLiteral("^\\s*([A-Za-z_$][\\w$]*)"));
                const QRegularExpressionMatch c = constant.match(part);
                if (!c.hasMatch())
                {
                    continue;
                }
                structure_symbol_t e;
                e.name = c.captured(1);
                e.kind = 22;
                e.visibility = e_member_visibility::public_access;
                const int at =
                    masked.indexOf(QRegularExpression(QStringLiteral("\\b") + e.name + QStringLiteral("\\b")), from);
                from = qMax(from, at);
                line_column(text, at, e.line, e.column);
                e.start_line = e.end_line = e.line;
                node.children.push_back(e);
            }
            continue;
        }
        const QRegularExpressionMatch nested = type_decl.match(m.head);
        if (nested.hasMatch())
        {
            const int head_at = masked.indexOf(m.head.trimmed().left(1), m.start);
            const int nested_name_at = masked.indexOf(
                QRegularExpression(QStringLiteral("\\b") + QRegularExpression::escape(nested.captured(2)) +
                                   QStringLiteral("\\b")),
                qMax(m.start, head_at));
            int nested_open = masked.indexOf(QLatin1Char('{'), nested_name_at);
            if (nested.captured(1) == QLatin1String("record"))
            {
                const int params_close = masked.indexOf(QLatin1Char(')'), nested_name_at);
                nested_open = masked.indexOf(QLatin1Char('{'), params_close);
            }
            if (m.body && nested_open >= 0 && nested_open < m.end)
            {
                node.children.push_back(outline_type(text, masked, nested.captured(1), nested.captured(2),
                                                     nested_name_at, m.head.left(nested.capturedStart()),
                                                     interface_body, nested_open, m.end));
            }
            continue;
        }
        const int eq = m.head.indexOf(QLatin1Char('='));
        const QString before_eq = eq >= 0 ? m.head.left(eq) : m.head;
        const int paren = before_eq.indexOf(QLatin1Char('('));
        if (paren >= 0)
        {
            const QRegularExpressionMatch match = method_name.match(before_eq.left(paren));
            if (!match.hasMatch())
            {
                continue;
            }
            structure_symbol_t method;
            method.name = match.captured(1);
            const int params_close = before_eq.lastIndexOf(QLatin1Char(')'));
            QStringList param_types;
            for (const QString& param : split_top_level(before_eq.mid(paren + 1, params_close - paren - 1)))
            {
                QStringList tokens = param.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                tokens.removeAll(QStringLiteral("final"));
                if (tokens.size() >= 2)
                {
                    tokens.removeLast();
                    param_types << tokens.join(QLatin1Char(' '));
                }
            }
            QStringList prefix =
                before_eq.left(match.capturedStart(1)).simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            static const QSet<QString> modifiers = { "public",   "protected",    "private", "static",  "final",
                                                     "abstract", "synchronized", "native",  "default", "strictfp" };
            while (!prefix.isEmpty() && modifiers.contains(prefix.first()))
            {
                prefix.removeFirst();
            }
            // Generic method type parameters precede the return type.
            if (!prefix.isEmpty() && prefix.first().startsWith(QLatin1Char('<')))
            {
                prefix.removeFirst();
            }
            const bool constructor = method.name == name && prefix.isEmpty();
            method.kind = constructor ? 9 : 6;
            method.detail = QStringLiteral("(") + param_types.join(QStringLiteral(", ")) + QStringLiteral(")") +
                            (constructor || prefix.isEmpty() ? QString() : QStringLiteral(": ") + prefix.join(' '));
            method.visibility = visibility_of(before_eq.left(match.capturedStart(1)), interface_body);
            const int name_offset =
                masked.indexOf(QRegularExpression(QStringLiteral("\\b") + QRegularExpression::escape(method.name) +
                                                  QStringLiteral("\\s*\\(")),
                               m.start);
            line_column(text, name_offset >= 0 ? name_offset : m.start, method.line, method.column);
            method.start_line = start_line;
            method.end_line = end_line;
            node.children.push_back(method);
            continue;
        }
        if (m.body)
        {
            continue; // An initializer block.
        }
        std::vector<java_field_t> fields;
        parse_field_statement(m.head.simplified(), fields);
        int from = m.start;
        for (const java_field_t& f : fields)
        {
            structure_symbol_t field;
            field.name = f.name;
            field.kind = 8;
            field.detail = QStringLiteral(": ") + f.type;
            field.visibility = visibility_of(m.head, interface_body);
            const int at = masked.indexOf(
                QRegularExpression(QStringLiteral("\\b") + QRegularExpression::escape(f.name) + QStringLiteral("\\b")),
                from);
            from = qMax(from, at);
            line_column(text, at >= 0 ? at : m.start, field.line, field.column);
            field.start_line = start_line;
            field.end_line = end_line;
            node.children.push_back(field);
        }
    }
    return node;
}

} // namespace

std::vector<structure_symbol_t> java_outline(const QString& text)
{
    const QString masked = mask_java(text);
    std::vector<structure_symbol_t> roots;
    static const QRegularExpression type_decl(
        QStringLiteral("\\b(@interface|class|interface|enum|record)\\s+([A-Za-z_$][\\w$]*)"));
    int from = 0;
    while (from < masked.size())
    {
        const QRegularExpressionMatch m = type_decl.match(masked, from);
        if (!m.hasMatch())
        {
            break;
        }
        int open = masked.indexOf(QLatin1Char('{'), m.capturedEnd(2));
        if (m.captured(1) == QLatin1String("record"))
        {
            open = masked.indexOf(QLatin1Char('{'), masked.indexOf(QLatin1Char(')'), m.capturedEnd(2)));
        }
        const int close = open < 0 ? -1 : match_brace(masked, open);
        if (close < 0)
        {
            break;
        }
        const int line_start = masked.lastIndexOf(QLatin1Char(';'), m.capturedStart()) + 1;
        QString head = masked.mid(line_start, m.capturedStart() - line_start);
        head.remove(annotation_rx());
        roots.push_back(
            outline_type(text, masked, m.captured(1), m.captured(2), m.capturedStart(2), head, false, open, close));
        from = close + 1;
    }
    return roots;
}

bool java_test_at(const QTextDocument* document, int block, java_test_t* out)
{
    static const QRegularExpression test_annotation(
        QStringLiteral("@(org\\.junit\\.(jupiter\\.api\\.)?)?(Test|ParameterizedTest|RepeatedTest|TestFactory|"
                       "TestTemplate)\\b"));
    static const QRegularExpression method_decl(
        QStringLiteral("^\\s*(?:@\\w+(?:\\([^)]*\\))?\\s+)*(?:(?:public|protected|private|static|final|abstract)\\s+)*"
                       "(?:<[^>]*>\\s*)?[\\w<>\\[\\],.? ]+\\s+([A-Za-z_$][\\w$]*)\\s*\\("));
    static const QRegularExpression class_decl(QStringLiteral("\\bclass\\s+([A-Za-z_$][\\w$]*)"));
    const QTextBlock line = document->findBlockByNumber(block);
    if (!line.isValid())
    {
        return false;
    }
    const QString text = line.text();
    QString method;
    const QRegularExpressionMatch class_match = class_decl.match(text);
    if (class_match.hasMatch() && !text.trimmed().startsWith(QLatin1String("//")) &&
        !text.trimmed().startsWith(QLatin1Char('*')))
    {
        // A class with test methods (cheap check on the document first).
        if (document->find(test_annotation, line.position()).isNull())
        {
            return false;
        }
    }
    else
    {
        const QRegularExpressionMatch m = method_decl.match(text);
        if (!m.hasMatch() || m.captured(1) == QLatin1String("new") || m.captured(1) == QLatin1String("return"))
        {
            return false;
        }
        // The test annotation on this line or on the annotation lines above.
        bool annotated = test_annotation.match(text.left(m.capturedStart(1))).hasMatch();
        for (QTextBlock above = line.previous(); !annotated && above.isValid(); above = above.previous())
        {
            const QString t = above.text().trimmed();
            if (t.isEmpty() || t.startsWith(QLatin1String("//")))
            {
                continue;
            }
            if (!t.startsWith(QLatin1Char('@')) && !t.startsWith(QLatin1Char(')')) && !t.endsWith(QLatin1Char(',')))
            {
                break;
            }
            annotated = test_annotation.match(t).hasMatch();
        }
        if (!annotated)
        {
            return false;
        }
        method = m.captured(1);
    }
    if (out)
    {
        const QString all = document->toPlainText();
        java_class_t cls;
        const int offset = line.position() + (method.isEmpty() ? class_match.capturedEnd(1) : text.size());
        QString name = class_match.captured(1);
        if (java_enclosing_class(all, method.isEmpty() ? offset + 1 : offset, cls))
        {
            name = method.isEmpty() ? name : cls.name;
        }
        const QString package = java_package(all);
        out->qualified_class = package.isEmpty() ? name : package + QLatin1Char('.') + name;
        out->method = method;
    }
    return true;
}

std::vector<java_jdk_t> java_detect_jdks()
{
    QStringList homes;
    const QString java_home = qEnvironmentVariable("JAVA_HOME");
    if (!java_home.isEmpty())
    {
        homes << java_home;
    }
    for (const QString& root : { QStringLiteral("/usr/lib/jvm"), QDir::homePath() + QStringLiteral("/.jdks"),
                                 QDir::homePath() + QStringLiteral("/.sdkman/candidates/java"),
                                 QStringLiteral("/usr/java"), QStringLiteral("/opt") })
    {
        for (const QFileInfo& entry : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        {
            homes << entry.absoluteFilePath();
        }
    }
    const QString javac = QStandardPaths::findExecutable(QStringLiteral("javac"));
    if (!javac.isEmpty())
    {
        homes << QFileInfo(QFileInfo(javac).canonicalFilePath()).dir().absoluteFilePath(QStringLiteral(".."));
    }
    std::vector<java_jdk_t> jdks;
    QSet<QString> seen;
    for (const QString& home : homes)
    {
        const QString canonical = QFileInfo(home).canonicalFilePath();
        if (canonical.isEmpty() || seen.contains(canonical) ||
            !QFileInfo::exists(canonical + QStringLiteral("/bin/javac")))
        {
            continue;
        }
        seen.insert(canonical);
        java_jdk_t jdk;
        jdk.home = canonical;
        jdk.name = QFileInfo(canonical).fileName();
        QFile release(canonical + QStringLiteral("/release"));
        if (release.open(QIODevice::ReadOnly))
        {
            for (const QString& l : QString::fromUtf8(release.readAll()).split(QLatin1Char('\n')))
            {
                const QString value = l.section(QLatin1Char('='), 1).remove(QLatin1Char('"')).trimmed();
                if (l.startsWith(QLatin1String("JAVA_VERSION=")))
                {
                    jdk.version = value;
                }
                else if (l.startsWith(QLatin1String("IMPLEMENTOR=")))
                {
                    jdk.vendor = value;
                }
            }
        }
        jdks.push_back(jdk);
    }
    return jdks;
}

QString java_find_junit_console()
{
    const QStringList roots = { QDir::homePath() + QStringLiteral("/.m2/repository/org/junit/platform"),
                                QDir::homePath() +
                                    QStringLiteral("/.gradle/caches/modules-2/files-2.1/org.junit.platform"),
                                QStringLiteral("/usr/share/java") };
    for (const QString& root : roots)
    {
        if (!QFileInfo(root).isDir())
        {
            continue;
        }
        QDirIterator it(root, { QStringLiteral("junit-platform-console-standalone*.jar") }, QDir::Files,
                        QDirIterator::Subdirectories);
        if (it.hasNext())
        {
            return it.next();
        }
    }
    return {};
}

} // namespace ts_ide
