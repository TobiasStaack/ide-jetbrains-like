/**
 * @file lsp/code_insight_change_signature.cpp
 * @brief c_code_insight: Change Signature (Ctrl+F6) for C/C++ functions. clangd has no such refactoring, so the
 *        declaration, definition and call sites (textDocument/references) are rewritten from their text.
 */
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "lsp/code_insight.h"
#include "lsp/lsp_client.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QVBoxLayout>
#include <memory>

namespace ts_ide
{

namespace
{

using parameter_t = signature_parameter_t;

/**
 * @brief Text of a file: the open editor's text if open, else the file on disk.
 */
QString file_text(c_editor_area* editors, const QString& path)
{
    for (c_code_editor* editor : editors->editors())
    {
        if (editor->file_path() == path)
        {
            return editor->toPlainText();
        }
    }
    QFile file(path);
    return file.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(file.readAll()) : QString();
}

/**
 * @brief Offset of a 0-based line/column in a text.
 */
int offset_of(const QString& text, int line, int column)
{
    int offset = 0;
    for (int i = 0; i < line && offset >= 0; ++i)
    {
        offset = text.indexOf(QLatin1Char('\n'), offset);
        offset = offset < 0 ? -1 : offset + 1;
    }
    return offset < 0 ? -1 : offset + column;
}

/**
 * @brief LSP position of an offset.
 */
QJsonObject position_of(const QString& text, int offset)
{
    const int line = static_cast<int>(text.left(offset).count(QLatin1Char('\n')));
    const int start = text.lastIndexOf(QLatin1Char('\n'), offset - 1) + 1;
    return QJsonObject { { "line", line }, { "character", offset - start } };
}

/**
 * @brief Finds the parenthesised list after a name: '(' and its matching ')'.
 * @param text  Text.
 * @param from  Offset after the name.
 * @param open  Receives the '(' offset.
 * @param close Receives the ')' offset.
 * @return False if there is no list (e.g. the name is not called here).
 */
bool paren_list(const QString& text, int from, int& open, int& close)
{
    open = from;
    while (open < text.size() && text.at(open).isSpace())
    {
        ++open;
    }
    if (open >= text.size() || text.at(open) != QLatin1Char('('))
    {
        return false;
    }
    int depth = 0;
    for (close = open; close < text.size(); ++close)
    {
        const QChar c = text.at(close);
        if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{'))
        {
            ++depth;
        }
        else if ((c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')) && --depth == 0)
        {
            return true;
        }
    }
    return false;
}

/**
 * @brief Splits a list at top-level commas (templates, calls and initialisers stay together).
 */
QStringList split_top_level(const QString& list)
{
    QStringList parts;
    int depth = 0;
    QString current;
    for (const QChar c : list)
    {
        if (c == QLatin1Char('(') || c == QLatin1Char('<') || c == QLatin1Char('[') || c == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (c == QLatin1Char(')') || c == QLatin1Char('>') || c == QLatin1Char(']') || c == QLatin1Char('}'))
        {
            --depth;
        }
        if (c == QLatin1Char(',') && depth == 0)
        {
            parts << current.trimmed();
            current.clear();
            continue;
        }
        current += c;
    }
    if (!current.trimmed().isEmpty())
    {
        parts << current.trimmed();
    }
    return parts;
}

/**
 * @brief Parses "const point& p = {}" into type, name and default value.
 */
parameter_t parse_parameter(const QString& text, int index)
{
    parameter_t p;
    p.original = index;
    QString decl = text;
    const QStringList eq = split_top_level(QString(decl).replace(QLatin1Char('='), QLatin1Char(',')));
    const int equals = decl.indexOf(QLatin1Char('='));
    if (equals >= 0 && eq.size() > 1)
    {
        p.default_value = decl.mid(equals + 1).trimmed();
        decl = decl.left(equals).trimmed();
    }
    static const QRegularExpression name(QStringLiteral("([A-Za-z_][A-Za-z0-9_]*)\\s*(\\[[^\\]]*\\])?$"));
    const QRegularExpressionMatch match = name.match(decl);
    if (match.hasMatch() && match.capturedStart(1) > 0)
    {
        p.name = match.captured(1);
        p.type = (decl.left(match.capturedStart(1)) + match.captured(2)).trimmed();
    }
    else
    {
        p.type = decl.trimmed();
    }
    return p;
}

/**
 * @brief Formats a parameter list for a declaration or definition.
 */
QString format_parameters(const std::vector<parameter_t>& parameters, bool defaults)
{
    QStringList parts;
    for (const parameter_t& p : parameters)
    {
        QString text = p.type;
        if (!p.name.isEmpty())
        {
            text += QLatin1Char(' ') + p.name;
        }
        // New parameters use the default value column for the call sites only (the reference behaviour).
        if (defaults && p.original >= 0 && !p.default_value.isEmpty())
        {
            text += QStringLiteral(" = ") + p.default_value;
        }
        parts << text;
    }
    return parts.join(QStringLiteral(", "));
}

} // namespace

void c_code_insight::change_signature(signature_fn then)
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
        m_notify(tr("Cannot perform refactoring.\nThe caret should be positioned at the name of the function to be "
                    "refactored"),
                 true);
        return;
    }
    const QJsonObject position = position_params(editor);
    auto targets = std::make_shared<std::vector<location_t>>();
    auto collect = [targets](const std::vector<location_t>& locations)
    {
        for (const location_t& loc : locations)
        {
            bool known = false;
            for (const location_t& t : *targets)
            {
                known = known || (t.path == loc.path && t.line == loc.line && t.column == loc.column);
            }
            if (!known)
            {
                targets->push_back(loc);
            }
        }
    };
    lsp->request(
        QStringLiteral("textDocument/declaration"), position,
        [this, lsp, position, targets, collect, name, then](const QJsonValue& declarations, const QString&)
        {
            collect(parse_locations(declarations));
            lsp->request(
                QStringLiteral("textDocument/definition"), position,
                [this, lsp, position, targets, collect, name, then](const QJsonValue& definitions, const QString&)
                {
                    collect(parse_locations(definitions));
                    if (targets->empty())
                    {
                        m_notify(tr("Cannot perform refactoring.\nThe caret should be positioned at the name of the "
                                    "function to be refactored"),
                                 true);
                        return;
                    }
                    // Parse the signature from the first declaration.
                    const location_t& first = targets->front();
                    const QString text = file_text(m_editors, first.path);
                    const int at = offset_of(text, first.line, first.column);
                    int open = 0;
                    int close = 0;
                    if (at < 0 || !paren_list(text, at + name.size(), open, close))
                    {
                        m_notify(tr("Cannot perform refactoring.\n'%1' is not a function").arg(name), true);
                        return;
                    }
                    std::vector<parameter_t> original;
                    const QStringList parts = split_top_level(text.mid(open + 1, close - open - 1));
                    for (int i = 0; i < parts.size(); ++i)
                    {
                        if (parts.at(i) != QLatin1String("void"))
                        {
                            original.push_back(parse_parameter(parts.at(i), i));
                        }
                    }
                    const int line_start = text.lastIndexOf(QLatin1Char('\n'), at - 1) + 1;
                    QString return_type = text.mid(line_start, at - line_start).trimmed();
                    static const QRegularExpression qualifier(QStringLiteral("([A-Za-z_][A-Za-z0-9_]*::)+$"));
                    return_type.remove(qualifier);
                    return_type = return_type.trimmed();
                    QJsonObject params = position;
                    params.insert("context", QJsonObject { { "includeDeclaration", false } });
                    lsp->request(
                        QStringLiteral("textDocument/references"), params,
                        [this, targets, name, original, return_type, then](const QJsonValue& refs, const QString&)
                        {
                            if (then)
                            {
                                then(name, return_type, original, *targets, parse_locations(refs));
                                return;
                            }
                            change_signature_dialog(name, return_type, original, *targets, parse_locations(refs));
                        });
                });
        });
}

void c_code_insight::change_signature_dialog(const QString& name, const QString& return_type,
                                             const std::vector<parameter_t>& original,
                                             const std::vector<location_t>& declarations,
                                             const std::vector<location_t>& usages)
{
    QDialog dialog(m_window);
    dialog.setWindowTitle(tr("Change Signature"));
    dialog.resize(720, 520);
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    auto* return_edit = new QLineEdit(return_type, &dialog);
    auto* name_edit = new QLineEdit(name, &dialog);
    form->addRow(tr("Return type:"), return_edit);
    form->addRow(tr("Name:"), name_edit);
    layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Parameters"), &dialog));
    auto* table = new QTableWidget(0, 3, &dialog);
    table->setHorizontalHeaderLabels({ tr("Type"), tr("Name"), tr("Default value") });
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto add_row = [table](const parameter_t& p)
    {
        const int row = table->rowCount();
        table->insertRow(row);
        auto* type = new QTableWidgetItem(p.type);
        type->setData(Qt::UserRole, p.original);
        table->setItem(row, 0, type);
        table->setItem(row, 1, new QTableWidgetItem(p.name));
        table->setItem(row, 2, new QTableWidgetItem(p.default_value));
    };
    for (const parameter_t& p : original)
    {
        add_row(p);
    }
    auto* buttons_row = new QHBoxLayout;
    auto* add = new QPushButton(tr("Add"), &dialog);
    auto* remove = new QPushButton(tr("Remove"), &dialog);
    auto* up = new QPushButton(tr("Move Up"), &dialog);
    auto* down = new QPushButton(tr("Move Down"), &dialog);
    for (QPushButton* b : { add, remove, up, down })
    {
        buttons_row->addWidget(b);
    }
    buttons_row->addStretch();
    auto* body = new QHBoxLayout;
    body->addWidget(table, 1);
    layout->addLayout(body, 1);
    layout->addLayout(buttons_row);
    layout->addWidget(new QLabel(tr("Signature Preview"), &dialog));
    auto* preview = new QPlainTextEdit(&dialog);
    preview->setReadOnly(true);
    preview->setFont(editor_font());
    preview->setMaximumHeight(70);
    layout->addWidget(preview);
    auto* box = new QDialogButtonBox(&dialog);
    box->addButton(tr("Refactor"), QDialogButtonBox::AcceptRole);
    box->addButton(QDialogButtonBox::Cancel);
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto read_table = [table]()
    {
        std::vector<parameter_t> list;
        for (int row = 0; row < table->rowCount(); ++row)
        {
            parameter_t p;
            p.type = table->item(row, 0) ? table->item(row, 0)->text().trimmed() : QString();
            p.original = table->item(row, 0) ? table->item(row, 0)->data(Qt::UserRole).toInt() : -1;
            p.name = table->item(row, 1) ? table->item(row, 1)->text().trimmed() : QString();
            p.default_value = table->item(row, 2) ? table->item(row, 2)->text().trimmed() : QString();
            list.push_back(p);
        }
        return list;
    };
    auto update_preview = [=]()
    {
        preview->setPlainText(QStringLiteral("%1 %2(%3)")
                                  .arg(return_edit->text().trimmed(), name_edit->text().trimmed(),
                                       format_parameters(read_table(), true)));
    };
    update_preview();
    connect(table, &QTableWidget::itemChanged, &dialog, update_preview);
    connect(return_edit, &QLineEdit::textChanged, &dialog, update_preview);
    connect(name_edit, &QLineEdit::textChanged, &dialog, update_preview);
    connect(add, &QPushButton::clicked, &dialog,
            [=]()
            {
                parameter_t p;
                p.type = QStringLiteral("int");
                p.name = QStringLiteral("i");
                p.default_value = QStringLiteral("0");
                add_row(p);
                update_preview();
            });
    connect(remove, &QPushButton::clicked, &dialog,
            [=]()
            {
                if (table->currentRow() >= 0)
                {
                    table->removeRow(table->currentRow());
                    update_preview();
                }
            });
    auto move = [=](int delta)
    {
        const int row = table->currentRow();
        const int target = row + delta;
        if (row < 0 || target < 0 || target >= table->rowCount())
        {
            return;
        }
        for (int column = 0; column < 3; ++column)
        {
            QTableWidgetItem* a = table->takeItem(row, column);
            QTableWidgetItem* b = table->takeItem(target, column);
            table->setItem(row, column, b);
            table->setItem(target, column, a);
        }
        table->setCurrentCell(target, table->currentColumn());
        update_preview();
    };
    connect(up, &QPushButton::clicked, &dialog, [=]() { move(-1); });
    connect(down, &QPushButton::clicked, &dialog, [=]() { move(1); });
    if (qEnvironmentVariableIsSet("TS_IDE_CHANGE_SIGNATURE_TEST"))
    {
        // Test hook: swap the parameters, add one and grab the dialog.
        add->click();
        table->setCurrentCell(0, 0);
        move(1);
        dialog.show();
        dialog.grab().save(qEnvironmentVariable("TS_IDE_CHANGE_SIGNATURE_TEST"));
        dialog.accept();
    }
    else if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    const std::vector<parameter_t> parameters = read_table();
    const QString new_name = name_edit->text().trimmed();
    const QString new_return = return_edit->text().trimmed();
    apply_signature(name, return_type, new_name, new_return, parameters, declarations, usages, {});
}

void c_code_insight::apply_signature(const QString& name, const QString& return_type, const QString& new_name,
                                     const QString& new_return, const std::vector<signature_parameter_t>& parameters,
                                     const std::vector<location_t>& declarations, const std::vector<location_t>& usages,
                                     const QHash<QString, QJsonArray>& extra)
{
    // Rewrite declarations (with default values only when there is a separate definition) and call sites.
    QHash<QString, QJsonArray> changes = extra;
    const bool separate = declarations.size() > 1;
    auto edit = [&changes](const QString& path, const QString& text, int from, int to, const QString& replacement)
    {
        changes[c_lsp_client::uri(path)].append(QJsonObject {
            { "range", QJsonObject { { "start", position_of(text, from) }, { "end", position_of(text, to) } } },
            { "newText", replacement } });
    };
    for (size_t i = 0; i < declarations.size(); ++i)
    {
        const location_t& loc = declarations[i];
        const QString text = file_text(m_editors, loc.path);
        const int at = offset_of(text, loc.line, loc.column);
        int open = 0;
        int close = 0;
        if (at < 0 || !paren_list(text, at + name.size(), open, close))
        {
            continue;
        }
        const bool definition = separate && i + 1 == declarations.size();
        if (new_return != return_type && !return_type.isEmpty())
        {
            const int line_start = text.lastIndexOf(QLatin1Char('\n'), at - 1) + 1;
            const int found = text.lastIndexOf(return_type, at);
            if (found >= line_start)
            {
                edit(loc.path, text, found, found + return_type.size(), new_return);
            }
        }
        edit(loc.path, text, at, at + name.size(), new_name);
        edit(loc.path, text, open + 1, close, format_parameters(parameters, !definition));
    }
    for (const location_t& loc : usages)
    {
        bool is_declaration = false;
        for (const location_t& d : declarations)
        {
            is_declaration = is_declaration || (d.path == loc.path && d.line == loc.line && d.column == loc.column);
        }
        if (is_declaration)
        {
            continue;
        }
        const QString text = file_text(m_editors, loc.path);
        const int at = offset_of(text, loc.line, loc.column);
        int open = 0;
        int close = 0;
        if (at < 0)
        {
            continue;
        }
        edit(loc.path, text, at, at + name.size(), new_name);
        if (!paren_list(text, at + name.size(), open, close))
        {
            continue;
        }
        const QStringList args = split_top_level(text.mid(open + 1, close - open - 1));
        QStringList out;
        for (const parameter_t& p : parameters)
        {
            out << (p.original >= 0 && p.original < args.size()
                        ? args.at(p.original)
                        : (p.default_value.isEmpty() ? p.name : p.default_value));
        }
        // Trailing arguments that equal the default value can stay implicit; new ones are written out.
        edit(loc.path, text, open + 1, close, out.join(QStringLiteral(", ")));
    }
    QJsonObject map;
    for (auto it = changes.constBegin(); it != changes.constEnd(); ++it)
    {
        map.insert(it.key(), it.value());
    }
    const int files = apply_workspace_edit(QJsonObject { { "changes", map } });
    m_notify(tr("Change Signature: updated %1 call site(s) in %2 file(s)").arg(usages.size()).arg(files), false);
}

} // namespace ts_ide
