/**
 * @file views/console_view.cpp
 * @brief Implementation of c_console_view.
 */
#include "views/console_view.h"
#include "core/theme.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>

namespace ts_ide
{

c_console_view::c_console_view(QWidget* parent) : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setFont(editor_font());
    setFrameShape(QFrame::NoFrame);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setMaximumBlockCount(20000);
    on_theme_changed(this,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         setStyleSheet(
                             QStringLiteral("QPlainTextEdit { background: %1; color: %2; padding-left: 8px; }")
                                 .arg(pal.editor_bg.name(), pal.editor_text.name()));
                     });
}

void c_console_view::append_text(const QString& text, const QColor& color)
{
    QScrollBar* bar = verticalScrollBar();
    const bool at_bottom = bar->value() >= bar->maximum() - 4;

    QTextCursor cursor(document());
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat format;
    format.setForeground(color.isValid() ? color : get_palette().editor_text);
    cursor.insertText(text, format);

    if (at_bottom)
    {
        bar->setValue(bar->maximum());
    }
}

void c_console_view::set_base_directory(const QString& directory)
{
    m_base = directory;
}

void c_console_view::mouseDoubleClickEvent(QMouseEvent* event)
{
    static const QRegularExpression location(QStringLiteral(R"(([\w./~+-]+\.\w+):(\d+)(?::(\d+))?)"));
    static const QRegularExpression python(QStringLiteral(R"re(File "([^"]+)", line (\d+))re"));

    const QString line = cursorForPosition(event->pos()).block().text();
    QRegularExpressionMatch match = python.match(line);
    if (!match.hasMatch())
    {
        match = location.match(line);
    }
    if (match.hasMatch())
    {
        QString path = match.captured(1);
        if (path.startsWith(QLatin1Char('~')))
        {
            path = QDir::homePath() + path.mid(1);
        }
        if (QFileInfo(path).isRelative() && !m_base.isEmpty())
        {
            path = QDir(m_base).absoluteFilePath(path);
        }
        if (QFileInfo(path).isFile())
        {
            emit location_activated(path, match.captured(2).toInt(),
                                    match.lastCapturedIndex() >= 3 ? match.captured(3).toInt() : 0);
            return;
        }
    }
    QPlainTextEdit::mouseDoubleClickEvent(event);
}

} // namespace ts_ide
