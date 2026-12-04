/**
 * @file editor/spell_checker.cpp
 * @brief Implementation of c_spell_checker.
 */
#include "editor/spell_checker.h"
#include "core/theme.h"
#include "widgets/list_popup.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTimer>

namespace ts_ide
{

namespace
{

/// The reference TYPO effect colour (a green wave).
const QColor c_typo_color(0x65, 0x9c, 0x6b);

/**
 * @brief Path of the user dictionary.
 * @return File path.
 */
QString user_dictionary()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/ts-ide/spelling/words.txt");
}

/**
 * @brief Loads the user dictionary.
 * @return Words (lower case).
 */
QSet<QString> user_words()
{
    QSet<QString> words;
    QFile file(user_dictionary());
    if (file.open(QIODevice::ReadOnly))
    {
        for (const QString& word : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        {
            words.insert(word.trimmed().toLower());
        }
    }
    return words;
}

/**
 * @brief Overlay painting the typo underlines.
 */
class c_typo_overlay : public QWidget
{
public:
    /**
     * @brief Creates the overlay.
     * @param editor Editor.
     * @param typos  Typos of the checker.
     */
    c_typo_overlay(QPlainTextEdit* editor, const QVector<typo_t>* typos)
        : QWidget(editor->viewport()), m_editor(editor), m_typos(typos)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    /**
     * @brief Paints a wave under every visible typo.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(c_typo_color, 1.0));
        for (const typo_t& typo : *m_typos)
        {
            QTextCursor start(m_editor->document());
            start.setPosition(typo.position);
            QTextCursor end(m_editor->document());
            end.setPosition(qMin(typo.position + typo.length, m_editor->document()->characterCount() - 1));
            const QRect a = m_editor->cursorRect(start);
            const QRect b = m_editor->cursorRect(end);
            if (a.bottom() < 0 || a.top() > height() || a.top() != b.top())
            {
                continue;
            }
            // The reference EffectType.WAVE_UNDERSCORE: a 2 px high zigzag with a 4 px period.
            QPainterPath wave;
            const double y = a.bottom() - 1.5;
            wave.moveTo(a.left(), y);
            bool up = true;
            for (double x = a.left() + 2; x <= b.left(); x += 2)
            {
                wave.lineTo(x, up ? y - 2 : y);
                up = !up;
            }
            painter.drawPath(wave);
        }
    }

private:
    QPlainTextEdit* m_editor;       ///< Editor.
    const QVector<typo_t>* m_typos; ///< Typos.
};

} // namespace

QString c_spell_checker::dictionary()
{
    static bool searched = false;
    static QString found;
    if (searched)
    {
        return found;
    }
    searched = true;
    if (QStandardPaths::findExecutable(QStringLiteral("hunspell")).isEmpty())
    {
        return found;
    }
    // hunspell's own search path first, then dictionaries of installed flatpak runtimes.
    QStringList roots = { QDir::homePath() + QStringLiteral("/.local/share/hunspell"),
                          QStringLiteral("/usr/local/share/hunspell"), QStringLiteral("/usr/share/hunspell"),
                          QStringLiteral("/usr/share/myspell"), QStringLiteral("/usr/share/myspell/dicts") };
    for (const QString& root : roots)
    {
        for (const QString& name : { QStringLiteral("en_US"), QStringLiteral("en_GB"), QStringLiteral("en") })
        {
            if (QFileInfo::exists(root + QLatin1Char('/') + name + QStringLiteral(".dic")))
            {
                found = root + QLatin1Char('/') + name;
                return found;
            }
        }
    }
    // Flatpak runtimes: <root>/<runtime>/<arch>/<branch>/active/files/share/hunspell.
    for (const QString& base : { QStringLiteral("/var/lib/flatpak/runtime"),
                                 QDir::homePath() + QStringLiteral("/.local/share/flatpak/runtime") })
    {
        for (const QString& runtime : QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        {
            for (const QString& arch :
                 QDir(base + QLatin1Char('/') + runtime).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            {
                const QString arch_path = base + QLatin1Char('/') + runtime + QLatin1Char('/') + arch;
                for (const QString& branch : QDir(arch_path).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                {
                    const QString dict =
                        arch_path + QLatin1Char('/') + branch + QStringLiteral("/active/files/share/hunspell/en_US");
                    if (QFileInfo::exists(dict + QStringLiteral(".dic")) &&
                        QFileInfo::exists(dict + QStringLiteral(".aff")))
                    {
                        found = dict;
                        return found;
                    }
                }
            }
        }
    }
    return found;
}

QSet<QString> c_spell_checker::misspelled(const QStringList& words)
{
    QSet<QString> bad;
    const QString dict = dictionary();
    if (dict.isEmpty() || words.isEmpty())
    {
        return bad;
    }
    QProcess process;
    process.start(QStringLiteral("hunspell"), { QStringLiteral("-l"), QStringLiteral("-d"), dict });
    if (!process.waitForStarted(3000))
    {
        return bad;
    }
    process.write(words.join(QLatin1Char('\n')).toUtf8() + '\n');
    process.closeWriteChannel();
    process.waitForFinished(5000);
    const QSet<QString> saved = user_words();
    for (const QString& word :
         QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (!saved.contains(word.trimmed().toLower()))
        {
            bad.insert(word.trimmed());
        }
    }
    return bad;
}

QStringList c_spell_checker::suggestions(const QString& word)
{
    const QString dict = dictionary();
    if (dict.isEmpty())
    {
        return {};
    }
    QProcess process;
    process.start(QStringLiteral("hunspell"), { QStringLiteral("-a"), QStringLiteral("-d"), dict });
    if (!process.waitForStarted(3000))
    {
        return {};
    }
    process.write(word.toUtf8() + '\n');
    process.closeWriteChannel();
    process.waitForFinished(5000);
    // "& word count offset: s1, s2, ..." (ispell pipe format).
    for (const QString& line : QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n')))
    {
        if (line.startsWith(QLatin1Char('&')))
        {
            QStringList list = line.section(QLatin1Char(':'), 1).split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (QString& item : list)
            {
                item = item.trimmed();
            }
            return list;
        }
    }
    return {};
}

void c_spell_checker::save_word(const QString& word)
{
    QDir().mkpath(QFileInfo(user_dictionary()).absolutePath());
    QFile file(user_dictionary());
    if (file.open(QIODevice::Append))
    {
        file.write(word.toLower().toUtf8() + '\n');
    }
}

c_spell_checker* c_spell_checker::for_editor(QPlainTextEdit* editor)
{
    if (dictionary().isEmpty())
    {
        return nullptr;
    }
    auto* existing = editor->findChild<c_spell_checker*>(QStringLiteral("spell_checker"), Qt::FindDirectChildrenOnly);
    return existing != nullptr ? existing : new c_spell_checker(editor);
}

c_spell_checker::c_spell_checker(QPlainTextEdit* editor) : QObject(editor), m_editor(editor)
{
    setObjectName(QStringLiteral("spell_checker"));
    m_overlay = new c_typo_overlay(editor, &m_typos);
    m_overlay->setGeometry(editor->viewport()->rect());
    m_overlay->show();
    connect(editor, &QPlainTextEdit::updateRequest, m_overlay,
            [this]()
            {
                m_overlay->setGeometry(m_editor->viewport()->rect());
                m_overlay->update();
            });
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(800);
    connect(m_timer, &QTimer::timeout, this, &c_spell_checker::check_now);
    connect(editor->document(), &QTextDocument::contentsChanged, m_timer, qOverload<>(&QTimer::start));
    // Positions shift with edits until the next check runs.
    connect(editor->document(), &QTextDocument::contentsChange, this,
            [this](int position, int removed, int added)
            {
                QVector<typo_t> kept;
                for (typo_t typo : std::as_const(m_typos))
                {
                    if (typo.position + typo.length <= position)
                    {
                        kept << typo;
                    }
                    else if (typo.position >= position + removed)
                    {
                        typo.position += added - removed;
                        kept << typo;
                    }
                }
                m_typos = kept;
            });
    m_timer->start();
}

QVector<typo_t> c_spell_checker::collect_words() const
{
    // Comments and string literals, like the reference's default "Process comments / literals" spellchecking.
    static const QRegularExpression c_regions(
        QStringLiteral(R"(//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n]){2,}')"));
    static const QRegularExpression c_hash_comment(
        QStringLiteral(R"((?:^|\s)#(?!include|define|if|endif|else|pragma|ifdef|ifndef|undef|elif)[^\n]*)"));
    static const QRegularExpression c_word(QStringLiteral(R"([A-Za-z]+)"));
    static const QRegularExpression c_camel(QStringLiteral(R"([A-Z]?[a-z]+|[A-Z]+(?![a-z]))"));
    const QString text = m_editor->toPlainText();
    QVector<typo_t> words;
    const auto scan = [&](int start, const QString& region)
    {
        QRegularExpressionMatchIterator it = c_word.globalMatch(region);
        while (it.hasNext())
        {
            const QRegularExpressionMatch word = it.next();
            // Skip words glued to digits, underscores or URL/path characters (identifiers, paths, hex numbers).
            const int s = static_cast<int>(word.capturedStart());
            const int e = static_cast<int>(word.capturedEnd());
            const auto glued = [&region](int i)
            {
                if (i < 0 || i >= region.size())
                {
                    return false;
                }
                const QChar c = region.at(i);
                return c.isDigit() || c == QLatin1Char('_') || c == QLatin1Char('/') || c == QLatin1Char('.') ||
                       c == QLatin1Char('\\') || c == QLatin1Char('%');
            };
            if (glued(s - 1) || glued(e))
            {
                continue;
            }
            QRegularExpressionMatchIterator parts = c_camel.globalMatch(word.captured());
            while (parts.hasNext())
            {
                const QRegularExpressionMatch part = parts.next();
                const QString piece = part.captured();
                if (piece.size() < 3 || piece == piece.toUpper())
                {
                    continue;
                }
                words << typo_t { start + s + static_cast<int>(part.capturedStart()), static_cast<int>(piece.size()),
                                  piece };
            }
        }
    };
    QRegularExpressionMatchIterator it = c_regions.globalMatch(text);
    while (it.hasNext())
    {
        const QRegularExpressionMatch region = it.next();
        scan(static_cast<int>(region.capturedStart()), region.captured());
    }
    it = c_hash_comment.globalMatch(text);
    while (it.hasNext())
    {
        const QRegularExpressionMatch region = it.next();
        // '#' comments only count in languages that use them; C-like files keep '#' for the preprocessor.
        if (text.contains(QLatin1String("#include")) || text.contains(QLatin1String("#define")))
        {
            break;
        }
        scan(static_cast<int>(region.capturedStart()), region.captured());
    }
    return words;
}

void c_spell_checker::check_now()
{
    const QVector<typo_t> words = collect_words();
    QStringList unique;
    QSet<QString> seen;
    for (const typo_t& word : words)
    {
        if (!seen.contains(word.word))
        {
            seen.insert(word.word);
            unique << word.word;
        }
    }
    apply(words, misspelled(unique));
}

void c_spell_checker::apply(const QVector<typo_t>& words, const QSet<QString>& bad)
{
    m_typos.clear();
    for (const typo_t& word : words)
    {
        if (bad.contains(word.word))
        {
            m_typos << word;
        }
    }
    m_overlay->update();
}

const typo_t* c_spell_checker::typo_at(int position) const
{
    for (const typo_t& typo : m_typos)
    {
        if (position >= typo.position && position <= typo.position + typo.length)
        {
            return &typo;
        }
    }
    return nullptr;
}

bool c_spell_checker::show_quick_fix()
{
    const typo_t* typo = typo_at(m_editor->textCursor().position());
    if (typo == nullptr)
    {
        return false;
    }
    const typo_t target = *typo;
    std::vector<list_popup_item_t> items;
    // The reference Typo quick fixes: "Change to..." expands to the suggestions, then "Save 'x' to dictionary".
    for (const QString& suggestion : suggestions(target.word).mid(0, 8))
    {
        list_popup_item_t item;
        item.text = tr("Change to '%1'").arg(suggestion);
        item.on_triggered = [this, target, suggestion]()
        {
            QTextCursor cursor(m_editor->document());
            cursor.setPosition(target.position);
            cursor.setPosition(target.position + target.length, QTextCursor::KeepAnchor);
            if (cursor.selectedText() == target.word)
            {
                cursor.insertText(suggestion);
            }
        };
        items.push_back(std::move(item));
    }
    if (!items.empty())
    {
        items.push_back(list_popup_item_t::make_separator());
    }
    list_popup_item_t save;
    save.text = tr("Save '%1' to dictionary").arg(target.word);
    save.on_triggered = [this, target]()
    {
        save_word(target.word);
        check_now();
    };
    items.push_back(std::move(save));
    auto* popup = new c_list_popup(tr("Typo: In word '%1'").arg(target.word), std::move(items), false, m_editor);
    popup->show_at(m_editor->viewport()->mapToGlobal(m_editor->cursorRect().bottomLeft() + QPoint(0, 4)));
    return true;
}

} // namespace ts_ide
