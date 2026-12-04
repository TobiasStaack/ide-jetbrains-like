/**
 * @file editor/cpp_editor_tools.cpp
 * @brief Surround With, Unwrap/Remove and live templates for C/C++ (the reference implements them on its own
 *        PSI; clangd has no equivalent, so they work on the text with a comment/string aware brace scan).
 */
#include "editor/cpp_editor_tools.h"
#include "editor/code_editor.h"
#include "editor/live_templates.h"
#include "widgets/list_popup.h"

#include <QApplication>
#include <QFileInfo>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns one indent step of the editor.
 * @param editor Editor.
 * @return Tab or spaces.
 */
QString indent_unit(const c_code_editor* editor)
{
    return editor->indent_uses_tabs() ? QStringLiteral("\t")
                                      : QString(qMax(1, editor->indent_size()), QLatin1Char(' '));
}

/**
 * @brief Returns the leading whitespace of a line.
 * @param line Line text.
 * @return Whitespace prefix.
 */
QString leading_ws(const QString& line)
{
    int i = 0;
    while (i < line.size() && (line.at(i) == QLatin1Char(' ') || line.at(i) == QLatin1Char('\t')))
    {
        ++i;
    }
    return line.left(i);
}

/**
 * @brief Copy of the text with comments, string and character literals blanked (newlines kept), so that
 *        braces can be matched without a parser.
 * @param text Document text.
 * @return Masked text of the same length.
 */
QString code_mask(const QString& text)
{
    QString out = text;
    enum
    {
        code,
        line_comment,
        block_comment,
        string,
        character
    } state = code;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar c = text.at(i);
        const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
        switch (state)
        {
        case code:
            if (c == QLatin1Char('/') && next == QLatin1Char('/'))
            {
                state = line_comment;
            }
            else if (c == QLatin1Char('/') && next == QLatin1Char('*'))
            {
                state = block_comment;
            }
            else if (c == QLatin1Char('"'))
            {
                state = string;
            }
            else if (c == QLatin1Char('\''))
            {
                state = character;
            }
            else
            {
                continue;
            }
            out[i] = QLatin1Char(' ');
            break;
        case line_comment:
            if (c == QLatin1Char('\n'))
            {
                state = code;
                continue;
            }
            out[i] = QLatin1Char(' ');
            break;
        case block_comment:
            if (c == QLatin1Char('*') && next == QLatin1Char('/'))
            {
                out[i] = QLatin1Char(' ');
                out[++i] = QLatin1Char(' ');
                state = code;
                continue;
            }
            if (c != QLatin1Char('\n'))
            {
                out[i] = QLatin1Char(' ');
            }
            break;
        case string:
        case character:
            if (c == QLatin1Char('\\') && i + 1 < text.size())
            {
                out[i] = QLatin1Char(' ');
                if (next != QLatin1Char('\n'))
                {
                    out[++i] = QLatin1Char(' ');
                }
                continue;
            }
            if ((state == string && c == QLatin1Char('"')) || (state == character && c == QLatin1Char('\'')) ||
                c == QLatin1Char('\n'))
            {
                state = code;
            }
            if (c != QLatin1Char('\n'))
            {
                out[i] = QLatin1Char(' ');
            }
            break;
        }
    }
    return out;
}

/**
 * @brief Finds the brace matching an opening brace in masked text.
 * @param mask Masked text.
 * @param open Position of '{'.
 * @return Position of the matching '}' or -1.
 */
int matching_close(const QString& mask, int open)
{
    int depth = 0;
    for (int i = open; i < mask.size(); ++i)
    {
        if (mask.at(i) == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (mask.at(i) == QLatin1Char('}') && --depth == 0)
        {
            return i;
        }
    }
    return -1;
}

/**
 * @brief Start of the line containing a position.
 */
int line_start(const QString& text, int pos)
{
    return text.lastIndexOf(QLatin1Char('\n'), pos - 1) + 1;
}

/**
 * @brief End of the line containing a position (index of '\n' or text size).
 */
int line_end(const QString& text, int pos)
{
    const int end = text.indexOf(QLatin1Char('\n'), pos);
    return end < 0 ? text.size() : end;
}

/**
 * @brief A braced statement around the caret.
 */
struct braced_t
{
    QString keyword;          ///< "if", "else", "for", "while", "do", "try", "catch", "switch" or "{}".
    int head = 0;             ///< Start of the header line.
    int open = 0;             ///< Position of '{'.
    int close = 0;            ///< Position of the matching '}'.
    int extent_end = 0;       ///< End of the whole statement (else/catch chain, do-while tail), at a line end.
    bool after_brace = false; ///< Header starts with "}" of a previous block ("} else {").
    QString indent;           ///< Indent of the header line.
};

/**
 * @brief Classifies the header in front of an opening brace.
 * @param text Document text.
 * @param mask Masked text.
 * @param open Position of '{'.
 * @param out  Filled statement.
 * @return False for function bodies, classes, namespaces, initialisers and lambdas.
 */
bool classify(const QString& text, const QString& mask, int open, braced_t& out)
{
    // Header text: the masked text from the previous statement boundary up to the brace.
    int start = open - 1;
    int parens = 0;
    for (; start >= 0; --start)
    {
        const QChar c = mask.at(start);
        if (c == QLatin1Char(')'))
        {
            ++parens;
        }
        else if (c == QLatin1Char('('))
        {
            --parens;
        }
        else if (parens == 0 && (c == QLatin1Char(';') || c == QLatin1Char('{') || c == QLatin1Char('}')))
        {
            break;
        }
    }
    QString header = mask.mid(start + 1, open - start - 1).simplified();
    out.after_brace = start >= 0 && mask.at(start) == QLatin1Char('}') &&
                      QRegularExpression(QStringLiteral("^(else|catch)\\b")).match(header).hasMatch();
    static const QRegularExpression keyword(QStringLiteral("^(if|else|for|while|do|try|catch|switch)\\b"));
    const QRegularExpressionMatch match = keyword.match(header);
    if (match.hasMatch())
    {
        out.keyword = match.captured(1);
    }
    else if (header.isEmpty())
    {
        out.keyword = QStringLiteral("{}");
    }
    else
    {
        return false;
    }
    const int header_pos =
        out.after_brace ? start : start + 1 + (mask.mid(start + 1).indexOf(QRegularExpression(QStringLiteral("\\S"))));
    out.head = line_start(text, header_pos);
    out.indent = leading_ws(text.mid(out.head, line_end(text, out.head) - out.head));
    out.open = open;
    out.close = matching_close(mask, open);
    if (out.close < 0)
    {
        return false;
    }
    // Statement extent: if/else and try/catch chains, the "while (...);" tail of do.
    int end = out.close;
    for (;;)
    {
        static const QRegularExpression chain(QStringLiteral("^\\s*(else|catch)\\b"));
        const QString rest = mask.mid(end + 1, 200);
        const QRegularExpressionMatch next = chain.match(rest);
        const bool wanted =
            next.hasMatch() && ((out.keyword == QLatin1String("if") && next.captured(1) == "else") ||
                                (out.keyword == QLatin1String("try") && next.captured(1) == "catch") ||
                                (out.keyword == QLatin1String("catch") && next.captured(1) == "catch") ||
                                (out.keyword == QLatin1String("else") && next.captured(1) == "else"));
        if (!wanted)
        {
            break;
        }
        const int brace = mask.indexOf(QLatin1Char('{'), end + 1);
        const int semicolon = mask.indexOf(QLatin1Char(';'), end + 1);
        if (brace < 0 || (semicolon >= 0 && semicolon < brace))
        {
            end = semicolon < 0 ? end : semicolon;
            break;
        }
        const int close = matching_close(mask, brace);
        if (close < 0)
        {
            break;
        }
        end = close;
    }
    if (out.keyword == QLatin1String("do"))
    {
        const int semicolon = mask.indexOf(QLatin1Char(';'), end);
        end = semicolon < 0 ? end : semicolon;
    }
    out.extent_end = line_end(text, end);
    return true;
}

/**
 * @brief Body lines of a block, with one indent step removed.
 * @param text   Document text.
 * @param block  Statement.
 * @param unit   Indent step.
 * @return Body text ending with '\n' (empty if the body is empty).
 */
QString dedented_body(const QString& text, const braced_t& block, const QString& unit)
{
    QStringList lines = text.mid(block.open + 1, block.close - block.open - 1).split(QLatin1Char('\n'));
    while (!lines.isEmpty() && lines.first().trimmed().isEmpty())
    {
        lines.removeFirst();
    }
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
    {
        lines.removeLast();
    }
    QString out;
    for (QString line : std::as_const(lines))
    {
        if (line.startsWith(unit))
        {
            line.remove(0, unit.size());
        }
        else if (line.startsWith(QLatin1Char('\t')))
        {
            line.remove(0, 1);
        }
        out += line + QLatin1Char('\n');
    }
    return out;
}

/**
 * @brief Replaces a range of the document in one undo step.
 * @param editor Editor.
 * @param from   Start.
 * @param to     End.
 * @param text   Replacement.
 */
void replace_range(c_code_editor* editor, int from, int to, const QString& text)
{
    QTextCursor cursor(editor->document());
    cursor.beginEditBlock();
    cursor.setPosition(from);
    cursor.setPosition(to, QTextCursor::KeepAnchor);
    cursor.insertText(text);
    cursor.endEditBlock();
    cursor.setPosition(from);
    editor->setTextCursor(cursor);
}

/**
 * @brief One tab stop of a running template: start/end cursors and the mirrors of the same variable.
 */
struct tab_stop_t
{
    QTextCursor start; ///< Keeps its position on insert, so typing at the start stays inside.
    QTextCursor end;   ///< Moves on insert.
    std::vector<std::pair<QTextCursor, QTextCursor>> mirrors; ///< Other occurrences of the variable.
};

/**
 * @brief Live template expansion and tab-stop navigation for one editor.
 */
class c_template_filter : public QObject
{
public:
    /**
     * @brief Creates the filter.
     * @param editor Editor.
     */
    explicit c_template_filter(c_code_editor* editor) : QObject(editor), m_editor(editor) {}

    /**
     * @brief Starts a tab-stop session.
     * @param stops    Variables in order.
     * @param end      Final caret.
     */
    void start(std::vector<tab_stop_t> stops, QTextCursor end)
    {
        m_stops = std::move(stops);
        m_end = end;
        m_index = -1;
        next();
    }

protected:
    /**
     * @brief Handles Tab / Enter / Escape.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if consumed.
     */
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched != m_editor || event->type() != QEvent::KeyPress)
        {
            return false;
        }
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->modifiers() & ~Qt::KeypadModifier & ~Qt::ShiftModifier)
        {
            return false;
        }
        const bool tab = key->key() == Qt::Key_Tab;
        if (active() && (tab || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !popup_open())
        {
            next();
            return true;
        }
        if (active() && key->key() == Qt::Key_Escape)
        {
            sync();
            m_stops.clear();
            return false;
        }
        if (tab && !active() && !popup_open() && !m_editor->textCursor().hasSelection())
        {
            const QTextCursor cursor = m_editor->textCursor();
            const QString before = cursor.block().text().left(cursor.positionInBlock());
            static const QRegularExpression word(QStringLiteral("([A-Za-z_][A-Za-z0-9_]*)$"));
            const QRegularExpressionMatch match = word.match(before);
            if (match.hasMatch())
            {
                // The templates of every group whose context matches the file (Settings | Editor | Live Templates).
                for (const live_template_t& entry : live_templates_for_file(m_editor->file_path(), false))
                {
                    if (entry.abbreviation == match.captured(1))
                    {
                        cpp_expand_template(m_editor, { entry.abbreviation, entry.description, entry.text },
                                            entry.abbreviation.size());
                        return true;
                    }
                }
            }
        }
        return false;
    }

private:
    c_code_editor* m_editor;         ///< Editor.
    std::vector<tab_stop_t> m_stops; ///< Variables of the running template.
    QTextCursor m_end;               ///< Final caret.
    int m_index = -1;                ///< Current variable.

    /**
     * @brief Tells whether a template session is running.
     */
    bool active() const { return !m_stops.empty(); }

    /**
     * @brief Tells whether a completion or list popup is open (it owns Tab/Enter then).
     */
    static bool popup_open()
    {
        if (QApplication::activePopupWidget())
        {
            return true;
        }
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            if (widget->isVisible() && QByteArray(widget->metaObject()->className()).contains("completion_popup"))
            {
                return true;
            }
        }
        return false;
    }

    /**
     * @brief Copies the current variable's text into its mirrors.
     */
    void sync()
    {
        if (m_index < 0 || m_index >= static_cast<int>(m_stops.size()))
        {
            return;
        }
        tab_stop_t& stop = m_stops[m_index];
        QTextCursor value(m_editor->document());
        value.setPosition(stop.start.position());
        value.setPosition(stop.end.position(), QTextCursor::KeepAnchor);
        const QString text = value.selectedText();
        QTextCursor edit(m_editor->document());
        edit.joinPreviousEditBlock();
        for (auto& [from, to] : stop.mirrors)
        {
            edit.setPosition(from.position());
            edit.setPosition(to.position(), QTextCursor::KeepAnchor);
            if (edit.selectedText() != text)
            {
                edit.insertText(text);
            }
        }
        edit.endEditBlock();
    }

    /**
     * @brief Moves to the next variable or ends the session at $END$.
     */
    void next()
    {
        sync();
        ++m_index;
        if (m_index >= static_cast<int>(m_stops.size()))
        {
            m_stops.clear();
            QTextCursor caret = m_editor->textCursor();
            caret.setPosition(m_end.position());
            m_editor->setTextCursor(caret);
            return;
        }
        QTextCursor caret = m_editor->textCursor();
        caret.setPosition(m_stops[m_index].start.position());
        caret.setPosition(m_stops[m_index].end.position(), QTextCursor::KeepAnchor);
        m_editor->setTextCursor(caret);
    }
};

/**
 * @brief Returns (and creates) the template filter of an editor.
 */
c_template_filter* template_filter(c_code_editor* editor)
{
    c_template_filter* filter = nullptr;
    for (QObject* child : editor->children())
    {
        filter = filter ? filter : dynamic_cast<c_template_filter*>(child);
    }
    if (!filter)
    {
        filter = new c_template_filter(editor);
        editor->installEventFilter(filter);
    }
    return filter;
}

} // namespace

const std::vector<cpp_live_template_t>& cpp_live_templates()
{
    // The reference C/C++ live templates (Settings | Editor | Live Templates | C/C++).
    static const std::vector<cpp_live_template_t> templates = []
    {
        std::vector<cpp_live_template_t> list {
            { "main", "main() function", "int main(int argc, char* argv[]) {\n\t$END$\n\treturn 0;\n}" },
            { "for", "for (...) loop", "for (int $I:i$ = 0; $I:i$ < $N:n$; ++$I:i$) {\n\t$END$\n}" },
            { "forr", "Reverse for (...) loop", "for (int $I:i$ = $N:n$ - 1; $I:i$ >= 0; --$I:i$) {\n\t$END$\n}" },
            { "foreach", "Range-based for loop", "for (auto& $ITEM:item$ : $CONTAINER:container$) {\n\t$END$\n}" },
            { "iter", "Iterate over a container with iterators",
              "for (auto $IT:it$ = $CONTAINER:container$.begin(); $IT:it$ != $CONTAINER:container$.end(); ++$IT:it$) "
              "{\n\t$END$\n}" },
            { "itit", "begin(), end() pair", "$CONTAINER:container$.begin(), $CONTAINER:container$.end()$END$" },
            { "while", "while (...) loop", "while ($CONDITION:true$) {\n\t$END$\n}" },
            { "do", "do ... while loop", "do {\n\t$END$\n} while ($CONDITION:true$);" },
            { "if", "if statement", "if ($CONDITION:true$) {\n\t$END$\n}" },
            { "ife", "if ... else statement", "if ($CONDITION:true$) {\n\t$END$\n} else {\n\t\n}" },
            { "else", "else block", "else {\n\t$END$\n}" },
            { "switch", "switch statement",
              "switch ($EXPRESSION:expression$) {\n\tcase "
              "$VALUE:0$:\n\t\t$END$\n\t\tbreak;\n\tdefault:\n\t\tbreak;\n}" },
            { "case", "case label", "case $VALUE:0$:\n\t$END$\n\tbreak;" },
            { "try", "try ... catch block", "try {\n\t$END$\n} catch ($EXCEPTION:const std::exception& e$) {\n\t\n}" },
            { "class", "Class declaration", "class $NAME:Name$ {\npublic:\n\t$END$\n};" },
            { "struct", "Struct declaration", "struct $NAME:Name$ {\n\t$END$\n};" },
            { "enum", "Enum declaration", "enum $NAME:Name$ {\n\t$END$\n};" },
            { "enumc", "Scoped enum declaration", "enum class $NAME:Name$ {\n\t$END$\n};" },
            { "union", "Union declaration", "union $NAME:Name$ {\n\t$END$\n};" },
            { "namespace", "Namespace declaration", "namespace $NAME:name$ {\n$END$\n} // namespace $NAME:name$" },
            { "lambda", "Lambda expression", "[$CAPTURE:&$]($PARAMS:$) {\n\t$END$\n}" },
            { "templ", "Template declaration", "template <typename $T:T$>$END$" },
            { "cout", "Print to std::cout", "std::cout << $EXPR:\"\"$$END$ << std::endl;" },
            { "cerr", "Print to std::cerr", "std::cerr << $EXPR:\"\"$$END$ << std::endl;" },
            { "cin", "Read from std::cin", "std::cin >> $VAR:value$;$END$" },
            { "inc", "#include <...>", "#include <$HEADER:header$>$END$" },
            { "incq", "#include \"...\"", "#include \"$HEADER:header.h$\"$END$" },
            { "ifdef", "#ifdef ... #endif", "#ifdef $MACRO:MACRO$\n$END$\n#endif // $MACRO:MACRO$" },
            { "ifndef", "#ifndef ... #endif", "#ifndef $MACRO:MACRO$\n$END$\n#endif // $MACRO:MACRO$" },
            { "once", "#pragma once", "#pragma once\n$END$" },
            { "guard", "Include guard",
              "#ifndef $GUARD:GUARD_H$\n#define $GUARD:GUARD_H$\n\n$END$\n\n#endif // $GUARD:GUARD_H$" },
            { "uptr", "std::unique_ptr", "std::unique_ptr<$TYPE:T$>$END$" },
            { "sptr", "std::shared_ptr", "std::shared_ptr<$TYPE:T$>$END$" },
            { "mkuptr", "std::make_unique", "std::make_unique<$TYPE:T$>($ARGS:$)$END$" },
            { "mksptr", "std::make_shared", "std::make_shared<$TYPE:T$>($ARGS:$)$END$" },
            { "sc", "static_cast", "static_cast<$TYPE:int$>($EXPR:value$)$END$" },
            { "rc", "reinterpret_cast", "reinterpret_cast<$TYPE:int$>($EXPR:value$)$END$" },
            { "dc", "dynamic_cast", "dynamic_cast<$TYPE:T*$>($EXPR:value$)$END$" },
            { "assert", "assert(...)", "assert($CONDITION:true$);$END$" },
        };
        std::sort(list.begin(), list.end(), [](const cpp_live_template_t& a, const cpp_live_template_t& b)
                  { return a.abbreviation < b.abbreviation; });
        return list;
    }();
    return templates;
}

void cpp_expand_template(c_code_editor* editor, const cpp_live_template_t& entry, int replace)
{
    QTextCursor cursor = editor->textCursor();
    const QString selection = cursor.selectedText().replace(QChar(0x2029), QLatin1Char('\n'));
    const QString indent = leading_ws(editor->document()->findBlock(cursor.selectionStart()).text());
    const QString unit = indent_unit(editor);
    // Expand variables: the first occurrence of each is a tab stop, later ones mirror it.
    QString out;
    struct var_t
    {
        QString name;
        int start;
        int length;
    };
    std::vector<var_t> vars;
    int end_offset = -1;
    const QString& text = entry.text;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\n'))
        {
            out += QLatin1Char('\n') + indent;
            continue;
        }
        if (c == QLatin1Char('\t'))
        {
            out += unit;
            continue;
        }
        const int close = c == QLatin1Char('$') ? text.indexOf(QLatin1Char('$'), i + 1) : -1;
        if (close < 0)
        {
            out += c;
            continue;
        }
        const QString spec = text.mid(i + 1, close - i - 1);
        i = close;
        if (spec == QLatin1String("SELECTION"))
        {
            out += selection;
            continue;
        }
        if (spec == QLatin1String("END"))
        {
            end_offset = out.size();
            continue;
        }
        const QString name = spec.section(QLatin1Char(':'), 0, 0);
        const QString value = spec.section(QLatin1Char(':'), 1);
        vars.push_back({ name, static_cast<int>(out.size()), static_cast<int>(value.size()) });
        out += value;
    }
    cursor.beginEditBlock();
    if (!cursor.hasSelection() && replace > 0)
    {
        cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, replace);
    }
    cursor.removeSelectedText();
    const int base = cursor.position();
    cursor.insertText(out);
    cursor.endEditBlock();
    auto make = [editor](int position, bool keep)
    {
        QTextCursor c(editor->document());
        c.setPosition(position);
        c.setKeepPositionOnInsert(keep);
        return c;
    };
    std::vector<tab_stop_t> stops;
    std::vector<QString> names;
    for (const var_t& var : vars)
    {
        const auto found = std::find(names.begin(), names.end(), var.name);
        if (found == names.end())
        {
            names.push_back(var.name);
            stops.push_back({ make(base + var.start, true), make(base + var.start + var.length, false), {} });
        }
        else
        {
            stops[found - names.begin()].mirrors.emplace_back(make(base + var.start, true),
                                                              make(base + var.start + var.length, false));
        }
    }
    template_filter(editor)->start(std::move(stops), make(base + (end_offset < 0 ? out.size() : end_offset), false));
}

const std::vector<cpp_live_template_t>& cpp_surround_templates()
{
    // Live templates that use $SELECTION$ (Code | Surround with Live Template).
    static const std::vector<cpp_live_template_t> templates {
        { "cb", "Surround with /* */ comment", "/* $SELECTION$ */$END$" },
        { "cast", "Surround with static_cast", "static_cast<$TYPE:int$>($SELECTION$)$END$" },
        { "par", "Surround with ( )", "($SELECTION$)$END$" },
        { "q", "Surround with quotes", "\"$SELECTION$\"$END$" },
        { "move", "Surround with std::move", "std::move($SELECTION$)$END$" },
        { "lambda", "Surround with a lambda", "[$CAPTURE:&$]() {\n\t$SELECTION$\n}$END$" },
        { "ns", "Surround with namespace", "namespace $NAME:name$ {\n$SELECTION$\n} // namespace $NAME:name$$END$" },
    };
    return templates;
}

void cpp_surround_with_live_template(c_code_editor* editor, QWidget* parent)
{
    if (!editor->textCursor().hasSelection())
    {
        QTextCursor line = editor->textCursor();
        line.movePosition(QTextCursor::StartOfBlock);
        line.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        editor->setTextCursor(line);
    }
    std::vector<list_popup_item_t> items;
    int number = 0;
    std::vector<cpp_live_template_t> available;
    for (const live_template_t& entry : live_templates_for_file(editor->file_path(), true))
    {
        available.push_back({ entry.abbreviation, entry.description, entry.text });
    }
    for (const cpp_live_template_t& entry : available)
    {
        list_popup_item_t item;
        item.text = QStringLiteral("%1. %2").arg(++number).arg(entry.abbreviation);
        item.hint = entry.description;
        QPointer<c_code_editor> target(editor);
        item.on_triggered = [target, entry]()
        {
            if (target)
            {
                target->setFocus();
                cpp_expand_template(target, entry, 0);
            }
        };
        items.push_back(std::move(item));
    }
    auto* popup = new c_list_popup(QObject::tr("Surround with Live Template"), std::move(items), false, parent);
    popup->show_at(editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
}

bool cpp_introduce(c_code_editor* editor, e_cpp_introduce kind, QWidget* parent, QString& error)
{
    QTextCursor cursor = editor->textCursor();
    const QString selected = cursor.selectedText().trimmed();
    if (selected.isEmpty() || selected.contains(QChar(0x2029)))
    {
        error = QObject::tr("Cannot perform refactoring.\nSelected block should represent an expression");
        return false;
    }
    const QString text = editor->toPlainText();
    const QString mask = code_mask(text);
    const int selection_start = cursor.selectionStart();
    // Start of the top-level declaration around the selection: after the last ';', '}' or preprocessor line at
    // depth 0.
    int boundary = 0;
    int depth = 0;
    int last_include_end = -1;
    for (int i = 0; i < selection_start; ++i)
    {
        const QChar c = mask.at(i);
        if (c == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (c == QLatin1Char('}'))
        {
            --depth;
            if (depth == 0)
            {
                boundary = i + 1;
            }
        }
        else if (c == QLatin1Char(';') && depth == 0)
        {
            boundary = i + 1;
        }
        else if (c == QLatin1Char('#') && (i == 0 || text.at(i - 1) == QLatin1Char('\n')))
        {
            boundary = line_end(text, i);
            if (text.mid(i, 8) == QLatin1String("#include") || text.mid(i, 7) == QLatin1String("#pragma"))
            {
                last_include_end = boundary;
            }
        }
    }
    static const char* titles[] = { QT_TRANSLATE_NOOP("cpp", "Introduce Constant"),
                                    QT_TRANSLATE_NOOP("cpp", "Introduce Typedef"),
                                    QT_TRANSLATE_NOOP("cpp", "Introduce Define") };
    static const char* defaults[] = { "value", "type", "VALUE" };
    const int index = static_cast<int>(kind);
    bool ok = false;
    const QString name = QInputDialog::getText(parent, QObject::tr(titles[index]), QObject::tr("Name:"),
                                               QLineEdit::Normal, QString::fromLatin1(defaults[index]), &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
    {
        return true;
    }
    QString declaration;
    int insert_at = 0;
    switch (kind)
    {
    case e_cpp_introduce::constant:
        declaration = QStringLiteral("static constexpr auto %1 = %2;\n").arg(name, selected);
        break;
    case e_cpp_introduce::type_alias:
        declaration = QStringLiteral("using %1 = %2;\n").arg(name, selected);
        break;
    case e_cpp_introduce::define:
        declaration = QStringLiteral("#define %1 %2\n").arg(name, selected);
        break;
    }
    if (kind == e_cpp_introduce::define)
    {
        insert_at = last_include_end < 0 ? 0 : qMin(static_cast<int>(text.size()), last_include_end + 1);
    }
    else
    {
        // The next non-empty line after the boundary.
        insert_at = boundary;
        while (insert_at < text.size() && text.at(insert_at).isSpace())
        {
            ++insert_at;
        }
        insert_at = line_start(text, insert_at);
    }
    const QString separator = kind == e_cpp_introduce::define ? QString() : QStringLiteral("\n");
    QTextCursor edit(editor->document());
    edit.beginEditBlock();
    edit.setPosition(cursor.selectionStart());
    edit.setPosition(cursor.selectionEnd(), QTextCursor::KeepAnchor);
    edit.insertText(name);
    edit.setPosition(insert_at);
    edit.insertText(declaration + separator);
    edit.endEditBlock();
    return true;
}

QString cpp_code_mask(const QString& text)
{
    return code_mask(text);
}

void cpp_install_live_templates(c_code_editor* editor)
{
    template_filter(editor);
}

void cpp_insert_live_template(c_code_editor* editor, QWidget* parent)
{
    const QTextCursor cursor = editor->textCursor();
    const QString before = cursor.block().text().left(cursor.positionInBlock());
    static const QRegularExpression word(QStringLiteral("([A-Za-z_][A-Za-z0-9_]*)$"));
    const QString prefix = cursor.hasSelection() ? QString() : word.match(before).captured(1);
    std::vector<list_popup_item_t> items;
    std::vector<cpp_live_template_t> available;
    for (const live_template_t& entry : live_templates_for_file(editor->file_path(), false))
    {
        available.push_back({ entry.abbreviation, entry.description, entry.text });
    }
    for (const cpp_live_template_t& entry : available)
    {
        if (!prefix.isEmpty() && entry.abbreviation == prefix)
        {
            cpp_expand_template(editor, entry, prefix.size());
            return;
        }
    }
    for (const cpp_live_template_t& entry : available)
    {
        if (!prefix.isEmpty() && !entry.abbreviation.startsWith(prefix))
        {
            continue;
        }
        list_popup_item_t item;
        item.text = entry.abbreviation;
        item.hint = entry.description;
        const int replace = prefix.size();
        QPointer<c_code_editor> target(editor);
        item.on_triggered = [target, entry, replace]()
        {
            if (target)
            {
                target->setFocus();
                cpp_expand_template(target, entry, replace);
            }
        };
        items.push_back(std::move(item));
    }
    if (items.empty())
    {
        return;
    }
    auto* popup = new c_list_popup(QString(), std::move(items), false, parent);
    popup->show_at(editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
}

void cpp_surround_with(c_code_editor* editor, QWidget* parent)
{
    // The reference C/C++ surrounders (CidrSurroundDescriptor): statements, braces, parentheses, preprocessor
    // conditionals and folding region comments. "$S$" is the caret after surrounding.
    struct surrounder_t
    {
        const char* text;
        const char* head;
        const char* tail;
        bool expression; ///< Wraps the selected text inline instead of whole lines.
    };
    static const surrounder_t surrounders[] = {
        { "if", "if ($S$) {", "}", false },
        { "if / else", "if ($S$) {", "} else {\n\n}", false },
        { "while", "while ($S$) {", "}", false },
        { "do / while", "do {", "} while ($S$);", false },
        { "for", "for ($S$) {", "}", false },
        { "try / catch", "try {", "} catch ($S$...) {\n\n}", false },
        { "{ }", "{", "}$S$", false },
        { "( )", "(", ")$S$", true },
        { "#if", "#if $S$", "#endif", false },
        { "#ifdef", "#ifdef $S$", "#endif", false },
        { "#ifndef", "#ifndef $S$", "#endif", false },
        { "<editor-fold...> Comments", "// <editor-fold desc=\"$S$Description\">", "// </editor-fold>", false },
        { "region...endregion Comments", "// region $S$Description", "// endregion", false },
    };
    std::vector<list_popup_item_t> items;
    int number = 0;
    for (const surrounder_t& s : surrounders)
    {
        list_popup_item_t item;
        ++number;
        item.text =
            (number <= 9 ? QStringLiteral("%1. ").arg(number) : QStringLiteral("%1. ").arg(QChar('A' + number - 10))) +
            QString::fromUtf8(s.text);
        QPointer<c_code_editor> target(editor);
        item.on_triggered = [target, s]()
        {
            if (!target)
            {
                return;
            }
            c_code_editor* ed = target;
            ed->setFocus();
            QTextCursor cursor = ed->textCursor();
            QString head = QString::fromUtf8(s.head);
            QString tail = QString::fromUtf8(s.tail);
            if (s.expression)
            {
                const QString selected = cursor.selectedText();
                QString text = head + selected + tail;
                const int caret = text.indexOf(QStringLiteral("$S$"));
                text.remove(caret, 3);
                const int start = cursor.selectionStart();
                cursor.insertText(text);
                cursor.setPosition(start + caret);
                ed->setTextCursor(cursor);
                return;
            }
            QTextDocument* document = ed->document();
            const QTextBlock first = document->findBlock(cursor.selectionStart());
            QTextBlock last = document->findBlock(cursor.selectionEnd());
            if (cursor.hasSelection() && last != first && cursor.selectionEnd() == last.position())
            {
                last = last.previous();
            }
            const int from = first.position();
            const int to = last.position() + last.length() - 1;
            QTextCursor range(document);
            range.setPosition(from);
            range.setPosition(to, QTextCursor::KeepAnchor);
            const QStringList lines = range.selectedText().split(QChar(0x2029));
            // Common indent of the non-empty lines becomes the indent of the new statement.
            QString indent;
            bool have = false;
            for (const QString& line : lines)
            {
                if (line.trimmed().isEmpty())
                {
                    continue;
                }
                const QString ws = leading_ws(line);
                if (!have || ws.size() < indent.size())
                {
                    indent = ws;
                    have = true;
                }
            }
            const bool preprocessor = head.startsWith(QLatin1Char('#'));
            const bool comment = head.startsWith(QLatin1String("//"));
            const QString unit = (preprocessor || comment) ? QString() : indent_unit(ed);
            const QString head_indent = preprocessor ? QString() : indent;
            QString text = head_indent + head + QLatin1Char('\n');
            for (const QString& line : lines)
            {
                text += (line.trimmed().isEmpty() ? QString() : unit + line) + QLatin1Char('\n');
            }
            tail.replace(QStringLiteral("\n\n"), QStringLiteral("\n") + indent + unit + QStringLiteral("\n") + indent);
            text += head_indent + tail;
            const int caret = text.indexOf(QStringLiteral("$S$"));
            text.remove(caret, 3);
            range.beginEditBlock();
            range.insertText(text);
            range.endEditBlock();
            range.setPosition(from + caret);
            ed->setTextCursor(range);
        };
        items.push_back(std::move(item));
    }
    auto* popup = new c_list_popup(QObject::tr("Surround With"), std::move(items), false, parent);
    popup->show_at(editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
}

bool cpp_unwrap_remove(c_code_editor* editor, QWidget* parent)
{
    const QString text = editor->toPlainText();
    const QString mask = code_mask(text);
    const int caret = editor->textCursor().position();
    const QString unit = indent_unit(editor);
    // Enclosing braces, innermost first; stops at the first function/class/namespace body.
    std::vector<braced_t> blocks;
    int depth = 0;
    for (int i = qMin(caret, static_cast<int>(mask.size())) - 1; i >= 0; --i)
    {
        if (mask.at(i) == QLatin1Char('}'))
        {
            ++depth;
        }
        else if (mask.at(i) == QLatin1Char('{'))
        {
            if (depth > 0)
            {
                --depth;
                continue;
            }
            braced_t block;
            if (!classify(text, mask, i, block))
            {
                break;
            }
            if (block.close >= caret)
            {
                blocks.push_back(block);
            }
        }
    }
    // A caret on the header line of a statement also targets it (the reference uses the element at the caret).
    {
        const int start = line_start(text, caret);
        const int end = line_end(text, caret);
        const int brace = mask.indexOf(QLatin1Char('{'), start);
        braced_t block;
        if (brace >= 0 && brace < end && brace >= caret && classify(text, mask, brace, block))
        {
            blocks.insert(blocks.begin(), block);
        }
    }
    if (blocks.empty())
    {
        return false;
    }
    std::vector<list_popup_item_t> items;
    QPointer<c_code_editor> target(editor);
    for (const braced_t& block : blocks)
    {
        const QString label = block.keyword == QLatin1String("{}") ? QStringLiteral("braces")
                                                                   : QStringLiteral("'%1...'").arg(block.keyword);
        // Unwrap: the body replaces the statement (else: the "}" of the if stays).
        if (block.keyword != QLatin1String("catch") && block.keyword != QLatin1String("switch"))
        {
            list_popup_item_t unwrap;
            unwrap.text = QObject::tr("Unwrap %1").arg(label);
            unwrap.on_triggered = [target, block, text, unit]()
            {
                if (!target)
                {
                    return;
                }
                QString body = dedented_body(text, block, unit);
                const int from = block.after_brace ? line_start(text, block.head) : block.head;
                QString replacement = block.after_brace ? block.indent + QStringLiteral("}\n") + body : body;
                if (replacement.endsWith(QLatin1Char('\n')))
                {
                    replacement.chop(1);
                }
                target->setFocus();
                replace_range(target, from, block.extent_end, replacement);
            };
            items.push_back(std::move(unwrap));
        }
        if (block.keyword != QLatin1String("{}"))
        {
            list_popup_item_t remove;
            remove.text = QObject::tr("Remove %1").arg(label);
            remove.on_triggered = [target, block, text]()
            {
                if (!target)
                {
                    return;
                }
                target->setFocus();
                if (block.after_brace)
                {
                    replace_range(target, block.head, block.extent_end, block.indent + QStringLiteral("}"));
                }
                else
                {
                    const int to = qMin(static_cast<int>(text.size()), block.extent_end + 1);
                    replace_range(target, block.head, to, QString());
                }
            };
            items.push_back(std::move(remove));
        }
    }
    auto* popup = new c_list_popup(QString(), std::move(items), false, parent);
    popup->show_at(editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
    return true;
}

} // namespace ts_ide
