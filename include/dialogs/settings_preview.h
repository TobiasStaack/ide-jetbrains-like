/**
 * @file dialogs/settings_preview.h
 * @brief Live previews for the Settings dialog (like the reference: previews always show the selected, unapplied
 * values).
 *
 * A single c_preview_hub holds the font and colour scheme currently selected in the dialog. The Font and
 * Color Scheme pages publish into it on every change; every c_code_preview listens and re-renders instantly,
 * so all previews use the editor font and the selected scheme colours — never the UI style.
 */
#pragma once

#include <QColor>
#include <QFont>
#include <QMap>
#include <QObject>
#include <QPlainTextEdit>
#include <QString>
#include <QStringList>

class QSyntaxHighlighter;

namespace ts_ide::preview
{

/** @brief Text attribute of a colour scheme entry (IntelliJ "TextAttributes"). */
struct attr_style_t
{
    QColor fg;           ///< Foreground (invalid = inherit default text).
    QColor bg;           ///< Background (invalid = none).
    bool bold = false;   ///< Bold font.
    bool italic = false; ///< Italic font.
    int effect = -1; ///< -1 none, 0 bordered, 1 underscored, 2 bold underscored, 3 underwaved, 4 strikeout, 5 dotted.
    QColor effect_color; ///< Effect colour.

    bool operator==(const attr_style_t& o) const
    {
        return fg == o.fg && bg == o.bg && bold == o.bold && italic == o.italic && effect == o.effect &&
               effect_color == o.effect_color;
    }
};

/**
 * @brief Editor colour scheme used by the previews.
 *
 * Attribute keys: line_comment, block_comment, doc_comment, doc_tag, keyword, identifier, local_variable,
 * parameter, function_decl, function_call, class, number, string, directive, macro, operator, brace, inlay,
 * cmake_command, cmake_variable.
 */
struct scheme_t
{
    QString name;                      ///< Scheme name.
    QColor bg;                         ///< Editor background.
    QColor fg;                         ///< Default text.
    QColor caret_line;                 ///< Caret row.
    QColor selection;                  ///< Selection background.
    QColor line_number;                ///< Gutter numbers.
    QColor changed_line;               ///< Code style preview: lines changed by the last option change.
    QColor focus;                      ///< Color Scheme preview: occurrences of the selected attribute.
    QMap<QString, attr_style_t> attrs; ///< Attribute styles.

    /** @return The predefined scheme of that name (unknown → Islands Dark). */
    static scheme_t named(const QString& name);
    /** @return Names of the bundled schemes in menu order. */
    static QStringList names();
    /** @return True for light schemes. */
    bool light() const;
};

/** @brief Editor font as currently selected on the Font page. */
struct font_t
{
    QString family = QStringLiteral("JetBrains Mono"); ///< Primary family.
    QString fallback;                                  ///< Fallback family (empty = none).
    double size = 13.0;                                ///< Pixel size.
    double line_height = 1.2;                          ///< Line height factor.
    bool ligatures = false;                            ///< Ligatures on.
    int main_weight = QFont::Normal;                   ///< Regular text weight.
    int bold_weight = QFont::Bold;                     ///< Bold text weight.

    /** @return Configured QFont (main weight). */
    QFont font() const;
    bool operator==(const font_t& o) const
    {
        return family == o.family && fallback == o.fallback && size == o.size && line_height == o.line_height &&
               ligatures == o.ligatures && main_weight == o.main_weight && bold_weight == o.bold_weight;
    }
};

/** @brief Maps a Typography weight name ("Regular", "Light", "Bold", "SemiBold" …) to a QFont weight. */
int weight_from_name(const QString& name);

/**
 * @brief Holds the dialog-wide preview state and notifies previews.
 */
class c_preview_hub : public QObject
{
    Q_OBJECT

public:
    /** @return The singleton. */
    static c_preview_hub& instance();

    /** @brief Re-reads the saved font/scheme (called when a Settings dialog opens or reverts). */
    void reset_from_saved();

    const scheme_t& scheme() const { return m_scheme; }
    const font_t& font() const { return m_font; }

    /** @brief Selects another bundled scheme (keeps nothing of the previous overrides). */
    void set_scheme_name(const QString& name);
    /** @brief Changes one attribute of the current scheme. */
    void set_attr(const QString& key, const attr_style_t& style);
    /** @brief Changes the preview font. */
    void set_font(const font_t& font);
    /** @brief Marks the attribute that previews should outline (empty = none). */
    void set_focus_attr(const QString& key);
    const QString& focus_attr() const { return m_focus; }

    /** @brief Persists scheme overrides of the current scheme (called on Apply). */
    void save_scheme() const;

signals:
    /** @brief Scheme or attribute changed. */
    void scheme_changed();
    /** @brief Font changed. */
    void font_changed();
    /** @brief Focused attribute changed. */
    void focus_changed();

private:
    c_preview_hub();

    scheme_t m_scheme; ///< Current scheme incl. overrides.
    scheme_t m_base;   ///< Scheme without overrides that m_scheme's overrides apply to.
    font_t m_font;     ///< Current font.
    QString m_focus;   ///< Outlined attribute.
};

/** @brief Language of a preview. */
enum class e_preview_language
{
    cpp,   ///< C/C++.
    cmake, ///< CMakeLists.txt.
    text,  ///< Plain text (font preview).
};

/** @brief An inlay hint drawn inside the preview text (offset is into the plain text). */
struct inlay_t
{
    int position = 0; ///< Character offset of the hint text inside the document.
    int length = 0;   ///< Hint text length.
};

/**
 * @brief Read-only code preview that follows the hub's font and scheme live.
 */
class c_code_preview : public QPlainTextEdit
{
    Q_OBJECT

public:
    /**
     * @param language Highlighting rules.
     * @param parent   Parent widget.
     */
    explicit c_code_preview(e_preview_language language, QWidget* parent = nullptr);

    /**
     * @brief Replaces the text, keeping the scroll position.
     * @param text         New text.
     * @param mark_changes Highlight the lines that differ from the previous text (Code Style previews).
     */
    void set_code(const QString& text, bool mark_changes = false);

    /** @brief Inlay hint ranges (Inlay Hints preview); drawn with the "inlay" attribute. */
    void set_inlays(const QList<inlay_t>& inlays);

    /** @brief Tab stop in columns. */
    void set_tab_width(int columns);

    /** @brief Draws the Bold: section of the Font preview with the bold weight. */
    void set_bold_section(bool on)
    {
        m_bold_section = on;
        refresh_look();
    }

    /**
     * @brief Takes the current text as the applied state; later changes are highlighted against it.
     */
    void mark_applied();

    /**
     * @brief Draws spaces as dim dots and tabs as arrows (Code Style previews).
     * @param on True shows the whitespace.
     */
    void set_show_whitespace(bool on)
    {
        m_show_whitespace = on;
        viewport()->update();
    }

    /**
     * @brief Draws the right-margin guide.
     * @param column Guide column (0 = none).
     */
    void set_right_margin(int column)
    {
        m_right_margin = column;
        viewport()->update();
    }

protected:
    /**
     * @brief Paints the text, then the whitespace marks and the right-margin guide on top.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    /** @brief Applies font, colours, line height and extra selections. */
    void refresh_look();

    e_preview_language m_language;
    QSyntaxHighlighter* m_highlighter = nullptr;
    QList<int> m_changed_lines; ///< Lines highlighted as changed.
    int m_tab_width = 4;        ///< Tab stop in columns.
    bool m_bold_section = false;
    bool m_show_whitespace = false; ///< Whitespace dots.
    int m_right_margin = 0;         ///< Right-margin column (0 = none).
    QString m_applied;              ///< Text of the applied options (changed lines are marked against it).
};

/**
 * @brief Makes an editable text field follow the hub's font and scheme colours (template editors).
 * @param edit                Text field.
 * @param template_highlight  Highlight ${VARIABLES} and #directives like the reference' template editor.
 */
void follow_hub(QPlainTextEdit* edit, bool template_highlight);

/** @brief Code style options the C/C++ sample is rendered with. */
struct cpp_style_t
{
    bool use_tabs = false;
    int indent_size = 4;
    int tab_width = 4;
    int namespace_indent = 0; ///< Columns.
    int access_indent = -4;   ///< Columns relative to members.
    int continuation = 8;     ///< Columns.
    int brace_namespace = 0;  ///< 0 end of line, 1 next line, 2 next line shifted.
    int brace_class = 0;
    int brace_function = 0;
    int brace_lambda = 0;
    int brace_other = 0;
    bool space_fn_decl = false, space_fn_call = false, space_if = true, space_for = true, space_while = true,
         space_switch = true;
    bool space_assign = true, space_logical = true, space_equality = true, space_additive = true;
    int keep_blank_code = 2, keep_blank_decl = 2;
    int blank_after_includes = 1, blank_around_class = 1, blank_around_method = 1, blank_around_field = 0,
        blank_around_namespace = 1;
    int force_braces_if = 0; ///< 0 do not force, 1 when multiline, 2 always.
    bool else_new_line = false;
    bool comment_space = true;
    bool comment_first_column = true;
    QString pointer_init = QStringLiteral("nullptr");
    QString class_case = QStringLiteral("PascalCase"), function_case = QStringLiteral("camelCase"),
            local_case = QStringLiteral("camelCase"), member_case = QStringLiteral("camelCase"),
            macro_case = QStringLiteral("SCREAMING_SNAKE_CASE");
    bool insert_override = true;
};

/** @brief Renders the C/C++ code style sample for the given options. */
QString render_cpp_sample(const cpp_style_t& style);

/** @brief Converts lower-case words to a naming convention ("PascalCase", "camelCase", "snake_case" …). */
QString apply_case(const QStringList& words, const QString& convention);

} // namespace ts_ide::preview
