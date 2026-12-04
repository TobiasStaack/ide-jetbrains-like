/**
 * @file editor/syntax_highlighter.cpp
 * @brief Implementation of c_syntax_highlighter.
 */
#include "editor/syntax_highlighter.h"
#include "core/theme.h"
#include "editor/editor_hooks.h"

#include <QFileInfo>
#include <QHash>

namespace ts_ide
{

/// Block state: inside a multi-line construct.
static constexpr int k_state_open = 1;
/// Block state: inside a documentation comment ("/**").
static constexpr int k_state_doc = 2;

/**
 * @brief Creates a character format with a foreground colour.
 * @param color Text colour.
 * @param bold  Bold weight.
 * @return The format.
 */
static QTextCharFormat make_format(const QColor& color, bool bold = false)
{
    QTextCharFormat format;
    format.setForeground(color);
    if (bold)
    {
        format.setFontWeight(QFont::Bold);
    }
    return format;
}

/**
 * @brief Builds an alternation regex "\b(?:a|b|c)\b" from a space separated word list.
 * @param words Space separated keywords.
 * @return Regex source.
 */
static QString word_pattern(const char* words)
{
    return QStringLiteral(R"(\b(?:%1)\b)")
        .arg(QString::fromLatin1(words).split(QLatin1Char(' '), Qt::SkipEmptyParts).join(QLatin1Char('|')));
}

c_syntax_highlighter::c_syntax_highlighter(QTextDocument* document, e_language language)
    : QSyntaxHighlighter(document), m_language(language)
{
    m_doc_tag_pattern = QRegularExpression(QStringLiteral(R"([@\\][a-zA-Z]+)"));
    const auto load_colours = [this]()
    {
        const palette_t& pal = get_palette();
        m_comment = make_format(pal.syn_comment);
        m_doc = make_format(pal.syn_doc);
        m_doc.setFontItalic(true);
        m_doc_tag = make_format(pal.syn_doc_tag);
        m_doc_tag.setFontItalic(true);
        m_string = make_format(pal.syn_string);
        m_rules.clear();
        build_rules();
    };
    load_colours();
    // The formats bake the palette colours in; rebuild them when the theme changes.
    connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, this,
            [this, load_colours]()
            {
                load_colours();
                rehighlight();
            });
}

e_language c_syntax_highlighter::detect_language(const QString& file_name)
{
    const QFileInfo info(file_name);
    const QString name = info.fileName();
    const QString suffix = info.suffix().toLower();
    static const QHash<QString, e_language> by_suffix = {
        { QStringLiteral("c"), e_language::cpp },          { QStringLiteral("cc"), e_language::cpp },
        { QStringLiteral("cpp"), e_language::cpp },        { QStringLiteral("cxx"), e_language::cpp },
        { QStringLiteral("h"), e_language::cpp },          { QStringLiteral("hh"), e_language::cpp },
        { QStringLiteral("hpp"), e_language::cpp },        { QStringLiteral("hxx"), e_language::cpp },
        { QStringLiteral("inl"), e_language::cpp },        { QStringLiteral("java"), e_language::java },
        { QStringLiteral("kt"), e_language::java },        { QStringLiteral("kts"), e_language::java },
        { QStringLiteral("gradle"), e_language::java },    { QStringLiteral("js"), e_language::javascript },
        { QStringLiteral("mjs"), e_language::javascript }, { QStringLiteral("cjs"), e_language::javascript },
        { QStringLiteral("jsx"), e_language::javascript }, { QStringLiteral("ts"), e_language::javascript },
        { QStringLiteral("tsx"), e_language::javascript }, { QStringLiteral("py"), e_language::python },
        { QStringLiteral("pyw"), e_language::python },     { QStringLiteral("go"), e_language::go },
        { QStringLiteral("rs"), e_language::rust },        { QStringLiteral("cs"), e_language::csharp },
        { QStringLiteral("sh"), e_language::shell },       { QStringLiteral("bash"), e_language::shell },
        { QStringLiteral("zsh"), e_language::shell },      { QStringLiteral("cmake"), e_language::cmake },
        { QStringLiteral("json"), e_language::json },      { QStringLiteral("md"), e_language::markdown },
        { QStringLiteral("xml"), e_language::xml },        { QStringLiteral("html"), e_language::xml },
        { QStringLiteral("htm"), e_language::xml },        { QStringLiteral("yml"), e_language::yaml },
        { QStringLiteral("yaml"), e_language::yaml },      { QStringLiteral("toml"), e_language::yaml },
        { QStringLiteral("mk"), e_language::makefile },    { QStringLiteral("sql"), e_language::sql },
        { QStringLiteral("ddl"), e_language::sql }
    };
    if (name == QLatin1String("CMakeLists.txt"))
    {
        return e_language::cmake;
    }
    if (name == QLatin1String("Makefile") || name == QLatin1String("makefile") || name == QLatin1String("GNUmakefile"))
    {
        return e_language::makefile;
    }
    return by_suffix.value(suffix, e_language::plain);
}

QString c_syntax_highlighter::line_comment_prefix(e_language language)
{
    switch (language)
    {
    case e_language::python:
    case e_language::shell:
    case e_language::cmake:
    case e_language::yaml:
    case e_language::makefile:
        return QStringLiteral("#");
    case e_language::sql:
        return QStringLiteral("--");
    case e_language::json:
    case e_language::markdown:
    case e_language::xml:
    case e_language::plain:
        return {};
    default:
        return QStringLiteral("//");
    }
}

QString c_syntax_highlighter::language_name(e_language language)
{
    switch (language)
    {
    case e_language::cpp:
        return QStringLiteral("C/C++");
    case e_language::java:
        return QStringLiteral("Java");
    case e_language::javascript:
        return QStringLiteral("JavaScript");
    case e_language::python:
        return QStringLiteral("Python");
    case e_language::go:
        return QStringLiteral("Go");
    case e_language::rust:
        return QStringLiteral("Rust");
    case e_language::csharp:
        return QStringLiteral("C#");
    case e_language::shell:
        return QStringLiteral("Shell Script");
    case e_language::cmake:
        return QStringLiteral("CMake");
    case e_language::json:
        return QStringLiteral("JSON");
    case e_language::markdown:
        return QStringLiteral("Markdown");
    case e_language::xml:
        return QStringLiteral("XML");
    case e_language::yaml:
        return QStringLiteral("YAML");
    case e_language::makefile:
        return QStringLiteral("Makefile");
    case e_language::sql:
        return QStringLiteral("SQL");
    case e_language::plain:
        break;
    }
    return QStringLiteral("Plain text");
}

void c_syntax_highlighter::build_rules()
{
    const palette_t& pal = get_palette();
    const QTextCharFormat keyword = make_format(pal.syn_keyword);
    const QTextCharFormat number = make_format(pal.syn_number);
    const QTextCharFormat annotation = make_format(pal.syn_preproc);
    auto add = [this](const QString& pattern, const QTextCharFormat& format, bool group = false)
    { m_rules.push_back({ QRegularExpression(pattern), format, group }); };
    const QString number_pattern =
        QStringLiteral(R"(\b(?:0[xX][0-9a-fA-F_']+|0[bB][01_']+|\d[\d_']*(?:\.\d+)?(?:[eE][+-]?\d+)?)[uUlLfFdD]*\b)");
    const QString dq_string = QStringLiteral(R"("(?:[^"\\]|\\.)*")");
    const QString sq_string = QStringLiteral(R"('(?:[^'\\]|\\.)*')");

    switch (m_language)
    {
    case e_language::cpp:
        add(word_pattern("alignas alignof auto bool break case catch char char8_t char16_t char32_t class concept "
                         "const consteval constexpr constinit const_cast continue co_await co_return co_yield "
                         "decltype default delete do double dynamic_cast else enum explicit export extern false "
                         "final float for friend goto if inline int long mutable namespace new noexcept nullptr "
                         "operator override private protected public register reinterpret_cast requires return "
                         "short signed sizeof static static_assert static_cast struct switch template this "
                         "thread_local throw true try typedef typeid typename union unsigned using virtual void "
                         "volatile wchar_t while signals slots emit"),
            keyword);
        add(number_pattern, number);
        add(QStringLiteral(R"(^\s*#\s*[a-z_]+)"), keyword);
        add(QStringLiteral(R"(^\s*#\s*include\s*(<[^>]*>))"), m_string, true);
        add(dq_string, m_string);
        add(QStringLiteral(R"('(?:[^'\\]|\\.)')"), m_string);
        add(QStringLiteral(R"(//.*$)"), m_comment);
        break;
    case e_language::java:
        add(word_pattern("abstract assert boolean break byte case catch char class const continue default do double "
                         "else enum extends final finally float for goto if implements import instanceof int "
                         "interface long native new package private protected public return short static strictfp "
                         "super switch synchronized this throw throws transient try void volatile while var record "
                         "sealed permits yield true false null fun val when object companion data suspend"),
            keyword);
        add(number_pattern, number);
        add(QStringLiteral(R"(@[A-Za-z_]\w*)"), annotation);
        add(dq_string, m_string);
        add(QStringLiteral(R"('(?:[^'\\]|\\.)')"), m_string);
        add(QStringLiteral(R"(//.*$)"), m_comment);
        break;
    case e_language::javascript:
        add(word_pattern("async await break case catch class const continue debugger default delete do else enum "
                         "export extends false finally for from function get if implements import in instanceof "
                         "interface let new null of package private protected public return set static super switch "
                         "this throw true try type typeof undefined var void while with yield as readonly keyof "
                         "declare namespace abstract any number string boolean never unknown"),
            keyword);
        add(number_pattern, number);
        add(dq_string, m_string);
        add(sq_string, m_string);
        add(QStringLiteral(R"(`(?:[^`\\]|\\.)*`)"), m_string);
        add(QStringLiteral(R"(//.*$)"), m_comment);
        break;
    case e_language::python:
        add(word_pattern("False None True and as assert async await break class continue def del elif else except "
                         "finally for from global if import in is lambda nonlocal not or pass raise return try while "
                         "with yield match case self print"),
            keyword);
        add(number_pattern, number);
        add(QStringLiteral(R"(^\s*@[\w.]+)"), annotation);
        add(QStringLiteral(R"([rbfuRBFU]?)") + dq_string, m_string);
        add(QStringLiteral(R"([rbfuRBFU]?)") + sq_string, m_string);
        add(QStringLiteral(R"(#.*$)"), m_comment);
        break;
    case e_language::go:
        add(word_pattern("break case chan const continue default defer else fallthrough for func go goto if import "
                         "interface map package range return select struct switch type var true false nil iota "
                         "string int int64 int32 uint byte rune float64 bool error any"),
            keyword);
        add(number_pattern, number);
        add(dq_string, m_string);
        add(QStringLiteral(R"(`[^`]*`)"), m_string);
        add(QStringLiteral(R"(//.*$)"), m_comment);
        break;
    case e_language::rust:
        add(word_pattern("as async await break const continue crate dyn else enum extern false fn for if impl in let "
                         "loop match mod move mut pub ref return self Self static struct super trait true type unsafe "
                         "use where while i8 i16 i32 i64 u8 u16 u32 u64 usize isize f32 f64 bool str String"),
            keyword);
        add(number_pattern, number);
        add(QStringLiteral(R"(\b\w+!)"), annotation);
        add(QStringLiteral(R"(#!?\[[^\]]*\])"), annotation);
        add(dq_string, m_string);
        add(QStringLiteral(R"(//.*$)"), m_comment);
        break;
    case e_language::csharp:
        add(word_pattern("abstract as base bool break byte case catch char checked class const continue decimal "
                         "default delegate do double else enum event explicit extern false finally fixed float for "
                         "foreach goto if implicit in int interface internal is lock long namespace new null object "
                         "operator out override params private protected public readonly ref return sbyte sealed "
                         "short sizeof static string struct switch this throw true try typeof uint ulong unchecked "
                         "unsafe ushort using var virtual void volatile while async await record"),
            keyword);
        add(number_pattern, number);
        add(dq_string, m_string);
        add(QStringLiteral(R"(//.*$)"), m_comment);
        break;
    case e_language::shell:
        add(word_pattern("if then else elif fi for while until do done case esac in function return local export "
                         "readonly echo exit source set unset shift"),
            keyword);
        add(QStringLiteral(R"(\$\{?[A-Za-z_0-9@#?*]+\}?)"), number);
        add(dq_string, m_string);
        add(sq_string, m_string);
        add(QStringLiteral(R"((?:^|\s)(#.*)$)"), m_comment, true);
        break;
    case e_language::cmake:
        add(QStringLiteral(R"(^\s*([A-Za-z_][A-Za-z0-9_]*)\s*\()"), keyword, true);
        add(QStringLiteral(R"(\b[A-Z][A-Z0-9_]{2,}\b)"), make_format(pal.syn_doc_tag));
        add(QStringLiteral(R"(\$\{[^}]*\})"), number);
        add(dq_string, m_string);
        add(QStringLiteral(R"(#.*$)"), m_comment);
        break;
    case e_language::makefile:
        add(QStringLiteral(R"(^([A-Za-z0-9_.%/-]+)\s*:)"), keyword, true);
        add(QStringLiteral(R"(\$[({][^)}]*[)}])"), number);
        add(QStringLiteral(R"(#.*$)"), m_comment);
        break;
    case e_language::json:
        add(word_pattern("true false null"), keyword);
        add(QStringLiteral(R"(-?\b\d+(?:\.\d+)?(?:[eE][+-]?\d+)?\b)"), number);
        add(dq_string, m_string);
        add(QStringLiteral(R"(("(?:[^"\\]|\\.)*")\s*:)"), make_format(QColor(0xc7, 0x7d, 0xbb)), true);
        break;
    case e_language::yaml:
        add(QStringLiteral(R"(^\s*-?\s*([\w.-]+)\s*[:=])"), keyword, true);
        add(QStringLiteral(R"(^\s*\[[^\]]+\])"), keyword);
        add(number_pattern, number);
        add(dq_string, m_string);
        add(sq_string, m_string);
        add(QStringLiteral(R"(#.*$)"), m_comment);
        break;
    case e_language::xml:
        add(QStringLiteral(R"(</?([\w:.-]+))"), keyword, true);
        add(QStringLiteral(R"(\b([\w:-]+)=)"), make_format(QColor(0xba, 0xba, 0xba)), true);
        add(dq_string, m_string);
        add(QStringLiteral(R"(<!--.*-->)"), m_comment);
        break;
    case e_language::markdown:
        add(QStringLiteral(R"(^#{1,6}\s.*$)"), make_format(pal.syn_keyword, true));
        add(QStringLiteral(R"(`[^`]*`)"), m_string);
        add(QStringLiteral(R"(\*\*[^*]+\*\*)"), make_format(pal.editor_text, true));
        add(QStringLiteral(R"(\[[^\]]*\]\([^)]*\))"), make_format(pal.link));
        add(QStringLiteral(R"(^\s*(?:[-*+]|\d+\.)\s)"), keyword);
        break;
    case e_language::sql:
    {
        // The reference SQL attributes (SQL_KEYWORD, SQL_TYPE, SQL_NUMBER, SQL_STRING, SQL_LINE_COMMENT) fall back to
        // the scheme's DEFAULT_* keys, so the palette's syntax colours apply. Keywords are case-insensitive.
        const QString sql_words = QStringLiteral(
            "select from where and or not in is null like ilike between exists as on join inner left right "
            "full outer cross natural using group by order having limit offset fetch first next rows only "
            "union all intersect except distinct insert into values update set delete merge returning create "
            "alter drop truncate rename table view index unique primary foreign key references constraint "
            "check default cascade restrict temporary temp if replace trigger before after instead of for "
            "each row begin end declare function procedure returns return language sequence schema database "
            "grant revoke commit rollback savepoint transaction with recursive case when then else asc desc "
            "nulls true false pragma explain analyze vacuum show describe use autoincrement collate escape "
            "over partition window filter lateral cast interval int integer bigint smallint tinyint serial "
            "bigserial real double precision float numeric decimal char varchar character varying text blob "
            "boolean bool date time timestamp timestamptz json jsonb uuid bytea ");
        m_rules.push_back(
            { QRegularExpression(QStringLiteral(R"(\b(?:%1)\b)")
                                     .arg(sql_words.simplified().replace(QLatin1Char(' '), QLatin1Char('|'))),
                                 QRegularExpression::CaseInsensitiveOption),
              keyword, false });
        add(number_pattern, number);
        add(sq_string, m_string);
        add(QStringLiteral(R"(--.*$)"), m_comment);
        break;
    }
    case e_language::plain:
        break;
    }
}

void c_syntax_highlighter::highlightBlock(const QString& text)
{
    for (const highlight_rule_t& rule : m_rules)
    {
        auto it = rule.pattern.globalMatch(text);
        while (it.hasNext())
        {
            const QRegularExpressionMatch match = it.next();
            const int group = rule.use_group && match.lastCapturedIndex() >= 1 ? 1 : 0;
            setFormat(static_cast<int>(match.capturedStart(group)), static_cast<int>(match.capturedLength(group)),
                      rule.format);
        }
    }

    setCurrentBlockState(0);
    switch (m_language)
    {
    case e_language::cpp:
    case e_language::java:
    case e_language::javascript:
    case e_language::go:
    case e_language::rust:
    case e_language::csharp:
    case e_language::sql:
        highlight_multiline(text, QStringLiteral("/*"), QStringLiteral("*/"));
        break;
    case e_language::python:
        highlight_multiline(text, QStringLiteral("\"\"\""), QStringLiteral("\"\"\""));
        break;
    case e_language::xml:
    case e_language::markdown:
        highlight_multiline(text, QStringLiteral("<!--"), QStringLiteral("-->"));
        break;
    default:
        break;
    }
    // Inline hints: widen the character before each hint so the text leaves room for it.
    if (editor_hooks_t::inline_hint_gaps)
    {
        for (const QPair<int, int>& gap : editor_hooks_t::inline_hint_gaps(document(), currentBlock()))
        {
            if (gap.first > 0 && gap.first <= text.size())
            {
                QTextCharFormat spaced = format(gap.first - 1);
                spaced.setFontLetterSpacingType(QFont::AbsoluteSpacing);
                spaced.setFontLetterSpacing(gap.second);
                setFormat(gap.first - 1, 1, spaced);
            }
        }
    }
}

void c_syntax_highlighter::highlight_multiline(const QString& text, const QString& begin, const QString& end)
{
    const bool python = m_language == e_language::python;
    const QString line_prefix = line_comment_prefix(m_language);
    int state = previousBlockState() > 0 ? previousBlockState() : 0;
    int start = 0;
    bool continued = state != 0;

    if (!continued)
    {
        start = static_cast<int>(text.indexOf(begin));
        const int line_comment = line_prefix.isEmpty() ? -1 : static_cast<int>(text.indexOf(line_prefix));
        if (line_comment >= 0 && line_comment < start)
        {
            start = -1;
        }
        if (start >= 0)
        {
            state = !python && text.mid(start, 3) == QLatin1String("/**") ? k_state_doc : k_state_open;
        }
    }

    while (start >= 0)
    {
        const int search_from = continued ? start : start + static_cast<int>(begin.length());
        const int stop = static_cast<int>(text.indexOf(end, search_from));
        int length = 0;
        if (stop < 0)
        {
            setCurrentBlockState(state);
            length = static_cast<int>(text.length()) - start;
        }
        else
        {
            length = stop - start + static_cast<int>(end.length());
        }

        setFormat(start, length, python ? m_string : state == k_state_doc ? m_doc : m_comment);
        if (state == k_state_doc)
        {
            auto it = m_doc_tag_pattern.globalMatch(text.mid(start, length));
            while (it.hasNext())
            {
                const QRegularExpressionMatch match = it.next();
                setFormat(start + static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()),
                          m_doc_tag);
            }
        }

        if (stop < 0)
        {
            break;
        }
        continued = false;
        start = static_cast<int>(text.indexOf(begin, stop + end.length()));
        if (start >= 0)
        {
            state = !python && text.mid(start, 3) == QLatin1String("/**") ? k_state_doc : k_state_open;
        }
    }
}

} // namespace ts_ide
