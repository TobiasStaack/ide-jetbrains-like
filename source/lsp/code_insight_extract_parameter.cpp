/**
 * @file lsp/code_insight_extract_parameter.cpp
 * @brief c_code_insight: Extract Parameter (Ctrl+Alt+P). clangd has no such tweak, so the expression type comes from
 *        clangd's textDocument/ast extension, the function from textDocument/documentSymbol, and the rewrite from
 *        Change Signature (the expression becomes the argument at every call site).
 */
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "lsp/code_insight.h"
#include "lsp/lsp_client.h"

#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QRegularExpression>
#include <QTextBlock>

namespace ts_ide
{

namespace
{

/**
 * @brief Finds the innermost function symbol whose range contains a line.
 * @param symbols DocumentSymbol[].
 * @param line    0-based line.
 * @param found   Receives the symbol.
 */
void find_function(const QJsonArray& symbols, int line, QJsonObject& found)
{
    for (const QJsonValue& value : symbols)
    {
        const QJsonObject symbol = value.toObject();
        const QJsonObject range = symbol.value("range").toObject();
        const int start = range.value("start").toObject().value("line").toInt();
        const int end = range.value("end").toObject().value("line").toInt();
        if (line < start || line > end)
        {
            continue;
        }
        const int kind = symbol.value("kind").toInt();
        if (kind == 12 || kind == 6 || kind == 9)
        {
            found = symbol;
        }
        find_function(symbol.value("children").toArray(), line, found);
    }
}

/**
 * @brief Type of an expression from a clangd AST node ("arcana" holds the clang dump: "... 'int' ...").
 * @param node ASTNode.
 * @return Parameter type (arrays decay to pointers), or empty.
 */
QString expression_type(const QJsonObject& node)
{
    static const QRegularExpression quoted(QStringLiteral("'([^']+)'"));
    const QRegularExpressionMatch match = quoted.match(node.value("arcana").toString());
    if (!match.hasMatch())
    {
        return {};
    }
    QString type = match.captured(1);
    static const QRegularExpression array(QStringLiteral("\\s*\\[\\d*\\]$"));
    if (array.match(type).hasMatch())
    {
        type.remove(array);
        type += QLatin1Char('*');
        if (!type.startsWith(QLatin1String("const ")))
        {
            type.prepend(QStringLiteral("const "));
        }
    }
    // A by-value parameter drops top-level const (the member of a const object is "const int").
    if (type.startsWith(QLatin1String("const ")) && !type.endsWith(QLatin1Char('*')) &&
        !type.endsWith(QLatin1Char('&')))
    {
        type.remove(0, 6);
    }
    return type;
}

} // namespace

void c_code_insight::extract_parameter()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QTextCursor cursor = editor->textCursor();
    const QString expression = cursor.selectedText().trimmed();
    if (expression.isEmpty() || expression.contains(QChar(0x2029)))
    {
        m_notify(tr("Cannot perform refactoring.\nSelected block should represent an expression"), true);
        return;
    }
    const QTextBlock first = editor->document()->findBlock(cursor.selectionStart());
    const int line = first.blockNumber();
    const int from = cursor.selectionStart() - first.position();
    const int to = cursor.selectionEnd() - first.position();
    const QString uri = c_lsp_client::uri(editor->file_path());
    const QJsonObject range { { "start", QJsonObject { { "line", line }, { "character", from } } },
                              { "end", QJsonObject { { "line", line }, { "character", to } } } };
    lsp->request(
        QStringLiteral("textDocument/ast"),
        QJsonObject { { "textDocument", QJsonObject { { "uri", uri } } }, { "range", range } },
        [this, lsp, editor, uri, range, expression, line](const QJsonValue& ast, const QString&)
        {
            QString type = expression_type(ast.toObject());
            bool ok = false;
            const QString name =
                QInputDialog::getText(
                    m_window, tr("Extract Parameter"),
                    tr("Parameter of type %1. Name:").arg(type.isEmpty() ? QStringLiteral("auto") : type),
                    QLineEdit::Normal, QStringLiteral("value"), &ok)
                    .trimmed();
            if (!ok || name.isEmpty())
            {
                return;
            }
            if (type.isEmpty())
            {
                type = QStringLiteral("auto");
            }
            lsp->request(
                QStringLiteral("textDocument/documentSymbol"),
                QJsonObject { { "textDocument", QJsonObject { { "uri", uri } } } },
                [this, editor, uri, range, expression, line, type, name](const QJsonValue& symbols, const QString&)
                {
                    QJsonObject function;
                    find_function(symbols.toArray(), line, function);
                    if (function.isEmpty())
                    {
                        m_notify(tr("Cannot perform refactoring.\nSelected expression is not inside a function"), true);
                        return;
                    }
                    // Change Signature works from the function name.
                    const QJsonObject start = function.value("selectionRange").toObject().value("start").toObject();
                    QTextCursor caret = editor->textCursor();
                    caret.setPosition(
                        editor->document_position(start.value("line").toInt(), start.value("character").toInt()));
                    editor->setTextCursor(caret);
                    change_signature(
                        [this, uri, range, expression, type,
                         name](const QString& function_name, const QString& return_type,
                               const std::vector<signature_parameter_t>& parameters,
                               const std::vector<location_t>& declarations, const std::vector<location_t>& usages)
                        {
                            std::vector<signature_parameter_t> extended = parameters;
                            signature_parameter_t added;
                            added.type = type;
                            added.name = name;
                            added.default_value = expression;
                            extended.push_back(added);
                            QHash<QString, QJsonArray> extra;
                            extra[uri].append(QJsonObject { { "range", range }, { "newText", name } });
                            apply_signature(function_name, return_type, function_name, return_type, extended,
                                            declarations, usages, extra);
                        });
                });
        });
}

} // namespace ts_ide
