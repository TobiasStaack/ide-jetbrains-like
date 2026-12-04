/**
 * @file lsp/code_insight_quick_definition.cpp
 * @brief c_code_insight: Quick Definition / Quick Type Definition popup (the reference ImplementationViewComponent
 *        shown by Ctrl+Shift+I), built from textDocument/definition and the definition's source text.
 */
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "lsp/code_insight.h"
#include "lsp/lsp_client.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonObject>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns the lines of a definition: from its first line to the closing brace of its body, or to the ';'
 *        of a declaration (comments and string literals are not special-cased; the result is capped).
 * @param lines File lines.
 * @param first 0-based first line.
 * @return Definition lines.
 */
QStringList definition_lines(const QStringList& lines, int first)
{
    constexpr int max_lines = 40;
    QStringList out;
    int depth = 0;
    bool opened = false;
    for (int i = first; i < lines.size() && out.size() < max_lines; ++i)
    {
        const QString& line = lines.at(i);
        out << line;
        for (const QChar c : line)
        {
            if (c == QLatin1Char('{'))
            {
                ++depth;
                opened = true;
            }
            else if (c == QLatin1Char('}'))
            {
                --depth;
            }
            else if (c == QLatin1Char(';') && !opened && depth == 0)
            {
                return out;
            }
        }
        if (opened && depth <= 0)
        {
            break;
        }
    }
    // Remove the common indent so the popup starts at column 0.
    int common = INT_MAX;
    for (const QString& line : std::as_const(out))
    {
        if (line.trimmed().isEmpty())
        {
            continue;
        }
        int ws = 0;
        while (ws < line.size() && line.at(ws).isSpace())
        {
            ++ws;
        }
        common = qMin(common, ws);
    }
    if (common != INT_MAX)
    {
        for (QString& line : out)
        {
            line.remove(0, qMin(common, static_cast<int>(line.size())));
        }
    }
    return out;
}

} // namespace

void c_code_insight::quick_definition(bool type)
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QString method =
        type ? QStringLiteral("textDocument/typeDefinition") : QStringLiteral("textDocument/definition");
    const QPoint pos = editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft());
    lsp->request(method, position_params(editor),
                 [this, pos](const QJsonValue& result, const QString& error)
                 {
                     if (!error.isEmpty())
                     {
                         m_notify(error, true);
                         return;
                     }
                     const std::vector<location_t> locations = parse_locations(result);
                     if (locations.empty())
                     {
                         m_notify(tr("No definition found"), false);
                         return;
                     }
                     const location_t& loc = locations.front();
                     QString source;
                     // Prefer the text of an open editor (unsaved changes), as the reference does.
                     if (c_code_editor* open = m_editors->current_editor(); open && open->file_path() == loc.path)
                     {
                         source = open->toPlainText();
                     }
                     else
                     {
                         QFile file(loc.path);
                         if (file.open(QIODevice::ReadOnly | QIODevice::Text))
                         {
                             source = QString::fromUtf8(file.readAll());
                         }
                     }
                     const QStringList code = definition_lines(source.split(QLatin1Char('\n')), loc.line);
                     const palette_t& pal = get_palette();
                     QString html =
                         QStringLiteral("<div style='color:%1; margin-bottom:6px'>%2&nbsp;&nbsp;(%3:%4)</div>")
                             .arg(pal.text_muted.name(), QFileInfo(loc.path).fileName().toHtmlEscaped(),
                                  QFileInfo(loc.path).absolutePath().toHtmlEscaped())
                             .arg(loc.line + 1);
                     html += QStringLiteral("<pre style=\"font-family:'%1'; margin:0\">%2</pre>")
                                 .arg(editor_font().family(), code.join(QLatin1Char('\n')).toHtmlEscaped());
                     if (locations.size() > 1)
                     {
                         html += QStringLiteral("<div style='color:%1; margin-top:6px'>%2</div>")
                                     .arg(pal.text_muted.name(), tr("1 of %1 definitions").arg(locations.size()));
                     }
                     show_doc_popup(html, pos);
                 });
}

} // namespace ts_ide
