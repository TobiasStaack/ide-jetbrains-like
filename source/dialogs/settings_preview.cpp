/**
 * @file dialogs/settings_preview.cpp
 * @brief Implementation of the live Settings previews.
 */
#include "dialogs/settings_preview.h"
#include "core/theme.h"
#include "editor/editor_options.h"

#include <QPainter>
#include <QPlainTextDocumentLayout>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>

#include <algorithm>
#include <vector>

namespace ts_ide::preview
{

// ---------------------------------------------------------------------------------------------------------------
// Schemes
// ---------------------------------------------------------------------------------------------------------------

namespace
{

attr_style_t mk(const QColor& c, bool bold = false, bool italic = false)
{
    attr_style_t a;
    a.fg = c;
    a.bold = bold;
    a.italic = italic;
    return a;
}

QString scheme_key(const QString& name)
{
    return QStringLiteral("editor_stored/scheme_attrs/") + QString(name).replace(QLatin1Char('/'), QLatin1Char('_'));
}

} // namespace

QStringList scheme_t::names()
{
    return { QStringLiteral("Islands Dark"), QStringLiteral("Classic Light"), QStringLiteral("Darcula"),
             QStringLiteral("High contrast"), QStringLiteral("Light") };
}

bool scheme_t::light() const
{
    return bg.lightness() > 128;
}

scheme_t scheme_t::named(const QString& raw)
{
    // Combo texts may carry a suffix ("Islands Dark  (Theme default)").
    QString name = raw.section(QStringLiteral("  "), 0, 0).trimmed();
    scheme_t s;
    const palette_t& pal = get_palette();
    if (name == QLatin1String("Darcula"))
    {
        s.bg = QColor(0x2B, 0x2B, 0x2B);
        s.fg = QColor(0xA9, 0xB7, 0xC6);
        s.caret_line = QColor(0x32, 0x32, 0x32);
        s.selection = QColor(0x21, 0x42, 0x83);
        s.line_number = QColor(0x60, 0x63, 0x66);
        s.changed_line = QColor(0x29, 0x44, 0x36);
        s.focus = QColor(0x52, 0x50, 0x3A);
        s.attrs = {
            { QStringLiteral("line_comment"), mk(QColor(0x80, 0x80, 0x80)) },
            { QStringLiteral("block_comment"), mk(QColor(0x80, 0x80, 0x80)) },
            { QStringLiteral("doc_comment"), mk(QColor(0x62, 0x97, 0x55), false, true) },
            { QStringLiteral("doc_tag"), mk(QColor(0x62, 0x97, 0x55), true, true) },
            { QStringLiteral("keyword"), mk(QColor(0xCC, 0x78, 0x32)) },
            { QStringLiteral("number"), mk(QColor(0x68, 0x97, 0xBB)) },
            { QStringLiteral("string"), mk(QColor(0x6A, 0x87, 0x59)) },
            { QStringLiteral("directive"), mk(QColor(0xBB, 0xB5, 0x29)) },
            { QStringLiteral("macro"), mk(QColor(0x90, 0x8B, 0x25)) },
            { QStringLiteral("function_decl"), mk(QColor(0xFF, 0xC6, 0x6D)) },
            { QStringLiteral("function_call"), mk(QColor(0xA9, 0xB7, 0xC6)) },
            { QStringLiteral("class"), mk(QColor(0xB5, 0xB6, 0xE3)) },
            { QStringLiteral("local_variable"), mk(QColor(0xA9, 0xB7, 0xC6)) },
            { QStringLiteral("parameter"), mk(QColor(0xA9, 0xB7, 0xC6)) },
            { QStringLiteral("operator"), mk(QColor(0xA9, 0xB7, 0xC6)) },
            { QStringLiteral("cmake_command"), mk(QColor(0xFF, 0xC6, 0x6D)) },
            { QStringLiteral("cmake_variable"), mk(QColor(0x98, 0x76, 0xAA)) },
        };
    }
    else if (name == QLatin1String("High contrast"))
    {
        s.bg = QColor(0, 0, 0);
        s.fg = QColor(0xFF, 0xFF, 0xFF);
        s.caret_line = QColor(0x1A, 0x1A, 0x1A);
        s.selection = QColor(0x00, 0x4F, 0xC6);
        s.line_number = QColor(0xC0, 0xC0, 0xC0);
        s.changed_line = QColor(0x00, 0x3D, 0x1A);
        s.focus = QColor(0x5A, 0x4A, 0x00);
        s.attrs = {
            { QStringLiteral("line_comment"), mk(QColor(0x00, 0xB3, 0x00)) },
            { QStringLiteral("block_comment"), mk(QColor(0x00, 0xB3, 0x00)) },
            { QStringLiteral("doc_comment"), mk(QColor(0x00, 0xB3, 0x00), false, true) },
            { QStringLiteral("doc_tag"), mk(QColor(0x00, 0xB3, 0x00), true) },
            { QStringLiteral("keyword"), mk(QColor(0x00, 0x97, 0xF2), true) },
            { QStringLiteral("number"), mk(QColor(0xFF, 0x80, 0x00)) },
            { QStringLiteral("string"), mk(QColor(0xFF, 0xD7, 0x00)) },
            { QStringLiteral("directive"), mk(QColor(0xFF, 0x80, 0xFF)) },
            { QStringLiteral("macro"), mk(QColor(0xFF, 0x80, 0xFF)) },
            { QStringLiteral("function_decl"), mk(QColor(0x00, 0xFF, 0xFF)) },
            { QStringLiteral("function_call"), mk(QColor(0xFF, 0xFF, 0xFF)) },
            { QStringLiteral("class"), mk(QColor(0x80, 0xFF, 0x80)) },
            { QStringLiteral("local_variable"), mk(QColor(0xFF, 0xFF, 0xFF)) },
            { QStringLiteral("parameter"), mk(QColor(0xFF, 0xFF, 0xFF)) },
            { QStringLiteral("operator"), mk(QColor(0xFF, 0xFF, 0xFF)) },
            { QStringLiteral("cmake_command"), mk(QColor(0x00, 0xFF, 0xFF)) },
            { QStringLiteral("cmake_variable"), mk(QColor(0xFF, 0x80, 0xFF)) },
        };
    }
    else if (name == QLatin1String("Classic Light") || name == QLatin1String("Light"))
    {
        const bool classic = name == QLatin1String("Classic Light");
        s.bg = QColor(0xFF, 0xFF, 0xFF);
        s.fg = QColor(0x08, 0x08, 0x08);
        s.caret_line = classic ? QColor(0xFF, 0xFF, 0xD7) : QColor(0xF5, 0xF8, 0xFE);
        s.selection = QColor(0xA6, 0xD2, 0xFF);
        s.line_number = QColor(0xAE, 0xB3, 0xC2);
        s.changed_line = QColor(0xE3, 0xF0, 0xE6);
        s.focus = QColor(0xFF, 0xF1, 0xAE);
        s.attrs = {
            { QStringLiteral("line_comment"), mk(QColor(0x8C, 0x8C, 0x8C), false, true) },
            { QStringLiteral("block_comment"), mk(QColor(0x8C, 0x8C, 0x8C), false, true) },
            { QStringLiteral("doc_comment"), mk(QColor(0x8C, 0x8C, 0x8C), false, true) },
            { QStringLiteral("doc_tag"), mk(QColor(0x8C, 0x8C, 0x8C), true, true) },
            { QStringLiteral("keyword"), mk(QColor(0x00, 0x33, 0xB3), classic) },
            { QStringLiteral("number"), mk(QColor(0x17, 0x50, 0xEB)) },
            { QStringLiteral("string"), mk(QColor(0x06, 0x7D, 0x17), classic) },
            { QStringLiteral("directive"), mk(QColor(0x9E, 0x88, 0x0D)) },
            { QStringLiteral("macro"), mk(QColor(0x1F, 0x54, 0x2E)) },
            { QStringLiteral("function_decl"), mk(QColor(0x00, 0x62, 0x7A)) },
            { QStringLiteral("function_call"), mk(QColor(0x08, 0x08, 0x08)) },
            { QStringLiteral("class"), mk(QColor(0x00, 0x00, 0x00)) },
            { QStringLiteral("local_variable"), mk(QColor(0x08, 0x08, 0x08)) },
            { QStringLiteral("parameter"), mk(QColor(0x08, 0x08, 0x08)) },
            { QStringLiteral("operator"), mk(QColor(0x08, 0x08, 0x08)) },
            { QStringLiteral("cmake_command"), mk(QColor(0x00, 0x62, 0x7A)) },
            { QStringLiteral("cmake_variable"), mk(QColor(0x87, 0x10, 0x94)) },
        };
    }
    else
    {
        name = QStringLiteral("Islands Dark");
        s.bg = pal.island_bg;
        s.fg = pal.editor_text;
        s.caret_line = pal.current_line;
        s.selection = pal.text_selection;
        s.line_number = pal.line_number;
        s.changed_line = QColor(0x22, 0x37, 0x2B);
        s.focus = QColor(0x4A, 0x45, 0x2A);
        s.attrs = {
            { QStringLiteral("line_comment"), mk(pal.syn_comment) },
            { QStringLiteral("block_comment"), mk(pal.syn_comment) },
            { QStringLiteral("doc_comment"), mk(pal.syn_doc, false, true) },
            { QStringLiteral("doc_tag"), mk(pal.syn_doc_tag, false, true) },
            { QStringLiteral("keyword"), mk(pal.syn_keyword) },
            { QStringLiteral("number"), mk(pal.syn_number) },
            { QStringLiteral("string"), mk(pal.syn_string) },
            { QStringLiteral("directive"), mk(pal.syn_preproc) },
            { QStringLiteral("macro"), mk(pal.syn_macro) },
            { QStringLiteral("function_decl"), mk(pal.syn_function) },
            { QStringLiteral("function_call"), mk(pal.editor_text) },
            { QStringLiteral("class"), mk(QColor(0xB5, 0xB6, 0xE3)) },
            { QStringLiteral("local_variable"), mk(pal.editor_text) },
            { QStringLiteral("parameter"), mk(pal.editor_text) },
            { QStringLiteral("operator"), mk(pal.editor_text) },
            { QStringLiteral("cmake_command"), mk(pal.syn_function) },
            { QStringLiteral("cmake_variable"), mk(QColor(0xC7, 0x7D, 0xBB)) },
        };
    }
    s.name = name;
    attr_style_t inlay;
    inlay.fg = s.light() ? QColor(0x80, 0x80, 0x80) : QColor(0x86, 0x8A, 0x91);
    inlay.bg = s.light() ? QColor(0xEB, 0xEC, 0xF0) : QColor(0x2B, 0x2D, 0x30);
    s.attrs.insert(QStringLiteral("inlay"), inlay);
    s.attrs.insert(QStringLiteral("brace"), mk(s.fg));
    s.attrs.insert(QStringLiteral("identifier"), mk(s.fg));
    return s;
}

QFont font_t::font() const
{
    editor_options_t o;
    o.font_family = family;
    o.font_size = size;
    o.ligatures = ligatures;
    QFont f = o.font();
    QStringList families { family.isEmpty() ? QStringLiteral("JetBrains Mono") : family };
    if (!fallback.isEmpty() && !fallback.startsWith(QLatin1Char('<')))
    {
        families << fallback;
    }
    f.setFamilies(families);
    f.setWeight(QFont::Weight(main_weight));
    return f;
}

int weight_from_name(const QString& name)
{
    static const QList<QPair<QString, int>> weights = {
        { QStringLiteral("Thin"), QFont::Thin },         { QStringLiteral("ExtraLight"), QFont::ExtraLight },
        { QStringLiteral("Light"), QFont::Light },       { QStringLiteral("Regular"), QFont::Normal },
        { QStringLiteral("Medium"), QFont::Medium },     { QStringLiteral("SemiBold"), QFont::DemiBold },
        { QStringLiteral("Bold"), QFont::Bold },         { QStringLiteral("ExtraBold"), QFont::ExtraBold },
    };
    for (const auto& [n, w] : weights)
    {
        if (name.compare(n, Qt::CaseInsensitive) == 0)
        {
            return w;
        }
    }
    return QFont::Normal;
}

// ---------------------------------------------------------------------------------------------------------------
// Hub
// ---------------------------------------------------------------------------------------------------------------

c_preview_hub& c_preview_hub::instance()
{
    static c_preview_hub* hub = new c_preview_hub();
    return *hub;
}

c_preview_hub::c_preview_hub()
{
    reset_from_saved();
    // The theme-default scheme takes its colours from the palette: rebase the overrides onto the new defaults, so a
    // theme switch does not show every attribute as modified.
    connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, this,
            [this]()
            {
                scheme_t next = scheme_t::named(m_scheme.name);
                for (auto it = m_scheme.attrs.cbegin(); it != m_scheme.attrs.cend(); ++it)
                {
                    if (!(m_base.attrs.value(it.key()) == it.value()))
                    {
                        next.attrs.insert(it.key(), it.value());
                    }
                }
                m_base = scheme_t::named(m_scheme.name);
                m_scheme = next;
                emit scheme_changed();
            });
}

void c_preview_hub::reset_from_saved()
{
    QSettings s;
    const editor_options_t o = editor_options_t::load();
    m_font = font_t {};
    m_font.family = o.font_family.isEmpty() ? QStringLiteral("JetBrains Mono") : o.font_family;
    m_font.size = o.font_size;
    m_font.line_height = o.line_height;
    m_font.ligatures = o.ligatures;
    m_font.fallback = s.value(QStringLiteral("editor_stored/font_fallback")).toString();
    m_font.main_weight = weight_from_name(s.value(QStringLiteral("editor_stored/font_main_weight"), QStringLiteral("Regular")).toString());
    m_font.bold_weight = weight_from_name(s.value(QStringLiteral("editor_stored/font_bold_weight"), QStringLiteral("Bold")).toString());

    m_scheme = scheme_t::named(s.value(QStringLiteral("editor_stored/color_scheme"), QStringLiteral("Islands Dark")).toString());
    m_base = m_scheme;
    s.beginGroup(scheme_key(m_scheme.name));
    for (const QString& key : s.childGroups())
    {
        attr_style_t a = m_scheme.attrs.value(key);
        s.beginGroup(key);
        a.fg = QColor(s.value(QStringLiteral("fg"), a.fg.name(QColor::HexArgb)).toString());
        const QString bg = s.value(QStringLiteral("bg")).toString();
        a.bg = bg.isEmpty() ? QColor() : QColor(bg);
        a.bold = s.value(QStringLiteral("bold"), a.bold).toBool();
        a.italic = s.value(QStringLiteral("italic"), a.italic).toBool();
        a.effect = s.value(QStringLiteral("effect"), a.effect).toInt();
        a.effect_color = QColor(s.value(QStringLiteral("effect_color")).toString());
        s.endGroup();
        m_scheme.attrs.insert(key, a);
    }
    s.endGroup();
    m_focus.clear();
    emit font_changed();
    emit scheme_changed();
}

void c_preview_hub::save_scheme() const
{
    QSettings s;
    const scheme_t base = scheme_t::named(m_scheme.name);
    s.remove(scheme_key(m_scheme.name));
    s.beginGroup(scheme_key(m_scheme.name));
    for (auto it = m_scheme.attrs.cbegin(); it != m_scheme.attrs.cend(); ++it)
    {
        if (base.attrs.value(it.key()) == it.value())
        {
            continue;
        }
        const attr_style_t& a = it.value();
        s.beginGroup(it.key());
        s.setValue(QStringLiteral("fg"), a.fg.isValid() ? a.fg.name() : QString());
        s.setValue(QStringLiteral("bg"), a.bg.isValid() ? a.bg.name() : QString());
        s.setValue(QStringLiteral("bold"), a.bold);
        s.setValue(QStringLiteral("italic"), a.italic);
        s.setValue(QStringLiteral("effect"), a.effect);
        s.setValue(QStringLiteral("effect_color"), a.effect_color.isValid() ? a.effect_color.name() : QString());
        s.endGroup();
    }
    s.endGroup();
}

void c_preview_hub::set_scheme_name(const QString& name)
{
    const scheme_t next = scheme_t::named(name);
    if (next.name == m_scheme.name)
    {
        return;
    }
    m_scheme = next;
    m_base = next;
    emit scheme_changed();
}

void c_preview_hub::set_attr(const QString& key, const attr_style_t& style)
{
    if (m_scheme.attrs.value(key) == style)
    {
        return;
    }
    m_scheme.attrs.insert(key, style);
    emit scheme_changed();
}

void c_preview_hub::set_font(const font_t& font)
{
    if (m_font == font)
    {
        return;
    }
    m_font = font;
    emit font_changed();
}

void c_preview_hub::set_focus_attr(const QString& key)
{
    if (m_focus == key)
    {
        return;
    }
    m_focus = key;
    emit focus_changed();
}

// ---------------------------------------------------------------------------------------------------------------
// Highlighter
// ---------------------------------------------------------------------------------------------------------------

namespace
{

QTextCharFormat to_format(const attr_style_t& a, const scheme_t& s, bool focused)
{
    QTextCharFormat f;
    f.setForeground(a.fg.isValid() ? a.fg : s.fg);
    if (a.bg.isValid())
    {
        f.setBackground(a.bg);
    }
    if (focused)
    {
        f.setBackground(s.focus);
    }
    const int bold_weight = c_preview_hub::instance().font().bold_weight;
    f.setFontWeight(a.bold ? bold_weight : c_preview_hub::instance().font().main_weight);
    f.setFontItalic(a.italic);
    const QColor effect = a.effect_color.isValid() ? a.effect_color : (a.fg.isValid() ? a.fg : s.fg);
    switch (a.effect)
    {
    case 0: // Bordered: approximated with an outline-coloured background frame.
        f.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        f.setUnderlineColor(effect);
        f.setTextOutline(QPen(Qt::NoPen));
        break;
    case 1:
        f.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        f.setUnderlineColor(effect);
        break;
    case 2:
        f.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        f.setUnderlineColor(effect);
        f.setFontWeight(bold_weight);
        break;
    case 3:
        f.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        f.setUnderlineColor(effect);
        break;
    case 4:
        f.setFontStrikeOut(true);
        break;
    case 5:
        f.setUnderlineStyle(QTextCharFormat::DotLine);
        f.setUnderlineColor(effect);
        break;
    default:
        break;
    }
    return f;
}

bool is_ident_start(QChar c)
{
    return c.isLetter() || c == QLatin1Char('_');
}

bool is_ident(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('_');
}

const QStringList& cpp_keywords()
{
    static const QStringList words =
        QStringLiteral(
            "alignas alignof auto bool break case catch char class const constexpr const_cast continue decltype "
            "default "
            "delete do double dynamic_cast else enum explicit extern false final float for friend goto if inline int "
            "long mutable namespace new noexcept nullptr operator override private protected public return short "
            "signed "
            "sizeof static static_assert static_cast struct switch template this throw true try typedef typename union "
            "unsigned using virtual void volatile while NULL "
            // Java (Code Style › Java preview).
            "abstract boolean byte extends finally implements import instanceof interface null package record super "
            "synchronized throws transient")
            .split(QLatin1Char(' '));
    return words;
}

class c_preview_highlighter : public QSyntaxHighlighter
{
public:
    c_preview_highlighter(QTextDocument* doc, e_preview_language language) : QSyntaxHighlighter(doc), m_language(language)
    {
    }

    QList<inlay_t> inlays;

protected:
    void highlightBlock(const QString& text) override
    {
        if (m_language == e_preview_language::text)
        {
            return;
        }
        const scheme_t& s = c_preview_hub::instance().scheme();
        const QString& focus = c_preview_hub::instance().focus_attr();
        auto put = [&](int start, int length, const QString& key) {
            if (length > 0)
            {
                setFormat(start, length, to_format(s.attrs.value(key), s, !focus.isEmpty() && focus == key));
            }
        };
        if (m_language == e_preview_language::cmake)
        {
            highlight_cmake(text, put);
        }
        else
        {
            highlight_cpp(text, put);
        }
        // Inlay hints of this block.
        const int base = currentBlock().position();
        for (const inlay_t& hint : inlays)
        {
            if (hint.position >= base && hint.position < base + text.size() + 1)
            {
                put(hint.position - base, hint.length, QStringLiteral("inlay"));
            }
        }
    }

private:
    template <typename F>
    void highlight_cmake(const QString& text, F&& put)
    {
        int i = 0;
        const int n = static_cast<int>(text.size());
        bool first_word = true;
        while (i < n)
        {
            const QChar c = text[i];
            if (c == QLatin1Char('#'))
            {
                put(i, n - i, QStringLiteral("line_comment"));
                return;
            }
            if (c == QLatin1Char('"'))
            {
                int j = i + 1;
                while (j < n && text[j] != QLatin1Char('"'))
                {
                    ++j;
                }
                put(i, qMin(n, j + 1) - i, QStringLiteral("string"));
                i = j + 1;
                continue;
            }
            if (c == QLatin1Char('$') && i + 1 < n && text[i + 1] == QLatin1Char('{'))
            {
                const int j = text.indexOf(QLatin1Char('}'), i);
                const int end = j < 0 ? n : j + 1;
                put(i, end - i, QStringLiteral("cmake_variable"));
                i = end;
                continue;
            }
            if (is_ident_start(c))
            {
                int j = i;
                while (j < n && is_ident(text[j]))
                {
                    ++j;
                }
                const QString word = text.mid(i, j - i);
                if (first_word && j < n && text.mid(j).trimmed().startsWith(QLatin1Char('(')))
                {
                    put(i, j - i, QStringLiteral("cmake_command"));
                }
                else if (word == word.toUpper() && word.size() > 1)
                {
                    put(i, j - i, QStringLiteral("keyword"));
                }
                first_word = false;
                i = j;
                continue;
            }
            if (c.isDigit())
            {
                int j = i;
                while (j < n && (text[j].isDigit() || text[j] == QLatin1Char('.')))
                {
                    ++j;
                }
                put(i, j - i, QStringLiteral("number"));
                i = j;
                continue;
            }
            ++i;
        }
    }

    template <typename F>
    void highlight_cpp(const QString& text, F&& put)
    {
        const int n = static_cast<int>(text.size());
        int i = 0;
        setCurrentBlockState(0);
        const int prev = previousBlockState();
        if (prev == 1 || prev == 2)
        {
            const QString key = prev == 2 ? QStringLiteral("doc_comment") : QStringLiteral("block_comment");
            const int end = text.indexOf(QStringLiteral("*/"));
            if (end < 0)
            {
                put(0, n, key);
                doc_tags(text, 0, n, prev == 2, put);
                setCurrentBlockState(prev);
                return;
            }
            put(0, end + 2, key);
            doc_tags(text, 0, end, prev == 2, put);
            i = end + 2;
        }
        const QString trimmed = text.trimmed();
        if (i == 0 && trimmed.startsWith(QLatin1Char('#')))
        {
            const int hash = text.indexOf(QLatin1Char('#'));
            int j = hash + 1;
            while (j < n && (text[j].isLetter() || text[j] == QLatin1Char(' ')))
            {
                ++j;
            }
            put(hash, j - hash, QStringLiteral("directive"));
            const int lt = text.indexOf(QLatin1Char('<'), j);
            const int q = text.indexOf(QLatin1Char('"'), j);
            if (trimmed.startsWith(QLatin1String("#include")) && (lt >= 0 || q >= 0))
            {
                const int start = lt >= 0 ? lt : q;
                put(start, n - start, QStringLiteral("string"));
                return;
            }
            i = j;
            if (trimmed.startsWith(QLatin1String("#define")))
            {
                while (i < n && text[i] == QLatin1Char(' '))
                {
                    ++i;
                }
                int k = i;
                while (k < n && is_ident(text[k]))
                {
                    ++k;
                }
                put(i, k - i, QStringLiteral("macro"));
                i = k;
            }
        }
        QString prev_word;
        while (i < n)
        {
            const QChar c = text[i];
            if (c == QLatin1Char('/') && i + 1 < n && text[i + 1] == QLatin1Char('/'))
            {
                put(i, n - i, QStringLiteral("line_comment"));
                return;
            }
            if (c == QLatin1Char('/') && i + 1 < n && text[i + 1] == QLatin1Char('*'))
            {
                const bool doc = i + 2 < n && text[i + 2] == QLatin1Char('*');
                const QString key = doc ? QStringLiteral("doc_comment") : QStringLiteral("block_comment");
                const int end = text.indexOf(QStringLiteral("*/"), i + 2);
                if (end < 0)
                {
                    put(i, n - i, key);
                    doc_tags(text, i, n, doc, put);
                    setCurrentBlockState(doc ? 2 : 1);
                    return;
                }
                put(i, end + 2 - i, key);
                doc_tags(text, i, end, doc, put);
                i = end + 2;
                continue;
            }
            if (c == QLatin1Char('"') || c == QLatin1Char('\''))
            {
                int j = i + 1;
                while (j < n && text[j] != c)
                {
                    j += text[j] == QLatin1Char('\\') ? 2 : 1;
                }
                put(i, qMin(n, j + 1) - i, QStringLiteral("string"));
                i = j + 1;
                continue;
            }
            if (c.isDigit())
            {
                int j = i;
                while (j < n && (text[j].isLetterOrNumber() || text[j] == QLatin1Char('.')))
                {
                    ++j;
                }
                put(i, j - i, QStringLiteral("number"));
                i = j;
                continue;
            }
            if (is_ident_start(c))
            {
                int j = i;
                while (j < n && is_ident(text[j]))
                {
                    ++j;
                }
                const QString word = text.mid(i, j - i);
                int k = j;
                while (k < n && text[k] == QLatin1Char(' '))
                {
                    ++k;
                }
                const bool call = k < n && text[k] == QLatin1Char('(');
                if (cpp_keywords().contains(word))
                {
                    put(i, j - i, QStringLiteral("keyword"));
                }
                else if (word.size() > 2 && word == word.toUpper())
                {
                    put(i, j - i, QStringLiteral("macro"));
                }
                else if (prev_word == QLatin1String("class") || prev_word == QLatin1String("struct") ||
                         prev_word == QLatin1String("namespace") || prev_word == QLatin1String("std") ||
                         (word[0].isUpper() && !call))
                {
                    put(i, j - i, QStringLiteral("class"));
                }
                else if (call)
                {
                    // Declaration if the previous token is a type or the name is qualified/destructor.
                    const bool decl = !prev_word.isEmpty() && (cpp_keywords().contains(prev_word) || prev_word[0].isUpper()) &&
                                      prev_word != QLatin1String("return") && prev_word != QLatin1String("if");
                    put(i, j - i, decl ? QStringLiteral("function_decl") : QStringLiteral("function_call"));
                }
                else
                {
                    put(i, j - i, QStringLiteral("local_variable"));
                }
                prev_word = word;
                i = j;
                continue;
            }
            if (QStringLiteral("{}()[]").contains(c))
            {
                put(i, 1, QStringLiteral("brace"));
            }
            else if (QStringLiteral("+-*/%=<>!&|^~?:").contains(c))
            {
                put(i, 1, QStringLiteral("operator"));
            }
            ++i;
        }
    }

    template <typename F>
    void doc_tags(const QString& text, int from, int to, bool doc, F&& put)
    {
        if (!doc)
        {
            return;
        }
        for (int i = from; i < to; ++i)
        {
            if ((text[i] == QLatin1Char('@') || text[i] == QLatin1Char('\\')) && i + 1 < to && text[i + 1].isLetter())
            {
                int j = i + 1;
                while (j < to && text[j].isLetter())
                {
                    ++j;
                }
                put(i, j - i, QStringLiteral("doc_tag"));
                i = j;
            }
        }
    }

    e_preview_language m_language;
};

/**
 * @brief Plain-text layout with a fixed row height, the same way the editor spaces lines
 *        (QPlainTextDocumentLayout ignores QTextBlockFormat::lineHeight).
 */
class c_preview_row_layout : public QPlainTextDocumentLayout
{
public:
    explicit c_preview_row_layout(QTextDocument* document) : QPlainTextDocumentLayout(document) {}

    void set_row_height(qreal height)
    {
        if (qFuzzyCompare(height, m_row_height))
        {
            return;
        }
        m_row_height = height;
        requestUpdate();
        documentChanged(0, 0, document()->characterCount());
    }

    QRectF blockBoundingRect(const QTextBlock& block) const override
    {
        const QRectF base = QPlainTextDocumentLayout::blockBoundingRect(block);
        QTextLayout* layout = block.layout();
        if (m_row_height <= 0 || !block.isVisible() || !layout || layout->lineCount() == 0)
        {
            return base;
        }
        for (int i = 0; i < layout->lineCount(); ++i)
        {
            QTextLine line = layout->lineAt(i);
            line.setPosition(QPointF(line.position().x(), i * m_row_height + qRound((m_row_height - line.height()) / 2.0)));
        }
        const qreal margin = block.next().isValid() ? 0.0 : document()->documentMargin();
        return QRectF(base.topLeft(), QSizeF(base.width(), layout->lineCount() * m_row_height + margin));
    }

private:
    qreal m_row_height = 0;
};

/** @brief Indices of lines in @p next that are not part of the longest common subsequence with @p prev. */
QList<int> changed_lines(const QStringList& prev, const QStringList& next)
{
    const int a = static_cast<int>(prev.size());
    const int b = static_cast<int>(next.size());
    std::vector<std::vector<int>> lcs(static_cast<size_t>(a + 1), std::vector<int>(static_cast<size_t>(b + 1), 0));
    for (int i = a - 1; i >= 0; --i)
    {
        for (int j = b - 1; j >= 0; --j)
        {
            lcs[i][j] = prev[i] == next[j] ? lcs[i + 1][j + 1] + 1 : std::max(lcs[i + 1][j], lcs[i][j + 1]);
        }
    }
    QList<int> changed;
    int i = 0;
    int j = 0;
    while (j < b)
    {
        if (i < a && prev[i] == next[j])
        {
            ++i;
            ++j;
        }
        else if (i < a && lcs[i + 1][j] >= lcs[i][j + 1])
        {
            ++i;
        }
        else
        {
            changed << j;
            ++j;
        }
    }
    return changed;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// Code preview
// ---------------------------------------------------------------------------------------------------------------

c_code_preview::c_code_preview(e_preview_language language, QWidget* parent) : QPlainTextEdit(parent), m_language(language)
{
    setReadOnly(language != e_preview_language::text);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setFrameShape(QFrame::NoFrame);
    setMinimumHeight(120);
    document()->setDocumentLayout(new c_preview_row_layout(document()));
    if (language != e_preview_language::text)
    {
        m_highlighter = new c_preview_highlighter(document(), language);
    }
    c_preview_hub& hub = c_preview_hub::instance();
    connect(&hub, &c_preview_hub::font_changed, this, [this]() { refresh_look(); });
    connect(&hub, &c_preview_hub::scheme_changed, this, [this]() { refresh_look(); });
    connect(&hub, &c_preview_hub::focus_changed, this, [this]() {
        if (m_highlighter)
        {
            m_highlighter->rehighlight();
        }
    });
    connect(this, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_language == e_preview_language::text)
        {
            refresh_look();
        }
    });
    refresh_look();
}

void c_code_preview::set_code(const QString& text, bool mark_changes)
{
    const QString old = toPlainText();
    const int v = verticalScrollBar()->value();
    const int h = horizontalScrollBar()->value();
    if (m_applied.isNull() && !text.isEmpty())
    {
        m_applied = text;
    }
    // Only lines that differ from the applied options are marked, so the highlight shows pending changes.
    m_changed_lines = mark_changes && m_applied != text
                          ? changed_lines(m_applied.split(QLatin1Char('\n')), text.split(QLatin1Char('\n')))
                          : QList<int> {};
    const bool scroll_to_change = !m_changed_lines.isEmpty() && old != text;
    if (old != text)
    {
        setPlainText(text);
    }
    refresh_look();
    verticalScrollBar()->setValue(v);
    horizontalScrollBar()->setValue(h);
    if (scroll_to_change)
    {
        // Make sure the first changed line is visible, like the reference scrolls the preview to the change.
        const QTextBlock block = document()->findBlockByNumber(m_changed_lines.first());
        if (block.isValid())
        {
            const QRectF r = blockBoundingGeometry(block).translated(contentOffset());
            if (r.top() < 0 || r.bottom() > viewport()->height())
            {
                QTextCursor c(block);
                setTextCursor(c);
                centerCursor();
            }
        }
    }
}

void c_code_preview::mark_applied()
{
    m_applied = toPlainText();
    m_changed_lines.clear();
    refresh_look();
}

void c_code_preview::set_inlays(const QList<inlay_t>& inlays)
{
    if (auto* h = static_cast<c_preview_highlighter*>(m_highlighter))
    {
        h->inlays = inlays;
        h->rehighlight();
    }
}

void c_code_preview::paintEvent(QPaintEvent* event)
{
    QPlainTextEdit::paintEvent(event);
    if (!m_show_whitespace && m_right_margin <= 0)
    {
        return;
    }
    QPainter painter(viewport());
    const scheme_t& s = c_preview_hub::instance().scheme();
    QColor dim = s.fg;
    dim.setAlphaF(0.28);
    const QFontMetricsF fm(font());
    const qreal space = fm.horizontalAdvance(QLatin1Char(' '));
    const QPointF offset = contentOffset();
    if (m_right_margin > 0)
    {
        const qreal x = offset.x() + document()->documentMargin() + space * m_right_margin;
        QColor guide = s.fg;
        guide.setAlphaF(0.12);
        painter.setPen(guide);
        painter.drawLine(QPointF(x, 0), QPointF(x, viewport()->height()));
    }
    if (!m_show_whitespace)
    {
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    for (QTextBlock block = firstVisibleBlock(); block.isValid(); block = block.next())
    {
        const QRectF geo = blockBoundingGeometry(block).translated(offset);
        if (geo.top() > viewport()->height())
        {
            break;
        }
        const QTextLayout* layout = block.layout();
        if (!layout || layout->lineCount() == 0)
        {
            continue;
        }
        const QString text = block.text();
        for (int i = 0; i < text.size(); ++i)
        {
            const QChar c = text.at(i);
            if (c != QLatin1Char(' ') && c != QLatin1Char('\t'))
            {
                continue;
            }
            const QTextLine line = layout->lineForTextPosition(i);
            if (!line.isValid())
            {
                continue;
            }
            const qreal x0 = geo.left() + line.cursorToX(i);
            const qreal x1 = geo.left() + line.cursorToX(i + 1);
            const qreal y = geo.top() + line.y() + line.height() / 2.0;
            if (c == QLatin1Char(' '))
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(dim);
                painter.drawEllipse(QPointF((x0 + x1) / 2.0, y), 1.0, 1.0);
            }
            else
            {
                painter.setPen(QPen(dim, 1.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawLine(QPointF(x0 + 2, y), QPointF(x1 - 3, y));
                painter.drawLine(QPointF(x1 - 6, y - 3), QPointF(x1 - 3, y));
                painter.drawLine(QPointF(x1 - 6, y + 3), QPointF(x1 - 3, y));
            }
        }
    }
}

void c_code_preview::set_tab_width(int columns)
{
    m_tab_width = qMax(1, columns);
    refresh_look();
}

void c_code_preview::refresh_look()
{
    const c_preview_hub& hub = c_preview_hub::instance();
    const scheme_t& s = hub.scheme();
    const QFont f = hub.font().font();
    if (font() != f)
    {
        setFont(f);
        document()->setDefaultFont(f);
    }
    setTabStopDistance(QFontMetricsF(f).horizontalAdvance(QLatin1Char(' ')) * m_tab_width);
    const QString style = QStringLiteral("QPlainTextEdit { background: %1; color: %2; selection-background-color: %3; "
                                         "border: 1px solid %4; }")
                              .arg(s.bg.name(), s.fg.name(), s.selection.name(), get_palette().separator.name());
    if (styleSheet() != style)
    {
        setStyleSheet(style);
    }

    // Line height for every block (without touching the undo stack of the editable font preview).
    {
        const bool was_blocked = document()->blockSignals(true);
        if (auto* layout = dynamic_cast<c_preview_row_layout*>(document()->documentLayout()))
        {
            // Same formula as the editor: 22 px rows at 13 px and line height 1.2.
            layout->set_row_height(qRound(f.pixelSize() * 22.0 / 13.0 * hub.font().line_height / 1.2));
        }
        if (m_language == e_preview_language::text)
        {
            QTextCursor c(document());
            c.select(QTextCursor::Document);
            // Font preview: "Bold:" section uses the bold weight, everything else the main weight.
            QTextCharFormat normal;
            normal.setFontWeight(hub.font().main_weight);
            c.mergeCharFormat(normal);
            if (m_bold_section)
            {
                bool in_bold = false;
                for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
                {
                    if (b.text().trimmed() == QLatin1String("Bold:"))
                    {
                        in_bold = true;
                    }
                    else if (b.text().trimmed().isEmpty())
                    {
                        in_bold = false;
                    }
                    if (in_bold)
                    {
                        QTextCursor bc(b);
                        bc.select(QTextCursor::BlockUnderCursor);
                        QTextCharFormat bold;
                        bold.setFontWeight(hub.font().bold_weight);
                        bc.mergeCharFormat(bold);
                    }
                }
            }
        }
        document()->blockSignals(was_blocked);
    }
    if (m_highlighter)
    {
        m_highlighter->rehighlight();
    }

    // Changed lines (Code Style previews).
    QList<QTextEdit::ExtraSelection> extras;
    for (int line : m_changed_lines)
    {
        const QTextBlock b = document()->findBlockByNumber(line);
        if (!b.isValid())
        {
            continue;
        }
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(b);
        sel.format.setBackground(s.changed_line);
        sel.format.setProperty(QTextFormat::FullWidthSelection, true);
        extras << sel;
    }
    setExtraSelections(extras);
    viewport()->update();
}

namespace
{

/** @brief Velocity-style template highlighting: ${VAR}, $VAR, #directives, ## comments. */
class c_template_highlighter : public QSyntaxHighlighter
{
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;

protected:
    void highlightBlock(const QString& text) override
    {
        const scheme_t& s = c_preview_hub::instance().scheme();
        const QString trimmed = text.trimmed();
        if (trimmed.startsWith(QLatin1String("##")))
        {
            setFormat(0, static_cast<int>(text.size()), to_format(s.attrs.value(QStringLiteral("line_comment")), s, false));
            return;
        }
        if (trimmed.startsWith(QLatin1Char('#')))
        {
            const int at = static_cast<int>(text.indexOf(QLatin1Char('#')));
            int j = at + 1;
            while (j < text.size() && text[j].isLetter())
            {
                ++j;
            }
            setFormat(at, j - at, to_format(s.attrs.value(QStringLiteral("keyword")), s, false));
        }
        static const QRegularExpression var(QStringLiteral(R"(\$\{?[A-Za-z_][A-Za-z0-9_]*\}?)"));
        for (auto it = var.globalMatch(text); it.hasNext();)
        {
            const auto m = it.next();
            setFormat(static_cast<int>(m.capturedStart()), static_cast<int>(m.capturedLength()),
                      to_format(s.attrs.value(QStringLiteral("cmake_variable")), s, false));
        }
    }
};

} // namespace

void follow_hub(QPlainTextEdit* edit, bool template_highlight)
{
    QSyntaxHighlighter* highlighter = template_highlight ? new c_template_highlighter(edit->document()) : nullptr;
    auto apply = [edit, highlighter]() {
        const c_preview_hub& hub = c_preview_hub::instance();
        const scheme_t& s = hub.scheme();
        const QFont f = hub.font().font();
        edit->setFont(f);
        edit->setTabStopDistance(QFontMetricsF(f).horizontalAdvance(QLatin1Char(' ')) * 4);
        edit->setStyleSheet(QStringLiteral("QPlainTextEdit { background: %1; color: %2; selection-background-color: %3; "
                                           "border: 1px solid %4; }")
                                .arg(s.bg.name(), s.fg.name(), s.selection.name(), get_palette().separator.name()));
        if (highlighter)
        {
            highlighter->rehighlight();
        }
    };
    QObject::connect(&c_preview_hub::instance(), &c_preview_hub::font_changed, edit, apply);
    QObject::connect(&c_preview_hub::instance(), &c_preview_hub::scheme_changed, edit, apply);
    apply();
}

// ---------------------------------------------------------------------------------------------------------------
// C/C++ code style sample
// ---------------------------------------------------------------------------------------------------------------

QString apply_case(const QStringList& words, const QString& convention)
{
    QStringList w = words;
    if (convention.startsWith(QLatin1String("SCREAMING")))
    {
        for (QString& x : w)
        {
            x = x.toUpper();
        }
        return w.join(QLatin1Char('_'));
    }
    if (convention == QLatin1String("snake_case"))
    {
        return w.join(QLatin1Char('_'));
    }
    QString out;
    for (int i = 0; i < w.size(); ++i)
    {
        QString x = w[i];
        if (!x.isEmpty() && (i > 0 || convention == QLatin1String("PascalCase")))
        {
            x[0] = x[0].toUpper();
        }
        out += x;
    }
    return out;
}

namespace
{

/** @brief Small line emitter with reference-like brace placement. */
class c_emitter
{
public:
    explicit c_emitter(const cpp_style_t& s) : m_s(s) {}

    QString indent(int columns) const
    {
        columns = qMax(0, columns);
        if (!m_s.use_tabs)
        {
            return QString(columns, QLatin1Char(' '));
        }
        const int size = qMax(1, m_s.indent_size);
        return QString(columns / size, QLatin1Char('\t')) + QString(columns % size, QLatin1Char(' '));
    }

    void line(int columns, const QString& text) { m_lines << (text.isEmpty() ? QString() : indent(columns) + text); }
    void blank(int count = 1)
    {
        for (int i = 0; i < count; ++i)
        {
            m_lines << QString();
        }
    }

    /** @brief Emits an opening brace; returns the column of the block body. */
    int open(int columns, const QString& header, int placement)
    {
        if (placement == 0)
        {
            line(columns, header + QStringLiteral(" {"));
            return columns + m_s.indent_size;
        }
        line(columns, header);
        if (placement == 1)
        {
            line(columns, QStringLiteral("{"));
            return columns + m_s.indent_size;
        }
        line(columns + m_s.indent_size, QStringLiteral("{"));
        return columns + m_s.indent_size;
    }

    /** @brief Closing brace for a block opened with @p placement at @p columns. */
    void close(int columns, int placement, const QString& suffix = {})
    {
        line(placement == 2 ? columns + m_s.indent_size : columns, QStringLiteral("}") + suffix);
    }

    QString text() const { return m_lines.join(QLatin1Char('\n')) + QLatin1Char('\n'); }

private:
    const cpp_style_t& m_s;
    QStringList m_lines;
};

} // namespace

QString render_cpp_sample(const cpp_style_t& s)
{
    const auto op = [](bool space, const QString& o) { return space ? QStringLiteral(" %1 ").arg(o) : o; };
    const auto kw = [](bool space, const QString& k) { return space ? k + QStringLiteral(" (") : k + QStringLiteral("("); };
    const QString assign = op(s.space_assign, QStringLiteral("="));
    const QString plus_assign = op(s.space_assign, QStringLiteral("+="));
    const QString and_op = op(s.space_logical, QStringLiteral("&&"));
    const QString ne_op = op(s.space_equality, QStringLiteral("!="));
    const QString eq_op = op(s.space_equality, QStringLiteral("=="));
    const QString plus = op(s.space_additive, QStringLiteral("+"));
    const QString minus = op(s.space_additive, QStringLiteral("-"));
    const QString decl_paren = s.space_fn_decl ? QStringLiteral(" (") : QStringLiteral("(");
    const QString call_paren = s.space_fn_call ? QStringLiteral(" (") : QStringLiteral("(");
    const QString comment = s.comment_space ? QStringLiteral("// ") : QStringLiteral("//");

    const QString macro = apply_case({ QStringLiteral("max"), QStringLiteral("count") }, s.macro_case);
    const QString cls = apply_case({ QStringLiteral("shape") }, s.class_case);
    const QString derived = apply_case({ QStringLiteral("circle") }, s.class_case);
    const QString area = apply_case({ QStringLiteral("area") }, s.function_case);
    const QString sum = apply_case({ QStringLiteral("sum"), QStringLiteral("values") }, s.function_case);
    const QString radius = apply_case({ QStringLiteral("radius") }, s.member_case);
    const QString next = apply_case({ QStringLiteral("next"), QStringLiteral("shape") }, s.member_case);
    const QString total = apply_case({ QStringLiteral("running"), QStringLiteral("total") }, s.local_case);
    const QString value = apply_case({ QStringLiteral("value") }, s.local_case);

    c_emitter e(s);
    e.line(0, QStringLiteral("#include <vector>"));
    e.blank(qMax(0, s.blank_after_includes));
    e.line(0, QStringLiteral("#define %1 10").arg(macro));
    e.blank(qMax(0, s.blank_around_namespace));

    e.open(0, QStringLiteral("namespace demo"), s.brace_namespace);
    const int ns_col = (s.brace_namespace == 2 ? s.indent_size : 0) + s.namespace_indent;

    // class
    int body = e.open(ns_col, QStringLiteral("class ") + cls, s.brace_class);
    const int access_col = qMax(0, body + s.access_indent);
    e.line(access_col, QStringLiteral("public:"));
    e.line(body, QStringLiteral("virtual ~%1()%2default;").arg(cls, assign));
    e.line(body, QStringLiteral("virtual double %1%2) const%3").arg(area, decl_paren, assign) + QStringLiteral("0;"));
    e.blank(qMax(0, s.blank_around_field));
    e.line(access_col, QStringLiteral("protected:"));
    e.line(body, QStringLiteral("%1* %2%3%4;").arg(cls, next, assign, s.pointer_init));
    e.close(ns_col, s.brace_class, QStringLiteral(";"));
    e.blank(qMax(0, s.blank_around_class));

    body = e.open(ns_col, QStringLiteral("class %1 final : public %2").arg(derived, cls), s.brace_class);
    e.line(qMax(0, body + s.access_indent), QStringLiteral("public:"));
    const int fn = e.open(body, QStringLiteral("double %1%2) const%3").arg(area, decl_paren,
                                                                           s.insert_override ? QStringLiteral(" override") : QString()),
                          s.brace_function);
    e.line(fn, QStringLiteral("return 3.14159 * %1 * %1;").arg(radius));
    e.close(body, s.brace_function);
    e.blank(qMax(0, s.blank_around_field));
    e.line(qMax(0, body + s.access_indent), QStringLiteral("private:"));
    e.line(body, QStringLiteral("double %1%2").arg(radius, assign) + QStringLiteral("1.0;"));
    e.close(ns_col, s.brace_class, QStringLiteral(";"));
    e.blank(qMax(0, s.blank_around_method));

    // function
    const int f = e.open(ns_col, QStringLiteral("int %1%2const std::vector<int>& values)").arg(sum, decl_paren),
                         s.brace_function);
    e.line(f, QStringLiteral("int %1%2").arg(total, assign) + QStringLiteral("0;"));
    const int loop = e.open(f, kw(s.space_for, QStringLiteral("for")) + QStringLiteral("int %1 : values)").arg(value),
                            s.brace_other);
    const QString cond = kw(s.space_if, QStringLiteral("if")) +
                         QStringLiteral("%1 > 0%2%1%3%4)").arg(value, and_op, ne_op, macro);
    if (s.force_braces_if == 2)
    {
        const int then = e.open(loop, cond, s.brace_other);
        e.line(then, QStringLiteral("%1%2%3;").arg(total, plus_assign, value));
        if (s.else_new_line)
        {
            e.close(loop, s.brace_other);
            const int other = e.open(loop, QStringLiteral("else"), s.brace_other);
            e.line(other, QStringLiteral("%1%2%1%3").arg(total, assign, minus) + QStringLiteral("1;"));
            e.close(loop, s.brace_other);
        }
        else if (s.brace_other == 0)
        {
            e.line(loop, QStringLiteral("} else {"));
            e.line(loop + s.indent_size, QStringLiteral("%1%2%1%3").arg(total, assign, minus) + QStringLiteral("1;"));
            e.close(loop, 0);
        }
        else
        {
            e.close(loop, s.brace_other);
            const int other = e.open(loop, QStringLiteral("else"), s.brace_other);
            e.line(other, QStringLiteral("%1%2%1%3").arg(total, assign, minus) + QStringLiteral("1;"));
            e.close(loop, s.brace_other);
        }
    }
    else
    {
        e.line(loop, cond);
        e.line(loop + s.indent_size, QStringLiteral("%1%2%3;").arg(total, plus_assign, value));
        e.line(loop, QStringLiteral("else"));
        e.line(loop + s.indent_size, QStringLiteral("%1%2%1%3").arg(total, assign, minus) + QStringLiteral("1;"));
    }
    e.close(f, s.brace_other);
    e.blank(qMin(qMax(0, s.keep_blank_code), 1));
    if (s.comment_first_column)
    {
        e.line(0, comment + QStringLiteral("dispatch on the result"));
    }
    else
    {
        e.line(f, comment + QStringLiteral("dispatch on the result"));
    }
    const int sw = e.open(f, kw(s.space_switch, QStringLiteral("switch")) + total + QLatin1Char(')'), s.brace_other);
    e.line(sw, QStringLiteral("case 0:"));
    e.line(sw + s.indent_size, QStringLiteral("return -1;"));
    e.line(sw, QStringLiteral("default:"));
    e.line(sw + s.indent_size, QStringLiteral("break;"));
    e.close(f, s.brace_other);
    const int wl = e.open(f, kw(s.space_while, QStringLiteral("while")) + total + QStringLiteral(" > ") + macro + QLatin1Char(')'),
                          s.brace_other);
    e.line(wl, QStringLiteral("%1%2%1%3%4;").arg(total, assign, minus, macro));
    e.close(f, s.brace_other);
    if (s.brace_lambda == 0)
    {
        e.line(f, QStringLiteral("auto twice%1[](int x) { return x%2x; };").arg(assign, plus));
    }
    else
    {
        const int lb = e.open(f, QStringLiteral("auto twice%1[](int x)").arg(assign), s.brace_lambda);
        e.line(lb, QStringLiteral("return x%1x;").arg(plus));
        e.close(f, s.brace_lambda, QStringLiteral(";"));
    }
    e.line(f, QStringLiteral("return twice%1%2) %3 0 ? 0 : %2;").arg(call_paren, total, eq_op.trimmed()));
    e.close(ns_col, s.brace_function);
    e.close(0, s.brace_namespace);

    QString text = e.text();
    // Collapse runs of blank lines to the "Keep maximum blank lines in code" limit.
    const int keep = qMax(0, s.keep_blank_code);
    QStringList lines = text.split(QLatin1Char('\n'));
    QStringList out;
    int run = 0;
    for (const QString& l : lines)
    {
        run = l.trimmed().isEmpty() ? run + 1 : 0;
        if (run <= qMax(keep, 1) || !l.trimmed().isEmpty())
        {
            out << l;
        }
    }
    return out.join(QLatin1Char('\n'));
}

} // namespace ts_ide::preview
