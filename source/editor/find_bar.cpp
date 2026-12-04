/**
 * @file editor/find_bar.cpp
 * @brief Implementation of c_find_bar.
 */
#include "editor/find_bar.h"
#include "core/icon_painter.h"
#include "editor/code_editor.h"
#include "widgets/flat_button.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTextBlock>
#include <QVBoxLayout>

namespace ts_ide
{

c_find_bar::c_find_bar(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 4, 10, 4);
    root->setSpacing(4);

    auto* find_row = new QHBoxLayout();
    m_find = new QLineEdit(this);
    m_find->setPlaceholderText(tr("Search"));
    m_find->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    m_find->installEventFilter(this);
    m_case = new QCheckBox(QStringLiteral("Cc"), this);
    m_case->setToolTip(tr("Match Case"));
    m_regex = new QCheckBox(QStringLiteral(".*"), this);
    m_regex->setToolTip(tr("Regex"));
    m_count = new QLabel(this);
    on_theme_changed(m_count,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_count->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    auto* up = new c_flat_button(e_icon::chevron_up, {}, e_button_style::ghost, this);
    auto* down = new c_flat_button(e_icon::chevron_down, {}, e_button_style::ghost, this);
    auto* close = new c_flat_button(e_icon::close_small, {}, e_button_style::ghost, this);
    for (c_flat_button* button : { up, down, close })
    {
        button->setFixedSize(26, 26);
    }
    find_row->addWidget(m_find, 1);
    find_row->addWidget(m_case);
    find_row->addWidget(m_regex);
    find_row->addWidget(m_count);
    find_row->addWidget(up);
    find_row->addWidget(down);
    find_row->addStretch(0);
    find_row->addWidget(close);
    root->addLayout(find_row);

    m_replace_row = new QWidget(this);
    auto* replace_row = new QHBoxLayout(m_replace_row);
    replace_row->setContentsMargins(0, 0, 0, 0);
    m_replace = new QLineEdit(m_replace_row);
    m_replace->setPlaceholderText(tr("Replace"));
    m_replace->installEventFilter(this);
    auto* replace = new QPushButton(tr("Replace"), m_replace_row);
    auto* replace_all_button = new QPushButton(tr("Replace All"), m_replace_row);
    replace_row->addWidget(m_replace, 1);
    replace_row->addWidget(replace);
    replace_row->addWidget(replace_all_button);
    root->addWidget(m_replace_row);

    connect(m_find, &QLineEdit::textChanged, this, &c_find_bar::highlight_all);
    connect(m_case, &QCheckBox::toggled, this, &c_find_bar::highlight_all);
    connect(m_regex, &QCheckBox::toggled, this, &c_find_bar::highlight_all);
    connect(up, &QAbstractButton::clicked, this, [this]() { find_next(true); });
    connect(down, &QAbstractButton::clicked, this, [this]() { find_next(false); });
    connect(close, &QAbstractButton::clicked, this,
            [this]()
            {
                hide();
                if (m_editor)
                {
                    m_editor->setExtraSelections({});
                    m_editor->setFocus();
                }
            });
    connect(replace, &QPushButton::clicked, this, &c_find_bar::replace_one);
    connect(replace_all_button, &QPushButton::clicked, this, &c_find_bar::replace_all);
    hide();
}

void c_find_bar::set_editor(c_code_editor* editor)
{
    m_editor = editor;
    if (!editor)
    {
        hide();
    }
    else if (isVisible())
    {
        highlight_all();
    }
}

void c_find_bar::open(bool replace)
{
    if (!m_editor)
    {
        return;
    }
    const QString selected = m_editor->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
    {
        m_find->setText(selected);
    }
    m_replace_row->setVisible(replace);
    show();
    m_find->setFocus();
    m_find->selectAll();
    highlight_all();
}

void c_find_bar::find_next(bool backward)
{
    if (!m_editor || m_find->text().isEmpty())
    {
        return;
    }
    QTextDocument::FindFlags flags;
    if (backward)
    {
        flags |= QTextDocument::FindBackward;
    }
    if (m_case->isChecked())
    {
        flags |= QTextDocument::FindCaseSensitively;
    }

    auto search = [&](const QTextCursor& from)
    {
        return m_regex->isChecked()
                   ? m_editor->document()->find(
                         QRegularExpression(m_find->text(), m_case->isChecked()
                                                                ? QRegularExpression::NoPatternOption
                                                                : QRegularExpression::CaseInsensitiveOption),
                         from, flags)
                   : m_editor->document()->find(m_find->text(), from, flags);
    };
    QTextCursor found = search(m_editor->textCursor());
    if (found.isNull())
    {
        // Wrap around.
        QTextCursor start(m_editor->document());
        start.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        found = search(start);
    }
    if (!found.isNull())
    {
        m_editor->setTextCursor(found);
        m_editor->centerCursor();
        highlight_all();
    }
}

bool c_find_bar::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress)
    {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape)
        {
            hide();
            if (m_editor)
            {
                m_editor->setExtraSelections({});
                m_editor->setFocus();
            }
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
        {
            if (watched == m_replace)
            {
                replace_one();
            }
            else
            {
                find_next(key->modifiers() & Qt::ShiftModifier);
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void c_find_bar::highlight_all()
{
    if (!m_editor)
    {
        return;
    }
    QList<QTextEdit::ExtraSelection> selections;
    // Keep the caret line highlight as the first selection.
    QTextEdit::ExtraSelection line;
    line.format.setBackground(get_palette().current_line);
    line.format.setProperty(QTextFormat::FullWidthSelection, true);
    line.cursor = m_editor->textCursor();
    line.cursor.clearSelection();
    selections << line;

    int count = 0;
    const QString text = m_find->text();
    if (!text.isEmpty())
    {
        QTextDocument::FindFlags flags;
        if (m_case->isChecked())
        {
            flags |= QTextDocument::FindCaseSensitively;
        }
        const QRegularExpression regex(text, m_case->isChecked() ? QRegularExpression::NoPatternOption
                                                                 : QRegularExpression::CaseInsensitiveOption);
        QTextCursor cursor(m_editor->document());
        while (count < 5000)
        {
            cursor = m_regex->isChecked() ? m_editor->document()->find(regex, cursor, flags)
                                          : m_editor->document()->find(text, cursor, flags);
            if (cursor.isNull() || !cursor.hasSelection())
            {
                break;
            }
            QTextEdit::ExtraSelection match;
            match.format.setBackground(get_palette().search_bg);
            match.cursor = cursor;
            selections << match;
            ++count;
        }
    }
    m_editor->setExtraSelections(selections);
    m_count->setText(text.isEmpty() ? QString() : (count == 0 ? tr("0 results") : tr("%n result(s)", nullptr, count)));
    m_find->setStyleSheet(!text.isEmpty() && count == 0 ? QStringLiteral("QLineEdit { border-color: #e55b4b; }")
                                                        : QString());
}

void c_find_bar::replace_one()
{
    if (!m_editor)
    {
        return;
    }
    QTextCursor cursor = m_editor->textCursor();
    const QString selected = cursor.selectedText();
    const bool matches =
        m_regex->isChecked()
            ? QRegularExpression(QStringLiteral("^(?:%1)$").arg(m_find->text())).match(selected).hasMatch()
            : selected.compare(m_find->text(), m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0;
    if (cursor.hasSelection() && matches)
    {
        cursor.insertText(m_replace->text());
    }
    find_next(false);
}

void c_find_bar::replace_all()
{
    if (!m_editor || m_find->text().isEmpty())
    {
        return;
    }
    QString text = m_editor->toPlainText();
    if (m_regex->isChecked())
    {
        text.replace(QRegularExpression(m_find->text(), m_case->isChecked()
                                                            ? QRegularExpression::NoPatternOption
                                                            : QRegularExpression::CaseInsensitiveOption),
                     m_replace->text());
    }
    else
    {
        text.replace(m_find->text(), m_replace->text(), m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive);
    }
    QTextCursor cursor(m_editor->document());
    cursor.select(QTextCursor::Document);
    cursor.insertText(text);
    highlight_all();
}

} // namespace ts_ide
