/**
 * @file editor/platform_actions.cpp
 * @brief Implementation of c_platform_actions.
 */
#include "editor/platform_actions.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "editor/folding_model.h"
#include "editor/local_history.h"
#include "editor/multi_caret.h"
#include "editor/spell_checker.h"
#include "views/find_in_files.h"
#include "views/search_everywhere.h"
#include "widgets/list_popup.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QShortcut>
#include <QSplitter>
#include <QTextBlock>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Maximum number of clipboard entries (the reference "Maximum number of contents to keep in clipboard").
constexpr int c_clipboard_limit = 100;
/// Maximum number of places kept in each navigation stack.
constexpr int c_place_limit = 100;
/// Caret moves of more lines than this count as a jump (the reference IdeDocumentHistory threshold).
constexpr int c_jump_lines = 10;

/**
 * @brief Returns the clipboard history storage, connecting the clipboard on first use.
 * @return History, newest first.
 */
QStringList& clipboard_storage()
{
    static QStringList history;
    static bool connected = false;
    if (!connected && QGuiApplication::clipboard() != nullptr)
    {
        connected = true;
        QObject::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged,
                         []()
                         {
                             const QString text = QGuiApplication::clipboard()->text();
                             if (text.trimmed().isEmpty())
                             {
                                 return;
                             }
                             QStringList& list = clipboard_storage();
                             list.removeAll(text);
                             list.prepend(text);
                             while (list.size() > c_clipboard_limit)
                             {
                                 list.removeLast();
                             }
                         });
        const QString current = QGuiApplication::clipboard()->text();
        if (!current.trimmed().isEmpty())
        {
            history.prepend(current);
        }
    }
    return history;
}

/**
 * @brief Returns true for identifier characters.
 * @param ch Character.
 * @return True for letters, digits and underscores.
 */
bool is_word(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}

/**
 * @brief Returns the closing bracket of an opening bracket.
 * @param open Opening bracket.
 * @return Closing bracket or a null character.
 */
QChar closing_of(QChar open)
{
    switch (open.unicode())
    {
    case '(':
        return QLatin1Char(')');
    case '[':
        return QLatin1Char(']');
    case '{':
        return QLatin1Char('}');
    default:
        return QChar();
    }
}

/**
 * @brief Returns the nesting depth of a region among all regions.
 * @param regions Regions.
 * @param index   Region index.
 * @param outer   Only count regions nested inside this region (-1 = all).
 * @return Depth (0 = outermost).
 */
int depth_of(const QVector<fold_region_t>& regions, int index, int outer)
{
    const fold_region_t& region = regions.at(index);
    int depth = 0;
    for (int i = 0; i < regions.size(); ++i)
    {
        const fold_region_t& other = regions.at(i);
        if (i == index || other.comment)
        {
            continue;
        }
        const bool contains = other.start_block <= region.start_block && region.end_block <= other.end_block;
        if (!contains)
        {
            continue;
        }
        if (outer >= 0)
        {
            const fold_region_t& top = regions.at(outer);
            if (i != outer && !(top.start_block <= other.start_block && other.end_block <= top.end_block))
            {
                continue;
            }
            if (i == outer)
            {
                continue;
            }
        }
        ++depth;
    }
    return depth;
}

/**
 * @brief Returns true if a region lies inside another one (or is it).
 * @param inner Candidate inner region.
 * @param outer Outer region.
 * @return True if nested.
 */
bool nested_in(const fold_region_t& inner, const fold_region_t& outer)
{
    return outer.start_block <= inner.start_block && inner.end_block <= outer.end_block;
}

} // namespace

c_platform_actions::c_platform_actions(c_editor_area* editors, const QString& root)
    : QObject(editors), m_editors(editors), m_root(root)
{
    clipboard_storage();
    for (c_code_editor* editor : editors->editors())
    {
        track(editor);
    }
    connect(editors, &c_editor_area::editor_created, this, &c_platform_actions::track);
    // Local History: a revision on every save (the reference also records before external changes).
    connect(editors, &c_editor_area::file_saved, this,
            [this](const QString& path)
            {
                for (c_code_editor* editor : m_editors->editors())
                {
                    if (editor->file_path() == path)
                    {
                        c_local_history::record(path, editor->toPlainText(), QStringLiteral("Saved"));
                        return;
                    }
                }
            });
    connect(editors, &c_editor_area::current_editor_changed, this,
            [this](c_code_editor* editor)
            {
                if (editor != nullptr)
                {
                    caret_changed(editor);
                }
            });
}

void c_platform_actions::set_root(const QString& root)
{
    m_root = root;
}

QStringList c_platform_actions::clipboard_history()
{
    return clipboard_storage();
}

void c_platform_actions::track(c_code_editor* editor)
{
    if (editor == nullptr || editor->property("ts_platform_tracked").toBool())
    {
        return;
    }
    editor->setProperty("ts_platform_tracked", true);
    c_multi_caret::for_editor(editor);
    c_spell_checker::for_editor(editor);
    if (!editor->file_path().isEmpty())
    {
        c_local_history::record(editor->file_path(), editor->toPlainText(), QStringLiteral("Opened"));
    }
    // A save clears the modified flag; that is when the reference records a revision as well.
    connect(editor->document(), &QTextDocument::modificationChanged, this,
            [editor](bool modified)
            {
                if (!modified && !editor->file_path().isEmpty())
                {
                    c_local_history::record(editor->file_path(), editor->toPlainText(), QStringLiteral("Saved"));
                }
            });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this,
            [this, editor]()
            {
                if (editor == m_editors->current_editor())
                {
                    caret_changed(editor);
                }
            });
    connect(
        editor->document(), &QTextDocument::contentsChange, this,
        [this, editor](int position, int /*removed*/, int added)
        {
            // Loading or reloading replaces the whole text; that is not an edit location.
            if (editor->file_path().isEmpty() || added >= editor->document()->characterCount() - 1)
            {
                return;
            }
            const QTextBlock block = editor->document()->findBlock(position);
            nav_place_t place { editor->file_path(), block.blockNumber() + 1, position - block.position() + 1, true };
            // Consecutive edits on neighbouring lines merge into one location like typing in the reference.
            if (!m_edits.isEmpty() && m_edits.last().path == place.path && qAbs(m_edits.last().line - place.line) <= 1)
            {
                m_edits.last() = place;
            }
            else
            {
                m_edits.append(place);
                if (m_edits.size() > c_place_limit)
                {
                    m_edits.removeFirst();
                }
            }
            m_edit_index = -1;
        });
}

nav_place_t c_platform_actions::place_of(c_code_editor* editor)
{
    const QTextCursor cursor = editor->textCursor();
    return nav_place_t { editor->file_path(), cursor.blockNumber() + 1, cursor.positionInBlock() + 1, false };
}

void c_platform_actions::caret_changed(c_code_editor* editor)
{
    const nav_place_t place = place_of(editor);
    if (place.path.isEmpty())
    {
        return;
    }
    if (!m_navigating && !m_last.path.isEmpty() &&
        (m_last.path != place.path || qAbs(m_last.line - place.line) > c_jump_lines))
    {
        if (m_back.isEmpty() || m_back.last().path != m_last.path || m_back.last().line != m_last.line)
        {
            m_back.append(m_last);
            if (m_back.size() > c_place_limit)
            {
                m_back.removeFirst();
            }
        }
        m_forward.clear();
    }
    m_last = place;
    m_last_editor = editor;
}

void c_platform_actions::go_to(const nav_place_t& place)
{
    m_navigating = true;
    if (c_code_editor* editor = m_editors->open_file(place.path))
    {
        editor->go_to(place.line, place.column);
        m_last = place_of(editor);
        m_last_editor = editor;
    }
    m_navigating = false;
}

void c_platform_actions::show_centered(c_list_popup* popup)
{
    QWidget* window = m_editors->window();
    popup->set_min_width(560);
    popup->show_at(window->mapToGlobal(QPoint((window->width() - 560) / 2, window->height() / 6)));
}

c_find_in_files* c_platform_actions::find_in_files()
{
    if (m_find_in_files)
    {
        return m_find_in_files;
    }
    m_find_in_files = new c_find_in_files(m_editors->window());
    // Open documents are searched and replaced with their unsaved text, like the reference.
    m_find_in_files->set_document_reader(
        [this](const QString& path, QString& text)
        {
            for (c_code_editor* editor : m_editors->editors())
            {
                if (editor->file_path() == path)
                {
                    text = editor->toPlainText();
                    return true;
                }
            }
            return false;
        });
    m_find_in_files->set_document_writer(
        [this](const QString& path, const QString& text)
        {
            for (c_code_editor* editor : m_editors->editors())
            {
                if (editor->file_path() == path)
                {
                    QTextCursor cursor(editor->document());
                    cursor.select(QTextCursor::Document);
                    cursor.insertText(text);
                    return true;
                }
            }
            return false;
        });
    connect(m_find_in_files, &c_find_in_files::open_requested, this,
            [this](const QString& path, int line, int column) { go_to(nav_place_t { path, line, column, false }); });
    return m_find_in_files;
}

void c_platform_actions::show_find_in_files(bool replace)
{
    QStringList open_files;
    for (c_code_editor* editor : m_editors->editors())
    {
        open_files << editor->file_path();
    }
    const c_code_editor* editor = m_editors->current_editor();
    find_in_files()->popup(m_root, replace, editor ? editor->textCursor().selectedText() : QString(), open_files);
}

void c_platform_actions::show_recent_files()
{
    std::vector<list_popup_item_t> items;
    const c_code_editor* current = m_editors->current_editor();
    for (const QString& path : m_editors->recent_files())
    {
        // The reference lists the current file last-but-not-first: it is preselected below the previous one.
        if (current != nullptr && current->file_path() == path && !items.empty())
        {
            continue;
        }
        list_popup_item_t item;
        const QFileInfo info(path);
        item.text = info.fileName();
        item.hint = m_root.isEmpty() ? info.absolutePath() : QDir(m_root).relativeFilePath(info.absolutePath());
        item.icon = c_icon_painter::file_icon(info.fileName());
        item.on_triggered = [this, path]()
        {
            if (m_editors->open_file(path) == nullptr)
            {
                return;
            }
        };
        items.push_back(std::move(item));
    }
    if (items.empty())
    {
        list_popup_item_t empty;
        empty.text = tr("No recent files");
        empty.enabled = false;
        items.push_back(std::move(empty));
    }
    show_centered(new c_list_popup(tr("Recent Files"), std::move(items), true, m_editors->window()));
}

void c_platform_actions::show_recent_locations(bool changed_only)
{
    // The reference Recent Locations popup: a title with a "Show changed only" toggle, a speed search field and
    // one row per place with the file name, line and a code snippet around the line.
    auto* popup = new QFrame(m_editors->window(), Qt::Popup | Qt::FramelessWindowHint);
    popup->setObjectName(QStringLiteral("recent_locations"));
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->resize(640, 560);
    auto* layout = new QVBoxLayout(popup);
    layout->setContentsMargins(10, 8, 10, 10);
    auto* header = new QHBoxLayout();
    auto* title = new QLabel(popup);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    header->addWidget(title);
    header->addStretch(1);
    auto* changed = new QCheckBox(tr("Show changed only"), popup);
    changed->setChecked(changed_only);
    header->addWidget(changed);
    layout->addLayout(header);
    auto* filter = new QLineEdit(popup);
    filter->setPlaceholderText(tr("Search"));
    layout->addWidget(filter);
    auto* list = new QListWidget(popup);
    list->setFrameShape(QFrame::NoFrame);
    list->setFont(editor_font());
    list->setIconSize(QSize(16, 16));
    list->setWordWrap(false);
    layout->addWidget(list, 1);
    on_theme_changed(popup,
                     [popup, list]()
                     {
                         const palette_t& pal = get_palette();
                         popup->setStyleSheet(
                             QStringLiteral("#recent_locations { background: %1; border: 1px solid %2; "
                                            "border-radius: 10px; }")
                                 .arg(pal.menu_bg.name(), pal.menu_border.name()));
                         list->setStyleSheet(QStringLiteral("QListWidget { background: %1; } QListWidget::item { "
                                                            "border-bottom: 1px solid %2; padding: 4px; }")
                                                 .arg(pal.menu_bg.name(), pal.menu_border.name()));
                     });

    const auto fill = [this, list, title, filter](bool only_changed)
    {
        list->clear();
        title->setText(only_changed ? tr("Recently Changed Locations") : tr("Recent Locations"));
        QVector<nav_place_t> places = only_changed ? m_edits : m_back + m_edits;
        if (!m_last.path.isEmpty() && !only_changed)
        {
            places << m_last;
        }
        std::reverse(places.begin(), places.end());
        QStringList seen;
        for (const nav_place_t& place : places)
        {
            const QString key = place.path + QLatin1Char(':') + QString::number(place.line);
            if (seen.contains(key) || !QFileInfo::exists(place.path))
            {
                continue;
            }
            seen.append(key);
            QStringList lines;
            for (c_code_editor* editor : m_editors->editors())
            {
                if (editor->file_path() == place.path)
                {
                    lines = editor->toPlainText().split(QLatin1Char('\n'));
                    break;
                }
            }
            if (lines.isEmpty())
            {
                QFile file(place.path);
                if (file.open(QIODevice::ReadOnly))
                {
                    lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
                }
            }
            // Snippet: the line with one line of context above and below, like the reference default.
            QStringList snippet;
            for (int i = qMax(0, place.line - 2); i < qMin(static_cast<int>(lines.size()), place.line + 1); ++i)
            {
                snippet << QStringLiteral("%1  %2").arg(i + 1, 4).arg(lines.at(i));
            }
            const QString text = QFileInfo(place.path).fileName() + QLatin1Char('\n') + snippet.join(QLatin1Char('\n'));
            if (!filter->text().isEmpty() && !text.contains(filter->text(), Qt::CaseInsensitive))
            {
                continue;
            }
            auto* item = new QListWidgetItem(c_icon_painter::file_icon(QFileInfo(place.path).fileName()), text, list);
            item->setData(Qt::UserRole, place.path);
            item->setData(Qt::UserRole + 1, place.line);
            item->setData(Qt::UserRole + 2, place.column);
        }
        if (list->count() == 0)
        {
            auto* empty = new QListWidgetItem(tr("No recent locations"), list);
            empty->setFlags(Qt::NoItemFlags);
        }
        list->setCurrentRow(0);
    };
    fill(changed_only);
    connect(changed, &QCheckBox::toggled, popup, fill);
    connect(filter, &QLineEdit::textChanged, popup, [fill, changed]() { fill(changed->isChecked()); });
    connect(list, &QListWidget::itemActivated, popup,
            [this, popup](QListWidgetItem* item)
            {
                const QString path = item->data(Qt::UserRole).toString();
                if (path.isEmpty())
                {
                    return;
                }
                const nav_place_t place { path, item->data(Qt::UserRole + 1).toInt(),
                                          item->data(Qt::UserRole + 2).toInt(), false };
                popup->close();
                go_to(place);
            });
    filter->installEventFilter(popup);
    connect(filter, &QLineEdit::returnPressed, popup,
            [list]()
            {
                if (list->currentItem() != nullptr)
                {
                    emit list->itemActivated(list->currentItem());
                }
            });
    QWidget* window = m_editors->window();
    popup->move(window->mapToGlobal(QPoint((window->width() - popup->width()) / 2, window->height() / 8)));
    popup->show();
    filter->setFocus();
}

void c_platform_actions::show_paste_history()
{
    QPointer<c_code_editor> editor = m_editors->current_editor();
    // The reference "Choose Content to Paste" dialog: the history list above a preview of the selected entry.
    auto* dialog = new QDialog(m_editors->window());
    dialog->setObjectName(QStringLiteral("paste_history_dialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Choose Content to Paste"));
    dialog->resize(700, 560);
    auto* layout = new QVBoxLayout(dialog);
    auto* splitter = new QSplitter(Qt::Vertical, dialog);
    auto* list = new QListWidget(splitter);
    auto* preview = new QPlainTextEdit(splitter);
    preview->setReadOnly(true);
    preview->setFont(editor_font());
    preview->setLineWrapMode(QPlainTextEdit::NoWrap);
    splitter->setSizes({ 300, 220 });
    layout->addWidget(splitter, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttons);
    on_theme_changed(
        dialog, [dialog]()
        { dialog->setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(get_palette().window_bg.name())); });

    const auto fill = [list]()
    {
        list->clear();
        for (const QString& text : clipboard_storage())
        {
            // Each row shows the first line, whitespace collapsed, like the reference.
            QString first = text.section(QLatin1Char('\n'), 0, 0).simplified();
            if (first.isEmpty())
            {
                first = text.simplified();
            }
            auto* item = new QListWidgetItem(first.left(100), list);
            item->setData(Qt::UserRole, text);
        }
        list->setCurrentRow(0);
    };
    fill();
    connect(list, &QListWidget::currentItemChanged, preview, [preview](QListWidgetItem* item)
            { preview->setPlainText(item ? item->data(Qt::UserRole).toString() : QString()); });
    if (list->currentItem() != nullptr)
    {
        preview->setPlainText(list->currentItem()->data(Qt::UserRole).toString());
    }
    const auto paste = [dialog, list, editor]()
    {
        // Several selected rows are pasted joined by line breaks, like the reference multi-selection.
        QStringList parts;
        for (int i = 0; i < list->count(); ++i)
        {
            if (list->item(i)->isSelected())
            {
                parts << list->item(i)->data(Qt::UserRole).toString();
            }
        }
        dialog->accept();
        if (!editor || parts.isEmpty())
        {
            return;
        }
        const QString text = parts.join(QLatin1Char('\n'));
        QGuiApplication::clipboard()->setText(text);
        editor->textCursor().insertText(text);
        editor->setFocus();
    };
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    connect(buttons, &QDialogButtonBox::accepted, dialog, paste);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(list, &QListWidget::itemActivated, dialog, paste);
    // Delete removes the selected entries from the history.
    auto* remove = new QShortcut(QKeySequence::Delete, list);
    connect(remove, &QShortcut::activated, list,
            [list, fill]()
            {
                for (QListWidgetItem* item : list->selectedItems())
                {
                    clipboard_storage().removeAll(item->data(Qt::UserRole).toString());
                }
                fill();
            });
    dialog->show();
    list->setFocus();
}

bool c_platform_actions::extend_range(const QString& text, int start, int end, int& out_start, int& out_end)
{
    const int size = static_cast<int>(text.size());
    std::vector<std::pair<int, int>> candidates;

    // The word (identifier) around the selection.
    int word_start = start;
    int word_end = end;
    while (word_start > 0 && is_word(text.at(word_start - 1)))
    {
        --word_start;
    }
    while (word_end < size && is_word(text.at(word_end)))
    {
        ++word_end;
    }
    bool inside_word = true;
    for (int i = start; i < end; ++i)
    {
        inside_word = inside_word && is_word(text.at(i));
    }
    if (inside_word && word_end > word_start)
    {
        candidates.emplace_back(word_start, word_end);
    }

    // Quoted strings on the selection's line: content, then content with the quotes.
    const int line_from = start > 0 ? text.lastIndexOf(QLatin1Char('\n'), start - 1) + 1 : 0;
    int line_end = text.indexOf(QLatin1Char('\n'), end);
    line_end = line_end < 0 ? size : line_end;
    for (int i = line_from; i < line_end; ++i)
    {
        const QChar quote = text.at(i);
        if (quote != QLatin1Char('"') && quote != QLatin1Char('\''))
        {
            continue;
        }
        int j = i + 1;
        while (j < line_end && text.at(j) != quote)
        {
            j += text.at(j) == QLatin1Char('\\') ? 2 : 1;
        }
        if (j >= line_end)
        {
            break;
        }
        if (i < start && end <= j + 1)
        {
            candidates.emplace_back(i + 1, j);
            candidates.emplace_back(i, j + 1);
        }
        i = j;
    }

    // Enclosing bracket pairs: content, then content with the brackets.
    std::vector<QChar> stack;
    for (int i = start - 1; i >= 0; --i)
    {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char(')') || ch == QLatin1Char(']') || ch == QLatin1Char('}'))
        {
            stack.push_back(ch);
            continue;
        }
        const QChar close = closing_of(ch);
        if (close.isNull())
        {
            continue;
        }
        if (!stack.empty())
        {
            if (stack.back() == close)
            {
                stack.pop_back();
            }
            continue;
        }
        int depth = 0;
        int match = -1;
        for (int j = i + 1; j < size; ++j)
        {
            if (text.at(j) == ch)
            {
                ++depth;
            }
            else if (text.at(j) == close)
            {
                if (depth == 0)
                {
                    match = j;
                    break;
                }
                --depth;
            }
        }
        if (match < end)
        {
            continue;
        }
        // Inner content without surrounding whitespace first, like the reference brace word selectioner.
        int inner_start = i + 1;
        int inner_end = match;
        while (inner_start < inner_end && text.at(inner_start).isSpace())
        {
            ++inner_start;
        }
        while (inner_end > inner_start && text.at(inner_end - 1).isSpace())
        {
            --inner_end;
        }
        candidates.emplace_back(inner_start, inner_end);
        candidates.emplace_back(i + 1, match);
        // A brace block also offers its whole lines (from the line of the opening brace to the closing one).
        const int block_start = text.lastIndexOf(QLatin1Char('\n'), i) + 1;
        int block_end = text.indexOf(QLatin1Char('\n'), match);
        block_end = block_end < 0 ? size : block_end;
        candidates.emplace_back(i, match + 1);
        candidates.emplace_back(block_start, block_end);
    }

    // The trimmed line(s), then the full lines.
    int trimmed_start = line_from;
    while (trimmed_start < line_end && text.at(trimmed_start).isSpace())
    {
        ++trimmed_start;
    }
    candidates.emplace_back(qMin(trimmed_start, start), line_end);
    candidates.emplace_back(line_from, qMin(size, line_end + 1));
    candidates.emplace_back(0, size);

    bool found = false;
    int best_start = 0;
    int best_end = size;
    for (const auto& [cs, ce] : candidates)
    {
        if (cs <= start && ce >= end && (cs < start || ce > end) && (!found || ce - cs < best_end - best_start))
        {
            found = true;
            best_start = cs;
            best_end = ce;
        }
    }
    out_start = best_start;
    out_end = best_end;
    return found;
}

bool c_platform_actions::fold_action(const QString& id)
{
    c_code_editor* editor = m_editors->current_editor();
    if (editor == nullptr)
    {
        return true;
    }
    c_folding_model* model = c_folding_model::for_editor(editor);
    const QVector<fold_region_t> regions = model->regions();
    const int caret = editor->textCursor().blockNumber();

    // The innermost brace region containing the caret line, and the collapsed region starting on the caret line.
    int innermost = -1;
    int at_caret = -1;
    for (int i = 0; i < regions.size(); ++i)
    {
        const fold_region_t& region = regions.at(i);
        if (region.start_block <= caret && caret <= region.end_block)
        {
            if (innermost < 0 || nested_in(region, regions.at(innermost)))
            {
                innermost = i;
            }
        }
        if (region.start_block == caret && region.collapsed)
        {
            at_caret = i;
        }
    }

    const QString name = id.mid(QStringLiteral("code.fold.").size());
    if (name == QLatin1String("expand_all") || name == QLatin1String("collapse_all"))
    {
        model->set_all_collapsed(name == QLatin1String("collapse_all"));
        return true;
    }
    if (name == QLatin1String("expand") || name == QLatin1String("expand_recursive"))
    {
        const int target = at_caret >= 0 ? at_caret : innermost;
        if (target < 0)
        {
            return true;
        }
        for (int i = 0; i < regions.size(); ++i)
        {
            if (i == target ||
                (name == QLatin1String("expand_recursive") && nested_in(regions.at(i), regions.at(target))))
            {
                model->set_region_collapsed(i, false);
            }
        }
    }
    else if (name == QLatin1String("collapse") || name == QLatin1String("collapse_recursive"))
    {
        // Collapse picks the innermost expanded region; a second press collapses the next outer one.
        int target = -1;
        for (int i = 0; i < regions.size(); ++i)
        {
            const fold_region_t& region = regions.at(i);
            if (!region.collapsed && region.start_block <= caret && caret <= region.end_block &&
                (target < 0 || nested_in(region, regions.at(target))))
            {
                target = i;
            }
        }
        if (target < 0)
        {
            return true;
        }
        for (int i = 0; i < regions.size(); ++i)
        {
            if (i == target ||
                (name == QLatin1String("collapse_recursive") && nested_in(regions.at(i), regions.at(target))))
            {
                model->set_region_collapsed(i, true);
            }
        }
    }
    else if (name.startsWith(QLatin1String("level_")) || name.startsWith(QLatin1String("all_level_")))
    {
        const bool all = name.startsWith(QLatin1String("all_"));
        const int level = name.section(QLatin1Char('_'), -1).toInt();
        const int outer = all ? -1 : innermost;
        if (!all && outer < 0)
        {
            return true;
        }
        for (int i = 0; i < regions.size(); ++i)
        {
            if (regions.at(i).comment || (!all && !nested_in(regions.at(i), regions.at(outer))))
            {
                continue;
            }
            const int depth = all ? depth_of(regions, i, -1) : (i == outer ? 0 : depth_of(regions, i, outer) + 1);
            model->set_region_collapsed(i, depth >= level);
        }
    }
    else if (name == QLatin1String("expand_doc") || name == QLatin1String("collapse_doc"))
    {
        for (int i = 0; i < regions.size(); ++i)
        {
            if (regions.at(i).comment)
            {
                model->set_region_collapsed(i, name == QLatin1String("collapse_doc"));
            }
        }
    }
    else
    {
        return false;
    }
    model->commit();
    editor->viewport()->update();
    return true;
}

bool c_platform_actions::handle(const QString& id)
{
    if (id == QLatin1String("navigate.back"))
    {
        if (!m_back.isEmpty())
        {
            if (c_code_editor* editor = m_editors->current_editor())
            {
                m_forward.append(place_of(editor));
            }
            go_to(m_back.takeLast());
        }
        return true;
    }
    if (id == QLatin1String("navigate.forward"))
    {
        if (!m_forward.isEmpty())
        {
            if (c_code_editor* editor = m_editors->current_editor())
            {
                m_back.append(place_of(editor));
            }
            go_to(m_forward.takeLast());
        }
        return true;
    }
    if (id == QLatin1String("navigate.last_edit") || id == QLatin1String("navigate.next_edit"))
    {
        if (m_edits.isEmpty())
        {
            return true;
        }
        if (m_edit_index < 0)
        {
            m_edit_index = static_cast<int>(m_edits.size());
        }
        m_edit_index += id == QLatin1String("navigate.last_edit") ? -1 : 1;
        m_edit_index = qBound(0, m_edit_index, static_cast<int>(m_edits.size()) - 1);
        const int index = m_edit_index;
        go_to(m_edits.at(index));
        m_edit_index = index;
        return true;
    }
    if (id == QLatin1String("find.in_files") || id == QLatin1String("find.replace_in_files"))
    {
        show_find_in_files(id == QLatin1String("find.replace_in_files"));
        return true;
    }
    if (id == QLatin1String("navigate.class") || id == QLatin1String("navigate.symbols"))
    {
        emit search_requested(static_cast<int>(id == QLatin1String("navigate.class") ? e_search_scope::classes
                                                                                     : e_search_scope::symbols));
        return true;
    }
    if (id == QLatin1String("localhistory.put_label"))
    {
        bool ok = false;
        const QString label = QInputDialog::getText(m_editors->window(), tr("Put Label"), tr("Label name:"),
                                                    QLineEdit::Normal, QString(), &ok);
        if (ok && !label.trimmed().isEmpty())
        {
            // A label marks the current state, so every open file gets a revision first.
            for (c_code_editor* open : m_editors->editors())
            {
                c_local_history::record(open->file_path(), open->toPlainText(), QStringLiteral("Before label"));
            }
            c_local_history::put_label(m_root, label.trimmed());
        }
        return true;
    }
    if (id == QLatin1String("navigate.recent_files"))
    {
        show_recent_files();
        return true;
    }
    if (id == QLatin1String("navigate.recent_locations") || id == QLatin1String("navigate.recent_changed"))
    {
        show_recent_locations(id == QLatin1String("navigate.recent_changed"));
        return true;
    }
    if (id.startsWith(QLatin1String("code.fold.")))
    {
        return fold_action(id);
    }
    c_code_editor* editor = m_editors->current_editor();
    if (editor == nullptr)
    {
        return false;
    }
    if (id == QLatin1String("code.quick_fix"))
    {
        // A typo under the caret gets the spelling quick fixes; anything else goes on to the other handlers.
        c_spell_checker* spelling = c_spell_checker::for_editor(editor);
        return spelling != nullptr && spelling->show_quick_fix();
    }
    if (id == QLatin1String("localhistory.show") || id == QLatin1String("localhistory.show_selection"))
    {
        int first = 0;
        int last = 0;
        if (id == QLatin1String("localhistory.show_selection") && editor->textCursor().hasSelection())
        {
            const QTextCursor cursor = editor->textCursor();
            first = editor->document()->findBlock(cursor.selectionStart()).blockNumber() + 1;
            last = editor->document()->findBlock(cursor.selectionEnd()).blockNumber() + 1;
        }
        QPointer<c_code_editor> target = editor;
        c_local_history::show_dialog(m_editors->window(), editor->file_path(), m_root, editor->toPlainText(), first,
                                     last,
                                     [target](const QString& text)
                                     {
                                         if (target)
                                         {
                                             QTextCursor cursor(target->document());
                                             cursor.select(QTextCursor::Document);
                                             cursor.insertText(text);
                                         }
                                     });
        return true;
    }
    if (id.startsWith(QLatin1String("edit.")))
    {
        c_multi_caret* carets = c_multi_caret::for_editor(editor);
        const std::pair<const char*, std::function<void()>> c_caret_actions[] = {
            { "edit.column_mode", [carets]() { carets->toggle_column_mode(); } },
            { "edit.carets_line_ends", [carets]() { carets->add_carets_to_line_ends(); } },
            { "edit.clone_caret_above", [carets]() { carets->clone_caret(false); } },
            { "edit.clone_caret_below", [carets]() { carets->clone_caret(true); } },
            { "edit.next_occurrence", [carets]() { carets->add_next_occurrence(); } },
            { "edit.unselect_occurrence", [carets]() { carets->unselect_occurrence(); } },
            { "edit.all_occurrences", [carets]() { carets->select_all_occurrences(); } },
        };
        for (const auto& [name, run] : c_caret_actions)
        {
            if (id == QLatin1String(name))
            {
                run();
                return true;
            }
        }
    }
    if (id == QLatin1String("edit.paste_history"))
    {
        show_paste_history();
        return true;
    }
    if (id == QLatin1String("edit.extend_selection") || id == QLatin1String("edit.shrink_selection"))
    {
        QTextCursor cursor = editor->textCursor();
        const QPair<int, int> current(cursor.selectionStart(), cursor.selectionEnd());
        // The stack only survives while the selection is the one the last Extend Selection produced.
        if (m_selection_editor != editor || current != m_selection_result)
        {
            m_selection_stack.clear();
        }
        m_selection_editor = editor;
        if (id == QLatin1String("edit.extend_selection"))
        {
            const auto apply = [this, editor, current](int start, int end)
            {
                if (m_selection_editor != editor)
                {
                    return;
                }
                QTextCursor next = editor->textCursor();
                m_selection_stack.append(current);
                next.setPosition(start);
                next.setPosition(end, QTextCursor::KeepAnchor);
                editor->setTextCursor(next);
                m_selection_result = qMakePair(start, end);
            };
            const auto fallback = [editor, current, apply]()
            {
                int start = 0;
                int end = 0;
                if (extend_range(editor->toPlainText(), current.first, current.second, start, end))
                {
                    apply(start, end);
                }
            };
            if (!m_selection_ranges)
            {
                fallback();
                return true;
            }
            // The language server's syntactic ranges win; the text based ranges fill in between them, so the
            // smallest of both that strictly contains the selection is taken.
            QPointer<c_code_editor> guard = editor;
            m_selection_ranges(editor, current.first,
                               [guard, current, apply, fallback](const QVector<QPair<int, int>>& ranges)
                               {
                                   if (!guard || guard->textCursor().selectionStart() != current.first ||
                                       guard->textCursor().selectionEnd() != current.second)
                                   {
                                       return;
                                   }
                                   int text_start = 0;
                                   int text_end = 0;
                                   const bool text_ok = extend_range(guard->toPlainText(), current.first,
                                                                     current.second, text_start, text_end);
                                   for (const auto& [start, end] : ranges)
                                   {
                                       if (start <= current.first && end >= current.second &&
                                           (start < current.first || end > current.second))
                                       {
                                           if (text_ok && text_end - text_start < end - start)
                                           {
                                               apply(text_start, text_end);
                                           }
                                           else
                                           {
                                               apply(start, end);
                                           }
                                           return;
                                       }
                                   }
                                   fallback();
                               });
        }
        else if (!m_selection_stack.isEmpty())
        {
            const QPair<int, int> previous = m_selection_stack.takeLast();
            if (previous.first == previous.second)
            {
                cursor.setPosition(previous.first);
            }
            else
            {
                cursor.setPosition(previous.first);
                cursor.setPosition(previous.second, QTextCursor::KeepAnchor);
            }
            editor->setTextCursor(cursor);
            m_selection_result = previous;
        }
        return true;
    }
    return false;
}

} // namespace ts_ide
