/**
 * @file editor/spell_checker.h
 * @brief The reference spellchecker (Typo inspection) on top of the hunspell command line tool: words in comments
 *        and string literals are checked in the background, typos get the reference green wavy underline, and the
 *        quick fix popup offers "Change to..." suggestions and "Save to dictionary".
 */
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QVector>

class QPlainTextEdit;
class QTimer;
class QWidget;

namespace ts_ide
{

/**
 * @brief A misspelled word in the document.
 */
struct typo_t
{
    int position = 0; ///< Document position of the word.
    int length = 0;   ///< Word length.
    QString word;     ///< The word.
};

/**
 * @brief Spellchecker of one editor.
 */
class c_spell_checker : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Returns the spellchecker of an editor, creating it on first use.
     * @param editor Editor.
     * @return Checker (owned by the editor), or nullptr when hunspell or an English dictionary is missing.
     */
    static c_spell_checker* for_editor(QPlainTextEdit* editor);

    /**
     * @brief Returns the hunspell dictionary used (path without extension), searched once.
     * @return Dictionary path or an empty string.
     */
    static QString dictionary();

    /**
     * @brief Checks a word list synchronously with hunspell.
     * @param words Words.
     * @return The misspelled ones.
     */
    static QSet<QString> misspelled(const QStringList& words);

    /**
     * @brief Returns hunspell's suggestions for a word.
     * @param word Word.
     * @return Suggestions, best first.
     */
    static QStringList suggestions(const QString& word);

    /**
     * @brief Adds a word to the user dictionary (it is never reported again).
     * @param word Word.
     */
    static void save_word(const QString& word);

    /** @return The current typos. */
    const QVector<typo_t>& typos() const { return m_typos; }

    /**
     * @brief Returns the typo at a document position.
     * @param position Position.
     * @return Typo or nullptr.
     */
    const typo_t* typo_at(int position) const;

    /** @brief Re-checks the document now (synchronously). */
    void check_now();

    /**
     * @brief Shows the quick fix popup for the typo at the caret.
     * @return False if the caret is not on a typo.
     */
    bool show_quick_fix();

private:
    /**
     * @brief Creates the checker.
     * @param editor Editor.
     */
    explicit c_spell_checker(QPlainTextEdit* editor);

    /**
     * @brief Collects the checked words (comments and strings) with their positions.
     * @return Word occurrences.
     */
    QVector<typo_t> collect_words() const;

    /**
     * @brief Applies the checked words.
     * @param words Occurrences.
     * @param bad   Misspelled words.
     */
    void apply(const QVector<typo_t>& words, const QSet<QString>& bad);

    QPlainTextEdit* m_editor;     ///< Editor.
    QWidget* m_overlay = nullptr; ///< Paints the wavy underlines.
    QTimer* m_timer = nullptr;    ///< Debounces checks after edits.
    QVector<typo_t> m_typos;      ///< Current typos.
};

} // namespace ts_ide
