/**
 * @file editor/editor_options.cpp
 * @brief Implementation of editor_options_t and file_templates.
 */
#include "editor/editor_options.h"

#include <QDate>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QSettings>
#include <QTime>

#include <optional>

namespace ts_ide
{

namespace
{

std::optional<editor_options_t>& cache()
{
    static std::optional<editor_options_t> value;
    return value;
}

} // namespace

editor_options_t editor_options_t::load()
{
    QSettings s;
    s.beginGroup(QStringLiteral("editor_options"));
    editor_options_t o;
    auto get = [&s](const char* key, auto fallback) {
        using T = decltype(fallback);
        return s.value(QLatin1String(key), QVariant::fromValue(fallback)).template value<T>();
    };
    o.font_family = get("font_family", o.font_family);
    // Older builds stored the size in "editor/font_size".
    o.font_size = s.value(QStringLiteral("font_size"),
                          QSettings().value(QStringLiteral("editor/font_size"), o.font_size))
                      .toDouble();
    o.line_height = get("line_height", o.line_height);
    o.ligatures = get("ligatures", o.ligatures);
    o.ctrl_wheel_zoom = get("ctrl_wheel_zoom", o.ctrl_wheel_zoom);
    o.soft_wrap = get("soft_wrap", o.soft_wrap);
    o.soft_wrap_patterns = get("soft_wrap_patterns", o.soft_wrap_patterns);
    o.smooth_scrolling = get("smooth_scrolling", o.smooth_scrolling);
    o.vertical_scroll_offset = get("vertical_scroll_offset", o.vertical_scroll_offset);
    o.strip_trailing = get("strip_trailing", o.strip_trailing);
    o.strip_trailing_enabled = get("strip_trailing_enabled", o.strip_trailing_enabled);
    o.keep_caret_line_spaces = get("keep_caret_line_spaces", o.keep_caret_line_spaces);
    o.remove_trailing_blank_lines = get("remove_trailing_blank_lines", o.remove_trailing_blank_lines);
    o.ensure_newline_at_eof = get("ensure_newline_at_eof", o.ensure_newline_at_eof);
    o.caret_blinking = get("caret_blinking", o.caret_blinking);
    o.caret_blink_ms = get("caret_blink_ms", o.caret_blink_ms);
    o.block_caret = get("block_caret", o.block_caret);
    o.line_numbers = s.value(QStringLiteral("line_numbers"),
                             QSettings().value(QStringLiteral("editor/line_numbers"), o.line_numbers))
                         .toBool();
    o.show_whitespaces = get("show_whitespaces", o.show_whitespaces);
    o.indent_guides = get("indent_guides", o.indent_guides);
    o.hard_wrap_guide = get("hard_wrap_guide", o.hard_wrap_guide);
    o.tab_placement = get("tab_placement", o.tab_placement);
    o.tab_show_icon = get("tab_show_icon", o.tab_show_icon);
    o.tab_show_extension = get("tab_show_extension", o.tab_show_extension);
    o.tab_mark_modified = get("tab_mark_modified", o.tab_mark_modified);
    o.tab_limit = get("tab_limit", o.tab_limit);
    o.line_separator = get("line_separator", o.line_separator);
    o.hard_wrap_at = get("hard_wrap_at", o.hard_wrap_at);
    o.use_tabs = get("use_tabs", o.use_tabs);
    o.indent_size = get("indent_size", o.indent_size);
    o.tab_width = get("tab_width", o.tab_width);
    o.clang_format = get("clang_format", o.clang_format);
    return o;
}

void editor_options_t::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("editor_options"));
    s.setValue(QStringLiteral("font_family"), font_family);
    s.setValue(QStringLiteral("font_size"), font_size);
    s.setValue(QStringLiteral("line_height"), line_height);
    s.setValue(QStringLiteral("ligatures"), ligatures);
    s.setValue(QStringLiteral("ctrl_wheel_zoom"), ctrl_wheel_zoom);
    s.setValue(QStringLiteral("soft_wrap"), soft_wrap);
    s.setValue(QStringLiteral("soft_wrap_patterns"), soft_wrap_patterns);
    s.setValue(QStringLiteral("smooth_scrolling"), smooth_scrolling);
    s.setValue(QStringLiteral("vertical_scroll_offset"), vertical_scroll_offset);
    s.setValue(QStringLiteral("strip_trailing"), strip_trailing);
    s.setValue(QStringLiteral("strip_trailing_enabled"), strip_trailing_enabled);
    s.setValue(QStringLiteral("keep_caret_line_spaces"), keep_caret_line_spaces);
    s.setValue(QStringLiteral("remove_trailing_blank_lines"), remove_trailing_blank_lines);
    s.setValue(QStringLiteral("ensure_newline_at_eof"), ensure_newline_at_eof);
    s.setValue(QStringLiteral("caret_blinking"), caret_blinking);
    s.setValue(QStringLiteral("caret_blink_ms"), caret_blink_ms);
    s.setValue(QStringLiteral("block_caret"), block_caret);
    s.setValue(QStringLiteral("line_numbers"), line_numbers);
    s.setValue(QStringLiteral("show_whitespaces"), show_whitespaces);
    s.setValue(QStringLiteral("indent_guides"), indent_guides);
    s.setValue(QStringLiteral("hard_wrap_guide"), hard_wrap_guide);
    s.setValue(QStringLiteral("tab_placement"), tab_placement);
    s.setValue(QStringLiteral("tab_show_icon"), tab_show_icon);
    s.setValue(QStringLiteral("tab_show_extension"), tab_show_extension);
    s.setValue(QStringLiteral("tab_mark_modified"), tab_mark_modified);
    s.setValue(QStringLiteral("tab_limit"), tab_limit);
    s.setValue(QStringLiteral("line_separator"), line_separator);
    s.setValue(QStringLiteral("hard_wrap_at"), hard_wrap_at);
    s.setValue(QStringLiteral("use_tabs"), use_tabs);
    s.setValue(QStringLiteral("indent_size"), indent_size);
    s.setValue(QStringLiteral("tab_width"), tab_width);
    s.setValue(QStringLiteral("clang_format"), clang_format);
    s.endGroup();
    // Keep the legacy keys in sync (ide_settings_t reads them).
    s.setValue(QStringLiteral("editor/font_size"), qRound(font_size));
    s.setValue(QStringLiteral("editor/line_numbers"), line_numbers);
    cache() = *this;
}

const editor_options_t& editor_options_t::current()
{
    if (!cache())
    {
        cache() = load();
    }
    return *cache();
}

QFont editor_options_t::font(int zoom) const
{
    QFont f(font_family.isEmpty() ? QStringLiteral("JetBrains Mono") : font_family);
    f.setPixelSize(qBound(6, qRound(font_size) + zoom, 72));
    f.setStyleHint(QFont::Monospace);
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setStyleStrategy(QFont::StyleStrategy(QFont::NoSubpixelAntialias | QFont::PreferAntialias));
    f.setFeature(QFont::Tag("calt"), ligatures ? 1 : 0);
    f.setFeature(QFont::Tag("liga"), ligatures ? 1 : 0);
    const qreal advance = QFontMetricsF(f).horizontalAdvance(QLatin1Char('m'));
    f.setLetterSpacing(QFont::AbsoluteSpacing, qRound(advance) - advance);
    return f;
}

QString editor_options_t::indent_unit() const
{
    return use_tabs ? QStringLiteral("\t") : QString(qMax(1, indent_size), QLatin1Char(' '));
}

bool editor_options_t::soft_wraps(const QString& file_name) const
{
    if (!soft_wrap)
    {
        return false;
    }
    for (QString pattern : soft_wrap_patterns.split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        pattern = pattern.trimmed();
        if (pattern.isEmpty())
        {
            continue;
        }
        const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(pattern),
                                    QRegularExpression::CaseInsensitiveOption);
        if (re.match(file_name).hasMatch())
        {
            return true;
        }
    }
    return false;
}

QString editor_options_t::clean_on_save(const QString& text, int caret_line) const
{
    QStringList lines = text.split(QLatin1Char('\n'));
    // "Modified lines" needs VCS knowledge; like "All" for files we cannot diff cheaply.
    if (strip_trailing_enabled && strip_trailing != QLatin1String("None"))
    {
        static const QRegularExpression trailing(QStringLiteral("[ \t]+$"));
        for (int i = 0; i < lines.size(); ++i)
        {
            if (keep_caret_line_spaces && i == caret_line)
            {
                continue;
            }
            lines[i].remove(trailing);
        }
    }
    QString out = lines.join(QLatin1Char('\n'));
    if (remove_trailing_blank_lines)
    {
        while (out.endsWith(QLatin1String("\n\n")))
        {
            out.chop(1);
        }
    }
    if (ensure_newline_at_eof && !out.isEmpty() && !out.endsWith(QLatin1Char('\n')))
    {
        out += QLatin1Char('\n');
    }
    return out;
}

QString editor_options_t::clang_format_yaml() const
{
    QString y;
    y += QStringLiteral("# Generated by TS IDE (Settings › Editor › Code Style › C/C++)\n");
    y += QStringLiteral("BasedOnStyle: LLVM\n");
    y += QStringLiteral("IndentWidth: %1\n").arg(indent_size);
    y += QStringLiteral("TabWidth: %1\n").arg(tab_width);
    y += QStringLiteral("UseTab: %1\n").arg(use_tabs ? QStringLiteral("ForIndentation") : QStringLiteral("Never"));
    y += QStringLiteral("ColumnLimit: %1\n").arg(hard_wrap_at);
    y += QStringLiteral("AccessModifierOffset: -%1\n").arg(indent_size);
    y += QStringLiteral("NamespaceIndentation: All\n");
    y += QStringLiteral("PointerAlignment: Right\n");
    y += QStringLiteral("AllowShortFunctionsOnASingleLine: All\n");
    y += QStringLiteral("KeepEmptyLinesAtTheStartOfBlocks: true\n");
    y += QStringLiteral("SortIncludes: CaseSensitive\n");
    return y;
}

// ---------------------------------------------------------------------------------------------------------------
// File templates
// ---------------------------------------------------------------------------------------------------------------

namespace file_templates
{

namespace
{

struct builtin_t
{
    const char* name;
    e_kind kind;
    const char* ext;
    const char* text;
};

const builtin_t k_builtin[] = {
    { "C Header File", e_kind::files, "h",
      "#parse(\"C File Header.h\")\n#[[#ifndef]]# ${INCLUDE_GUARD}\n#[[#define]]# ${INCLUDE_GUARD}\n\n"
      "#[[#endif]]# //${INCLUDE_GUARD}\n" },
    { "C Source File", e_kind::files, "c",
      "#parse(\"C File Header.h\")\n#if (${HEADER_FILENAME})\n#[[#include]]# \"${HEADER_FILENAME}\"\n#end\n" },
    { "C++ Class", e_kind::files, "cpp",
      "#parse(\"C File Header.h\")\n#[[#include]]# \"${HEADER_FILENAME}\"\n\n${NAMESPACES_OPEN}\n${NAMESPACES_CLOSE}\n" },
    { "C++ Class Header", e_kind::files, "h",
      "#parse(\"C File Header.h\")\n#[[#ifndef]]# ${INCLUDE_GUARD}\n#[[#define]]# ${INCLUDE_GUARD}\n\n"
      "${NAMESPACES_OPEN}\nclass ${NAME} {\n\n};\n${NAMESPACES_CLOSE}\n\n#[[#endif]]# //${INCLUDE_GUARD}\n" },
    { "C++ Module File", e_kind::files, "cppm", "#parse(\"C File Header.h\")\nexport module ${NAME};\n" },
    { "CMakeLists.txt", e_kind::files, "txt",
      "cmake_minimum_required(VERSION ${CMAKE_MINIMUM_VERSION})\nproject(${PROJECT_NAME})\n\n"
      "set(CMAKE_CXX_STANDARD ${CXX_STANDARD})\n" },
    { "Markdown File", e_kind::files, "md", "# ${NAME}\n" },
    { "C File Header", e_kind::includes, "h",
      "#if (${HEADER_COMMENTS})\n//\n// Created by ${USER_NAME} on ${DATE}.\n//\n"
      "#if (${ORGANIZATION_NAME})\n// Copyright (c) ${YEAR} ${ORGANIZATION_NAME} All rights reserved.\n//\n#end\n\n#end" },
    { "New C++ Function", e_kind::code, "cpp", "${RETURN_TYPE} ${NAME}(${PARAMETERS}) {\n    ${BODY}\n}\n" },
    { "New C Function", e_kind::code, "c", "${RETURN_TYPE} ${NAME}(${PARAMETERS}) {\n    ${BODY}\n}\n" },
    { "Default Constructor", e_kind::code, "cpp", "${CLASS_NAME}::${CLASS_NAME}() {\n}\n" },
    { "Destructor", e_kind::code, "cpp", "${CLASS_NAME}::~${CLASS_NAME}() {\n}\n" },
    { "Getter", e_kind::code, "cpp", "${RETURN_TYPE} ${NAME}() const {\n    return ${FIELD_NAME};\n}\n" },
    { "Setter", e_kind::code, "cpp",
      "void ${NAME}(${PARAMETER_TYPE} ${PARAMETER_NAME}) {\n    ${FIELD_NAME} = ${PARAMETER_NAME};\n}\n" },
};

const builtin_t* find(const QString& name)
{
    for (const builtin_t& t : k_builtin)
    {
        if (name == QLatin1String(t.name))
        {
            return &t;
        }
    }
    return nullptr;
}

QString strip_ext(QString name)
{
    // #parse("C File Header.h") refers to the include by name + extension.
    if (!find(name))
    {
        const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && find(name.left(dot)))
        {
            name.truncate(dot);
        }
    }
    return name;
}

QString substitute(const QString& line, const QMap<QString, QString>& vars)
{
    static const QRegularExpression var(QStringLiteral(R"(\$\{([A-Za-z_][A-Za-z0-9_]*)\}|\$([A-Za-z_][A-Za-z0-9_]*))"));
    QString out;
    qsizetype last = 0;
    auto it = var.globalMatch(line);
    while (it.hasNext())
    {
        const auto m = it.next();
        const QString key = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
        out += line.mid(last, m.capturedStart() - last);
        out += vars.contains(key) ? vars.value(key) : m.captured(0);
        last = m.capturedEnd();
    }
    out += line.mid(last);
    return out;
}

QString render_impl(const QString& text, const QMap<QString, QString>& vars, int depth)
{
    // Protect #[[ … ]]# literals first.
    QStringList literals;
    QString src = text;
    static const QRegularExpression literal(QStringLiteral(R"(#\[\[(.*?)\]\]#)"),
                                            QRegularExpression::DotMatchesEverythingOption);
    for (auto m = literal.match(src); m.hasMatch(); m = literal.match(src))
    {
        literals << m.captured(1);
        src.replace(m.capturedStart(), m.capturedLength(),
                    QStringLiteral("\x01%1\x02").arg(literals.size() - 1));
    }

    static const QRegularExpression if_re(QStringLiteral(R"(^\s*#if\s*\(\s*\$\{?([A-Za-z_][A-Za-z0-9_]*)\}?\s*\)\s*$)"));
    static const QRegularExpression parse_re(QStringLiteral(R"re(^\s*#parse\s*\(\s*"([^"]+)"\s*\)\s*$)re"));
    QString out;
    std::vector<std::pair<bool, bool>> stack; // (active, branch taken)
    auto active = [&stack]() {
        for (const auto& s : stack)
        {
            if (!s.first)
            {
                return false;
            }
        }
        return true;
    };
    const QStringList lines = src.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString& line = lines[i];
        const bool last = i == lines.size() - 1;
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("##")))
        {
            continue;
        }
        if (auto m = if_re.match(line); m.hasMatch())
        {
            const QString value = vars.value(m.captured(1));
            const bool truthy = !value.isEmpty() && value != QLatin1String("false");
            stack.emplace_back(truthy, truthy);
            continue;
        }
        if (trimmed == QLatin1String("#else"))
        {
            if (!stack.empty())
            {
                stack.back().first = !stack.back().second;
            }
            continue;
        }
        if (trimmed == QLatin1String("#end"))
        {
            if (!stack.empty())
            {
                stack.pop_back();
            }
            continue;
        }
        if (!active())
        {
            continue;
        }
        if (auto m = parse_re.match(line); m.hasMatch())
        {
            if (depth < 4)
            {
                out += render_impl(file_templates::text(strip_ext(m.captured(1))), vars, depth + 1);
            }
            continue;
        }
        out += substitute(line, vars);
        if (!last)
        {
            out += QLatin1Char('\n');
        }
    }
    for (int i = 0; i < literals.size(); ++i)
    {
        out.replace(QStringLiteral("\x01%1\x02").arg(i), literals[i]);
    }
    return out;
}

} // namespace

QStringList names(e_kind kind)
{
    QStringList list;
    for (const builtin_t& t : k_builtin)
    {
        if (t.kind == kind)
        {
            list << QLatin1String(t.name);
        }
    }
    return list;
}

QString default_text(const QString& name)
{
    const builtin_t* t = find(name);
    return t ? QString::fromUtf8(t->text) : QString();
}

QString extension(const QString& name)
{
    const builtin_t* t = find(name);
    return t ? QLatin1String(t->ext) : QStringLiteral("txt");
}

QString text(const QString& name)
{
    QSettings s;
    const QString key = QStringLiteral("file_templates/") + name;
    return s.contains(key) ? s.value(key).toString() : default_text(name);
}

void save(const QMap<QString, QString>& texts)
{
    QSettings s;
    for (auto it = texts.begin(); it != texts.end(); ++it)
    {
        const QString key = QStringLiteral("file_templates/") + it.key();
        if (it.value() == default_text(it.key()))
        {
            s.remove(key);
        }
        else
        {
            s.setValue(key, it.value());
        }
    }
}

QString render_text(const QString& text, const QMap<QString, QString>& variables)
{
    QMap<QString, QString> vars = variables;
    QString user = qEnvironmentVariable("USERNAME");
    if (user.isEmpty())
    {
        user = qEnvironmentVariable("USER");
    }
    vars.insert(QStringLiteral("USER_NAME"), vars.value(QStringLiteral("USER_NAME"), user));
    vars.insert(QStringLiteral("USER"), vars.value(QStringLiteral("USER"), user));
    vars.insert(QStringLiteral("DATE"), QDate::currentDate().toString(QStringLiteral("dd.MM.yyyy")));
    vars.insert(QStringLiteral("TIME"), QTime::currentTime().toString(QStringLiteral("HH:mm")));
    vars.insert(QStringLiteral("YEAR"), QString::number(QDate::currentDate().year()));
    if (!vars.contains(QStringLiteral("HEADER_COMMENTS")))
    {
        vars.insert(QStringLiteral("HEADER_COMMENTS"), QStringLiteral("true"));
    }
    QString out = render_impl(text, vars, 0);
    // Velocity leaves blank lines where directives were; collapse runs of 3+ newlines like the reference' output.
    static const QRegularExpression blank(QStringLiteral("\n{3,}"));
    out.replace(blank, QStringLiteral("\n\n"));
    while (out.startsWith(QLatin1Char('\n')))
    {
        out.remove(0, 1);
    }
    return out;
}

QString render(const QString& name, const QMap<QString, QString>& variables)
{
    return render_text(text(name), variables);
}

} // namespace file_templates

} // namespace ts_ide
