/**
 * @file dialogs/settings_spec.h
 * @brief Declarative builder for reference settings pages that are transcribed 1:1 from reference and only store their
 *        values (rows of check boxes, radio groups, combos, fields, list boxes …).
 */
#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>
#include <vector>

class QWidget;

namespace ts_ide
{
class c_settings_dialog;
}

namespace ts_ide::spec
{

/** @brief Row kind. */
enum class e_row
{
    section,      ///< Titled separator ("Native Languages ────").
    collapsible,  ///< Collapsed titled separator ("› Advanced ────"), rows until the next section are hidden.
    check,        ///< Check box (+ optional grey comment below).
    radios,       ///< Radio group with an optional label row above (+ optional comment per item).
    combo,        ///< Label + combo box.
    field,        ///< Label + line edit.
    browse,       ///< Label + line edit with folder button.
    expand,       ///< Label + line edit with expand button.
    env,          ///< Label + "Environment variables" field with list button.
    spin,         ///< Label + number field.
    text,         ///< Plain text (label, help text, note).
    link,         ///< Link-coloured text.
    button,       ///< Push button.
    list,         ///< Bordered list with icon toolbar and an empty text (or fixed rows).
    table,        ///< Bordered table with header, toolbar and rows (or an empty text).
    master,       ///< Master/detail empty state: left list (toolbar + empty text) and right hint.
    editor,       ///< Multi-line monospace text box.
    centered,     ///< Page-wide centred grey text ("No Meson project detected").
    value,        ///< Label + read-only value text (label = caption, placeholder = value).
    split         ///< Left list (toolbar + items) with detail rows on the right.
};

/** @brief One row of a page. */
struct row_t
{
    e_row kind = e_row::text;
    QString key;              ///< Settings key (relative to the page scope); empty = not stored.
    QString label;            ///< Label / text / title.
    QVariant fallback;        ///< Default value.
    QStringList items;        ///< Combo / radio items, list rows, table columns.
    QList<QStringList> rows;  ///< Table rows.
    QStringList comments;     ///< Radio item comments (same order as items).
    QString comment;          ///< Grey help text below the row.
    QString placeholder;      ///< Greyed placeholder in fields.
    QStringList toolbar;      ///< Icon names of the list / table toolbar ("add", "remove", "move_up" …).
    int indent = 0;           ///< Indentation level (24 px each).
    bool disabled = false;    ///< Greyed out.
    bool muted = true;        ///< text rows: grey (true) or normal colour.
    bool help = false;        ///< Shows the round "?" help icon after the label.
    int height = 0;           ///< list / table / editor: fixed height (0 = default).
    bool horizontal = false;  ///< radios: items in one row after the label; check: label left, box right.
    bool checkable = false;   ///< list / table: first column has check boxes (all checked unless "!" prefix).
    QString trailing;         ///< check: text / link shown right of the box; combo: text right of the combo.
    QString inline_key;       ///< check: key of an inline field after the trailing text.
    QString inline_value;     ///< check: default of the inline field.
    std::vector<row_t> detail; ///< split: rows of the right side.
    QString when_key;          ///< Key of an earlier radio group / check box this row depends on (empty = none).
    QList<int> when_values;    ///< Values of when_key (radio index, check box 0 / 1) for which the row is active.
    bool when_hide = false;    ///< Hide the row (true) or only disable it (false) while inactive.
};

/** @brief Returns a copy of @p r with the round "?" help icon. */
row_t with_help(row_t r);
/** @brief Returns a copy of @p r rendered disabled. */
row_t disabled(row_t r);
/**
 * @brief Returns a copy of @p r that is only shown while an earlier row has one of the given values.
 * @param r      Row.
 * @param key    Key of the earlier radio group (value = index) or check box (value = 0 / 1).
 * @param values Values for which the row is shown.
 * @return Row.
 */
row_t shown_when(row_t r, const QString& key, const QList<int>& values);
/**
 * @brief Returns a copy of @p r that is only enabled while an earlier row has one of the given values.
 * @param r      Row.
 * @param key    Key of the earlier radio group (value = index) or check box (value = 0 / 1).
 * @param values Values for which the row is enabled.
 * @return Row.
 */
row_t enabled_when(row_t r, const QString& key, const QList<int>& values);

/** @name Row constructors */
///@{
row_t section(const QString& title);
row_t collapsible(const QString& title);
row_t check(const QString& key, const QString& label, bool fallback, int indent = 0, const QString& comment = {},
            bool disabled = false);
row_t radios(const QString& key, const QString& label, const QStringList& items, int fallback, int indent = 0,
             const QStringList& comments = {});
row_t combo(const QString& key, const QString& label, const QStringList& items, const QString& fallback,
            int indent = 0, const QString& comment = {});
row_t field(const QString& key, const QString& label, const QString& fallback, const QString& placeholder = {},
            int indent = 0, const QString& comment = {});
row_t browse(const QString& key, const QString& label, const QString& fallback, const QString& placeholder = {},
             int indent = 0, const QString& comment = {});
row_t expand(const QString& key, const QString& label, const QString& fallback, const QString& placeholder = {},
             int indent = 0, const QString& comment = {});
row_t env(const QString& key, const QString& label, int indent = 0, const QString& comment = {});
row_t spin(const QString& key, const QString& label, int fallback, int indent = 0, const QString& comment = {});
row_t text(const QString& text, int indent = 0, bool muted = true);
row_t link(const QString& text, int indent = 0);
row_t button(const QString& text, int indent = 0, bool disabled = false);
row_t list(const QStringList& toolbar, const QStringList& items, const QString& empty, int height = 0, int indent = 0);
row_t table(const QStringList& toolbar, const QStringList& columns, const QList<QStringList>& rows,
            const QString& empty = {}, int height = 0, int indent = 0);
row_t master(const QStringList& toolbar, const QString& left_empty, const QString& right_hint);
row_t editor(const QString& key, const QString& fallback, int height = 110);
row_t centered(const QString& text);
row_t value(const QString& label, const QString& text, int indent = 0);
row_t split(const QStringList& toolbar, const QStringList& items, const std::vector<row_t>& detail, int left_width = 260);
///@}

/**
 * @brief Builds a page from rows.
 * @param scope  Settings group the keys live in ("ide/bed/coverage").
 * @param rows   Rows in visual order.
 * @param savers Receives one writer per stored control (called on Apply).
 * @return Page widget (no parent).
 */
QWidget* build(const QString& scope, const std::vector<row_t>& rows,
               std::vector<std::function<void(QSettings&)>>& savers);

/**
 * @brief Builds a page and registers it in the dialog; its values are written on Apply / OK.
 * @param dialog        Settings dialog.
 * @param path          Tree path ("Build, Execution, Deployment|Coverage").
 * @param scope         Settings group of the keys.
 * @param rows          Rows.
 * @param project_level Shows the project-level marker.
 * @param keywords      Extra search words.
 */
void register_page(c_settings_dialog* dialog, const QString& path, const QString& scope,
                   const std::vector<row_t>& rows, bool project_level, const QStringList& keywords = {});

/**
 * @brief Registers a group node (page listing its children, optional description).
 */
void register_group(c_settings_dialog* dialog, const QString& path, const QString& description,
                    bool project_level = false);

/** @return The settings store used by the pages. */
QSettings store();

} // namespace ts_ide::spec
