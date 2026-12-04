/**
 * @file lsp/code_insight_members.cpp
 * @brief c_code_insight: Pull Members Up, Push Members Down and Move for C/C++. clangd has none of them; classes come
 *        from the text (brace matching on a comment/string mask), base classes from textDocument/definition and
 *        derived classes from the type hierarchy.
 */
#include "editor/code_editor.h"
#include "editor/cpp_editor_tools.h"
#include "editor/editor_area.h"
#include "lsp/code_insight.h"
#include "lsp/lsp_client.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QUrl>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief One member declaration of a class body.
 */
struct member_t
{
    int start = 0;  ///< Start offset (line start).
    int end = 0;    ///< End offset (after the line break).
    QString text;   ///< Declaration text (whole lines).
    QString access; ///< Access specifier in effect ("public" …).
    QString label;  ///< One-line label for the dialog.
};

/**
 * @brief A class found around the caret.
 */
struct class_t
{
    QString name;           ///< Class name.
    QStringList bases;      ///< Base class names (without access and template arguments).
    int name_offset = -1;   ///< Offset of the name.
    int open = -1;          ///< Offset of '{'.
    int close = -1;         ///< Offset of the matching '}'.
    bool is_struct = false; ///< Struct (default access public).
};

/**
 * @brief Text of a file: the open editor's text if open, else the file on disk.
 */
QString document_text(c_editor_area* editors, const QString& path)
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
 * @brief Matching closing brace in masked text.
 */
int match_brace(const QString& mask, int open)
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
 * @brief Parses the class whose header is in front of an opening brace.
 * @return False if the brace does not open a class or struct.
 */
bool parse_class(const QString& text, const QString& mask, int open, class_t& out)
{
    int start = open - 1;
    while (start >= 0 && mask.at(start) != QLatin1Char(';') && mask.at(start) != QLatin1Char('{') &&
           mask.at(start) != QLatin1Char('}'))
    {
        --start;
    }
    const QString header = mask.mid(start + 1, open - start - 1);
    static const QRegularExpression pattern(QStringLiteral(
        "\\b(class|struct)\\s+(?:\\[\\[[^\\]]*\\]\\]\\s*)?([A-Za-z_][A-Za-z0-9_]*)\\s*(?:final\\s*)?(?::([^{]*))?$"));
    const QRegularExpressionMatch match = pattern.match(header.trimmed());
    if (!match.hasMatch())
    {
        return false;
    }
    out.is_struct = match.captured(1) == QLatin1String("struct");
    out.name = match.captured(2);
    out.name_offset =
        start + 1 + static_cast<int>(header.indexOf(QRegularExpression(QStringLiteral("\\b%1\\b").arg(out.name))));
    out.open = open;
    out.close = match_brace(mask, open);
    out.bases.clear();
    QString bases = match.captured(3);
    bases.remove(QRegularExpression(QStringLiteral("<[^<>]*>")));
    for (QString base : bases.split(QLatin1Char(','), Qt::SkipEmptyParts))
    {
        base.remove(QRegularExpression(QStringLiteral("\\b(public|protected|private|virtual)\\b")));
        base = base.trimmed();
        if (!base.isEmpty())
        {
            out.bases << base;
        }
    }
    return out.close > 0;
}

/**
 * @brief Finds the innermost class around an offset.
 */
bool enclosing_class(const QString& text, const QString& mask, int offset, class_t& out)
{
    int depth = 0;
    for (int i = qMin(offset, static_cast<int>(mask.size())) - 1; i >= 0; --i)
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
            }
            else if (parse_class(text, mask, i, out))
            {
                return true;
            }
        }
    }
    // The caret on the class header line.
    const int brace = mask.indexOf(QLatin1Char('{'), offset);
    return brace >= 0 && mask.mid(offset, brace - offset).count(QLatin1Char(';')) == 0 &&
           parse_class(text, mask, brace, out);
}

/**
 * @brief Member declarations of a class body, split at top-level ';' and '}' (access specifiers tracked).
 */
std::vector<member_t> class_members(const QString& text, const QString& mask, const class_t& cls)
{
    std::vector<member_t> members;
    QString access = cls.is_struct ? QStringLiteral("public") : QStringLiteral("private");
    static const QRegularExpression specifier(QStringLiteral("^\\s*(public|protected|private)\\s*:"));
    int depth = 0;
    int start = cls.open + 1;
    for (int i = cls.open + 1; i < cls.close; ++i)
    {
        const QChar c = mask.at(i);
        if (c == QLatin1Char('{'))
        {
            ++depth;
            continue;
        }
        if (c == QLatin1Char('}'))
        {
            --depth;
        }
        if (depth == 0 && c == QLatin1Char(':'))
        {
            const QRegularExpressionMatch m = specifier.match(mask.mid(start, i - start + 1));
            if (m.hasMatch() && mask.mid(start, i - start + 1).trimmed().endsWith(QLatin1Char(':')) &&
                !mask.mid(start, i - start + 1).contains(QLatin1String("::")))
            {
                access = m.captured(1);
                start = i + 1;
                continue;
            }
        }
        if (depth != 0 || (c != QLatin1Char(';') && c != QLatin1Char('}')))
        {
            continue;
        }
        int end = i + 1;
        if (c == QLatin1Char('}'))
        {
            // "} ;" after an inline definition belongs to it.
            int k = end;
            while (k < cls.close && (mask.at(k) == QLatin1Char(' ') || mask.at(k) == QLatin1Char('\t')))
            {
                ++k;
            }
            if (k < cls.close && mask.at(k) == QLatin1Char(';'))
            {
                end = k + 1;
                i = k;
            }
        }
        // Whole lines: from the first non-space line to the line break after the end.
        int from = start;
        while (from < end && text.at(from).isSpace())
        {
            ++from;
        }
        from = text.lastIndexOf(QLatin1Char('\n'), from - 1) + 1;
        int to = text.indexOf(QLatin1Char('\n'), end - 1);
        to = to < 0 ? end : to + 1;
        if (to > cls.close)
        {
            to = end;
        }
        member_t member;
        member.start = from;
        member.end = to;
        member.text = text.mid(from, to - from);
        member.access = access;
        member.label = member.text.simplified();
        if (member.label.size() > 90)
        {
            member.label = member.label.left(87) + QStringLiteral("...");
        }
        // Constructors and destructors belong to their class and are not offered.
        const QRegularExpression special(
            QStringLiteral("^(?:explicit\\s+|virtual\\s+|constexpr\\s+|inline\\s+)*~?%1\\s*\\(").arg(cls.name));
        if (!member.label.isEmpty() && member.label != QLatin1String(";") && !special.match(member.label).hasMatch())
        {
            members.push_back(member);
        }
        start = std::max(i + 1, to);
        i = start - 1;
    }
    return members;
}

/**
 * @brief Access specifier in effect at the end of a class body.
 */
QString trailing_access(const QString& text, const QString& mask, const class_t& cls)
{
    QString access = cls.is_struct ? QStringLiteral("public") : QStringLiteral("private");
    static const QRegularExpression specifier(QStringLiteral("(?:^|[;{}\\s])(public|protected|private)\\s*:(?!:)"));
    QRegularExpressionMatchIterator it = specifier.globalMatch(mask.mid(cls.open + 1, cls.close - cls.open - 1));
    while (it.hasNext())
    {
        access = it.next().captured(1);
    }
    Q_UNUSED(text);
    return access;
}

/**
 * @brief Member text for insertion before a closing brace, with access specifiers where the access changes.
 */
QString members_text(const std::vector<member_t>& members, const QString& closing_indent, const QString& current)
{
    QString out;
    QString access = current;
    for (const member_t& m : members)
    {
        if (m.access != access)
        {
            out += closing_indent + m.access + QStringLiteral(":\n");
            access = m.access;
        }
        out += m.text.endsWith(QLatin1Char('\n')) ? m.text : m.text + QLatin1Char('\n');
    }
    return out;
}

/**
 * @brief LSP position of an offset in a text.
 */
QJsonObject lsp_position(const QString& text, int offset)
{
    const int line = static_cast<int>(text.left(offset).count(QLatin1Char('\n')));
    const int start = text.lastIndexOf(QLatin1Char('\n'), offset - 1) + 1;
    return QJsonObject { { "line", line }, { "character", offset - start } };
}

/**
 * @brief TextEdit JSON.
 */
QJsonObject text_edit(const QString& text, int from, int to, const QString& replacement)
{
    return QJsonObject { { "range",
                           QJsonObject { { "start", lsp_position(text, from) }, { "end", lsp_position(text, to) } } },
                         { "newText", replacement } };
}

/**
 * @brief Members dialog of Pull Members Up / Push Members Down.
 * @param parent   Parent.
 * @param title    Window title.
 * @param caption  Caption above the target combo.
 * @param targets  Target classes.
 * @param members  Members.
 * @param target   Receives the chosen target index.
 * @param chosen   Receives the checked members.
 * @return True if accepted.
 */
bool members_dialog(QWidget* parent, const QString& title, const QString& caption, const QStringList& targets,
                    const std::vector<member_t>& members, int& target, std::vector<member_t>& chosen)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.resize(640, 440);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(caption, &dialog));
    auto* combo = new QComboBox(&dialog);
    combo->addItems(targets);
    combo->setEnabled(targets.size() > 1);
    layout->addWidget(combo);
    layout->addWidget(new QLabel(QObject::tr("Members to be moved (static members can not be moved)"), &dialog));
    auto* list = new QListWidget(&dialog);
    for (const member_t& m : members)
    {
        auto* item = new QListWidgetItem(QStringLiteral("%1  %2").arg(m.label, m.access), list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    layout->addWidget(list, 1);
    auto* box = new QDialogButtonBox(&dialog);
    box->addButton(QObject::tr("Refactor"), QDialogButtonBox::AcceptRole);
    box->addButton(QDialogButtonBox::Cancel);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(box);
    const QString test = qEnvironmentVariable("TS_IDE_MEMBERS_TEST");
    if (!test.isEmpty())
    {
        // Test hook: check the first member and grab the dialog.
        if (list->count() > 0)
        {
            list->item(0)->setCheckState(Qt::Checked);
        }
        dialog.show();
        dialog.grab().save(test);
    }
    else if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }
    target = combo->currentIndex();
    for (int i = 0; i < list->count(); ++i)
    {
        if (list->item(i)->checkState() == Qt::Checked)
        {
            chosen.push_back(members[i]);
        }
    }
    return !chosen.empty();
}

} // namespace

void c_code_insight::pull_members_up()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QString path = editor->file_path();
    const QString text = editor->toPlainText();
    const QString mask = cpp_code_mask(text);
    class_t cls;
    if (!enclosing_class(text, mask, editor->textCursor().position(), cls))
    {
        m_notify(tr("Cannot perform refactoring.\nThe caret should be inside a class"), true);
        return;
    }
    if (cls.bases.isEmpty())
    {
        m_notify(tr("Cannot perform refactoring.\nClass %1 does not have base classes").arg(cls.name), true);
        return;
    }
    const std::vector<member_t> members = class_members(text, mask, cls);
    int target = 0;
    std::vector<member_t> chosen;
    if (!members_dialog(m_window, tr("Pull Members Up"), tr("Pull up members of %1 to:").arg(cls.name), cls.bases,
                        members, target, chosen))
    {
        return;
    }
    // Locate the base class through its name in the derived class header.
    const QString base = cls.bases.at(target);
    const int base_offset = mask.indexOf(
        QRegularExpression(
            QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(base.section(QStringLiteral("::"), -1)))),
        cls.name_offset + cls.name.size());
    const QJsonObject params { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(path) } } },
                               { "position", lsp_position(text, base_offset) } };
    lsp->request(
        QStringLiteral("textDocument/definition"), params,
        [this, path, text, chosen, base](const QJsonValue& result, const QString&)
        {
            const std::vector<location_t> locations = parse_locations(result);
            if (locations.empty())
            {
                m_notify(tr("Cannot perform refactoring.\nCannot find the definition of %1").arg(base), true);
                return;
            }
            const location_t& loc = locations.front();
            const QString base_text = loc.path == path ? text : document_text(m_editors, loc.path);
            const QString base_mask = cpp_code_mask(base_text);
            int offset = 0;
            for (int i = 0; i < loc.line; ++i)
            {
                offset = base_text.indexOf(QLatin1Char('\n'), offset) + 1;
            }
            offset += loc.column;
            const int open = base_mask.indexOf(QLatin1Char('{'), offset);
            class_t base_class;
            if (open < 0 || !parse_class(base_text, base_mask, open, base_class))
            {
                m_notify(tr("Cannot perform refactoring.\n%1 is not a class definition").arg(base), true);
                return;
            }
            const int close_line = base_text.lastIndexOf(QLatin1Char('\n'), base_class.close - 1) + 1;
            const QString closing_indent = base_text.mid(close_line, base_class.close - close_line);
            QHash<QString, QJsonArray> changes;
            const QString uri = c_lsp_client::uri(path);
            for (const member_t& m : chosen)
            {
                changes[uri].append(text_edit(text, m.start, m.end, QString()));
            }
            changes[c_lsp_client::uri(loc.path)].append(
                text_edit(base_text, close_line, close_line,
                          members_text(chosen, closing_indent, trailing_access(base_text, base_mask, base_class))));
            QJsonObject map;
            for (auto it = changes.constBegin(); it != changes.constEnd(); ++it)
            {
                map.insert(it.key(), it.value());
            }
            apply_workspace_edit(QJsonObject { { "changes", map } });
            m_notify(tr("Pulled %n member(s) up to %1", nullptr, static_cast<int>(chosen.size())).arg(base), false);
        });
}

void c_code_insight::push_members_down()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QString path = editor->file_path();
    const QString text = editor->toPlainText();
    const QString mask = cpp_code_mask(text);
    class_t cls;
    if (!enclosing_class(text, mask, editor->textCursor().position(), cls))
    {
        m_notify(tr("Cannot perform refactoring.\nThe caret should be inside a class"), true);
        return;
    }
    // Derived classes from the type hierarchy (clangd typeHierarchy/subtypes).
    const QJsonObject params { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(path) } } },
                               { "position", lsp_position(text, cls.name_offset) } };
    lsp->request(
        QStringLiteral("textDocument/prepareTypeHierarchy"), params,
        [this, lsp, path, text, mask, cls](const QJsonValue& items, const QString&)
        {
            const QJsonArray array = items.toArray();
            if (array.isEmpty())
            {
                m_notify(tr("Cannot perform refactoring.\nClass %1 has no derived classes").arg(cls.name), true);
                return;
            }
            lsp->request(
                QStringLiteral("typeHierarchy/subtypes"), QJsonObject { { "item", array.first() } },
                [this, path, text, mask, cls](const QJsonValue& subtypes, const QString&)
                {
                    const QJsonArray derived = subtypes.toArray();
                    if (derived.isEmpty())
                    {
                        m_notify(tr("Cannot perform refactoring.\nClass %1 has no derived classes").arg(cls.name),
                                 true);
                        return;
                    }
                    const std::vector<member_t> members = class_members(text, mask, cls);
                    QStringList names;
                    for (const QJsonValue& d : derived)
                    {
                        names << d.toObject().value("name").toString();
                    }
                    int target = 0;
                    std::vector<member_t> chosen;
                    if (!members_dialog(
                            m_window, tr("Push Members Down"),
                            tr("Push down members of %1 to: %2").arg(cls.name, names.join(QStringLiteral(", "))), names,
                            members, target, chosen))
                    {
                        return;
                    }
                    QHash<QString, QJsonArray> changes;
                    for (const member_t& m : chosen)
                    {
                        changes[c_lsp_client::uri(path)].append(text_edit(text, m.start, m.end, QString()));
                    }
                    // A copy goes into every direct subclass (the reference pushes into all of them).
                    for (const QJsonValue& d : derived)
                    {
                        const QJsonObject item = d.toObject();
                        const QString file = QUrl(item.value("uri").toString()).toLocalFile();
                        const QString sub_text = file == path ? text : document_text(m_editors, file);
                        const QString sub_mask = cpp_code_mask(sub_text);
                        const QJsonObject start = item.value("selectionRange").toObject().value("start").toObject();
                        int offset = 0;
                        for (int i = 0; i < start.value("line").toInt(); ++i)
                        {
                            offset = sub_text.indexOf(QLatin1Char('\n'), offset) + 1;
                        }
                        offset += start.value("character").toInt();
                        const int open = sub_mask.indexOf(QLatin1Char('{'), offset);
                        class_t sub;
                        if (open < 0 || !parse_class(sub_text, sub_mask, open, sub))
                        {
                            continue;
                        }
                        const int close_line = sub_text.lastIndexOf(QLatin1Char('\n'), sub.close - 1) + 1;
                        const QString closing_indent = sub_text.mid(close_line, sub.close - close_line);
                        changes[c_lsp_client::uri(file)].append(
                            text_edit(sub_text, close_line, close_line,
                                      members_text(chosen, closing_indent, trailing_access(sub_text, sub_mask, sub))));
                    }
                    QJsonObject map;
                    for (auto it = changes.constBegin(); it != changes.constEnd(); ++it)
                    {
                        map.insert(it.key(), it.value());
                    }
                    apply_workspace_edit(QJsonObject { { "changes", map } });
                    m_notify(tr("Pushed %n member(s) down", nullptr, static_cast<int>(chosen.size())), false);
                });
        });
}

void c_code_insight::move_declaration()
{
    c_code_editor* editor = nullptr;
    if (!client(editor))
    {
        return;
    }
    // The top-level declaration around the caret: from the last top-level boundary to its ';' or closing '}'.
    const QString text = editor->toPlainText();
    const QString mask = cpp_code_mask(text);
    const int caret = editor->textCursor().position();
    int depth = 0;
    int boundary = 0;
    for (int i = 0; i < caret && i < mask.size(); ++i)
    {
        const QChar c = mask.at(i);
        if (c == QLatin1Char('{'))
        {
            ++depth;
        }
        else if (c == QLatin1Char('}') && --depth == 0)
        {
            boundary = i + 1;
        }
        else if (c == QLatin1Char(';') && depth == 0)
        {
            boundary = i + 1;
        }
        else if (c == QLatin1Char('#') && depth == 0 && (i == 0 || text.at(i - 1) == QLatin1Char('\n')))
        {
            boundary = text.indexOf(QLatin1Char('\n'), i);
            boundary = boundary < 0 ? text.size() : boundary;
        }
    }
    if (depth != 0)
    {
        // Inside a body: the declaration that owns the outermost brace.
        int level = 0;
        for (int i = caret - 1; i >= 0; --i)
        {
            if (mask.at(i) == QLatin1Char('}'))
            {
                ++level;
            }
            else if (mask.at(i) == QLatin1Char('{') && --level < 0 && --depth == 0)
            {
                break;
            }
        }
    }
    int from = boundary;
    while (from < text.size() && text.at(from).isSpace())
    {
        ++from;
    }
    int end = -1;
    int d = 0;
    for (int i = from; i < mask.size(); ++i)
    {
        if (mask.at(i) == QLatin1Char('{'))
        {
            ++d;
        }
        else if (mask.at(i) == QLatin1Char('}') && --d == 0)
        {
            end = i + 1;
            if (end < mask.size() && mask.at(end) == QLatin1Char(';'))
            {
                ++end;
            }
            break;
        }
        else if (mask.at(i) == QLatin1Char(';') && d == 0)
        {
            end = i + 1;
            break;
        }
    }
    if (end < 0 || from >= end)
    {
        m_notify(tr("Cannot perform refactoring.\nThe caret should be on a top-level declaration"), true);
        return;
    }
    from = text.lastIndexOf(QLatin1Char('\n'), from - 1) + 1;
    int to = text.indexOf(QLatin1Char('\n'), end);
    to = to < 0 ? text.size() : to + 1;
    const QString declaration = text.mid(from, to - from);
    bool ok = false;
    const QString default_target = QFileInfo(editor->file_path()).dir().filePath(QStringLiteral("moved.cpp"));
    QString target =
        QInputDialog::getText(m_window, tr("Move"), tr("Move %1 to file:").arg(declaration.simplified().left(60)),
                              QLineEdit::Normal, qEnvironmentVariable("TS_IDE_MOVE_TEST", default_target), &ok)
            .trimmed();
    if (!ok || target.isEmpty())
    {
        return;
    }
    target = QFileInfo(QDir(QFileInfo(editor->file_path()).dir()), target).absoluteFilePath();
    if (target == editor->file_path())
    {
        return;
    }
    if (!QFileInfo::exists(target))
    {
        QFile create(target);
        if (!create.open(QIODevice::WriteOnly))
        {
            m_notify(tr("Cannot create %1").arg(target), true);
            return;
        }
    }
    const QString target_text = document_text(m_editors, target);
    QString insert = declaration;
    if (!target_text.isEmpty() && !target_text.endsWith(QStringLiteral("\n\n")))
    {
        insert.prepend(target_text.endsWith(QLatin1Char('\n')) ? QStringLiteral("\n") : QStringLiteral("\n\n"));
    }
    QJsonObject map;
    map.insert(c_lsp_client::uri(editor->file_path()), QJsonArray { text_edit(text, from, to, QString()) });
    map.insert(c_lsp_client::uri(target),
               QJsonArray { text_edit(target_text, target_text.size(), target_text.size(), insert) });
    apply_workspace_edit(QJsonObject { { "changes", map } });
    m_notify(tr("Moved to %1").arg(QFileInfo(target).fileName()), false);
}

} // namespace ts_ide
