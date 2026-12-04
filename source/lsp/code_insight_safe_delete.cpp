/**
 * @file lsp/code_insight_safe_delete.cpp
 * @brief c_code_insight: Safe Delete (Alt+Delete). The reference searches usages first; without usages the
 *        declaration and definition are deleted, otherwise the "Usages Detected" dialog offers to view them or to
 *        delete anyway. clangd has no such refactoring, so it is built from references, declaration and definition.
 */
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "lsp/code_insight.h"
#include "lsp/lsp_client.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTextBlock>
#include <memory>

namespace ts_ide
{

namespace
{

/**
 * @brief Returns the lines of a file (the open editor's text if open).
 * @param editors Editors.
 * @param path    File.
 * @return Lines.
 */
QStringList file_lines(c_editor_area* editors, const QString& path)
{
    for (c_code_editor* editor : editors->editors())
    {
        if (editor->file_path() == path)
        {
            return editor->toPlainText().split(QLatin1Char('\n'));
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return {};
    }
    return QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
}

/**
 * @brief Extent of the declaration starting on a line: to the ';' of a declaration or the '}' of a body (and a
 *        following ';'), plus the documentation comment directly above.
 * @param lines File lines.
 * @param line  0-based line of the symbol.
 * @param first Receives the first line to delete.
 * @param last  Receives the last line to delete.
 */
void declaration_extent(const QStringList& lines, int line, int& first, int& last)
{
    first = line;
    while (first > 0)
    {
        const QString above = lines.at(first - 1).trimmed();
        if (above.startsWith(QLatin1String("///")) || above.startsWith(QLatin1String("//!")) ||
            above.startsWith(QLatin1Char('*')) || above.startsWith(QLatin1String("/**")) ||
            above.startsWith(QLatin1String("template")))
        {
            --first;
            continue;
        }
        break;
    }
    int depth = 0;
    bool opened = false;
    for (last = line; last < lines.size(); ++last)
    {
        for (const QChar c : lines.at(last))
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
            else if (c == QLatin1Char(';') && depth == 0)
            {
                return;
            }
        }
        if (opened && depth <= 0)
        {
            return;
        }
    }
    last = qMin(last, static_cast<int>(lines.size()) - 1);
}

} // namespace

void c_code_insight::safe_delete()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QString name = editor->word_at(editor->textCursor().position());
    if (name.isEmpty())
    {
        m_notify(tr("Cannot perform refactoring.\nSelected element is not a symbol"), true);
        return;
    }
    const QJsonObject position = position_params(editor);
    // Collect the declaration and definition locations, then the usages.
    auto targets = std::make_shared<std::vector<location_t>>();
    auto run_delete = [this, targets, name]()
    {
        QHash<QString, QJsonArray> changes;
        QSet<QString> seen;
        for (const location_t& loc : *targets)
        {
            const QString key = QStringLiteral("%1:%2").arg(loc.path).arg(loc.line);
            if (seen.contains(key))
            {
                continue;
            }
            seen.insert(key);
            const QStringList lines = file_lines(m_editors, loc.path);
            int first = 0;
            int last = 0;
            declaration_extent(lines, loc.line, first, last);
            changes[c_lsp_client::uri(loc.path)].append(QJsonObject {
                { "range", QJsonObject { { "start", QJsonObject { { "line", first }, { "character", 0 } } },
                                         { "end", QJsonObject { { "line", last + 1 }, { "character", 0 } } } } },
                { "newText", QString() } });
        }
        QJsonObject map;
        for (auto it = changes.constBegin(); it != changes.constEnd(); ++it)
        {
            map.insert(it.key(), it.value());
        }
        const int files = apply_workspace_edit(QJsonObject { { "changes", map } });
        m_notify(tr("Safe Delete: '%1' deleted in %2 file(s)").arg(name).arg(files), false);
    };
    auto parse_into = [this, targets](const QJsonValue& result)
    {
        for (const location_t& loc : parse_locations(result))
        {
            targets->push_back(loc);
        }
    };
    lsp->request(
        QStringLiteral("textDocument/declaration"), position,
        [this, lsp, position, parse_into, targets, run_delete, name](const QJsonValue& declarations, const QString&)
        {
            parse_into(declarations);
            lsp->request(QStringLiteral("textDocument/definition"), position,
                         [this, lsp, position, parse_into, targets, run_delete, name](const QJsonValue& definitions,
                                                                                      const QString&)
                         {
                             parse_into(definitions);
                             if (targets->empty())
                             {
                                 m_notify(tr("Cannot perform refactoring.\nSelected element is not a symbol"), true);
                                 return;
                             }
                             QJsonObject params = position;
                             params.insert("context", QJsonObject { { "includeDeclaration", false } });
                             lsp->request(QStringLiteral("textDocument/references"), params,
                                          [this, targets, run_delete, name](const QJsonValue& result, const QString&)
                                          {
                                              // Usages inside the deleted declarations themselves (recursion, the
                                              // definition's own name) do not count.
                                              std::vector<location_t> usages;
                                              for (const location_t& loc : parse_locations(result))
                                              {
                                                  bool inside = false;
                                                  for (const location_t& target : *targets)
                                                  {
                                                      const QStringList lines = file_lines(m_editors, target.path);
                                                      int first = 0;
                                                      int last = 0;
                                                      declaration_extent(lines, target.line, first, last);
                                                      inside = inside || (loc.path == target.path &&
                                                                          loc.line >= first && loc.line <= last);
                                                  }
                                                  if (!inside)
                                                  {
                                                      usages.push_back(loc);
                                                  }
                                              }
                                              if (usages.empty())
                                              {
                                                  run_delete();
                                                  return;
                                              }
                                              QMessageBox box(QMessageBox::Warning, tr("Usages Detected"),
                                                              tr("%1 '%2' has %3 usage(s) that are not safe to delete.")
                                                                  .arg(tr("Symbol"), name)
                                                                  .arg(usages.size()),
                                                              QMessageBox::NoButton, m_window);
                                              QPushButton* view =
                                                  box.addButton(tr("View Usages"), QMessageBox::AcceptRole);
                                              QPushButton* anyway =
                                                  box.addButton(tr("Delete Anyway"), QMessageBox::DestructiveRole);
                                              box.addButton(QMessageBox::Cancel);
                                              box.setDefaultButton(view);
                                              box.exec();
                                              if (box.clickedButton() == view)
                                              {
                                                  m_results(tr("Usages of '%1'").arg(name), usages, false);
                                              }
                                              else if (box.clickedButton() == anyway)
                                              {
                                                  run_delete();
                                              }
                                          });
                         });
        });
}

} // namespace ts_ide
