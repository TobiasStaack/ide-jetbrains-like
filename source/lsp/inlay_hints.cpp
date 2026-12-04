/**
 * @file lsp/inlay_hints.cpp
 * @brief c_inlay_hints: parameter name and deduced type hints from textDocument/inlayHint.
 */
#include "lsp/inlay_hints.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include "editor/editor_hooks.h"
#include "lsp/lsp_client.h"
#include "lsp/lsp_manager.h"

#include <algorithm>

#include <QFontMetrics>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTimer>

namespace ts_ide
{

namespace
{

/**
 * @brief One hint in a block.
 */
struct hint_t
{
    QTextCursor anchor; ///< Position the hint is drawn in front of (follows edits until the next refresh).
    QString text;       ///< Label.
    int width = 0;      ///< Reserved width in pixels (label, padding and margins).
    bool operator==(const hint_t& other) const
    {
        return anchor.position() == other.anchor.position() && text == other.text && width == other.width;
    }
};

using block_hints_t = QList<hint_t>; ///< Hints of a document.

/**
 * @brief Hints of every document with hints.
 */
QHash<const QTextDocument*, block_hints_t>& registry()
{
    static QHash<const QTextDocument*, block_hints_t> hints;
    return hints;
}

/**
 * @brief Font of the hints: the editor font, slightly smaller (the reference InlayHintsUtils font).
 * @param editor Editor.
 * @return Font.
 */
QFont hint_font(const c_code_editor* editor)
{
    QFont font = editor->font();
    font.setPointSizeF(font.pointSizeF() > 0 ? font.pointSizeF() * 0.88 : font.pointSizeF());
    if (font.pixelSize() > 0)
    {
        font.setPixelSize(qMax(8, font.pixelSize() * 88 / 100));
    }
    return font;
}

/**
 * @brief Options of the reference Editor | Inlay Hints | C/C++ pages (stored by the settings dialog).
 */
struct hint_options_t
{
    bool enabled = true;        ///< "Enable Inlay Hints" and the default visibility.
    bool parameters = true;     ///< Parameter Name Hints: visibility for function parameters.
    bool non_literals = false;  ///< Parameter Name Hints: false while "Hide for non-literals" is checked.
    bool variable_types = true; ///< Type Name Hints: implicitly typed variables.
    bool return_types = true;   ///< Type Name Hints: function / lambda return types.
    bool designators = true;    ///< Aggregate Initialization: element names.

    /**
     * @brief Loads the options.
     * @return Options.
     */
    static hint_options_t load()
    {
        QSettings settings;
        const QString root = QStringLiteral("editor_stored/spec/Editor/Inlay Hints|C/C++");
        // The visibility combo of a section is stored as "<section>/combo<n>"; "Never" and "Push-to-Hint" hide it.
        auto visible = [&settings](const QString& group)
        {
            settings.beginGroup(group); // QSettings folds "//" of the empty section into "/".
            QStringList keys = settings.childKeys();
            settings.endGroup();
            std::sort(keys.begin(), keys.end(), [](const QString& a, const QString& b)
                      { return a.size() != b.size() ? a.size() < b.size() : a < b; });
            for (const QString& key : std::as_const(keys))
            {
                if (key.startsWith(QLatin1String("combo")))
                {
                    const QString value = settings.value(group + QLatin1Char('/') + key).toString();
                    return value != QLatin1String("Never") && value != QLatin1String("Push-to-Hint");
                }
            }
            return true;
        };
        hint_options_t o;
        o.enabled = settings.value(root + QStringLiteral("//EnableInlayHints"), true).toBool() &&
                    visible(root + QStringLiteral("/"));
        o.parameters = visible(root + QStringLiteral("|Parameter Name Hints/"));
        o.non_literals =
            !settings.value(root + QStringLiteral("|Parameter Name Hints//Hidefornonliterals"), true).toBool();
        o.variable_types = visible(root + QStringLiteral("|Type Name Hints/Implicitly typed variables"));
        o.return_types =
            visible(root + QStringLiteral("|Type Name Hints/Function return type in function declarations")) ||
            visible(root + QStringLiteral("|Type Name Hints/Lambda return types"));
        o.designators =
            visible(root + QStringLiteral("|Aggregate Initialization/Element names in aggregate initialization"));
        return o;
    }
};

/**
 * @brief Tells whether an argument is a literal (the reference shows parameter names only for those by default).
 * @param text Text from the hint position.
 * @return True for numbers, strings, characters, true/false/nullptr and negated numbers.
 */
bool starts_with_literal(const QString& text)
{
    static const QRegularExpression literal(
        QStringLiteral(R"(^\s*(-?[0-9.]|"|'|L"|u8?"|U"|R"|true\b|false\b|nullptr\b|NULL\b))"));
    return literal.match(text).hasMatch();
}

constexpr int hint_padding = 4; ///< Horizontal text padding inside the hint background.
constexpr int hint_margin = 2;  ///< Gap between the hint background and the code.

} // namespace

c_inlay_hints::c_inlay_hints(c_lsp_manager* lsp, QObject* parent) : QObject(parent), m_lsp(lsp)
{
    editor_hooks_t::inline_hint_gaps = [](const QTextDocument* document, const QTextBlock& block)
    {
        QList<QPair<int, int>> gaps;
        const auto doc = registry().constFind(document);
        if (doc == registry().constEnd())
        {
            return gaps;
        }
        const int start = block.position();
        const int end = start + block.length();
        for (const hint_t& hint : *doc)
        {
            const int position = hint.anchor.position();
            if (position >= start && position < end)
            {
                gaps.append({ position - start, hint.width });
            }
        }
        return gaps;
    };
    editor_hooks_t::paint_inline_hints = [](const c_code_editor* editor, QPainter& painter, const QRect& rect)
    {
        const auto doc = registry().constFind(editor->document());
        if (doc == registry().constEnd() || doc->isEmpty())
        {
            return;
        }
        const palette_t& pal = get_palette();
        QColor background = pal.editor_text;
        background.setAlpha(26);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setFont(hint_font(editor));
        for (const hint_t& hint : *doc)
        {
            const QTextBlock block = hint.anchor.block();
            if (!block.isValid() || !block.isVisible())
            {
                continue;
            }
            const QRect caret = editor->cursorRect(hint.anchor);
            if (caret.bottom() < rect.top() || caret.top() > rect.bottom())
            {
                continue;
            }
            const QRectF box(caret.left() - hint.width + hint_margin, caret.top() + 1, hint.width - 2 * hint_margin,
                             caret.height() - 2);
            painter.setPen(Qt::NoPen);
            painter.setBrush(background);
            painter.drawRoundedRect(box, 3, 3);
            painter.setPen(pal.text_muted);
            painter.drawText(box, Qt::AlignCenter, hint.text);
        }
        painter.restore();
    };
}

bool c_inlay_hints::enabled()
{
    return hint_options_t::load().enabled;
}

void c_inlay_hints::attach(c_code_editor* editor)
{
    auto* timer = new QTimer(editor);
    timer->setSingleShot(true);
    timer->setInterval(400);
    connect(timer, &QTimer::timeout, this, [this, editor]() { request(editor); });
    QTextDocument* document = editor->document();
    connect(document, &QTextDocument::contentsChanged, timer, qOverload<>(&QTimer::start));
    connect(editor, &QObject::destroyed, this, [document]() { registry().remove(document); });
    QTimer::singleShot(1200, timer, qOverload<>(&QTimer::start));
}

void c_inlay_hints::request(c_code_editor* editor)
{
    if (!enabled())
    {
        return;
    }
    c_lsp_client* lsp = m_lsp->client_for(editor->file_path());
    if (!lsp || !lsp->supports(QStringLiteral("inlayHintProvider")))
    {
        return;
    }
    m_lsp->flush(editor);
    QTextDocument* document = editor->document();
    const QJsonObject params {
        { "textDocument", QJsonObject { { "uri", c_lsp_client::uri(editor->file_path()) } } },
        { "range", QJsonObject { { "start", QJsonObject { { "line", 0 }, { "character", 0 } } },
                                 { "end", QJsonObject { { "line", document->blockCount() }, { "character", 0 } } } } }
    };
    QPointer<c_code_editor> target(editor);
    lsp->request(
        QStringLiteral("textDocument/inlayHint"), params,
        [target](const QJsonValue& result, const QString& error)
        {
            if (!target || !error.isEmpty())
            {
                return;
            }
            const QFontMetrics metrics(hint_font(target));
            const hint_options_t options = hint_options_t::load();
            block_hints_t hints;
            for (const QJsonValue& value : result.toArray())
            {
                const QJsonObject object = value.toObject();
                const QJsonObject position = object.value("position").toObject();
                QString label;
                const QJsonValue raw = object.value("label");
                if (raw.isString())
                {
                    label = raw.toString();
                }
                else
                {
                    for (const QJsonValue& part : raw.toArray())
                    {
                        label += part.toObject().value("value").toString();
                    }
                }
                label = label.trimmed();
                if (label.isEmpty())
                {
                    continue;
                }
                // Per-kind options (clangd kinds: 1 = type, 2 = parameter, none = designator).
                const int kind = object.value("kind").toInt();
                const bool designator = kind == 0 && label.startsWith(QLatin1Char('.'));
                const bool return_type = kind == 1 && label.startsWith(QLatin1String("->"));
                if ((kind == 2 && !options.parameters) || (designator && !options.designators) ||
                    (return_type && !options.return_types) || (kind == 1 && !return_type && !options.variable_types))
                {
                    continue;
                }
                if (kind == 2 && !options.non_literals)
                {
                    const QTextBlock line = target->document()->findBlockByNumber(position.value("line").toInt());
                    if (!starts_with_literal(line.text().mid(position.value("character").toInt())))
                    {
                        continue;
                    }
                }
                hint_t hint;
                QTextDocument* document = target->document();
                const QTextBlock block = document->findBlockByNumber(position.value("line").toInt());
                if (!block.isValid())
                {
                    continue;
                }
                hint.anchor = QTextCursor(document);
                hint.anchor.setPosition(block.position() +
                                        qMin(position.value("character").toInt(), block.length() - 1));
                hint.text = label;
                hint.width = metrics.horizontalAdvance(label) + 2 * hint_padding + 2 * hint_margin;
                hints.append(hint);
            }
            QTextDocument* document = target->document();
            const block_hints_t old = registry().value(document);
            registry()[document] = hints;
            auto* highlighter = document->findChild<QSyntaxHighlighter*>();
            if (!highlighter)
            {
                return;
            }
            // Blocks whose hints changed are re-laid out so that their gaps match.
            QSet<int> changed;
            for (const hint_t& hint : old)
            {
                changed.insert(hint.anchor.block().blockNumber());
            }
            for (const hint_t& hint : hints)
            {
                changed.insert(hint.anchor.block().blockNumber());
            }
            for (const int block : std::as_const(changed))
            {
                highlighter->rehighlightBlock(document->findBlockByNumber(block));
            }
            target->viewport()->update();
        });
}

} // namespace ts_ide
