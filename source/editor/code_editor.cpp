/**
 * @file editor/code_editor.cpp
 * @brief Implementation of c_code_editor.
 */
#include "editor/code_editor.h"
#include "analysis/cpp_tests.h"
#include "app/java_actions.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "core/user_prefs.h"
#include "dotnet/dotnet_solution.h"
#include "editor/editor_hooks.h"
#include "editor/editor_options.h"
#include "editor/folding_model.h"
#include "editor/syntax_highlighter.h"

#include <QApplication>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QSettings>

#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <algorithm>

#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QPlainTextDocumentLayout>
#include <QSaveFile>
#include <QScrollBar>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QStyleOptionSlider>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextStream>
#include <array>

#include "web/web_tooling.h"

namespace ts_ide
{

namespace
{

/**
 * @brief Child widget that delegates painting to c_code_editor::paint_gutter().
 */
class c_gutter_widget : public QWidget
{
public:
    /**
     * @brief Creates the gutter.
     * @param editor Owning editor.
     */
    explicit c_gutter_widget(c_code_editor* editor) : QWidget(editor), m_editor(editor) { setMouseTracking(true); }

    /**
     * @brief Preferred size derived from the editor's line count.
     * @return Size hint.
     */
    QSize sizeHint() const override { return { m_editor->gutter_width(), 0 }; }

protected:
    /**
     * @brief Forwards painting to the editor.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override { m_editor->paint_gutter(event); }

    /**
     * @brief Forwards clicks to the editor (run markers).
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            const QPoint pos = event->position().toPoint();
            if (pos.x() >= fold_area_x() && c_folding_model::for_editor(m_editor)->toggle_at(
                                                m_editor->cursorForPosition(QPoint(0, pos.y())).blockNumber()))
            {
                return;
            }
            // The line number area holds the breakpoints.
            if (pos.x() < width() - 36 && editor_hooks_t::gutter_line_clicked &&
                editor_hooks_t::gutter_line_clicked(m_editor,
                                                    m_editor->cursorForPosition(QPoint(0, pos.y())).blockNumber()))
            {
                return;
            }
            m_editor->gutter_clicked(pos.y());
        }
    }

    /**
     * @brief Shows the expanded fold markers while the mouse is over the gutter.
     * @param event Enter event.
     */
    void enterEvent(QEnterEvent* event) override
    {
        c_folding_model::for_editor(m_editor)->set_gutter_hovered(true);
        update();
        QWidget::enterEvent(event);
    }

    /**
     * @brief Hides the expanded fold markers again.
     * @param event Leave event.
     */
    void leaveEvent(QEvent* event) override
    {
        c_folding_model::for_editor(m_editor)->set_gutter_hovered(false);
        update();
        QWidget::leaveEvent(event);
    }

public:
    /**
     * @brief Left edge of the folding area (followed by the 8 px right free painters area of the reference).
     * @return X in gutter coordinates.
     */
    int fold_area_x() const { return width() - 8 - c_folding_model::area_width(); }

private:
    c_code_editor* m_editor; ///< Owning editor.
};

/**
 * @brief Byte order mark found at the start of a file.
 */
struct bom_t
{
    QString encoding; ///< Encoding the BOM stands for (empty = no BOM).
    int length = 0;   ///< BOM length in bytes.
};

/**
 * @brief Detects a byte order mark (the reference CharsetToolkit.guessFromBOM).
 * @param bytes File content.
 * @return Encoding and length of the BOM.
 */
bom_t detect_bom(const QByteArray& bytes)
{
    if (bytes.startsWith("\xEF\xBB\xBF"))
    {
        return { QStringLiteral("UTF-8"), 3 };
    }
    if (bytes.startsWith(QByteArray("\xFF\xFE\x00\x00", 4)))
    {
        return { QStringLiteral("UTF-32LE"), 4 };
    }
    if (bytes.startsWith(QByteArray("\x00\x00\xFE\xFF", 4)))
    {
        return { QStringLiteral("UTF-32BE"), 4 };
    }
    if (bytes.startsWith("\xFF\xFE"))
    {
        return { QStringLiteral("UTF-16LE"), 2 };
    }
    if (bytes.startsWith("\xFE\xFF"))
    {
        return { QStringLiteral("UTF-16BE"), 2 };
    }
    return {};
}

/**
 * @brief Tells whether two encodings belong to the same Unicode encoding (so a BOM of one fits the other).
 * @param a First encoding name.
 * @param b Second encoding name.
 * @return True if both are UTF-8, both UTF-16 or both UTF-32.
 */
bool same_unicode_family(const QString& a, const QString& b)
{
    const auto family = [](const QString& name) { return name.toUpper().left(6); };
    return family(a).startsWith(QLatin1String("UTF-")) && family(a) == family(b);
}

/**
 * @brief Tells whether an encoding needs a BOM to tell its byte order (the reference CharsetToolkit.getMandatoryBom).
 * @param encoding Encoding name.
 * @return True for plain "UTF-16" and "UTF-32".
 */
bool mandatory_bom(const QString& encoding)
{
    const QString upper = encoding.toUpper();
    return upper == QLatin1String("UTF-16") || upper == QLatin1String("UTF-32");
}

/**
 * @brief Decodes bytes without a BOM.
 * @param bytes    Content after the BOM.
 * @param encoding Encoding name.
 * @return Text (UTF-8 if the encoding is unknown).
 */
QString decode_text(const QByteArray& bytes, const QString& encoding)
{
    QStringDecoder decoder(encoding.toUtf8().constData(), QStringConverter::Flag::ConvertInitialBom);
    if (!decoder.isValid())
    {
        decoder = QStringDecoder(QStringConverter::Utf8, QStringConverter::Flag::ConvertInitialBom);
    }
    return decoder.decode(bytes);
}

/**
 * @brief Encodes text.
 * @param text     Text with the final line separators.
 * @param encoding Encoding name.
 * @param bom      True to write a byte order mark.
 * @return Bytes (UTF-8 if the encoding is unknown).
 */
QByteArray encode_text(const QString& text, const QString& encoding, bool bom)
{
    const QStringConverter::Flags flags = bom ? QStringConverter::Flag::WriteBom : QStringConverter::Flag::Default;
    QStringEncoder encoder(encoding.toUtf8().constData(), flags);
    if (!encoder.isValid())
    {
        encoder = QStringEncoder(QStringConverter::Utf8, flags);
    }
    return encoder.encode(text);
}

/**
 * @brief Detects the line separator from the first line break (the reference LoadTextUtil.detectLineSeparator).
 * @param text Decoded file content.
 * @return "\r\n", "\r" or "\n" (also for files without line breaks).
 */
QString detect_line_separator(const QString& text)
{
    for (qsizetype i = 0; i < text.size(); ++i)
    {
        if (text.at(i) == QLatin1Char('\n'))
        {
            return QStringLiteral("\n");
        }
        if (text.at(i) == QLatin1Char('\r'))
        {
            return i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n') ? QStringLiteral("\r\n")
                                                                              : QStringLiteral("\r");
        }
    }
    return QStringLiteral("\n");
}

/**
 * @brief Replaces the "\n" line breaks of the document text with a line separator.
 * @param text      Document text.
 * @param separator Line separator.
 * @return Text to save.
 */
QString with_separator(QString text, const QString& separator)
{
    if (separator != QLatin1String("\n"))
    {
        text.replace(QLatin1Char('\n'), separator);
    }
    return text;
}

} // namespace

/**
 * @brief The reference error stripe: the editor's vertical scroll bar with error, warning and usage marks painted in
 *        its track below the translucent thumb; clicking a mark moves the caret to its line.
 */
class c_error_stripe_bar : public QScrollBar
{
public:
    /**
     * @brief Creates the scroll bar.
     * @param editor Owning editor.
     */
    explicit c_error_stripe_bar(c_code_editor* editor) : QScrollBar(Qt::Vertical, editor), m_editor(editor)
    {
        setMouseTracking(true);
    }

protected:
    /** @copydoc QWidget::paintEvent */
    void paintEvent(QPaintEvent* event) override
    {
        QPainter painter(this);
        // Marks of lower layers first so errors stay on top (the reference orders stripes by highlighter layer).
        for (const mark_t& mark : marks())
        {
            painter.fillRect(mark.rect, mark.color);
        }
        painter.end();
        // The style sheet paints the translucent thumb over the marks.
        QScrollBar::paintEvent(event);
    }

    /** @copydoc QWidget::mouseMoveEvent */
    void mouseMoveEvent(QMouseEvent* event) override
    {
        const mark_t* hit = mark_at(event->position().toPoint());
        setCursor(hit ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (hit && !hit->tooltip.isEmpty())
        {
            QToolTip::showText(event->globalPosition().toPoint(), hit->tooltip, this);
        }
        else
        {
            QToolTip::hideText();
        }
        QScrollBar::mouseMoveEvent(event);
    }

    /** @copydoc QWidget::mousePressEvent */
    void mousePressEvent(QMouseEvent* event) override
    {
        const QPoint pos = event->position().toPoint();
        const QStyleOptionSlider opt = options();
        const bool on_thumb =
            style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarSlider, this).contains(pos);
        if (const mark_t* hit = on_thumb ? nullptr : mark_at(pos); hit && event->button() == Qt::LeftButton)
        {
            m_editor->go_to(hit->line + 1, 1);
            m_editor->setFocus();
            return;
        }
        QScrollBar::mousePressEvent(event);
    }

private:
    /**
     * @brief One painted mark.
     */
    struct mark_t
    {
        QRect rect;      ///< Painted rectangle.
        QColor color;    ///< Stripe colour.
        int line = 0;    ///< 0-based target line.
        QString tooltip; ///< Diagnostic message (empty for usages).
    };

    /** @return Style options of the bar. */
    QStyleOptionSlider options() const
    {
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        return opt;
    }

    /** @return Track area the document is mapped onto (below the inspection widget). */
    QRect track_rect() const
    {
        const QStyleOptionSlider opt = options();
        QRect groove = style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarGroove, this);
        if (!groove.isValid() || groove.height() <= 0)
        {
            groove = rect().adjusted(0, c_track_top, 0, 0);
        }
        return groove;
    }

    /** @return Marks in paint order (usages, warnings, errors). */
    std::vector<mark_t> marks() const
    {
        std::vector<mark_t> result;
        const QRect track = track_rect();
        const int lines = std::max(1, m_editor->document()->blockCount());
        auto add = [&](int first, int last, const QColor& color, const QString& tooltip)
        {
            int top = track.top() + static_cast<int>(static_cast<qint64>(first) * track.height() / lines);
            int bottom = track.top() + static_cast<int>(static_cast<qint64>(last + 1) * track.height() / lines);
            bottom = std::max(bottom, top + c_min_mark_height);
            // Wide marks leave the thin-mark column and gap free at the left, as in the reference.
            result.push_back(
                { QRect(c_wide_mark_x, top, width() - c_wide_mark_x - 1, bottom - top), color, first, tooltip });
        };
        const QTextDocument* document = m_editor->document();
        for (const QPair<int, int>& usage : m_editor->usage_highlights())
        {
            const int line = document->findBlock(usage.first).blockNumber();
            add(line, line, get_palette().usage_stripe, QString());
        }
        for (int severity : { 2, 1 })
        {
            for (const diagnostic_t& d : m_editor->diagnostics())
            {
                if (d.severity == severity)
                {
                    add(d.line, std::max(d.line, d.end_line),
                        severity == 1 ? get_palette().error_stripe : get_palette().warning_stripe, d.message);
                }
            }
        }
        return result;
    }

    /**
     * @brief Finds the topmost mark near a point (marks are hard to hit, so the reference widens the hit area).
     * @param pos Point in bar coordinates.
     * @return Mark or nullptr.
     */
    const mark_t* mark_at(const QPoint& pos) const
    {
        m_hit_marks = marks();
        for (auto it = m_hit_marks.rbegin(); it != m_hit_marks.rend(); ++it)
        {
            if (it->rect.adjusted(-c_wide_mark_x, -2 * c_min_mark_height, width(), 2 * c_min_mark_height).contains(pos))
            {
                return &*it;
            }
        }
        return nullptr;
    }

    static constexpr int c_track_top = 30;      ///< Track start below the inspection widget.
    static constexpr int c_min_mark_height = 3; ///< Minimum mark height (reference minMarkHeight plus rounding).
    static constexpr int c_wide_mark_x = 2;     ///< Left inset of wide marks (reference thinGap).

    c_code_editor* m_editor;                 ///< Editor.
    mutable std::vector<mark_t> m_hit_marks; ///< Marks of the last hit test.
};

/**
 * @brief IntelliJ's editor inspection widget: a green check mark when the file is clean,
 *        otherwise error / warning icons with counts.
 */
class c_inspection_widget : public QWidget
{
public:
    /**
     * @brief Creates the widget.
     * @param editor Owning editor.
     */
    explicit c_inspection_widget(c_code_editor* editor) : QWidget(editor), m_editor(editor)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_TranslucentBackground);
    }

    /**
     * @brief Recomputes the size from the diagnostics.
     */
    void refresh()
    {
        m_errors = 0;
        m_warnings = 0;
        for (const diagnostic_t& d : m_editor->diagnostics())
        {
            (d.severity == 1 ? m_errors : d.severity == 2 ? m_warnings : m_hints)++;
        }
        const QFontMetrics fm(ui_font());
        int width = 22;
        if (m_errors + m_warnings > 0)
        {
            width = 6;
            for (int count : { m_errors, m_warnings })
            {
                if (count > 0)
                {
                    width += 16 + 3 + fm.horizontalAdvance(QString::number(count)) + 6;
                }
            }
        }
        resize(width, 22);
        setToolTip(m_errors + m_warnings == 0 ? QObject::tr("No problems found")
                                              : QObject::tr("%1 errors, %2 warnings").arg(m_errors).arg(m_warnings));
        update();
    }

protected:
    /** @copydoc QWidget::paintEvent */
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (m_errors + m_warnings == 0)
        {
            c_icon_painter::draw_svg(painter, QRectF(3, 3, 16, 16), QStringLiteral("inspections_ok"));
            return;
        }
        painter.setFont(ui_font());
        int x = 4;
        auto item = [&](int count, const QString& icon)
        {
            if (count == 0)
            {
                return;
            }
            c_icon_painter::draw_svg(painter, QRectF(x, 3, 16, 16), icon);
            x += 19;
            painter.setPen(get_palette().text);
            const QString text = QString::number(count);
            painter.drawText(QRect(x, 0, 40, height()), Qt::AlignVCenter | Qt::AlignLeft, text);
            x += painter.fontMetrics().horizontalAdvance(text) + 6;
        };
        item(m_errors, QStringLiteral("status_error"));
        item(m_warnings, QStringLiteral("status_warning"));
    }

    /** @copydoc QWidget::mousePressEvent */
    void mousePressEvent(QMouseEvent*) override { emit m_editor->inspection_clicked(); }

private:
    c_code_editor* m_editor; ///< Editor.
    int m_errors = 0;        ///< Error count.
    int m_warnings = 0;      ///< Warning count.
    int m_hints = 0;         ///< Hints (not shown).
};

/**
 * @brief Plain-text layout with a fixed row height (QPlainTextDocumentLayout ignores QTextBlockFormat::lineHeight).
 *
 * Lines are re-positioned after Qt's own layout so each visual line occupies exactly the row height with the
 * glyphs vertically centred, which is how IntelliJ spaces its editor (22 px rows for 13 px JetBrains Mono).
 */
class c_row_layout : public QPlainTextDocumentLayout
{
public:
    /**
     * @brief Creates the layout.
     * @param document Document to lay out.
     */
    explicit c_row_layout(QTextDocument* document) : QPlainTextDocumentLayout(document) {}

    /**
     * @brief Sets the row height and re-lays out the document.
     * @param height Row height in pixels.
     */
    void set_row_height(qreal height)
    {
        m_row_height = height;
        requestUpdate();
        documentChanged(0, 0, document()->characterCount());
    }

    /**
     * @brief Returns the block rectangle with the fixed row height applied.
     * @param block Block.
     * @return Bounding rectangle.
     */
    QRectF blockBoundingRect(const QTextBlock& block) const override
    {
        const QRectF base = QPlainTextDocumentLayout::blockBoundingRect(block);
        QTextLayout* layout = block.layout();
        if (m_row_height <= 0 || !block.isVisible() || !layout || layout->lineCount() == 0)
        {
            return base;
        }
        for (int i = 0; i < layout->lineCount(); ++i)
        {
            QTextLine line = layout->lineAt(i);
            line.setPosition(
                QPointF(line.position().x(), i * m_row_height + qRound((m_row_height - line.height()) / 2.0)));
        }
        const qreal margin = block.next().isValid() ? 0.0 : document()->documentMargin();
        return QRectF(base.topLeft(), QSizeF(base.width(), layout->lineCount() * m_row_height + margin));
    }

private:
    qreal m_row_height = 0; ///< Fixed row height (0 = Qt default).
};

c_code_editor::c_code_editor(QWidget* parent) : QPlainTextEdit(parent)
{
    document()->setDocumentLayout(new c_row_layout(document()));
    setFont(editor_options_t::current().font());
    m_font_size = font().pixelSize();
    apply_line_height();
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    m_inspection = new c_inspection_widget(this);
    static_cast<c_inspection_widget*>(m_inspection)->refresh();
    m_hover_timer = new QTimer(this);
    m_hover_timer->setSingleShot(true);
    m_hover_timer->setInterval(700);
    connect(m_hover_timer, &QTimer::timeout, this,
            [this]()
            {
                if (!viewport()->rect().contains(viewport()->mapFromGlobal(QCursor::pos())))
                {
                    return;
                }
                const QTextCursor at = cursorForPosition(m_hover_pos);
                if (word_at(at.position()).isEmpty())
                {
                    return;
                }
                emit hover_requested(at.blockNumber(), at.positionInBlock(), viewport()->mapToGlobal(m_hover_pos));
            });
    setFrameShape(QFrame::NoFrame);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    setCursorWidth(2);
    apply_options();

    on_theme_changed(
        this,
        [this]()
        {
            const palette_t& pal = get_palette();
            QPalette p = palette();
            p.setColor(QPalette::Base, pal.editor_bg);
            p.setColor(QPalette::Text, pal.editor_text);
            p.setColor(QPalette::Highlight, pal.text_selection);
            p.setColor(QPalette::HighlightedText, pal.editor_text);
            setPalette(p);
            // Editor scrollbar as in the reference: 7 px rounded thumb (ScrollBar.thumbColor
            // #80808059), track starting below the inspection widget.
            setStyleSheet(
                QStringLiteral("QPlainTextEdit { background: %1; color: %2; }"
                               "QScrollBar:vertical { background: transparent; width: 12px; margin: 30px 0px 0px 0px; }"
                               "QScrollBar::handle:vertical { background: rgba(128,128,128,89); min-height: 30px;"
                               " border-radius: 3px; margin: 0px 3px 0px 2px; }"
                               "QScrollBar::handle:vertical:hover { background: rgba(128,128,128,140); }")
                    .arg(pal.editor_bg.name(), pal.editor_text.name()));
            // The caret line and usage highlights carry palette colours.
            refresh_overlays();
        });

    setVerticalScrollBar(new c_error_stripe_bar(this));
    m_gutter = new c_gutter_widget(this);

    connect(this, &QPlainTextEdit::blockCountChanged, this,
            [this]() { setViewportMargins(gutter_width(), banner_height(), 0, 0); });
    connect(this, &QPlainTextEdit::updateRequest, this,
            [this](const QRect& rect, int dy)
            {
                if (dy)
                {
                    m_gutter->scroll(0, dy);
                }
                else
                {
                    m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
                }
            });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this,
            [this]()
            {
                highlight_current_line();
                m_gutter->update();
                const QTextCursor cursor = textCursor();
                emit caret_moved(cursor.blockNumber() + 1, cursor.positionInBlock() + 1);
            });

    setViewportMargins(gutter_width(), banner_height(), 0, 0);
    highlight_current_line();
}

bool c_code_editor::load_file(const QString& path, const QString& encoding)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    const QByteArray bytes = file.readAll();

    // A BOM wins over everything (the reference CharsetToolkit.guessFromBOM); otherwise keep the encoding the file
    // was loaded with, as the reference keeps the per-file encoding mapping, and default to UTF-8.
    const bom_t bom = detect_bom(bytes);
    QString name = !bom.encoding.isEmpty() ? bom.encoding
                   : !encoding.isEmpty()   ? encoding
                   : path == m_path        ? m_encoding
                                           : QStringLiteral("UTF-8");
    if (!QStringDecoder(name.toUtf8().constData()).isValid())
    {
        name = QStringLiteral("UTF-8");
    }
    m_encoding = name;
    m_bom = !bom.encoding.isEmpty();
    QString text = decode_text(bytes.mid(bom.length), name);
    m_line_separator = detect_line_separator(text);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    m_path = path;
    m_indent_discarded = false;
    setPlainText(text);
    apply_options();
    document()->setModified(false);

    delete m_highlighter;
    m_highlighter = new c_syntax_highlighter(document(), c_syntax_highlighter::detect_language(path));
    moveCursor(QTextCursor::Start);
    emit file_format_changed();
    return true;
}

bool c_code_editor::save()
{
    if (m_path.isEmpty())
    {
        return false;
    }
    if (!document()->isModified())
    {
        return true;
    }

    // Settings › Tools › Actions on Save › Reformat code.
    if (actions_on_save::reformat())
    {
        reformat();
    }

    // Settings › Editor › General › On Save.
    const QString original = toPlainText();
    const QString cleaned = editor_options_t::current().clean_on_save(original, textCursor().blockNumber());
    if (cleaned != original)
    {
        const int position = textCursor().position();
        QTextCursor all(document());
        all.select(QTextCursor::Document);
        all.insertText(cleaned);
        QTextCursor caret(document());
        caret.setPosition(qMin(position, document()->characterCount() - 1));
        setTextCursor(caret);
    }

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }
    file.write(encode_text(with_separator(cleaned, m_line_separator), m_encoding, m_bom));
    if (!file.commit())
    {
        return false;
    }
    document()->setModified(false);
    return true;
}

QString c_code_editor::line_separator() const
{
    return m_line_separator;
}

void c_code_editor::set_line_separator(const QString& separator)
{
    if (separator == m_line_separator)
    {
        return;
    }
    // The reference saves the document and rewrites the file with the new separator right away.
    m_line_separator = separator;
    document()->setModified(true);
    save();
    emit file_format_changed();
}

QString c_code_editor::encoding() const
{
    return m_encoding;
}

bool c_code_editor::has_bom() const
{
    return m_bom;
}

void c_code_editor::set_bom(bool bom)
{
    if (bom == m_bom)
    {
        return;
    }
    m_bom = bom;
    document()->setModified(true);
    save();
    emit file_format_changed();
}

c_code_editor::e_encoding_safety c_code_editor::safe_to_reload_in(const QString& encoding) const
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return e_encoding_safety::no_way;
    }
    const QByteArray bytes = file.readAll();
    // A file with a BOM cannot be reloaded in an encoding that does not have it.
    const bom_t bom = detect_bom(bytes);
    if (!bom.encoding.isEmpty() && !same_unicode_family(bom.encoding, encoding))
    {
        return e_encoding_safety::no_way;
    }
    // Encodings with a mandatory BOM (plain UTF-16 / UTF-32) need it in the file.
    if (mandatory_bom(encoding) && bom.encoding.isEmpty())
    {
        return e_encoding_safety::no_way;
    }
    QString loaded = decode_text(bytes.mid(bom.length), encoding);
    QByteArray to_save = encode_text(loaded, encoding, !bom.encoding.isEmpty());
    loaded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    loaded.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (to_save != bytes)
    {
        return e_encoding_safety::no_way;
    }
    return loaded == toPlainText() ? e_encoding_safety::absolutely : e_encoding_safety::well_if_you_insist;
}

c_code_editor::e_encoding_safety c_code_editor::safe_to_convert_to(const QString& encoding) const
{
    if (!QStringEncoder(encoding.toUtf8().constData()).isValid())
    {
        return e_encoding_safety::no_way;
    }
    const QString text = toPlainText();
    const bool bom = m_bom || mandatory_bom(encoding);
    const QByteArray saved = encode_text(with_separator(text, m_line_separator), encoding, bom);
    const bom_t saved_bom = detect_bom(saved);
    QString back = decode_text(saved.mid(saved_bom.length), encoding);
    back.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    back.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (back != text)
    {
        return e_encoding_safety::no_way;
    }
    QFile file(m_path);
    const QByteArray on_disk = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    return saved == on_disk ? e_encoding_safety::absolutely : e_encoding_safety::well_if_you_insist;
}

bool c_code_editor::reload_in_encoding(const QString& encoding)
{
    const int position = textCursor().position();
    if (!load_file(m_path, encoding))
    {
        return false;
    }
    QTextCursor caret(document());
    caret.setPosition(qMin(position, document()->characterCount() - 1));
    setTextCursor(caret);
    return true;
}

bool c_code_editor::convert_to_encoding(const QString& encoding)
{
    if (!QStringEncoder(encoding.toUtf8().constData()).isValid())
    {
        return false;
    }
    // A UTF-8 BOM survives a conversion between Unicode encodings; UTF-16 / UTF-32 without a byte order need one.
    m_bom = mandatory_bom(encoding) || (m_bom && same_unicode_family(QStringLiteral("UTF-8"), encoding));
    m_encoding = encoding;
    document()->setModified(true);
    const bool ok = save();
    emit file_format_changed();
    return ok;
}

bool c_code_editor::indent_uses_tabs() const
{
    return m_indent_detected ? m_indent_tabs : editor_options_t::current().use_tabs;
}

int c_code_editor::indent_size() const
{
    return m_indent_detected ? m_indent_size : editor_options_t::current().indent_size;
}

bool c_code_editor::indent_detected() const
{
    return m_indent_detected;
}

bool c_code_editor::indent_discarded() const
{
    return m_indent_discarded;
}

QString c_code_editor::discarded_indent_info() const
{
    if (!m_indent_discarded)
    {
        return QString();
    }
    return m_indent_tabs ? tr("Tab") : tr("%n space(s)", nullptr, m_indent_size);
}

QString c_code_editor::indent_unit() const
{
    return indent_uses_tabs() ? QStringLiteral("\t") : QString(qMax(1, indent_size()), QLatin1Char(' '));
}

void c_code_editor::detect_indent()
{
    const bool was_detected = m_indent_detected;
    const bool was_tabs = indent_uses_tabs();
    const int was_size = indent_size();
    m_indent_detected = false;
    if (!m_indent_discarded && QSettings().value(QStringLiteral("editor_stored/detect_indents"), true).toBool())
    {
        // Simplified IndentUsageStatisticsImpl: count lines indented with tabs and the positive indent changes
        // between consecutive space-indented lines; the most frequent change is the indent size.
        int tab_lines = 0;
        int space_lines = 0;
        int previous = 0;
        std::array<int, 9> changes {};
        for (QTextBlock block = document()->begin(); block.isValid(); block = block.next())
        {
            const QString line = block.text();
            if (line.trimmed().isEmpty())
            {
                continue;
            }
            if (line.startsWith(QLatin1Char('\t')))
            {
                ++tab_lines;
                continue;
            }
            int spaces = 0;
            while (spaces < line.size() && line.at(spaces) == QLatin1Char(' '))
            {
                ++spaces;
            }
            if (spaces > 0)
            {
                ++space_lines;
            }
            // A change of one column is usually a "*" continuation line of a block comment.
            const int change = spaces - previous;
            if (change > 1 && change < static_cast<int>(changes.size()))
            {
                ++changes[change];
            }
            previous = spaces;
        }
        const editor_options_t& options = editor_options_t::current();
        bool tabs = options.use_tabs;
        int size = options.indent_size;
        bool found = false;
        if (tab_lines > space_lines)
        {
            tabs = true;
            found = true;
        }
        else if (space_lines > 0)
        {
            const auto best = std::max_element(changes.begin(), changes.end());
            if (*best > 0)
            {
                tabs = false;
                size = static_cast<int>(best - changes.begin());
                found = true;
            }
        }
        // Detected options only count when they differ from the code style.
        if (found && (tabs != options.use_tabs || (!tabs && size != options.indent_size)))
        {
            m_indent_detected = true;
            m_indent_tabs = tabs;
            m_indent_size = size;
        }
    }
    if (was_detected != m_indent_detected || was_tabs != indent_uses_tabs() || was_size != indent_size())
    {
        emit file_format_changed();
    }
}

void c_code_editor::reject_detected_indent()
{
    if (!m_indent_detected)
    {
        return;
    }
    // m_indent_tabs / m_indent_size keep the discarded options for apply_discarded_indent().
    m_indent_detected = false;
    m_indent_discarded = true;
    emit file_format_changed();
}

void c_code_editor::apply_discarded_indent()
{
    if (!m_indent_discarded)
    {
        return;
    }
    m_indent_discarded = false;
    m_indent_detected = true;
    emit file_format_changed();
}

void c_code_editor::reindent_with_code_style()
{
    if (!m_indent_detected)
    {
        return;
    }
    const bool old_tabs = m_indent_tabs;
    const int old_size = qMax(1, m_indent_size);
    m_indent_detected = false;
    const QString unit = indent_unit();
    // Converts the leading whitespace level by level from the detected indent to the code style indent.
    QStringList lines = toPlainText().split(QLatin1Char('\n'));
    for (QString& line : lines)
    {
        int columns = 0;
        int i = 0;
        for (; i < line.size(); ++i)
        {
            if (line.at(i) == QLatin1Char('\t'))
            {
                columns += old_tabs ? old_size : editor_options_t::current().tab_width;
            }
            else if (line.at(i) == QLatin1Char(' '))
            {
                ++columns;
            }
            else
            {
                break;
            }
        }
        if (i == 0 || i == line.size())
        {
            continue;
        }
        line = unit.repeated(columns / old_size) + QString(columns % old_size, QLatin1Char(' ')) + line.mid(i);
    }
    QTextCursor all(document());
    const int position = textCursor().position();
    all.beginEditBlock();
    all.select(QTextCursor::Document);
    all.insertText(lines.join(QLatin1Char('\n')));
    all.endEditBlock();
    QTextCursor caret(document());
    caret.setPosition(qMin(position, document()->characterCount() - 1));
    setTextCursor(caret);
    emit file_format_changed();
}

QString c_code_editor::file_path() const
{
    return m_path;
}

void c_code_editor::set_file_path(const QString& path)
{
    m_path = path;
    delete m_highlighter;
    m_highlighter = new c_syntax_highlighter(document(), c_syntax_highlighter::detect_language(path));
}

void c_code_editor::share_document(const c_code_editor* other)
{
    // The shared document already carries the row layout and the highlighter of the other view.
    m_path = other->m_path;
    m_line_separator = other->m_line_separator;
    m_encoding = other->m_encoding;
    m_bom = other->m_bom;
    m_indent_detected = other->m_indent_detected;
    m_indent_tabs = other->m_indent_tabs;
    m_indent_size = other->m_indent_size;
    m_indent_discarded = other->m_indent_discarded;
    setDocument(other->document());
    apply_options();
    setViewportMargins(gutter_width(), banner_height(), 0, 0);
    highlight_current_line();
}

void c_code_editor::apply_line_height()
{
    // Fixed 22 px rows like IntelliJ at the default 13 px editor font (scales with the font size).
    if (auto* layout = dynamic_cast<c_row_layout*>(document()->documentLayout()))
    {
        layout->set_row_height(
            qRound(font().pixelSize() * 22.0 / 13.0 * editor_options_t::current().line_height / 1.2));
    }
    viewport()->update();
}

/// Right edge of the line numbers inside the gutter (IntelliJ: 8 px + digits).
static int number_right(const QFontMetrics& metrics, int block_count)
{
    const int digits = qMax(3, static_cast<int>(QString::number(block_count).size()));
    return 8 + metrics.horizontalAdvance(QLatin1Char('9')) * digits;
}

int c_code_editor::gutter_width() const
{
    if (!m_line_numbers)
    {
        return 42;
    }
    // Numbers, then IntelliJ's icon / fold area (42 px) before the text.
    return number_right(fontMetrics(), blockCount()) + 39;
}

void c_code_editor::paint_gutter(QPaintEvent* event)
{
    const palette_t& pal = get_palette();
    QPainter painter(m_gutter);
    painter.fillRect(event->rect(), pal.editor_bg);
    painter.setFont(font());

    QTextBlock block = firstVisibleBlock();
    int number = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());
    const int current = textCursor().blockNumber();

    while (block.isValid() && top <= event->rect().bottom())
    {
        if (block.isVisible() && bottom >= event->rect().top())
        {
            if (number == current)
            {
                painter.fillRect(QRect(0, top, m_gutter->width(), bottom - top), pal.current_line);
            }
            if (is_entry_point(number))
            {
                const int size = 14;
                c_icon_painter::draw_svg(painter,
                                         QRectF(m_gutter->width() - 34, top + (bottom - top - size) / 2.0, size, size),
                                         QStringLiteral("run"));
            }
            const bool marker = editor_hooks_t::paint_gutter_line &&
                                editor_hooks_t::paint_gutter_line(
                                    this, painter, QRect(0, top, m_gutter->width() - 36, bottom - top), number);
            if (m_line_numbers && !marker)
            {
                painter.setPen(number == current ? pal.line_number_cur : pal.line_number);
                painter.drawText(QRect(0, top, number_right(fontMetrics(), blockCount()), bottom - top),
                                 Qt::AlignRight | Qt::AlignVCenter, QString::number(number + 1));
            }
            if (const auto mark = m_coverage.constFind(number); mark != m_coverage.constEnd())
            {
                // The editor scheme LINE_NONE / PARTIAL / FULL_COVERAGE colours of the active theme.
                const QColor colors[] = { pal.coverage_none, pal.coverage_partial, pal.coverage_full };
                const int state = std::clamp(*mark, 0, 2);
                const int x = static_cast<c_gutter_widget*>(m_gutter)->fold_area_x() - 8;
                painter.fillRect(QRect(x, top, 6, bottom - top), colors[state]);
            }
            c_folding_model::for_editor(this)->paint_gutter_row(
                painter, static_cast<c_gutter_widget*>(m_gutter)->fold_area_x(), top, bottom - top, number);
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++number;
    }
}

void c_code_editor::set_coverage(const QHash<int, int>& lines)
{
    m_coverage = lines;
    m_gutter->update();
}

bool c_code_editor::is_entry_point(int block_number) const
{
    static const QRegularExpression c_main(QStringLiteral(R"(^\s*(?:int|auto|void)\s+main\s*\()"));
    static const QRegularExpression java_main(QStringLiteral(R"(\bstatic\s+void\s+main\s*\()"));
    static const QRegularExpression python_main(QStringLiteral(R"re(^if\s+__name__\s*==\s*['"]__main__['"])re"));
    static const QRegularExpression go_main(QStringLiteral(R"(^func\s+main\s*\()"));
    static const QRegularExpression rust_main(QStringLiteral(R"(^\s*(?:pub\s+)?(?:async\s+)?fn\s+main\s*\()"));
    static const QRegularExpression kotlin_main(QStringLiteral(R"(^fun\s+main\s*\()"));

    // package.json scripts and Jest / Vitest tests carry run markers like in the reference.
    if (web_tooling::marker_at(m_path, document(), block_number).kind != e_web_marker::none)
    {
        return true;
    }
    const QString text = document()->findBlockByNumber(block_number).text();
    switch (c_syntax_highlighter::detect_language(m_path))
    {
    case e_language::cpp:
        return c_main.match(text).hasMatch() || cpp_test_at(document(), block_number);
    case e_language::java:
        return java_main.match(text).hasMatch() || kotlin_main.match(text).hasMatch() ||
               (m_path.endsWith(QLatin1String(".java")) && java_test_at(document(), block_number));
    case e_language::csharp:
        return java_main.match(text).hasMatch() || dotnet_test_at(document(), block_number);
    case e_language::python:
        return python_main.match(text).hasMatch();
    case e_language::go:
        return go_main.match(text).hasMatch();
    case e_language::rust:
        return rust_main.match(text).hasMatch();
    case e_language::shell:
        return block_number == 0 && text.startsWith(QLatin1String("#!"));
    default:
        return false;
    }
}

void c_code_editor::gutter_clicked(int y)
{
    // Only the right part of the gutter holds the run markers.
    QTextBlock block = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    while (block.isValid())
    {
        const int bottom = top + qRound(blockBoundingRect(block).height());
        if (y >= top && y < bottom)
        {
            if (is_entry_point(block.blockNumber()))
            {
                m_run_marker_line = block.blockNumber();
                emit run_marker_clicked(m_gutter->mapToGlobal(QPoint(m_gutter->width() - 34, bottom)));
            }
            return;
        }
        block = block.next();
        top = bottom;
    }
}

void c_code_editor::apply_options()
{
    const editor_options_t& o = editor_options_t::current();
    const int base = qRound(o.font_size);
    m_font_size = base;
    setFont(o.font());
    apply_line_height();
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * o.tab_width);
    setLineWrapMode(!m_path.isEmpty() && o.soft_wraps(QFileInfo(m_path).fileName()) ? QPlainTextEdit::WidgetWidth
                                                                                    : QPlainTextEdit::NoWrap);
    QTextOption option = document()->defaultTextOption();
    QTextOption::Flags flags = option.flags();
    flags.setFlag(QTextOption::ShowTabsAndSpaces, o.show_whitespaces);
    option.setFlags(flags);
    document()->setDefaultTextOption(option);
    setCursorWidth(o.block_caret ? qMax(2, fontMetrics().horizontalAdvance(QLatin1Char('m'))) : 2);
    QApplication::setCursorFlashTime(o.caret_blinking ? o.caret_blink_ms * 2 : 0);
    setViewportMargins(gutter_width(), banner_height(), 0, 0);
    viewport()->update();
    // The code style indent or the detection option may have changed.
    detect_indent();
}

void c_code_editor::set_line_numbers_visible(bool visible)
{
    m_line_numbers = visible;
    setViewportMargins(gutter_width(), banner_height(), 0, 0);
    m_gutter->update();
}

void c_code_editor::zoom(int delta)
{
    const editor_options_t& o = editor_options_t::current();
    const int base = qRound(o.font_size);
    m_font_size = delta == 0 ? base : qBound(6, m_font_size + delta, 72);
    // Keep integer character advances (see editor_font()).
    setFont(o.font(m_font_size - base));
    apply_line_height();
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * o.tab_width);
    setViewportMargins(gutter_width(), banner_height(), 0, 0);
}

void c_code_editor::resizeEvent(QResizeEvent* event)
{
    QPlainTextEdit::resizeEvent(event);
    const QRect cr = contentsRect();
    m_gutter->setGeometry(QRect(cr.left(), cr.top() + banner_height(), gutter_width(), cr.height() - banner_height()));
    if (m_banner && m_banner->isVisible())
    {
        m_banner->setGeometry(cr.left(), cr.top(), cr.width(), banner_height());
    }
    place_inspection_widget();
}

void c_code_editor::place_inspection_widget()
{
    // Top-right corner of the text area, 4 px from the top, right-aligned over the scrollbar column.
    const QRect cr = contentsRect();
    m_inspection->move(cr.right() - m_inspection->width() - 2, cr.top() + banner_height() + 4);
    m_inspection->raise();
    m_inspection->show();
}

void c_code_editor::keyPressEvent(QKeyEvent* event)
{
    // HintManager.HIDE_BY_ANY_KEY (modifier keys alone keep the hint).
    if (event->key() != Qt::Key_Control && event->key() != Qt::Key_Shift && event->key() != Qt::Key_Alt &&
        event->key() != Qt::Key_Meta && event->key() != Qt::Key_AltGr)
    {
        hide_information_hint();
    }
    // Report typed characters after the key was processed (auto-popup completion).
    const QString typed_text = event->text();
    if (!typed_text.isEmpty() && typed_text.at(0).isPrint() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))
    {
        QTimer::singleShot(0, this, [this, typed_text]() { emit typed(typed_text); });
    }
    QTextCursor cursor = textCursor();

    // Tab / Shift+Tab: indent with spaces or (un)indent the selection.
    if (event->key() == Qt::Key_Tab && event->modifiers() == Qt::NoModifier)
    {
        if (cursor.hasSelection() && cursor.selectedText().contains(QChar::ParagraphSeparator))
        {
            indent_lines(true);
        }
        else
        {
            cursor.insertText(QString(4 - cursor.positionInBlock() % 4, QLatin1Char(' ')));
        }
        return;
    }
    if (event->key() == Qt::Key_Backtab)
    {
        indent_lines(false);
        return;
    }

    // Enter: keep indentation, add one level after '{'.
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        const QString line = cursor.block().text();
        QString indent;
        for (QChar c : line)
        {
            if (c != QLatin1Char(' ') && c != QLatin1Char('\t'))
            {
                break;
            }
            indent += c;
        }
        const QString before = line.left(cursor.positionInBlock()).trimmed();
        const QString after = line.mid(cursor.positionInBlock()).trimmed();
        cursor.beginEditBlock();
        if (before.endsWith(QLatin1Char('{')) && after.startsWith(QLatin1Char('}')))
        {
            cursor.insertText(QLatin1Char('\n') + indent + indent_unit());
            const int pos = cursor.position();
            cursor.insertText(QLatin1Char('\n') + indent);
            cursor.setPosition(pos);
        }
        else
        {
            if (before.endsWith(QLatin1Char('{')))
            {
                indent += indent_unit();
            }
            cursor.insertText(QLatin1Char('\n') + indent);
        }
        cursor.endEditBlock();
        setTextCursor(cursor);
        return;
    }

    // Auto-close brackets and quotes.
    static const QHash<QString, QString> pairs = { { QStringLiteral("("), QStringLiteral(")") },
                                                   { QStringLiteral("["), QStringLiteral("]") },
                                                   { QStringLiteral("{"), QStringLiteral("}") },
                                                   { QStringLiteral("\""), QStringLiteral("\"") } };
    const QString typed = event->text();
    if (pairs.contains(typed) && !cursor.hasSelection())
    {
        const QString next = cursor.block().text().mid(cursor.positionInBlock(), 1);
        if (typed == QLatin1String("\"") && next == typed)
        {
            cursor.movePosition(QTextCursor::NextCharacter);
            setTextCursor(cursor);
            return;
        }
        cursor.insertText(typed + pairs.value(typed));
        cursor.movePosition(QTextCursor::PreviousCharacter);
        setTextCursor(cursor);
        return;
    }
    if ((typed == QLatin1String(")") || typed == QLatin1String("]") || typed == QLatin1String("}")) &&
        cursor.block().text().mid(cursor.positionInBlock(), 1) == typed)
    {
        cursor.movePosition(QTextCursor::NextCharacter);
        setTextCursor(cursor);
        return;
    }

    QPlainTextEdit::keyPressEvent(event);
}

void c_code_editor::wheelEvent(QWheelEvent* event)
{
    if (event->modifiers() & Qt::ControlModifier)
    {
        zoom(event->angleDelta().y() > 0 ? 1 : -1);
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void c_code_editor::contextMenuEvent(QContextMenuEvent* event)
{
    // Like the reference, a right click outside the selection moves the caret to the clicked position first.
    if (event->reason() == QContextMenuEvent::Mouse)
    {
        const QTextCursor clicked = cursorForPosition(event->pos());
        const QTextCursor current = textCursor();
        if (!current.hasSelection() || clicked.position() < current.selectionStart() ||
            clicked.position() > current.selectionEnd())
        {
            setTextCursor(clicked);
        }
    }
    setFocus(Qt::MouseFocusReason);
    emit context_menu_requested(event->globalPos());
}

void c_code_editor::highlight_current_line()
{
    refresh_overlays();
}

void c_code_editor::refresh_overlays()
{
    QList<QTextEdit::ExtraSelection> selections;
    QTextEdit::ExtraSelection line;
    line.format.setBackground(get_palette().current_line);
    line.format.setProperty(QTextFormat::FullWidthSelection, true);
    line.cursor = textCursor();
    line.cursor.clearSelection();
    selections << line;

    // Usages of the symbol under the caret (IntelliJ "identifier under caret" highlight).
    for (const QPair<int, int>& range : std::as_const(m_usages))
    {
        QTextEdit::ExtraSelection usage;
        usage.format.setBackground(get_palette().usage_bg);
        usage.cursor = QTextCursor(document());
        usage.cursor.setPosition(range.first);
        usage.cursor.setPosition(range.second, QTextCursor::KeepAnchor);
        selections << usage;
    }

    // Diagnostics: wavy underlines in the Islands Dark scheme colours (ERRORS_ATTRIBUTES / WARNING_ATTRIBUTES).
    for (const diagnostic_t& d : m_diagnostics)
    {
        QTextEdit::ExtraSelection mark;
        mark.cursor = QTextCursor(document());
        int start = document_position(d.line, d.column);
        int end = document_position(d.end_line, d.end_column);
        if (end <= start)
        {
            // Zero-width range: underline the word (or one character) at the position.
            QTextCursor word(document());
            word.setPosition(start);
            word.select(QTextCursor::WordUnderCursor);
            start = word.hasSelection() ? word.selectionStart() : start;
            end = word.hasSelection() ? word.selectionEnd() : qMin(start + 1, document()->characterCount() - 1);
        }
        mark.cursor.setPosition(start);
        mark.cursor.setPosition(end, QTextCursor::KeepAnchor);
        const QColor color = d.severity == 1   ? QColor(0xf7, 0x54, 0x64)
                             : d.severity == 2 ? QColor(0xf2, 0xc5, 0x5c)
                                               : QColor(0x8c, 0x8c, 0x8c);
        mark.format.setUnderlineStyle(d.severity <= 2 ? QTextCharFormat::WaveUnderline : QTextCharFormat::DotLine);
        mark.format.setUnderlineColor(color);
        selections << mark;
    }
    if (editor_hooks_t::extra_selections)
    {
        editor_hooks_t::extra_selections(this, selections);
    }
    setExtraSelections(selections);
}

void c_code_editor::set_usage_highlights(const QList<QPair<int, int>>& ranges)
{
    m_usages = ranges;
    refresh_overlays();
    verticalScrollBar()->update();
}

void c_code_editor::set_diagnostics(const std::vector<diagnostic_t>& diagnostics)
{
    m_diagnostics = diagnostics;
    refresh_overlays();
    verticalScrollBar()->update();
    static_cast<c_inspection_widget*>(m_inspection)->refresh();
    place_inspection_widget();
}

const QList<QPair<int, int>>& c_code_editor::usage_highlights() const
{
    return m_usages;
}

const std::vector<diagnostic_t>& c_code_editor::diagnostics() const
{
    return m_diagnostics;
}

void c_code_editor::caret_position(int& line, int& column) const
{
    const QTextCursor cursor = textCursor();
    line = cursor.blockNumber();
    column = cursor.positionInBlock();
}

int c_code_editor::document_position(int line, int column) const
{
    if (line >= document()->blockCount())
    {
        return qMax(0, document()->characterCount() - 1);
    }
    const QTextBlock block = document()->findBlockByNumber(qMax(0, line));
    return block.position() + qBound(0, column, block.length() - 1);
}

void c_code_editor::apply_text_edits(std::vector<text_edit_t> edits)
{
    if (edits.empty())
    {
        return;
    }
    // Apply from the end of the document so earlier ranges stay valid.
    std::sort(edits.begin(), edits.end(), [](const text_edit_t& a, const text_edit_t& b)
              { return a.line != b.line ? a.line > b.line : a.column > b.column; });
    QTextCursor cursor(document());
    cursor.beginEditBlock();
    for (const text_edit_t& edit : edits)
    {
        cursor.setPosition(document_position(edit.line, edit.column));
        cursor.setPosition(document_position(edit.end_line, edit.end_column), QTextCursor::KeepAnchor);
        cursor.insertText(edit.text);
    }
    cursor.endEditBlock();
}

QString c_code_editor::word_at(int position) const
{
    const QTextBlock block = document()->findBlock(position);
    const QString text = block.text();
    int start = position - block.position();
    int end = start;
    auto ident = [](QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); };
    while (start > 0 && ident(text.at(start - 1)))
    {
        --start;
    }
    while (end < text.size() && ident(text.at(end)))
    {
        ++end;
    }
    return text.mid(start, end - start);
}

QString c_code_editor::word_before_caret(int* start) const
{
    const QTextCursor cursor = textCursor();
    const QString text = cursor.block().text();
    int begin = cursor.positionInBlock();
    while (begin > 0 && (text.at(begin - 1).isLetterOrNumber() || text.at(begin - 1) == QLatin1Char('_')))
    {
        --begin;
    }
    if (start)
    {
        *start = cursor.block().position() + begin;
    }
    return text.mid(begin, cursor.positionInBlock() - begin);
}

void c_code_editor::mouseMoveEvent(QMouseEvent* event)
{
    QPlainTextEdit::mouseMoveEvent(event);
    if (event->buttons() != Qt::NoButton)
    {
        return;
    }
    m_hover_pos = event->position().toPoint();
    viewport()->setCursor((event->modifiers() & Qt::ControlModifier) ? Qt::PointingHandCursor : Qt::IBeamCursor);

    // Diagnostics get an immediate tooltip, like IntelliJ's error description on hover.
    const QTextCursor at = cursorForPosition(m_hover_pos);
    const int line = at.blockNumber();
    const int column = at.positionInBlock();
    for (const diagnostic_t& d : m_diagnostics)
    {
        const bool inside = (line > d.line || (line == d.line && column >= d.column)) &&
                            (line < d.end_line || (line == d.end_line && column <= qMax(d.end_column, d.column + 1)));
        if (inside)
        {
            QToolTip::showText(
                event->globalPosition().toPoint(),
                QStringLiteral("<b>%1</b>%2")
                    .arg(d.message.toHtmlEscaped(),
                         d.source.isEmpty()
                             ? QString()
                             : QStringLiteral("<br><span style='color:#868a91'>%1</span>").arg(d.source)),
                viewport());
            m_hover_timer->stop();
            return;
        }
    }
    m_hover_timer->start();
}

void c_code_editor::mousePressEvent(QMouseEvent* event)
{
    hide_information_hint();
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier))
    {
        const QTextCursor at = cursorForPosition(event->position().toPoint());
        setTextCursor(at);
        emit ctrl_clicked(at.blockNumber(), at.positionInBlock());
        return;
    }
    if (event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier && textCursor().hasSelection() &&
        !drag_and_drop_enabled())
    {
        // With drag-and-drop off, a press inside the selection starts a new selection like the reference.
        const int position = cursorForPosition(event->position().toPoint()).position();
        if (position >= textCursor().selectionStart() && position <= textCursor().selectionEnd())
        {
            QTextCursor cursor = textCursor();
            cursor.setPosition(position);
            setTextCursor(cursor);
        }
    }
    QPlainTextEdit::mousePressEvent(event);
}

void c_code_editor::paintEvent(QPaintEvent* event)
{
    QPlainTextEdit::paintEvent(event);
    {
        QPainter guides(viewport());
        c_folding_model::for_editor(this)->paint_viewport(guides, event->rect());
        if (editor_hooks_t::paint_viewport)
        {
            editor_hooks_t::paint_viewport(this, guides, event->rect());
        }
        if (editor_hooks_t::paint_inline_hints)
        {
            editor_hooks_t::paint_inline_hints(this, guides, event->rect());
        }
    }
    if (m_drop_position < 0)
    {
        return;
    }
    if (!m_drop_caret_on)
    {
        return;
    }
    // The reference moves its own caret to the drop position, so the drop caret is drawn exactly like the real caret.
    const QTextBlock block = document()->findBlock(m_drop_position);
    if (!block.isValid() || !block.isVisible() || block.layout() == nullptr)
    {
        return;
    }
    QPainter painter(viewport());
    painter.setPen(palette().color(QPalette::Text));
    block.layout()->drawCursor(&painter, blockBoundingGeometry(block).translated(contentOffset()).topLeft(),
                               m_drop_position - block.position(), m_drop_saved_cursor_width);
}

bool c_code_editor::is_file_drag(const QMimeData* mime)
{
    if (mime == nullptr || !mime->hasUrls())
    {
        return false;
    }
    const QList<QUrl> urls = mime->urls();
    return std::any_of(urls.begin(), urls.end(), [](const QUrl& url) { return url.isLocalFile(); });
}

bool c_code_editor::drag_and_drop_enabled()
{
    return QSettings().value(QStringLiteral("editor_stored/drag_and_drop"), true).toBool();
}

void c_code_editor::set_drop_position(int position)
{
    if (position == m_drop_position)
    {
        return;
    }
    if (m_drop_blink_timer == nullptr)
    {
        m_drop_blink_timer = new QTimer(this);
        connect(m_drop_blink_timer, &QTimer::timeout, this,
                [this]()
                {
                    m_drop_caret_on = !m_drop_caret_on;
                    viewport()->update();
                });
    }
    if (m_drop_position < 0 && position >= 0)
    {
        // The real caret is hidden while the drop caret stands in for it.
        m_drop_saved_cursor_width = cursorWidth();
        setCursorWidth(0);
    }
    else if (m_drop_position >= 0 && position < 0)
    {
        setCursorWidth(m_drop_saved_cursor_width);
    }
    m_drop_position = position;
    // A caret move shows the caret fully and restarts the blink period, like the reference caret.
    m_drop_caret_on = true;
    m_drop_blink_timer->stop();
    const int flash = QApplication::cursorFlashTime();
    if (position >= 0 && flash > 0)
    {
        m_drop_blink_timer->start(flash / 2);
    }
    viewport()->update();
}

void c_code_editor::ensure_drop_caret_visible()
{
    if (m_drop_position < 0)
    {
        return;
    }
    QTextCursor at(document());
    at.setPosition(qMin(m_drop_position, document()->characterCount() - 1));
    const QRect caret = cursorRect(at);
    const QRect view = viewport()->rect();
    // The vertical scroll bar counts lines, the horizontal one pixels.
    if (caret.top() < view.top())
    {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - 1);
    }
    else if (caret.bottom() > view.bottom())
    {
        verticalScrollBar()->setValue(verticalScrollBar()->value() + 1);
    }
    if (caret.left() < view.left())
    {
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + caret.left() - view.left());
    }
    else if (caret.left() + m_drop_saved_cursor_width > view.right())
    {
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + caret.left() + m_drop_saved_cursor_width -
                                        view.right());
    }
}

bool c_code_editor::drop_inside_own_selection(const QDropEvent* event) const
{
    if (event->source() != this || !textCursor().hasSelection())
    {
        return false;
    }
    const int position = cursorForPosition(event->position().toPoint()).position();
    return position > textCursor().selectionStart() && position < textCursor().selectionEnd();
}

void c_code_editor::dragEnterEvent(QDragEnterEvent* event)
{
    // Files are opened by the editor area, so the drag is left to the parent widgets.
    if (is_file_drag(event->mimeData()) || isReadOnly() || (event->source() == this && !drag_and_drop_enabled()))
    {
        event->ignore();
        return;
    }
    QPlainTextEdit::dragEnterEvent(event);
    if (event->isAccepted())
    {
        set_drop_position(cursorForPosition(event->position().toPoint()).position());
    }
}

void c_code_editor::dragMoveEvent(QDragMoveEvent* event)
{
    if (is_file_drag(event->mimeData()) || isReadOnly() || (event->source() == this && !drag_and_drop_enabled()))
    {
        event->ignore();
        set_drop_position(-1);
        return;
    }
    // The base class is skipped: it would paint its own steady feedback caret and auto-scroll on a timer, while the
    // reference moves its caret to the mouse and scrolls only to keep that caret visible.
    if (!canInsertFromMimeData(event->mimeData()))
    {
        event->ignore();
        set_drop_position(-1);
        return;
    }
    if (event->source() == this)
    {
        // Ctrl copies, otherwise an own selection is moved.
        event->setDropAction((event->modifiers() & Qt::ControlModifier) ? Qt::CopyAction : Qt::MoveAction);
        event->accept();
    }
    else
    {
        event->acceptProposedAction();
    }
    set_drop_position(cursorForPosition(event->position().toPoint()).position());
    ensure_drop_caret_visible();
    // The reference editor takes the focus while text is dragged over it.
    setFocus();
}

void c_code_editor::dragLeaveEvent(QDragLeaveEvent* event)
{
    set_drop_position(-1);
    QPlainTextEdit::dragLeaveEvent(event);
}

void c_code_editor::dropEvent(QDropEvent* event)
{
    set_drop_position(-1);
    if (is_file_drag(event->mimeData()) || isReadOnly() || (event->source() == this && !drag_and_drop_enabled()))
    {
        event->ignore();
        return;
    }
    if (drop_inside_own_selection(event))
    {
        // Dropping a fragment onto itself changes nothing.
        event->setDropAction(Qt::CopyAction);
        event->accept();
        return;
    }
    if (event->source() == this)
    {
        event->setDropAction((event->modifiers() & Qt::ControlModifier) ? Qt::CopyAction : Qt::MoveAction);
    }
    // The base class removes the moved selection and inserts the text inside one edit block (one undo step).
    const int length = static_cast<int>(event->mimeData()->text().length());
    QPlainTextEdit::dropEvent(event);
    setFocus();
    if (event->isAccepted() && length > 0)
    {
        // The reference selects the inserted fragment and leaves the caret at its start.
        QTextCursor cursor = textCursor();
        const int end = cursor.position();
        cursor.setPosition(end);
        cursor.setPosition(qMax(0, end - length), QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
}

QTextCursor c_code_editor::select_full_lines() const
{
    QTextCursor cursor = textCursor();
    const int start = cursor.selectionStart();
    int end = cursor.selectionEnd();
    QTextCursor result(document());
    result.setPosition(start);
    result.movePosition(QTextCursor::StartOfBlock);
    QTextCursor end_cursor(document());
    end_cursor.setPosition(end);
    // A selection ending at column 0 does not include that line.
    if (cursor.hasSelection() && end_cursor.positionInBlock() == 0 && end > start)
    {
        end_cursor.movePosition(QTextCursor::PreviousCharacter);
    }
    end_cursor.movePosition(QTextCursor::EndOfBlock);
    result.setPosition(end_cursor.position(), QTextCursor::KeepAnchor);
    return result;
}

void c_code_editor::toggle_line_comment()
{
    QString prefix = c_syntax_highlighter::line_comment_prefix(c_syntax_highlighter::detect_language(m_path));
    if (prefix.isEmpty())
    {
        prefix = QStringLiteral("//");
    }
    const int prefix_length = static_cast<int>(prefix.length());
    QTextCursor cursor = select_full_lines();
    QStringList lines = cursor.selectedText().split(QChar::ParagraphSeparator);
    const bool all_commented = std::all_of(lines.begin(), lines.end(), [&prefix](const QString& line)
                                           { return line.trimmed().isEmpty() || line.trimmed().startsWith(prefix); });
    for (QString& line : lines)
    {
        if (all_commented)
        {
            const int idx = static_cast<int>(line.indexOf(prefix));
            if (idx >= 0)
            {
                line.remove(idx,
                            line.mid(idx + prefix_length, 1) == QLatin1String(" ") ? prefix_length + 1 : prefix_length);
            }
        }
        else if (!line.trimmed().isEmpty())
        {
            line.prepend(prefix);
        }
    }
    cursor.insertText(lines.join(QLatin1Char('\n')));
}

void c_code_editor::toggle_block_comment()
{
    QTextCursor cursor = textCursor();
    const QString text = cursor.selectedText();
    if (text.startsWith(QLatin1String("/*")) && text.endsWith(QLatin1String("*/")))
    {
        cursor.insertText(text.mid(2, text.length() - 4));
    }
    else
    {
        cursor.insertText(QLatin1String("/*") + text + QLatin1String("*/"));
    }
}

void c_code_editor::duplicate_line_or_selection()
{
    QTextCursor cursor = textCursor();
    cursor.beginEditBlock();
    if (cursor.hasSelection())
    {
        const QString text = cursor.selectedText();
        cursor.setPosition(cursor.selectionEnd());
        cursor.insertText(text);
    }
    else
    {
        const QString line = cursor.block().text();
        const int column = cursor.positionInBlock();
        cursor.movePosition(QTextCursor::EndOfBlock);
        cursor.insertText(QLatin1Char('\n') + line);
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, column);
    }
    cursor.endEditBlock();
    setTextCursor(cursor);
}

void c_code_editor::move_lines(bool down)
{
    QTextCursor cursor = select_full_lines();
    const int start_block = document()->findBlock(cursor.selectionStart()).blockNumber();
    const int end_block = document()->findBlock(cursor.selectionEnd()).blockNumber();
    if ((!down && start_block == 0) || (down && end_block >= blockCount() - 1))
    {
        return;
    }

    const QString moving = cursor.selectedText();
    cursor.beginEditBlock();
    QTextBlock neighbour =
        down ? document()->findBlockByNumber(end_block + 1) : document()->findBlockByNumber(start_block - 1);
    const QString other = neighbour.text();

    QTextCursor all(document());
    all.setPosition(down ? cursor.selectionStart() : neighbour.position());
    QTextBlock last = down ? neighbour : document()->findBlockByNumber(end_block);
    all.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
    const QString replaced =
        down ? other + QChar::ParagraphSeparator + moving : moving + QChar::ParagraphSeparator + other;
    all.insertText(QString(replaced).replace(QChar::ParagraphSeparator, QLatin1Char('\n')));
    cursor.endEditBlock();

    QTextCursor caret(document()->findBlockByNumber(down ? start_block + 1 : start_block - 1));
    setTextCursor(caret);
}

void c_code_editor::toggle_case()
{
    QTextCursor cursor = textCursor();
    if (!cursor.hasSelection())
    {
        cursor.select(QTextCursor::WordUnderCursor);
    }
    const QString text = cursor.selectedText();
    const int start = cursor.selectionStart();
    const QString changed = text == text.toUpper() ? text.toLower() : text.toUpper();
    cursor.insertText(changed);
    cursor.setPosition(start);
    cursor.setPosition(start + static_cast<int>(changed.length()), QTextCursor::KeepAnchor);
    setTextCursor(cursor);
}

void c_code_editor::join_lines()
{
    QTextCursor cursor = textCursor();
    cursor.movePosition(QTextCursor::EndOfBlock);
    if (cursor.atEnd())
    {
        return;
    }
    cursor.beginEditBlock();
    cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
    // Swallow leading whitespace of the next line.
    while (!cursor.atBlockEnd() && cursor.block().text().at(cursor.positionInBlock()).isSpace())
    {
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
    }
    cursor.insertText(QStringLiteral(" "));
    cursor.endEditBlock();
    setTextCursor(cursor);
}

void c_code_editor::sort_lines(bool reverse)
{
    QTextCursor cursor = select_full_lines();
    QStringList lines = cursor.selectedText().split(QChar::ParagraphSeparator);
    if (reverse)
    {
        std::reverse(lines.begin(), lines.end());
    }
    else
    {
        lines.sort();
    }
    cursor.insertText(lines.join(QLatin1Char('\n')));
}

void c_code_editor::indent_lines(bool indent)
{
    QTextCursor cursor = select_full_lines();
    const int start = cursor.selectionStart();
    QStringList lines = cursor.selectedText().split(QChar::ParagraphSeparator);
    for (QString& line : lines)
    {
        if (indent)
        {
            line.prepend(indent_unit());
        }
        else
        {
            int remove = 0;
            if (line.startsWith(QLatin1Char('	')))
            {
                line.remove(0, 1);
                continue;
            }
            const int step = indent_size();
            while (remove < step && remove < line.size() && line.at(remove) == QLatin1Char(' '))
            {
                ++remove;
            }
            line.remove(0, remove);
        }
    }
    const QString text = lines.join(QLatin1Char('\n'));
    cursor.insertText(text);
    cursor.setPosition(start);
    cursor.setPosition(start + static_cast<int>(text.length()), QTextCursor::KeepAnchor);
    setTextCursor(cursor);
}

format_result_t c_code_editor::reformat()
{
    return reformat(format_request_t());
}

format_result_t c_code_editor::reformat(const format_request_t& request, int* changed_lines)
{
    if (changed_lines)
    {
        *changed_lines = 0;
    }
    const QString original = toPlainText();
    format_result_t result =
        c_code_formatter::format(m_path.isEmpty() ? QStringLiteral("untitled.txt") : m_path, original, request);
    if (!result.ok || result.text == original)
    {
        return result;
    }
    if (changed_lines)
    {
        *changed_lines = c_code_formatter::changed_line_count(original, result.text);
    }

    // Replace the document in one undoable step and restore the caret line / column and the selection lines.
    const QTextCursor old_cursor = textCursor();
    const int line = old_cursor.blockNumber();
    const int column = old_cursor.positionInBlock();
    const int scroll = verticalScrollBar()->value();
    QTextCursor cursor(document());
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.insertText(result.text);
    cursor.endEditBlock();

    QTextBlock block = document()->findBlockByNumber(qMin(line, blockCount() - 1));
    QTextCursor caret(block);
    caret.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, qMin(column, block.length() - 1));
    setTextCursor(caret);
    verticalScrollBar()->setValue(scroll);
    return result;
}

std::vector<line_range_t> c_code_editor::selected_lines() const
{
    const QTextCursor cursor = textCursor();
    if (!cursor.hasSelection())
    {
        return {};
    }
    const QTextBlock first = document()->findBlock(cursor.selectionStart());
    QTextBlock last = document()->findBlock(cursor.selectionEnd());
    if (last != first && cursor.selectionEnd() == last.position())
    {
        last = last.previous();
    }
    return { { first.blockNumber(), last.blockNumber() } };
}

void c_code_editor::show_information_hint(const QString& html, const std::function<void()>& on_link)
{
    if (!m_hint)
    {
        m_hint = new QLabel(this);
        m_hint->setTextFormat(Qt::RichText);
        m_hint->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
        m_hint->setContentsMargins(0, 0, 0, 0);
        on_theme_changed(m_hint,
                         [this]()
                         {
                             // HintUtil.createInformationLabel: INFORMATION_HINT background, HINT_BORDER line.
                             const palette_t& pal = get_palette();
                             m_hint->setStyleSheet(QStringLiteral("QLabel { background: %1; color: %2; border: 1px "
                                                                  "solid %3; padding: 4px 8px; }")
                                                       .arg(pal.tooltip_bg.name(), pal.tooltip_text.name(),
                                                            pal.field_border.name()));
                         });
        connect(this, &QPlainTextEdit::textChanged, this, &c_code_editor::hide_information_hint);
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &c_code_editor::hide_information_hint);
        connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, &c_code_editor::hide_information_hint);
    }
    m_hint->disconnect(SIGNAL(linkActivated(QString)));
    connect(m_hint, &QLabel::linkActivated, this,
            [this, on_link](const QString&)
            {
                hide_information_hint();
                if (on_link)
                {
                    on_link();
                }
            });
    m_hint->setText(html);
    m_hint->adjustSize();

    // Below the caret line when the caret is visible, else centred at the bottom of the visible area.
    const QRect caret = cursorRect();
    const QRect area = viewport()->rect();
    QPoint pos;
    if (area.contains(caret.center()))
    {
        pos = viewport()->mapTo(this, caret.bottomLeft() + QPoint(0, 2));
        pos.setY(qMin(pos.y(), viewport()->geometry().bottom() - m_hint->height()));
    }
    else
    {
        pos = viewport()->mapTo(this, QPoint(area.center().x() - m_hint->width() / 2, area.bottom() - m_hint->height()));
    }
    pos.setX(qBound(viewport()->geometry().left(), pos.x(), qMax(0, viewport()->geometry().right() - m_hint->width())));
    m_hint->move(pos);
    m_hint->show();
    m_hint->raise();
}

void c_code_editor::hide_information_hint()
{
    if (m_hint)
    {
        m_hint->hide();
    }
}

void c_code_editor::extend_selection()
{
    QTextCursor cursor = textCursor();
    if (!cursor.hasSelection())
    {
        cursor.select(QTextCursor::WordUnderCursor);
    }
    else if (cursor.selectedText() != cursor.block().text())
    {
        cursor.select(QTextCursor::LineUnderCursor);
    }
    else
    {
        cursor.select(QTextCursor::Document);
    }
    setTextCursor(cursor);
}

void c_code_editor::go_to(int line, int column)
{
    QTextBlock block = document()->findBlockByNumber(qMax(0, line - 1));
    if (!block.isValid())
    {
        block = document()->lastBlock();
    }
    QTextCursor cursor(block);
    cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, qBound(0, column - 1, block.length() - 1));
    setTextCursor(cursor);
    centerCursor();
    setFocus();
}

int c_code_editor::banner_height() const
{
    return m_banner && !m_banner->isHidden() ? 30 : 0;
}

void c_code_editor::set_banner(const QString& text, const QString& action)
{
    if (text.isEmpty())
    {
        if (m_banner)
        {
            m_banner->hide();
        }
    }
    else
    {
        if (!m_banner)
        {
            // Yellow-tinted notification bar like IntelliJ's EditorNotificationPanel.
            m_banner = new QWidget(this);
            m_banner->setObjectName(QStringLiteral("editor_banner"));
            m_banner->setAttribute(Qt::WA_StyledBackground, true);
            on_theme_changed(
                m_banner,
                [banner = m_banner]()
                {
                    const palette_t& p = get_palette();
                    const bool dark = true;
                    banner->setStyleSheet(
                        QStringLiteral("#editor_banner { background: %1; border-bottom: 1px solid %2; }"
                                       "#editor_banner QLabel { color: %3; background: transparent; }"
                                       "#editor_banner QLabel#banner_link { color: %4; }"
                                       "#editor_banner QToolButton { border: none; background: transparent; }")
                            .arg(dark ? QStringLiteral("#3d3223") : QStringLiteral("#fdf3d8"),
                                 dark ? QStringLiteral("#5e4d33") : QStringLiteral("#f2d593"), p.text.name(),
                                 p.link.name()));
                });
            auto* row = new QHBoxLayout(m_banner);
            row->setContentsMargins(10, 0, 6, 0);
            row->setSpacing(8);
            auto* icon = new QLabel(m_banner);
            on_theme_changed(
                icon,
                [icon]()
                {
                    icon->setPixmap(
                        c_icon_painter::make_icon(e_icon::problems, QColor(0xf2, 0xc5, 0x5c)).pixmap(16, 16));
                });
            auto* label = new QLabel(m_banner);
            label->setObjectName(QStringLiteral("banner_text"));
            auto* link = new QLabel(m_banner);
            link->setObjectName(QStringLiteral("banner_link"));
            link->setCursor(Qt::PointingHandCursor);
            link->setTextFormat(Qt::RichText);
            connect(link, &QLabel::linkActivated, this, &c_code_editor::banner_action_clicked);
            auto* close = new QToolButton(m_banner);
            close->setIcon(c_icon_painter::make_icon(e_icon::close_small, &palette_t::text_muted));
            close->setAutoRaise(true);
            connect(close, &QToolButton::clicked, this, [this]() { set_banner(QString()); });
            row->addWidget(icon);
            row->addWidget(label, 1);
            row->addWidget(link);
            row->addWidget(close);
        }
        m_banner->findChild<QLabel*>(QStringLiteral("banner_text"))->setText(text);
        auto* link = m_banner->findChild<QLabel*>(QStringLiteral("banner_link"));
        link->setText(action.isEmpty()
                          ? QString()
                          : QStringLiteral("<a href=\"fix\" style=\"text-decoration:none; color:%1\">%2</a>")
                                .arg(get_palette().link.name(), action.toHtmlEscaped()));
        link->setVisible(!action.isEmpty());
        m_banner->show();
        m_banner->raise();
    }
    setViewportMargins(gutter_width(), banner_height(), 0, 0);
    QResizeEvent event(size(), size());
    resizeEvent(&event);
}

} // namespace ts_ide
