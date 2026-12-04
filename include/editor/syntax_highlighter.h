/**
 * @file editor/syntax_highlighter.h
 * @brief Multi-language syntax highlighter using the Islands Dark colour scheme.
 */
#pragma once

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <vector>

namespace ts_ide
{

/**
 * @brief Language families the highlighter knows about.
 */
enum class e_language
{
    plain,      ///< No highlighting.
    cpp,        ///< C / C++ sources and headers.
    java,       ///< Java and Kotlin sources.
    javascript, ///< JavaScript / TypeScript / JSX / TSX.
    python,     ///< Python sources.
    go,         ///< Go sources.
    rust,       ///< Rust sources.
    csharp,     ///< C# sources.
    shell,      ///< Shell scripts (sh, bash, zsh).
    cmake,      ///< CMakeLists.txt and *.cmake.
    json,       ///< JSON documents.
    markdown,   ///< Markdown documents.
    xml,        ///< XML / HTML documents (pom.xml, …).
    yaml,       ///< YAML / TOML configuration files.
    makefile,   ///< Makefiles.
    sql         ///< SQL scripts and query consoles.
};

/**
 * @brief One regular-expression based highlighting rule.
 */
struct highlight_rule_t
{
    QRegularExpression pattern; ///< Pattern to search for.
    QTextCharFormat format;     ///< Format applied to the match (or capture group 1 if requested).
    bool use_group = false;     ///< Colour only capture group 1 instead of the whole match.
};

/**
 * @brief Highlights keywords, strings, numbers, comments, Doxygen/Javadoc tags and directives.
 */
class c_syntax_highlighter : public QSyntaxHighlighter
{
    Q_OBJECT

public:
    /**
     * @brief Creates a highlighter for the given language.
     * @param document Document to highlight.
     * @param language Language rules to use.
     */
    c_syntax_highlighter(QTextDocument* document, e_language language);

    /**
     * @brief Detects the language from a file name.
     * @param file_name File name with extension.
     * @return Detected language.
     */
    static e_language detect_language(const QString& file_name);

    /**
     * @brief Returns the line comment prefix of a language ("//", "#", …).
     * @param language Language to query.
     * @return Comment prefix (empty if the language has none).
     */
    static QString line_comment_prefix(e_language language);

    /**
     * @brief Human-readable language name for the status bar.
     * @param language Language to query.
     * @return Display name.
     */
    static QString language_name(e_language language);

protected:
    /**
     * @brief Applies all rules to one block of text.
     * @param text Text of the current block.
     */
    void highlightBlock(const QString& text) override;

private:
    /**
     * @brief Builds the rule list for the configured language.
     */
    void build_rules();

    /**
     * @brief Highlights multi-line comments / strings delimited by begin and end markers.
     * @param text  Text of the current block.
     * @param begin Opening delimiter (C block comment opener or Python triple quote).
     * @param end   Closing delimiter.
     */
    void highlight_multiline(const QString& text, const QString& begin, const QString& end);

    e_language m_language;                 ///< Active language.
    std::vector<highlight_rule_t> m_rules; ///< Single-line rules.
    QTextCharFormat m_comment;             ///< Plain comment format.
    QTextCharFormat m_doc;                 ///< Doc comment body format (reference DEFAULT_DOC_COMMENT).
    QTextCharFormat m_doc_tag;             ///< Doc comment tag format.
    QTextCharFormat m_string;              ///< String format (Python docstrings).
    QRegularExpression m_doc_tag_pattern;  ///< Matches \@tags inside comments.
};

} // namespace ts_ide
