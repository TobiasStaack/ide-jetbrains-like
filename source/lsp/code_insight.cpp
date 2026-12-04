/**
 * @file lsp/code_insight.cpp
 * @brief Implementation of c_code_insight.
 */
#include "lsp/code_insight.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/cpp_editor_tools.h"
#include "editor/editor_area.h"
#include "lsp/completion_popup.h"
#include "lsp/inlay_hints.h"
#include "lsp/inline_rename.h"
#include "lsp/lsp_client.h"
#include "lsp/lsp_manager.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QSaveFile>
#include <QScreen>
#include <QTextBlock>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace ts_ide
{

namespace
{

/**
 * @brief Converts LSP MarkupContent / MarkedString / arrays to HTML.
 * @param value Hover contents or documentation.
 * @return HTML (empty if nothing).
 */
QString markup_to_html(const QJsonValue& value)
{
    QString markdown;
    auto add = [&markdown](const QJsonValue& part)
    {
        if (part.isString())
        {
            markdown += part.toString() + QStringLiteral("\n\n");
        }
        else if (part.isObject())
        {
            const QJsonObject o = part.toObject();
            if (o.contains("language"))
            {
                markdown += QStringLiteral("```%1\n%2\n```\n\n")
                                .arg(o.value("language").toString(), o.value("value").toString());
            }
            else
            {
                markdown += o.value("value").toString() + QStringLiteral("\n\n");
            }
        }
    };
    if (value.isArray())
    {
        for (const QJsonValue& part : value.toArray())
        {
            add(part);
        }
    }
    else
    {
        add(value);
    }
    markdown = markdown.trimmed();
    if (markdown.isEmpty())
    {
        return {};
    }
    QTextDocument document;
    document.setMarkdown(markdown);
    return document.toHtml();
}

/**
 * @brief Reads a range position.
 * @param position LSP Position.
 * @param line     Receives the line.
 * @param column   Receives the character.
 */
void read_position(const QJsonObject& position, int& line, int& column)
{
    line = position.value("line").toInt();
    column = position.value("character").toInt();
}

} // namespace

c_code_insight::c_code_insight(c_editor_area* editors, c_lsp_manager* lsp, QWidget* window)
    : QObject(window), m_editors(editors), m_lsp(lsp), m_window(window)
{
    m_popup = new c_completion_popup(window);
    m_completion_timer = new QTimer(this);
    m_completion_timer->setSingleShot(true);
    m_completion_timer->setInterval(120);
    connect(m_completion_timer, &QTimer::timeout, this, [this]() { complete(true); });
    m_highlight_timer = new QTimer(this);
    m_highlight_timer->setSingleShot(true);
    m_highlight_timer->setInterval(350);
    connect(m_highlight_timer, &QTimer::timeout, this, &c_code_insight::highlight_usages);
    connect(lsp, &c_lsp_manager::apply_edit, this, [this](const QJsonObject& edit) { apply_workspace_edit(edit); });
    m_inlay_hints = new c_inlay_hints(lsp, this);
}

void c_code_insight::set_callbacks(open_fn open, notify_fn notify, results_fn results)
{
    m_open = std::move(open);
    m_notify = std::move(notify);
    m_results = std::move(results);
}

void c_code_insight::attach(c_code_editor* editor)
{
    m_lsp->attach(editor);
    cpp_install_live_templates(editor);
    m_inlay_hints->attach(editor);
    connect(editor, &c_code_editor::hover_requested, this,
            [this, editor](int line, int column, const QPoint& pos) { hover(editor, line, column, pos); });
    connect(editor, &c_code_editor::ctrl_clicked, this,
            [this](int, int) { goto_request(QStringLiteral("textDocument/definition"), tr("Choose Declaration")); });
    connect(editor, &c_code_editor::typed, this,
            [this, editor](const QString& text)
            {
                if (m_popup->active())
                {
                    return;
                }
                // IntelliJ pops completion up while typing identifiers and after member access characters.
                const QChar c = text.back();
                int start = 0;
                const QString word = editor->word_before_caret(&start);
                const QString before = editor->textCursor().block().text().left(editor->textCursor().positionInBlock());
                const bool trigger = c == QLatin1Char('.') || before.endsWith(QLatin1String("->")) ||
                                     before.endsWith(QLatin1String("::"));
                if (trigger || ((c.isLetter() || c == QLatin1Char('_')) && !word.isEmpty()))
                {
                    m_completion_timer->start();
                }
                if (c == QLatin1Char('('))
                {
                    QTimer::singleShot(150, this, &c_code_insight::parameter_info);
                }
            });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this,
            [this]()
            {
                if (c_code_editor* current = m_editors->current_editor())
                {
                    current->set_usage_highlights({});
                }
                m_highlight_timer->start();
            });
}

c_lsp_client* c_code_insight::client(c_code_editor*& editor, bool quiet)
{
    editor = m_editors->current_editor();
    if (!editor)
    {
        return nullptr;
    }
    c_lsp_client* result = m_lsp->client_for(editor->file_path());
    if (!result)
    {
        if (!quiet && m_notify)
        {
            m_notify(tr("No language server for %1 files. Install one (see Settings › Languages & Frameworks › "
                        "Language Servers).")
                         .arg(QFileInfo(editor->file_path()).suffix()),
                     true);
        }
        return nullptr;
    }
    m_lsp->flush(editor);
    return result;
}

QJsonObject c_code_insight::position_params(c_code_editor* editor)
{
    int line = 0;
    int column = 0;
    editor->caret_position(line, column);
    return QJsonObject { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(editor->file_path()) } } },
                         { "position", QJsonObject { { "line", line }, { "character", column } } } };
}

std::vector<location_t> c_code_insight::parse_locations(const QJsonValue& value)
{
    std::vector<location_t> result;
    auto add = [&result](const QJsonObject& o)
    {
        location_t loc;
        const bool link = o.contains("targetUri");
        loc.path = c_lsp_client::path(o.value(link ? "targetUri" : "uri").toString());
        const QJsonObject range = o.value(link ? "targetSelectionRange" : "range").toObject();
        read_position(range.value("start").toObject(), loc.line, loc.column);
        read_position(range.value("end").toObject(), loc.end_line, loc.end_column);
        result.push_back(loc);
    };
    if (value.isArray())
    {
        for (const QJsonValue& v : value.toArray())
        {
            add(v.toObject());
        }
    }
    else if (value.isObject())
    {
        add(value.toObject());
    }
    return result;
}

void c_code_insight::navigate(const QString& title, const std::vector<location_t>& locations)
{
    if (locations.empty())
    {
        if (m_notify)
        {
            m_notify(tr("Cannot find declaration to go to"), false);
        }
        return;
    }
    if (locations.size() == 1)
    {
        m_open(locations.front().path, locations.front().line + 1, locations.front().column + 1);
        return;
    }
    // Chooser popup, like IntelliJ's "Choose Declaration".
    QMenu* menu = new QMenu(m_window);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(title);
    for (const location_t& loc : locations)
    {
        QFile file(loc.path);
        QString text;
        if (file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
            text = lines.value(loc.line).trimmed();
        }
        menu->addAction(
            c_icon_painter::file_icon(QFileInfo(loc.path).fileName()),
            QStringLiteral("%1   %2:%3").arg(text.left(80), QFileInfo(loc.path).fileName()).arg(loc.line + 1), this,
            [this, loc]() { m_open(loc.path, loc.line + 1, loc.column + 1); });
    }
    c_code_editor* editor = m_editors->current_editor();
    menu->popup(editor ? editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()) : QCursor::pos());
}

void c_code_insight::goto_request(const QString& method, const QString& title)
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QString key = method.section(QLatin1Char('/'), 1) + QStringLiteral("Provider");
    if (!lsp->supports(key))
    {
        m_notify(tr("%1 does not support %2").arg(lsp->name(), method.section(QLatin1Char('/'), 1)), false);
        return;
    }
    const QString origin = editor->file_path();
    int line = 0;
    int column = 0;
    editor->caret_position(line, column);
    lsp->request(method, position_params(editor),
                 [this, title, origin, line, method, lsp](const QJsonValue& result, const QString& error)
                 {
                     if (!error.isEmpty())
                     {
                         m_notify(error, true);
                         return;
                     }
                     std::vector<location_t> locations = parse_locations(result);
                     // Ctrl+B on a declaration shows its usages (IntelliJ "Declaration or Usages").
                     if (method == QLatin1String("textDocument/definition") && locations.size() == 1 &&
                         locations.front().path == origin && locations.front().line == line)
                     {
                         find_usages();
                         return;
                     }
                     Q_UNUSED(lsp);
                     navigate(title, locations);
                 });
}

void c_code_insight::complete(bool automatic)
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor, automatic);
    if (!lsp || !lsp->supports(QStringLiteral("completionProvider")))
    {
        return;
    }
    int start = 0;
    editor->word_before_caret(&start);
    if (m_completion_request)
    {
        lsp->cancel(m_completion_request);
    }
    QJsonObject params = position_params(editor);
    params.insert("context", QJsonObject { { "triggerKind", 1 } });
    const int caret = editor->textCursor().position();
    m_completion_request =
        lsp->request(QStringLiteral("textDocument/completion"), params,
                     [this, editor, start, caret, automatic](const QJsonValue& result, const QString&)
                     {
                         m_completion_request = 0;
                         if (m_editors->current_editor() != editor || editor->textCursor().position() < caret)
                         {
                             return;
                         }
                         const QJsonArray list =
                             result.isArray() ? result.toArray() : result.toObject().value("items").toArray();
                         std::vector<completion_item_t> items;
                         for (const QJsonValue& v : list)
                         {
                             const QJsonObject o = v.toObject();
                             completion_item_t item;
                             item.label = o.value("label").toString().trimmed();
                             item.detail = o.value("detail").toString();
                             if (item.detail.isEmpty())
                             {
                                 item.detail = o.value("labelDetails").toObject().value("description").toString();
                             }
                             item.filter = o.value("filterText").toString(item.label);
                             item.insert = o.value("insertText").toString(item.label);
                             item.snippet = o.value("insertTextFormat").toInt() == 2;
                             item.kind = o.value("kind").toInt();
                             item.sort = o.value("sortText").toString();
                             item.raw = o;
                             items.push_back(item);
                         }
                         if (items.empty())
                         {
                             if (!automatic)
                             {
                                 m_notify(tr("No suggestions"), false);
                             }
                             return;
                         }
                         m_popup->show_items(editor, std::move(items), start);
                     });
}

void c_code_insight::show_doc_popup(const QString& html, const QPoint& global_pos)
{
    delete m_doc_popup;
    auto* popup = new QLabel(m_window, Qt::ToolTip | Qt::FramelessWindowHint);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setTextFormat(Qt::RichText);
    popup->setWordWrap(true);
    popup->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    on_theme_changed(
        popup,
        [=]()
        {
            const palette_t& pal = get_palette();
            popup->setStyleSheet(
                QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; padding: 10px 12px; }")
                    .arg(pal.menu_bg.name(), pal.text.name(), pal.menu_border.name()));
        });
    popup->setText(html);
    popup->setMaximumWidth(620);
    popup->adjustSize();
    QPoint pos = global_pos + QPoint(0, 18);
    const QRect screen =
        QGuiApplication::screenAt(global_pos) ? QGuiApplication::screenAt(global_pos)->availableGeometry() : QRect();
    if (screen.isValid())
    {
        pos.setX(qMin(pos.x(), screen.right() - popup->width()));
        if (pos.y() + popup->height() > screen.bottom())
        {
            pos.setY(global_pos.y() - popup->height() - 6);
        }
    }
    popup->move(pos);
    popup->show();
    m_doc_popup = popup;
    // Close when the caret moves or after the mouse leaves (simple and predictable).
    if (c_code_editor* editor = m_editors->current_editor())
    {
        connect(editor, &QPlainTextEdit::cursorPositionChanged, popup, &QWidget::close, Qt::SingleShotConnection);
    }
    QTimer::singleShot(15000, popup, &QWidget::close);
}

void c_code_insight::hover(c_code_editor* editor, int line, int column, const QPoint& global_pos)
{
    c_lsp_client* lsp = m_lsp->client_for(editor->file_path());
    if (!lsp || !lsp->supports(QStringLiteral("hoverProvider")))
    {
        return;
    }
    m_lsp->flush(editor);
    const QJsonObject params { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(editor->file_path()) } } },
                               { "position", QJsonObject { { "line", line }, { "character", column } } } };
    lsp->request(QStringLiteral("textDocument/hover"), params,
                 [this, global_pos](const QJsonValue& result, const QString&)
                 {
                     const QString html = markup_to_html(result.toObject().value("contents"));
                     if (!html.isEmpty())
                     {
                         show_doc_popup(html, global_pos);
                     }
                 });
}

void c_code_insight::parameter_info()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor, true);
    if (!lsp || !lsp->supports(QStringLiteral("signatureHelpProvider")))
    {
        return;
    }
    const QPoint pos = editor->viewport()->mapToGlobal(editor->cursorRect().topLeft() - QPoint(0, 40));
    lsp->request(QStringLiteral("textDocument/signatureHelp"), position_params(editor),
                 [this, pos](const QJsonValue& result, const QString&)
                 {
                     const QJsonObject help = result.toObject();
                     const QJsonArray signatures = help.value("signatures").toArray();
                     if (signatures.isEmpty())
                     {
                         return;
                     }
                     const int active_signature = help.value("activeSignature").toInt();
                     QStringList rows;
                     for (int s = 0; s < signatures.size(); ++s)
                     {
                         const QJsonObject sig = signatures.at(s).toObject();
                         const int active_parameter = sig.contains("activeParameter")
                                                          ? sig.value("activeParameter").toInt()
                                                          : help.value("activeParameter").toInt();
                         QString label = sig.value("label").toString();
                         const QJsonArray parameters = sig.value("parameters").toArray();
                         // Bold the active parameter (label offsets or substring).
                         if (active_parameter >= 0 && active_parameter < parameters.size())
                         {
                             const QJsonValue plabel = parameters.at(active_parameter).toObject().value("label");
                             int from = -1;
                             int to = -1;
                             if (plabel.isArray())
                             {
                                 from = plabel.toArray().at(0).toInt();
                                 to = plabel.toArray().at(1).toInt();
                             }
                             else
                             {
                                 from = static_cast<int>(label.indexOf(plabel.toString()));
                                 to = from + static_cast<int>(plabel.toString().size());
                             }
                             if (from >= 0 && to > from)
                             {
                                 label = label.left(from).toHtmlEscaped() + QStringLiteral("<b>") +
                                         label.mid(from, to - from).toHtmlEscaped() + QStringLiteral("</b>") +
                                         label.mid(to).toHtmlEscaped();
                             }
                             else
                             {
                                 label = label.toHtmlEscaped();
                             }
                         }
                         else
                         {
                             label = label.toHtmlEscaped();
                         }
                         rows << (s == active_signature
                                      ? label
                                      : QStringLiteral("<span style='color:#868a91'>%1</span>").arg(label));
                     }
                     show_doc_popup(QStringLiteral("<span style='font-family:\"JetBrains Mono\"'>%1</span>")
                                        .arg(rows.join(QStringLiteral("<br>"))),
                                    pos);
                 });
}

void c_code_insight::find_usages()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    if (!lsp->supports(QStringLiteral("referencesProvider")))
    {
        m_notify(tr("%1 does not support Find Usages").arg(lsp->name()), false);
        return;
    }
    const QString word = editor->word_at(editor->textCursor().position());
    QJsonObject params = position_params(editor);
    params.insert("context", QJsonObject { { "includeDeclaration", false } });
    m_notify(tr("Searching for usages of '%1'…").arg(word), false);
    lsp->request(QStringLiteral("textDocument/references"), params,
                 [this, word](const QJsonValue& result, const QString& error)
                 {
                     if (!error.isEmpty())
                     {
                         m_notify(error, true);
                         return;
                     }
                     const std::vector<location_t> locations = parse_locations(result);
                     if (locations.empty())
                     {
                         m_notify(tr("No usages of '%1' found in the project").arg(word), false);
                         return;
                     }
                     m_results(tr("Usages of '%1'").arg(word), locations, false);
                 });
}

int c_code_insight::apply_workspace_edit(const QJsonObject& edit)
{
    // Collect edits per file from "changes" and "documentChanges".
    QHash<QString, std::vector<text_edit_t>> per_file;
    auto collect = [&per_file](const QString& uri, const QJsonArray& edits)
    {
        for (const QJsonValue& value : edits)
        {
            const QJsonObject e = value.toObject();
            const QJsonObject range = e.value("range").toObject();
            text_edit_t t;
            read_position(range.value("start").toObject(), t.line, t.column);
            read_position(range.value("end").toObject(), t.end_line, t.end_column);
            t.text = e.value("newText").toString();
            per_file[c_lsp_client::path(uri)].push_back(t);
        }
    };
    const QJsonObject changes = edit.value("changes").toObject();
    for (auto it = changes.begin(); it != changes.end(); ++it)
    {
        collect(it.key(), it.value().toArray());
    }
    for (const QJsonValue& value : edit.value("documentChanges").toArray())
    {
        const QJsonObject change = value.toObject();
        const QString kind = change.value("kind").toString();
        if (kind == QLatin1String("rename"))
        {
            QFile::rename(c_lsp_client::path(change.value("oldUri").toString()),
                          c_lsp_client::path(change.value("newUri").toString()));
        }
        else if (kind == QLatin1String("create"))
        {
            QFile file(c_lsp_client::path(change.value("uri").toString()));
            if (file.open(QIODevice::WriteOnly | QIODevice::Append))
            {
                file.close();
            }
        }
        else if (kind == QLatin1String("delete"))
        {
            QFile::remove(c_lsp_client::path(change.value("uri").toString()));
        }
        else
        {
            collect(change.value("textDocument").toObject().value("uri").toString(), change.value("edits").toArray());
        }
    }

    for (auto it = per_file.begin(); it != per_file.end(); ++it)
    {
        // Open editors get an undoable edit; other files are rewritten on disk.
        c_code_editor* target = nullptr;
        for (c_code_editor* editor : m_editors->editors())
        {
            if (editor->file_path() == it.key())
            {
                target = editor;
            }
        }
        if (target)
        {
            target->apply_text_edits(it.value());
            continue;
        }
        QFile file(it.key());
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            continue;
        }
        QTextDocument document;
        document.setPlainText(QString::fromUtf8(file.readAll()));
        file.close();
        std::vector<text_edit_t> edits = it.value();
        std::sort(edits.begin(), edits.end(), [](const text_edit_t& a, const text_edit_t& b)
                  { return a.line != b.line ? a.line > b.line : a.column > b.column; });
        for (const text_edit_t& e : edits)
        {
            QTextCursor cursor(&document);
            const QTextBlock start = document.findBlockByNumber(e.line);
            const QTextBlock end = document.findBlockByNumber(e.end_line);
            cursor.setPosition(start.position() + qMin(e.column, start.length() - 1));
            cursor.setPosition(end.position() + qMin(e.end_column, end.length() - 1), QTextCursor::KeepAnchor);
            cursor.insertText(e.text);
        }
        QSaveFile out(it.key());
        if (out.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            out.write(document.toPlainText().toUtf8() +
                      (document.toPlainText().endsWith(QLatin1Char('\n')) ? "" : "\n"));
            out.commit();
        }
    }
    return static_cast<int>(per_file.size());
}

void c_code_insight::rename()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    if (!lsp->supports(QStringLiteral("renameProvider")))
    {
        m_notify(tr("%1 does not support Rename").arg(lsp->name()), false);
        return;
    }
    // Shift+F6 during an in-place rename opens the dialog with the typed name (the reference behaviour).
    if (c_inline_rename* session = c_inline_rename::active(editor))
    {
        const QString typed = session->current_name();
        session->cancel();
        rename_dialog(editor, typed);
        return;
    }
    const QString old_name = editor->word_at(editor->textCursor().position());
    if (old_name.isEmpty())
    {
        return;
    }
    QPointer<c_code_editor> target(editor);
    auto start_inline = [this, target, lsp, old_name]()
    {
        if (!target)
        {
            return;
        }
        // Occurrences in this file come from documentHighlight; the commit renames all files through the server.
        lsp->request(QStringLiteral("textDocument/documentHighlight"), position_params(target),
                     [this, target, old_name](const QJsonValue& result, const QString&)
                     {
                         if (!target)
                         {
                             return;
                         }
                         QList<QPair<int, int>> ranges;
                         for (const QJsonValue& v : result.toArray())
                         {
                             const QJsonObject range = v.toObject().value("range").toObject();
                             int l1 = 0;
                             int c1 = 0;
                             int l2 = 0;
                             int c2 = 0;
                             read_position(range.value("start").toObject(), l1, c1);
                             read_position(range.value("end").toObject(), l2, c2);
                             ranges << qMakePair(target->document_position(l1, c1), target->document_position(l2, c2));
                         }
                         if (ranges.isEmpty())
                         {
                             const int caret = target->textCursor().position();
                             const QTextBlock block = target->document()->findBlock(caret);
                             const int column = block.text().lastIndexOf(old_name, caret - block.position());
                             ranges << qMakePair(block.position() + qMax(0, column),
                                                 block.position() + qMax(0, column) + old_name.size());
                         }
                         c_code_editor* ed = target;
                         new c_inline_rename(
                             ed, ranges, old_name,
                             [this, target, old_name](const QString& name, int position)
                             {
                                 if (target)
                                 {
                                     rename_request(target, old_name, name, position);
                                 }
                             },
                             [this, target, old_name]()
                             {
                                 if (target)
                                 {
                                     rename_dialog(target, old_name);
                                 }
                             });
                     });
    };
    // The reference refuses before starting when the element cannot be renamed (prepareRename).
    const QJsonValue provider = lsp->capabilities().value("renameProvider");
    if (provider.isObject() && provider.toObject().value("prepareProvider").toBool())
    {
        lsp->request(QStringLiteral("textDocument/prepareRename"), position_params(editor),
                     [this, start_inline](const QJsonValue& result, const QString& error)
                     {
                         if (!error.isEmpty() || result.isNull() || result.isUndefined())
                         {
                             m_notify(tr("Cannot perform refactoring.\n%1")
                                          .arg(error.isEmpty() ? tr("The caret should be positioned at the symbol "
                                                                    "to be renamed")
                                                               : error),
                                      true);
                             return;
                         }
                         start_inline();
                     });
        return;
    }
    start_inline();
}

void c_code_insight::rename_dialog(c_code_editor* editor, const QString& initial)
{
    const QString old_name = editor->word_at(editor->textCursor().position());
    bool ok = false;
    const QString new_name =
        QInputDialog::getText(m_window, tr("Rename"), tr("Rename '%1' and its usages to:").arg(old_name),
                              QLineEdit::Normal, initial.isEmpty() ? old_name : initial, &ok)
            .trimmed();
    if (!ok || new_name.isEmpty() || new_name == old_name)
    {
        return;
    }
    rename_request(editor, old_name, new_name);
}

void c_code_insight::rename_request(c_code_editor* editor, const QString& old_name, const QString& new_name,
                                    int position)
{
    c_lsp_client* lsp = m_lsp->client_for(editor->file_path());
    if (!lsp)
    {
        return;
    }
    m_lsp->flush(editor);
    QJsonObject params = position_params(editor);
    if (position >= 0)
    {
        const QTextBlock block = editor->document()->findBlock(position);
        params.insert("position",
                      QJsonObject { { "line", block.blockNumber() }, { "character", position - block.position() } });
    }
    params.insert("newName", new_name);
    lsp->request(QStringLiteral("textDocument/rename"), params,
                 [this, old_name, new_name](const QJsonValue& result, const QString& error)
                 {
                     if (!error.isEmpty())
                     {
                         m_notify(tr("Rename failed: %1").arg(error), true);
                         return;
                     }
                     const int files = apply_workspace_edit(result.toObject());
                     m_notify(tr("Renamed '%1' to '%2' in %3 file(s)").arg(old_name, new_name).arg(files), false);
                 });
}

void c_code_insight::run_code_action(c_lsp_client* lsp, const QJsonObject& action)
{
    auto execute = [this, lsp](const QJsonObject& a)
    {
        if (a.contains("edit"))
        {
            apply_workspace_edit(a.value("edit").toObject());
        }
        // A Command is either the action itself ("command" is a string) or nested under "command".
        const QJsonValue command = a.value("command");
        const QJsonObject cmd = command.isObject() ? command.toObject() : (command.isString() ? a : QJsonObject());
        if (!cmd.isEmpty())
        {
            lsp->request(
                QStringLiteral("workspace/executeCommand"),
                QJsonObject { { "command", cmd.value("command").toString() }, { "arguments", cmd.value("arguments") } },
                [this](const QJsonValue&, const QString& error)
                {
                    if (!error.isEmpty())
                    {
                        m_notify(error, true);
                    }
                });
        }
    };
    if (!action.contains("edit") && !action.contains("command") && action.contains("data"))
    {
        // Lazy action: resolve first.
        lsp->request(QStringLiteral("codeAction/resolve"), action,
                     [execute](const QJsonValue& resolved, const QString&) { execute(resolved.toObject()); });
        return;
    }
    execute(action);
}

void c_code_insight::code_actions(const QStringList& kinds, const QString& title, bool apply_single,
                                  const QString& title_filter)
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    if (!lsp->supports(QStringLiteral("codeActionProvider")))
    {
        m_notify(tr("%1 does not provide code actions").arg(lsp->name()), false);
        return;
    }
    QTextCursor cursor = editor->textCursor();
    const QTextBlock start_block = editor->document()->findBlock(cursor.selectionStart());
    const QTextBlock end_block = editor->document()->findBlock(cursor.selectionEnd());
    const QJsonObject range {
        { "start", QJsonObject { { "line", start_block.blockNumber() },
                                 { "character", cursor.selectionStart() - start_block.position() } } },
        { "end", QJsonObject { { "line", end_block.blockNumber() },
                               { "character", cursor.selectionEnd() - end_block.position() } } }
    };
    // Diagnostics overlapping the caret line are sent as context (needed for quick fixes).
    QJsonArray diagnostics;
    for (const diagnostic_t& d : editor->diagnostics())
    {
        if (d.line <= end_block.blockNumber() && d.end_line >= start_block.blockNumber())
        {
            diagnostics.append(QJsonObject {
                { "range",
                  QJsonObject { { "start", QJsonObject { { "line", d.line }, { "character", d.column } } },
                                { "end", QJsonObject { { "line", d.end_line }, { "character", d.end_column } } } } },
                { "severity", d.severity },
                { "message", d.message },
                { "source", d.source } });
        }
    }
    QJsonObject context { { "diagnostics", diagnostics } };
    // clangd reports every tweak with the kind "refactor" (no sub kinds), so "only" stays at the parent kind.
    if (!kinds.isEmpty())
    {
        context.insert("only", QJsonArray::fromStringList(kinds));
    }
    const QJsonObject params { { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(editor->file_path()) } } },
                               { "range", range },
                               { "context", context } };
    const QPoint pos = editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft());
    lsp->request(QStringLiteral("textDocument/codeAction"), params,
                 [this, lsp, title, pos, apply_single, kinds, title_filter](const QJsonValue& result,
                                                                            const QString& error)
                 {
                     if (!error.isEmpty())
                     {
                         m_notify(error, true);
                         return;
                     }
                     QList<QJsonObject> actions;
                     for (const QJsonValue& v : result.toArray())
                     {
                         const QJsonObject a = v.toObject();
                         const QString kind = a.value("kind").toString();
                         bool wanted = kinds.isEmpty();
                         for (const QString& k : kinds)
                         {
                             wanted = wanted || kind == k || kind.startsWith(k + QLatin1Char('.'));
                         }
                         wanted = wanted && (title_filter.isEmpty() ||
                                             a.value("title").toString().contains(title_filter, Qt::CaseInsensitive));
                         if (wanted && !a.contains("disabled"))
                         {
                             actions << a;
                         }
                     }
                     if (actions.isEmpty())
                     {
                         m_notify(tr("No %1 available here").arg(title.toLower()), false);
                         return;
                     }
                     if (apply_single && actions.size() == 1)
                     {
                         run_code_action(lsp, actions.first());
                         if (title_filter == QLatin1String("variable") || title_filter == QLatin1String("function"))
                         {
                             // The reference asks for the new name right away: rename clangd's placeholder in place.
                             QTimer::singleShot(400, this,
                                                [this]()
                                                {
                                                    c_code_editor* ed = m_editors->current_editor();
                                                    if (!ed)
                                                    {
                                                        return;
                                                    }
                                                    const QString name =
                                                        ed->toPlainText().contains(QLatin1String("placeholder"))
                                                            ? QStringLiteral("placeholder")
                                                            : QStringLiteral("extracted");
                                                    QTextCursor found =
                                                        ed->document()->find(name, 0, QTextDocument::FindWholeWords);
                                                    if (found.isNull())
                                                    {
                                                        return;
                                                    }
                                                    found.setPosition(found.selectionStart());
                                                    ed->setTextCursor(found);
                                                    rename();
                                                });
                         }
                         return;
                     }
                     // Intention popup (bulb menu): preferred quick fixes first.
                     std::stable_sort(actions.begin(), actions.end(), [](const QJsonObject& a, const QJsonObject& b)
                                      { return a.value("isPreferred").toBool() > b.value("isPreferred").toBool(); });
                     QMenu* menu = new QMenu(m_window);
                     menu->setAttribute(Qt::WA_DeleteOnClose);
                     menu->setProperty("ts_list_popup", true);
                     menu->addSection(title);
                     for (const QJsonObject& a : std::as_const(actions))
                     {
                         const QString kind = a.value("kind").toString();
                         const e_icon icon = kind.startsWith(QLatin1String("quickfix"))   ? e_icon::error
                                             : kind.startsWith(QLatin1String("refactor")) ? e_icon::edit
                                                                                          : e_icon::none;
                         QAction* item = icon == e_icon::none ? menu->addAction(a.value("title").toString())
                                                              : menu->addAction(c_icon_painter::make_icon(icon),
                                                                                a.value("title").toString());
                         connect(item, &QAction::triggered, this, [this, lsp, a]() { run_code_action(lsp, a); });
                     }
                     menu->setActiveAction(menu->actions().value(1));
                     menu->popup(pos);
                 });
}

void c_code_insight::next_error(bool forward)
{
    c_code_editor* editor = m_editors->current_editor();
    if (!editor)
    {
        return;
    }
    std::vector<diagnostic_t> list = editor->diagnostics();
    // F2 goes to errors first; warnings only when there are no errors (IntelliJ default).
    const bool has_errors =
        std::any_of(list.begin(), list.end(), [](const diagnostic_t& d) { return d.severity == 1; });
    list.erase(std::remove_if(list.begin(), list.end(), [has_errors](const diagnostic_t& d)
                              { return has_errors ? d.severity != 1 : d.severity > 2; }),
               list.end());
    if (list.empty())
    {
        m_notify(tr("No problems in this file"), false);
        return;
    }
    std::sort(list.begin(), list.end(), [](const diagnostic_t& a, const diagnostic_t& b)
              { return a.line != b.line ? a.line < b.line : a.column < b.column; });
    int line = 0;
    int column = 0;
    editor->caret_position(line, column);
    const diagnostic_t* target = nullptr;
    if (forward)
    {
        for (const diagnostic_t& d : list)
        {
            if (d.line > line || (d.line == line && d.column > column))
            {
                target = &d;
                break;
            }
        }
        target = target ? target : &list.front();
    }
    else
    {
        for (auto it = list.rbegin(); it != list.rend(); ++it)
        {
            if (it->line < line || (it->line == line && it->column < column))
            {
                target = &*it;
                break;
            }
        }
        target = target ? target : &list.back();
    }
    editor->go_to(target->line + 1, target->column + 1);
    show_doc_popup(QStringLiteral("<b>%1</b>").arg(target->message.toHtmlEscaped()),
                   editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
}

void c_code_insight::go_to_symbol()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp || !lsp->supports(QStringLiteral("workspaceSymbolProvider")))
    {
        if (lsp)
        {
            m_notify(tr("%1 does not support Go to Symbol").arg(lsp->name()), false);
        }
        return;
    }
    // Popup like IntelliJ's "Symbols" tab of Search Everywhere.
    auto* dialog = new QDialog(m_window, Qt::Popup | Qt::FramelessWindowHint);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    on_theme_changed(dialog,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         dialog->setStyleSheet(
                             QStringLiteral("QDialog { background: %1; border: 1px solid %2; border-radius: 8px; }")
                                 .arg(pal.menu_bg.name(), pal.menu_border.name()));
                     });
    auto* layout = new QVBoxLayout(dialog);
    auto* title = new QLabel(tr("Symbols"), dialog);
    auto* input = new QLineEdit(dialog);
    input->setPlaceholderText(tr("Type symbol name"));
    auto* list = new QListWidget(dialog);
    list->setFrameShape(QFrame::NoFrame);
    layout->addWidget(title);
    layout->addWidget(input);
    layout->addWidget(list, 1);
    dialog->resize(680, 420);
    dialog->move(m_window->mapToGlobal(QPoint((m_window->width() - 680) / 2, 120)));
    auto* timer = new QTimer(dialog);
    timer->setSingleShot(true);
    timer->setInterval(150);
    connect(input, &QLineEdit::textChanged, timer, qOverload<>(&QTimer::start));
    connect(timer, &QTimer::timeout, dialog,
            [lsp, input, list]()
            {
                lsp->request(QStringLiteral("workspace/symbol"), QJsonObject { { "query", input->text() } },
                             [list](const QJsonValue& result, const QString&)
                             {
                                 list->clear();
                                 for (const QJsonValue& v : result.toArray())
                                 {
                                     const QJsonObject s = v.toObject();
                                     const QJsonObject loc = s.value("location").toObject();
                                     const QString path = c_lsp_client::path(loc.value("uri").toString());
                                     QPixmap pixmap(32, 32);
                                     pixmap.setDevicePixelRatio(2.0);
                                     pixmap.fill(Qt::transparent);
                                     QPainter painter(&pixmap);
                                     c_icon_painter::draw_svg(
                                         painter, QRectF(0, 0, 16, 16),
                                         c_completion_popup::kind_icon(s.value("kind").toInt(), true));
                                     painter.end();
                                     auto* item = new QListWidgetItem(QIcon(pixmap),
                                                                      QStringLiteral("%1   %2  %3")
                                                                          .arg(s.value("name").toString(),
                                                                               s.value("containerName").toString(),
                                                                               QFileInfo(path).fileName()),
                                                                      list);
                                     const QJsonObject start = loc.value("range").toObject().value("start").toObject();
                                     item->setData(Qt::UserRole, path);
                                     item->setData(Qt::UserRole + 1, start.value("line").toInt());
                                     item->setData(Qt::UserRole + 2, start.value("character").toInt());
                                     if (list->count() >= 200)
                                     {
                                         break;
                                     }
                                 }
                                 list->setCurrentRow(0);
                             });
            });
    auto open = [this, dialog, list]()
    {
        if (QListWidgetItem* item = list->currentItem())
        {
            m_open(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toInt() + 1,
                   item->data(Qt::UserRole + 2).toInt() + 1);
        }
        dialog->close();
    };
    connect(input, &QLineEdit::returnPressed, dialog, open);
    connect(list, &QListWidget::itemActivated, dialog, open);
    // Arrow keys in the input move the list selection.
    connect(input, &QLineEdit::textEdited, list, [list]() { list->setCurrentRow(0); });
    dialog->show();
    input->setFocus();
    const QString word = editor->word_at(editor->textCursor().position());
    input->setText(word);
    input->selectAll();
}

void c_code_insight::hierarchy(bool calls)
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor);
    if (!lsp)
    {
        return;
    }
    const QString provider = calls ? QStringLiteral("callHierarchyProvider") : QStringLiteral("typeHierarchyProvider");
    if (!lsp->supports(provider))
    {
        m_notify(tr("%1 does not support %2").arg(lsp->name(), calls ? tr("Call Hierarchy") : tr("Type Hierarchy")),
                 false);
        return;
    }
    const QString prepare = calls ? QStringLiteral("textDocument/prepareCallHierarchy")
                                  : QStringLiteral("textDocument/prepareTypeHierarchy");
    lsp->request(
        prepare, position_params(editor),
        [this, lsp, calls](const QJsonValue& result, const QString& error)
        {
            const QJsonArray roots = result.toArray();
            if (!error.isEmpty() || roots.isEmpty())
            {
                m_notify(error.isEmpty() ? tr("No hierarchy for the element at the caret") : error, !error.isEmpty());
                return;
            }
            const QJsonObject root = roots.first().toObject();
            auto item_location = [](const QJsonObject& item, int depth)
            {
                location_t loc;
                loc.path = c_lsp_client::path(item.value("uri").toString());
                read_position(item.value("selectionRange").toObject().value("start").toObject(), loc.line, loc.column);
                loc.label =
                    item.value("name").toString() + (item.value("detail").toString().isEmpty()
                                                         ? QString()
                                                         : QStringLiteral("  ") + item.value("detail").toString());
                loc.depth = depth;
                return loc;
            };
            const QString name = root.value("name").toString();
            // Callers of / supertypes of (IntelliJ default views), one level deep plus the root.
            const QString method =
                calls ? QStringLiteral("callHierarchy/incomingCalls") : QStringLiteral("typeHierarchy/supertypes");
            lsp->request(method, QJsonObject { { "item", root } },
                         [this, root, name, calls, item_location, lsp](const QJsonValue& level, const QString&)
                         {
                             std::vector<location_t> locations { item_location(root, 0) };
                             for (const QJsonValue& v : level.toArray())
                             {
                                 const QJsonObject entry = v.toObject();
                                 locations.push_back(item_location(calls ? entry.value("from").toObject() : entry, 1));
                             }
                             if (!calls)
                             {
                                 // Subtypes as well.
                                 lsp->request(QStringLiteral("typeHierarchy/subtypes"),
                                              QJsonObject { { "item", root } },
                                              [this, locations, name, item_location](const QJsonValue& subs,
                                                                                     const QString&) mutable
                                              {
                                                  for (const QJsonValue& v : subs.toArray())
                                                  {
                                                      location_t loc = item_location(v.toObject(), 1);
                                                      loc.label = QStringLiteral("↓ ") + loc.label;
                                                      locations.push_back(loc);
                                                  }
                                                  m_results(tr("Type hierarchy of '%1'").arg(name), locations, true);
                                              });
                                 return;
                             }
                             m_results(tr("Callers of '%1'").arg(name), locations, true);
                         });
        });
}

void c_code_insight::related_file()
{
    c_code_editor* editor = m_editors->current_editor();
    if (!editor)
    {
        return;
    }
    const QString path = editor->file_path();
    if (c_lsp_client* lsp = m_lsp->client_for(path); lsp && lsp->name().startsWith(QLatin1String("clangd")))
    {
        lsp->request(QStringLiteral("textDocument/switchSourceHeader"),
                     QJsonObject { { "uri", c_lsp_client::uri(path) } },
                     [this](const QJsonValue& result, const QString&)
                     {
                         if (result.isString())
                         {
                             m_open(c_lsp_client::path(result.toString()), 0, 0);
                         }
                         else
                         {
                             m_notify(tr("No related file found"), false);
                         }
                     });
        return;
    }
    // Generic: same base name with another extension, searched in the project tree.
    const QFileInfo info(path);
    QDir dir = info.dir();
    for (const QFileInfo& candidate : dir.entryInfoList(QDir::Files))
    {
        if (candidate.completeBaseName() == info.completeBaseName() && candidate.fileName() != info.fileName())
        {
            m_open(candidate.absoluteFilePath(), 0, 0);
            return;
        }
    }
    m_notify(tr("No related file found"), false);
}

void c_code_insight::highlight_usages()
{
    c_code_editor* editor = nullptr;
    c_lsp_client* lsp = client(editor, true);
    if (!lsp || !lsp->supports(QStringLiteral("documentHighlightProvider")) || editor->textCursor().hasSelection())
    {
        return;
    }
    const int caret = editor->textCursor().position();
    lsp->request(QStringLiteral("textDocument/documentHighlight"), position_params(editor),
                 [this, editor, caret](const QJsonValue& result, const QString&)
                 {
                     if (m_editors->current_editor() != editor || editor->textCursor().position() != caret)
                     {
                         return;
                     }
                     QList<QPair<int, int>> ranges;
                     for (const QJsonValue& v : result.toArray())
                     {
                         const QJsonObject range = v.toObject().value("range").toObject();
                         int l1 = 0;
                         int c1 = 0;
                         int l2 = 0;
                         int c2 = 0;
                         read_position(range.value("start").toObject(), l1, c1);
                         read_position(range.value("end").toObject(), l2, c2);
                         ranges << qMakePair(editor->document_position(l1, c1), editor->document_position(l2, c2));
                     }
                     // A single occurrence is not highlighted (IntelliJ shows nothing for unique identifiers).
                     editor->set_usage_highlights(ranges.size() > 1 ? ranges : QList<QPair<int, int>>());
                 });
}

bool c_code_insight::handle_action(const QString& id)
{
    static const QStringList ids = { "code.completion",
                                     "code.quick_fix",
                                     "code.generate",
                                     "code.optimize_imports",
                                     "code.cleanup",
                                     "code.quick_doc",
                                     "code.parameter_info",
                                     "navigate.declaration",
                                     "navigate.implementation",
                                     "navigate.type_declaration",
                                     "navigate.super_method",
                                     "navigate.related",
                                     "navigate.symbol",
                                     "navigate.next_error",
                                     "navigate.prev_error",
                                     "navigate.call_hierarchy",
                                     "navigate.type_hierarchy",
                                     "edit.find_usages",
                                     "refactor.rename",
                                     "refactor.this",
                                     "refactor.extract",
                                     "refactor.inline",
                                     "navigate.quick_definition",
                                     "navigate.quick_type_definition",
                                     "refactor.extract_variable",
                                     "refactor.extract_function",
                                     "refactor.safe_delete",
                                     "refactor.change_signature",
                                     "refactor.extract_parameter",
                                     "refactor.pull_up",
                                     "refactor.push_down",
                                     "refactor.move" };
    if (!ids.contains(id))
    {
        return false;
    }
    if (!m_editors->current_editor())
    {
        return true;
    }
    if (id == QLatin1String("code.completion"))
    {
        complete(false);
    }
    else if (id == QLatin1String("code.quick_fix"))
    {
        code_actions({}, tr("Intention Actions"));
    }
    else if (id == QLatin1String("code.generate"))
    {
        code_actions({ QStringLiteral("source"), QStringLiteral("refactor.rewrite") }, tr("Generate"));
    }
    else if (id == QLatin1String("code.optimize_imports"))
    {
        // clangd reports unused includes as diagnostics; Optimize Imports removes those lines like the reference.
        c_code_editor* editor = m_editors->current_editor();
        QList<int> unused;
        for (const diagnostic_t& d : editor->diagnostics())
        {
            if (d.message.startsWith(QLatin1String("Included header")) &&
                d.message.contains(QLatin1String("not used directly")) && !unused.contains(d.line))
            {
                unused << d.line;
            }
        }
        if (!unused.isEmpty())
        {
            std::sort(unused.begin(), unused.end(), std::greater<int>());
            QTextCursor cursor(editor->document());
            cursor.beginEditBlock();
            for (const int line : std::as_const(unused))
            {
                const QTextBlock block = editor->document()->findBlockByNumber(line);
                cursor.setPosition(block.position());
                cursor.setPosition(qMin(block.position() + block.length(), editor->document()->characterCount() - 1),
                                   QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
            }
            cursor.endEditBlock();
            m_notify(tr("Removed %n unused #include directive(s)", nullptr, unused.size()), false);
            return true;
        }
        code_actions({ QStringLiteral("source.organizeImports") }, tr("Optimize Imports"), true);
    }
    else if (id == QLatin1String("code.cleanup"))
    {
        code_actions({ QStringLiteral("source.fixAll") }, tr("Code Cleanup"), true);
    }
    else if (id == QLatin1String("code.quick_doc"))
    {
        c_code_editor* editor = m_editors->current_editor();
        int line = 0;
        int column = 0;
        editor->caret_position(line, column);
        hover(editor, line, column, editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
    }
    else if (id == QLatin1String("code.parameter_info"))
    {
        parameter_info();
    }
    else if (id == QLatin1String("navigate.declaration"))
    {
        goto_request(QStringLiteral("textDocument/definition"), tr("Choose Declaration"));
    }
    else if (id == QLatin1String("navigate.implementation"))
    {
        goto_request(QStringLiteral("textDocument/implementation"), tr("Choose Implementation"));
    }
    else if (id == QLatin1String("navigate.type_declaration"))
    {
        goto_request(QStringLiteral("textDocument/typeDefinition"), tr("Choose Type Declaration"));
    }
    else if (id == QLatin1String("navigate.super_method"))
    {
        goto_request(QStringLiteral("textDocument/declaration"), tr("Choose Super Method"));
    }
    else if (id == QLatin1String("navigate.related"))
    {
        related_file();
    }
    else if (id == QLatin1String("navigate.symbol"))
    {
        go_to_symbol();
    }
    else if (id == QLatin1String("navigate.next_error") || id == QLatin1String("navigate.prev_error"))
    {
        next_error(id == QLatin1String("navigate.next_error"));
    }
    else if (id == QLatin1String("navigate.call_hierarchy") || id == QLatin1String("navigate.type_hierarchy"))
    {
        hierarchy(id == QLatin1String("navigate.call_hierarchy"));
    }
    else if (id == QLatin1String("edit.find_usages"))
    {
        find_usages();
    }
    else if (id == QLatin1String("refactor.rename"))
    {
        rename();
    }
    else if (id == QLatin1String("refactor.this"))
    {
        code_actions({ QStringLiteral("refactor") }, tr("Refactor This"));
    }
    else if (id == QLatin1String("refactor.extract"))
    {
        code_actions({ QStringLiteral("refactor") }, tr("Extract"), false, QStringLiteral("extract"));
    }
    else if (id == QLatin1String("navigate.quick_definition") || id == QLatin1String("navigate.quick_type_definition"))
    {
        quick_definition(id == QLatin1String("navigate.quick_type_definition"));
    }
    else if (id == QLatin1String("refactor.pull_up"))
    {
        pull_members_up();
    }
    else if (id == QLatin1String("refactor.push_down"))
    {
        push_members_down();
    }
    else if (id == QLatin1String("refactor.move"))
    {
        move_declaration();
    }
    else if (id == QLatin1String("refactor.extract_parameter"))
    {
        extract_parameter();
    }
    else if (id == QLatin1String("refactor.change_signature"))
    {
        change_signature();
    }
    else if (id == QLatin1String("refactor.safe_delete"))
    {
        safe_delete();
    }
    else if (id == QLatin1String("refactor.extract_variable"))
    {
        code_actions({ QStringLiteral("refactor") }, tr("Extract Variable"), true, QStringLiteral("variable"));
    }
    else if (id == QLatin1String("refactor.extract_function"))
    {
        code_actions({ QStringLiteral("refactor") }, tr("Extract Function"), true, QStringLiteral("function"));
    }
    else if (id == QLatin1String("refactor.inline"))
    {
        code_actions({ QStringLiteral("refactor") }, tr("Inline"), true, QStringLiteral("inline"));
    }
    return true;
}

} // namespace ts_ide
