/**
 * @file lsp/completion_popup.cpp
 * @brief Implementation of c_completion_popup.
 */
#include "lsp/completion_popup.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "editor/code_editor.h"

#include <QApplication>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QTimer>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_item_role = Qt::UserRole + 1;   ///< Index into m_items.
constexpr int k_prefix_role = Qt::UserRole + 2; ///< Current prefix (for match highlighting).

/**
 * @brief Fuzzy "camel hump" match like IntelliJ: all prefix characters in order, case-insensitive.
 * @param text      Candidate.
 * @param prefix    Typed prefix.
 * @param positions Receives matched character positions.
 * @return True on match.
 */
bool fuzzy_match(const QString& text, const QString& prefix, QList<int>* positions = nullptr)
{
    int at = 0;
    for (QChar c : prefix)
    {
        const int found = text.indexOf(c, at, Qt::CaseInsensitive);
        if (found < 0)
        {
            return false;
        }
        if (positions)
        {
            positions->append(found);
        }
        at = found + 1;
    }
    return true;
}

/**
 * @brief Paints a proposal row: icon, label with matched characters in blue, detail right-aligned.
 */
class c_completion_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /** @copydoc QStyledItemDelegate::sizeHint */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        return { QStyledItemDelegate::sizeHint(option, index).width(), 22 };
    }

    /** @copydoc QStyledItemDelegate::paint */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (option.state & QStyle::State_Selected)
        {
            // LookupCellRenderer: CompletionPopup.selectionBackground. The popup never takes the focus; the lookup
            // itself is focused while the editor is, so the inactive variant is not used here.
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.completion_selection);
            painter->drawRoundedRect(QRectF(option.rect).adjusted(4, 0, -4, 0), 4, 4);
        }
        const QRect r = option.rect;
        c_icon_painter::draw_svg(*painter, QRectF(r.left() + 10, r.top() + 3, 16, 16),
                                 index.data(Qt::DecorationRole).toString());

        const QString label = index.data(Qt::DisplayRole).toString();
        const QString detail = index.data(Qt::ToolTipRole).toString();
        const QString prefix = index.data(k_prefix_role).toString();
        QList<int> matched;
        fuzzy_match(label, prefix, &matched);

        painter->setFont(editor_font());
        const QFontMetrics fm(painter->font());
        int x = r.left() + 32;
        const int baseline = r.top() + (r.height() + fm.ascent() - fm.descent()) / 2;
        for (int i = 0; i < label.size(); ++i)
        {
            painter->setPen(matched.contains(i) ? pal.completion_match : pal.completion_text);
            painter->drawText(x, baseline, label.mid(i, 1));
            x += fm.horizontalAdvance(label.at(i));
        }
        if (!detail.isEmpty())
        {
            // LookupCellRenderer.getGrayedForeground: the context help grey.
            painter->setPen(pal.info_text);
            const QString elided = fm.elidedText(detail, Qt::ElideRight, qMax(40, r.right() - x - 24));
            painter->drawText(QRect(x + 16, r.top(), r.right() - x - 26, r.height()), Qt::AlignVCenter | Qt::AlignRight,
                              elided);
        }
        painter->restore();
    }
};

/**
 * @brief Expands LSP snippet syntax to plain text and returns the caret offset of $1 / $0.
 * @param snippet Snippet text.
 * @param caret   Receives the caret offset inside the result (-1 = end).
 * @return Plain text.
 */
QString expand_snippet(const QString& snippet, int& caret)
{
    QString out;
    caret = -1;
    int first_stop = -1;
    for (int i = 0; i < snippet.size(); ++i)
    {
        const QChar c = snippet.at(i);
        if (c == QLatin1Char('\\') && i + 1 < snippet.size())
        {
            out += snippet.at(++i);
            continue;
        }
        if (c != QLatin1Char('$') || i + 1 >= snippet.size())
        {
            out += c;
            continue;
        }
        if (snippet.at(i + 1).isDigit())
        {
            int j = i + 1;
            while (j < snippet.size() && snippet.at(j).isDigit())
            {
                ++j;
            }
            const int stop = snippet.mid(i + 1, j - i - 1).toInt();
            if (first_stop < 0 || (stop != 0 && stop < first_stop))
            {
                first_stop = stop;
                caret = out.size();
            }
            i = j - 1;
            continue;
        }
        if (snippet.at(i + 1) == QLatin1Char('{'))
        {
            // ${1:default} or ${1|a,b|}: keep the default text, put the caret before it.
            int depth = 0;
            int j = i + 1;
            for (; j < snippet.size(); ++j)
            {
                if (snippet.at(j) == QLatin1Char('{'))
                {
                    ++depth;
                }
                else if (snippet.at(j) == QLatin1Char('}') && --depth == 0)
                {
                    break;
                }
            }
            const QString body = snippet.mid(i + 2, j - i - 2);
            const qsizetype colon = body.indexOf(QLatin1Char(':'));
            const int stop = body.left(colon < 0 ? body.indexOf(QLatin1Char('|')) : colon).toInt();
            if (first_stop < 0 || (stop != 0 && stop < first_stop))
            {
                first_stop = stop;
                caret = out.size();
            }
            int inner_caret = 0;
            if (colon >= 0)
            {
                out += expand_snippet(body.mid(colon + 1), inner_caret);
            }
            else if (body.contains(QLatin1Char('|')))
            {
                out += body.section(QLatin1Char('|'), 1, 1).section(QLatin1Char(','), 0, 0);
            }
            i = j;
            continue;
        }
        out += c;
    }
    return out;
}

} // namespace

c_completion_popup::c_completion_popup(QWidget* parent) : QFrame(parent, Qt::ToolTip | Qt::FramelessWindowHint)
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    on_theme_changed(this,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         setStyleSheet(
                             QStringLiteral("c_completion_popup, QFrame { background: %1; border: 1px solid %2; }"
                                            "QListWidget { background: %1; border: none; outline: 0; }")
                                 .arg(pal.completion_bg.name(), pal.menu_border.name()));
                     });
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 4, 1, 0);
    layout->setSpacing(0);
    m_list = new QListWidget(this);
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setItemDelegate(new c_completion_delegate(m_list));
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(true);
    layout->addWidget(m_list, 1);
    m_footer = new QLabel(tr("Press Enter to insert, Tab to replace"), this);
    on_theme_changed(
        m_footer,
        [=]()
        {
            const palette_t& pal = get_palette();
            m_footer->setStyleSheet(
                // JBUI.CurrentTheme.Advertiser: Popup.Advertiser colours and the new UI insets (6, 20).
                QStringLiteral("color: %1; background: %2; padding: 6px 20px; border: none; border-top: 1px solid %3;")
                    .arg(pal.advertiser_fg.name(), pal.advertiser_bg.name(), pal.advertiser_border.name()));
        });
    QFont small = ui_font();
    small.setPixelSize(12);
    m_footer->setFont(small);
    layout->addWidget(m_footer);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this]() { accept_current(); });
    hide();
}

QString c_completion_popup::kind_icon(int kind, bool symbol)
{
    if (symbol)
    {
        // SymbolKind: 1 File 2 Module 3 Namespace 4 Package 5 Class 6 Method 7 Property 8 Field 9 Constructor 10 Enum
        // 11 Interface 12 Function 13 Variable 14 Constant 15 String … 22 EnumMember 23 Struct 25 Operator 26
        // TypeParameter
        switch (kind)
        {
        case 2:
        case 3:
        case 4:
            return QStringLiteral("node_package");
        case 5:
            return QStringLiteral("class");
        case 6:
            return QStringLiteral("method");
        case 7:
            return QStringLiteral("node_property");
        case 8:
            return QStringLiteral("field");
        case 9:
            return QStringLiteral("node_constructor");
        case 10:
            return QStringLiteral("enum");
        case 11:
            return QStringLiteral("interface");
        case 12:
            return QStringLiteral("function");
        case 14:
        case 22:
            return QStringLiteral("constant");
        case 23:
            return QStringLiteral("node_record");
        case 26:
            return QStringLiteral("node_type");
        default:
            return QStringLiteral("variable");
        }
    }
    // CompletionItemKind: 1 Text 2 Method 3 Function 4 Constructor 5 Field 6 Variable 7 Class 8 Interface 9 Module
    // 10 Property 11 Unit 12 Value 13 Enum 14 Keyword 15 Snippet 16 Color 17 File 18 Reference 19 Folder
    // 20 EnumMember 21 Constant 22 Struct 23 Event 24 Operator 25 TypeParameter
    switch (kind)
    {
    case 2:
        return QStringLiteral("method");
    case 3:
        return QStringLiteral("function");
    case 4:
        return QStringLiteral("node_constructor");
    case 5:
        return QStringLiteral("field");
    case 6:
        return QStringLiteral("variable");
    case 7:
        return QStringLiteral("class");
    case 8:
        return QStringLiteral("interface");
    case 9:
        return QStringLiteral("node_package");
    case 10:
        return QStringLiteral("node_property");
    case 13:
        return QStringLiteral("enum");
    case 14:
        return QStringLiteral("node_word");
    case 15:
        return QStringLiteral("node_template");
    case 17:
    case 19:
        return QStringLiteral("folder");
    case 20:
    case 21:
        return QStringLiteral("constant");
    case 22:
        return QStringLiteral("node_record");
    case 25:
        return QStringLiteral("node_type");
    default:
        return QStringLiteral("node_word");
    }
}

void c_completion_popup::show_items(c_code_editor* editor, std::vector<completion_item_t> items, int start)
{
    if (m_editor && m_editor != editor)
    {
        m_editor->removeEventFilter(this);
    }
    m_editor = editor;
    m_items = std::move(items);
    m_start = start;
    std::stable_sort(m_items.begin(), m_items.end(), [](const completion_item_t& a, const completion_item_t& b)
                     { return (a.sort.isEmpty() ? a.label : a.sort) < (b.sort.isEmpty() ? b.label : b.sort); });
    editor->installEventFilter(this);
    refilter();
}

bool c_completion_popup::active() const
{
    return isVisible();
}

void c_completion_popup::refilter()
{
    if (!m_editor)
    {
        return;
    }
    const QTextCursor caret = m_editor->textCursor();
    if (caret.position() < m_start || caret.block() != m_editor->document()->findBlock(m_start))
    {
        hide();
        return;
    }
    QTextCursor range(m_editor->document());
    range.setPosition(m_start);
    range.setPosition(caret.position(), QTextCursor::KeepAnchor);
    const QString prefix = range.selectedText();

    m_list->clear();
    // Prefix matches first, then fuzzy matches (IntelliJ ranks exact-start matches higher).
    std::vector<int> exact;
    std::vector<int> fuzzy;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i)
    {
        const QString& f = m_items[static_cast<size_t>(i)].filter;
        if (f.startsWith(prefix, Qt::CaseInsensitive))
        {
            exact.push_back(i);
        }
        else if (fuzzy_match(f, prefix))
        {
            fuzzy.push_back(i);
        }
    }
    for (const std::vector<int>* group : { &exact, &fuzzy })
    {
        for (int i : *group)
        {
            const completion_item_t& item = m_items[static_cast<size_t>(i)];
            auto* row = new QListWidgetItem(item.label, m_list);
            row->setData(Qt::DecorationRole, kind_icon(item.kind));
            row->setData(Qt::ToolTipRole, item.detail);
            row->setData(k_item_role, i);
            row->setData(k_prefix_role, prefix);
            if (m_list->count() >= 200)
            {
                break;
            }
        }
    }
    if (m_list->count() == 0)
    {
        hide();
        return;
    }
    m_list->setCurrentRow(0);

    // Geometry: below the caret, width fits the longest entry (IntelliJ grows the popup up to ~700 px).
    const QFontMetrics fm(editor_font());
    int width = 300;
    for (int i = 0; i < qMin(m_list->count(), 50); ++i)
    {
        const QListWidgetItem* row = m_list->item(i);
        width = qMax(width, 70 + fm.horizontalAdvance(row->text()) +
                                fm.horizontalAdvance(row->data(Qt::ToolTipRole).toString()));
    }
    width = qMin(width, 700);
    const int rows = qMin(m_list->count(), 11);
    resize(width, rows * 22 + 8 + m_footer->sizeHint().height() + 2);
    const QRect caret_rect = m_editor->cursorRect();
    QPoint pos = m_editor->viewport()->mapToGlobal(caret_rect.bottomLeft() + QPoint(-32, 4));
    const QRect screen = m_editor->screen()->availableGeometry();
    if (pos.y() + height() > screen.bottom())
    {
        pos.setY(m_editor->viewport()->mapToGlobal(caret_rect.topLeft()).y() - height() - 4);
    }
    pos.setX(qMin(pos.x(), screen.right() - width));
    move(pos);
    show();
    raise();
}

bool c_completion_popup::handle_key(int key)
{
    if (!isVisible())
    {
        return false;
    }
    switch (key)
    {
    case Qt::Key_Up:
        m_list->setCurrentRow(m_list->currentRow() > 0 ? m_list->currentRow() - 1 : m_list->count() - 1);
        return true;
    case Qt::Key_Down:
        m_list->setCurrentRow((m_list->currentRow() + 1) % m_list->count());
        return true;
    case Qt::Key_PageUp:
        m_list->setCurrentRow(qMax(0, m_list->currentRow() - 10));
        return true;
    case Qt::Key_PageDown:
        m_list->setCurrentRow(qMin(m_list->count() - 1, m_list->currentRow() + 10));
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Tab:
        accept_current();
        return true;
    case Qt::Key_Escape:
        hide();
        return true;
    default:
        return false;
    }
}

bool c_completion_popup::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_editor && isVisible())
    {
        if (event->type() == QEvent::KeyPress)
        {
            auto* key = static_cast<QKeyEvent*>(event);
            if (handle_key(key->key()))
            {
                return true;
            }
            // Let the editor insert the character, then narrow the list.
            QTimer::singleShot(0, this, &c_completion_popup::refilter);
        }
        else if (event->type() == QEvent::FocusOut || event->type() == QEvent::MouseButtonPress)
        {
            hide();
        }
    }
    return QFrame::eventFilter(watched, event);
}

void c_completion_popup::accept_current()
{
    QListWidgetItem* row = m_list->currentItem();
    hide();
    if (!row || !m_editor)
    {
        return;
    }
    const completion_item_t& item = m_items[static_cast<size_t>(row->data(k_item_role).toInt())];
    emit accepted(item, m_start);

    // Range to replace: textEdit range if given, otherwise prefix start → end of the identifier at the caret.
    QTextCursor cursor = m_editor->textCursor();
    int from = m_start;
    int to = cursor.position();
    QString text = item.insert;
    const QJsonObject edit = item.raw.value("textEdit").toObject();
    if (!edit.isEmpty())
    {
        const QJsonObject range =
            edit.contains("range") ? edit.value("range").toObject() : edit.value("replace").toObject();
        from = m_editor->document_position(range.value("start").toObject().value("line").toInt(),
                                           range.value("start").toObject().value("character").toInt());
        text = edit.value("newText").toString();
    }
    int caret = -1;
    if (item.snippet)
    {
        text = expand_snippet(text, caret);
    }
    cursor.beginEditBlock();
    cursor.setPosition(from);
    cursor.setPosition(qMax(from, to), QTextCursor::KeepAnchor);
    cursor.insertText(text);
    cursor.endEditBlock();
    if (caret >= 0)
    {
        cursor.setPosition(from + caret);
    }
    m_editor->setTextCursor(cursor);

    // Additional edits (e.g. auto-inserted #include / import).
    std::vector<text_edit_t> extra;
    for (const QJsonValue& value : item.raw.value("additionalTextEdits").toArray())
    {
        const QJsonObject e = value.toObject();
        const QJsonObject range = e.value("range").toObject();
        extra.push_back({ range.value("start").toObject().value("line").toInt(),
                          range.value("start").toObject().value("character").toInt(),
                          range.value("end").toObject().value("line").toInt(),
                          range.value("end").toObject().value("character").toInt(), e.value("newText").toString() });
    }
    m_editor->apply_text_edits(extra);
}

} // namespace ts_ide
