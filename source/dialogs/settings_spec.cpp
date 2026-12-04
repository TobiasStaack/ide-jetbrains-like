/**
 * @file dialogs/settings_spec.cpp
 * @brief Implementation of the declarative settings page builder.
 */
#include "dialogs/settings_spec.h"

#include "core/theme.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_icons.h"
#include "dialogs/settings_ui.h"

#include <QButtonGroup>
#include <QHash>
#include <QCheckBox>
#include <QComboBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <memory>

namespace ts_ide::spec
{

namespace
{

constexpr int k_indent = 24; ///< One indentation level.

QString muted_css()
{
    return QStringLiteral("color: %1;").arg(get_palette().text_muted.name());
}

/** @brief Grey "?" help glyph shown after labels that have a context help tooltip in reference. */
QLabel* help_icon(QWidget* parent)
{
    auto* l = new QLabel(parent);
    on_theme_changed(l, [l]() { l->setPixmap(settings_icons::icon(QStringLiteral("help"), 14).pixmap(14, 14)); });
    return l;
}

/** @brief Bordered box with an icon toolbar on top and a body widget. */
QWidget* boxed(QWidget* parent, const QStringList& toolbar, QWidget*& body_parent, QVBoxLayout*& body)
{
    auto* frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("spec_box"));
    on_theme_changed(
        frame,
        [=]()
        {
            frame->setStyleSheet(
                QStringLiteral("QFrame#spec_box { border: 1px solid %1; }").arg(get_palette().separator.name()));
        });
    auto* v = new QVBoxLayout(frame);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);
    if (!toolbar.isEmpty())
    {
        auto* bar = new QWidget(frame);
        auto* h = new QHBoxLayout(bar);
        h->setContentsMargins(4, 2, 4, 2);
        h->setSpacing(2);
        for (const QString& name : toolbar)
        {
            QToolButton* b = settings_icons::tool_button(bar, name, QString());
            b->setEnabled(name == QLatin1String("add"));
            h->addWidget(b);
        }
        h->addStretch(1);
        v->addWidget(bar);
        auto* line = new QFrame(frame);
        line->setFixedHeight(1);
        on_theme_changed(
            line,
            [=]() { line->setStyleSheet(QStringLiteral("background: %1;").arg(get_palette().separator.name())); });
        v->addWidget(line);
    }
    body_parent = frame;
    body = v;
    return frame;
}

QLabel* empty_label(const QString& text, QWidget* parent)
{
    auto* l = new QLabel(text, parent);
    l->setAlignment(Qt::AlignCenter);
    l->setStyleSheet(muted_css());
    l->setWordWrap(true);
    return l;
}

/** @brief Label + control row with reference spacing. */
QWidget* labelled(QWidget* parent, const row_t& r, QWidget* control, bool stretch)
{
    auto* w = new QWidget(parent);
    w->setProperty("ts_setting_row", true);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(r.indent * k_indent, 0, 0, 0);
    v->setSpacing(4);
    auto* h = new QHBoxLayout();
    h->setSpacing(8);
    if (!r.label.isEmpty())
    {
        auto* label = new QLabel(r.label, w);
        label->setEnabled(!r.disabled);
        h->addWidget(label);
    }
    control->setParent(w);
    control->setEnabled(!r.disabled);
    h->addWidget(control, stretch ? 1 : 0);
    if (r.help)
    {
        h->addWidget(help_icon(w));
    }
    if (!stretch)
    {
        h->addStretch(1);
    }
    v->addLayout(h);
    if (!r.comment.isEmpty())
    {
        int offset = 0;
        if (!r.label.isEmpty())
        {
            offset = QFontMetrics(w->font()).horizontalAdvance(r.label) + 8;
        }
        v->addWidget(settings_ui::comment_label(r.comment, w, offset));
    }
    return w;
}

} // namespace

// -------------------------------------------------------------------------------------------------------------

row_t section(const QString& title)
{
    row_t r;
    r.kind = e_row::section;
    r.label = title;
    return r;
}

row_t collapsible(const QString& title)
{
    row_t r;
    r.kind = e_row::collapsible;
    r.label = title;
    return r;
}

row_t check(const QString& key, const QString& label, bool fallback, int indent, const QString& comment, bool disabled)
{
    row_t r;
    r.kind = e_row::check;
    r.key = key;
    r.label = label;
    r.fallback = fallback;
    r.indent = indent;
    r.comment = comment;
    r.disabled = disabled;
    return r;
}

row_t radios(const QString& key, const QString& label, const QStringList& items, int fallback, int indent,
             const QStringList& comments)
{
    row_t r;
    r.kind = e_row::radios;
    r.key = key;
    r.label = label;
    r.items = items;
    r.fallback = fallback;
    r.indent = indent;
    r.comments = comments;
    return r;
}

row_t combo(const QString& key, const QString& label, const QStringList& items, const QString& fallback, int indent,
            const QString& comment)
{
    row_t r;
    r.kind = e_row::combo;
    r.key = key;
    r.label = label;
    r.items = items;
    r.fallback = fallback;
    r.indent = indent;
    r.comment = comment;
    return r;
}

static row_t text_field(e_row kind, const QString& key, const QString& label, const QString& fallback,
                        const QString& placeholder, int indent, const QString& comment)
{
    row_t r;
    r.kind = kind;
    r.key = key;
    r.label = label;
    r.fallback = fallback;
    r.placeholder = placeholder;
    r.indent = indent;
    r.comment = comment;
    return r;
}

row_t field(const QString& key, const QString& label, const QString& fallback, const QString& placeholder, int indent,
            const QString& comment)
{
    return text_field(e_row::field, key, label, fallback, placeholder, indent, comment);
}

row_t browse(const QString& key, const QString& label, const QString& fallback, const QString& placeholder,
             int indent, const QString& comment)
{
    return text_field(e_row::browse, key, label, fallback, placeholder, indent, comment);
}

row_t expand(const QString& key, const QString& label, const QString& fallback, const QString& placeholder,
             int indent, const QString& comment)
{
    return text_field(e_row::expand, key, label, fallback, placeholder, indent, comment);
}

row_t env(const QString& key, const QString& label, int indent, const QString& comment)
{
    return text_field(e_row::env, key, label, QString(), QObject::tr("Environment variables"), indent, comment);
}

row_t spin(const QString& key, const QString& label, int fallback, int indent, const QString& comment)
{
    row_t r;
    r.kind = e_row::spin;
    r.key = key;
    r.label = label;
    r.fallback = fallback;
    r.indent = indent;
    r.comment = comment;
    return r;
}

row_t text(const QString& t, int indent, bool muted)
{
    row_t r;
    r.kind = e_row::text;
    r.label = t;
    r.indent = indent;
    r.muted = muted;
    return r;
}

row_t link(const QString& t, int indent)
{
    row_t r;
    r.kind = e_row::link;
    r.label = t;
    r.indent = indent;
    return r;
}

row_t button(const QString& t, int indent, bool disabled)
{
    row_t r;
    r.kind = e_row::button;
    r.label = t;
    r.indent = indent;
    r.disabled = disabled;
    return r;
}

row_t list(const QStringList& toolbar, const QStringList& items, const QString& empty, int height, int indent)
{
    row_t r;
    r.kind = e_row::list;
    r.toolbar = toolbar;
    r.items = items;
    r.label = empty;
    r.height = height;
    r.indent = indent;
    return r;
}

row_t table(const QStringList& toolbar, const QStringList& columns, const QList<QStringList>& rows,
            const QString& empty, int height, int indent)
{
    row_t r;
    r.kind = e_row::table;
    r.toolbar = toolbar;
    r.items = columns;
    r.rows = rows;
    r.label = empty;
    r.height = height;
    r.indent = indent;
    return r;
}

row_t master(const QStringList& toolbar, const QString& left_empty, const QString& right_hint)
{
    row_t r;
    r.kind = e_row::master;
    r.toolbar = toolbar;
    r.label = left_empty;
    r.comment = right_hint;
    return r;
}

row_t editor(const QString& key, const QString& fallback, int height)
{
    row_t r;
    r.kind = e_row::editor;
    r.key = key;
    r.fallback = fallback;
    r.height = height;
    return r;
}

row_t centered(const QString& t)
{
    row_t r;
    r.kind = e_row::centered;
    r.label = t;
    return r;
}

row_t value(const QString& label, const QString& t, int indent)
{
    row_t r;
    r.kind = e_row::value;
    r.label = label;
    r.placeholder = t;
    r.indent = indent;
    return r;
}

row_t split(const QStringList& toolbar, const QStringList& items, const std::vector<row_t>& detail, int left_width)
{
    row_t r;
    r.kind = e_row::split;
    r.toolbar = toolbar;
    r.items = items;
    r.detail = detail;
    r.height = left_width;
    return r;
}

row_t with_help(row_t r)
{
    r.help = true;
    return r;
}

row_t disabled(row_t r)
{
    r.disabled = true;
    return r;
}

row_t shown_when(row_t r, const QString& key, const QList<int>& values)
{
    r.when_key = key;
    r.when_values = values;
    r.when_hide = true;
    return r;
}

row_t enabled_when(row_t r, const QString& key, const QList<int>& values)
{
    r.when_key = key;
    r.when_values = values;
    r.when_hide = false;
    return r;
}

QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

// -------------------------------------------------------------------------------------------------------------

static void build_into(QWidget* page, QVBoxLayout* v, const QString& scope, const std::vector<row_t>& rows,
                       std::vector<std::function<void(QSettings&)>>& savers, bool top);

QWidget* build(const QString& scope, const std::vector<row_t>& rows,
               std::vector<std::function<void(QSettings&)>>& savers)
{
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 4, 0, 0);
    v->setSpacing(6);
    build_into(page, v, scope, rows, savers, true);
    return page;
}

static void build_into(QWidget* page, QVBoxLayout* v, const QString& scope, const std::vector<row_t>& rows,
                       std::vector<std::function<void(QSettings&)>>& savers, bool top)
{
    QSettings s = store();
    auto full = [&scope](const QString& key) { return scope + QLatin1Char('/') + key; };
    bool stretch_added = false;
    std::vector<QWidget*>* collapse_target = nullptr;
    std::vector<std::vector<QWidget*>> collapsed_groups;
    collapsed_groups.reserve(rows.size());

    auto add = [&](QWidget* w)
    {
        v->addWidget(w);
        if (collapse_target)
        {
            collapse_target->push_back(w);
            w->setVisible(false);
        }
    };

    // Radio groups and check boxes by key, for rows that depend on them (shown_when / enabled_when).
    QHash<QString, QWidget*> controllers;
    for (const row_t& r : rows)
    {
        const int first_widget = v->count();
        switch (r.kind)
        {
        case e_row::section:
            collapse_target = nullptr;
            v->addWidget(settings_ui::titled_separator(r.label, page));
            break;
        case e_row::collapsible:
        {
            collapse_target = nullptr;
            auto* head = new QWidget(page);
            head->setProperty("ts_section", true);
            auto* h = new QHBoxLayout(head);
            h->setContentsMargins(0, 20, 0, 8);
            h->setSpacing(6);
            auto* toggle = new QToolButton(head);
            toggle->setAutoRaise(true);
            toggle->setIcon(settings_icons::icon(QStringLiteral("tree_chevron_right"), 12));
            toggle->setText(r.label);
            toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            toggle->setCheckable(true);
            h->addWidget(toggle);
            auto* line = new QFrame(head);
            line->setFixedHeight(1);
            on_theme_changed(
                line,
                [=]() { line->setStyleSheet(QStringLiteral("background: %1;").arg(get_palette().separator.name())); });
            h->addWidget(line, 1, Qt::AlignVCenter);
            v->addWidget(head);
            collapsed_groups.emplace_back();
            collapse_target = &collapsed_groups.back();
            std::vector<QWidget*>* group = collapse_target;
            QObject::connect(toggle, &QToolButton::toggled, head,
                             [toggle, group](bool open)
                             {
                                 toggle->setIcon(settings_icons::icon(
                                     open ? QStringLiteral("tree_chevron_down") : QStringLiteral("tree_chevron_right"),
                                     12));
                                 for (QWidget* w : *group)
                                 {
                                     w->setVisible(open);
                                 }
                             });
            break;
        }
        case e_row::check:
        {
            auto* w = new QWidget(page);
            w->setProperty("ts_setting_row", true);
            auto* col = new QVBoxLayout(w);
            col->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            col->setSpacing(4);
            auto* line = new QHBoxLayout();
            line->setSpacing(6);
            auto* box = new QCheckBox(r.horizontal ? QString() : r.label, w);
            box->setChecked(r.key.isEmpty() ? r.fallback.toBool() : s.value(full(r.key), r.fallback).toBool());
            box->setEnabled(!r.disabled);
            if (r.horizontal)
            {
                auto* caption = new QLabel(r.label, w);
                caption->setEnabled(!r.disabled);
                line->addWidget(caption);
            }
            line->addWidget(box);
            if (r.help)
            {
                line->addWidget(help_icon(w));
            }
            if (!r.trailing.isEmpty())
            {
                auto* t = new QLabel(r.trailing, w);
                t->setOpenExternalLinks(true);
                line->addWidget(t);
            }
            if (!r.inline_key.isEmpty())
            {
                auto* edit = new QLineEdit(s.value(full(r.inline_key), r.inline_value).toString(), w);
                edit->setFixedWidth(r.placeholder.isEmpty() ? 70 : 170);
                edit->setPlaceholderText(r.placeholder);
                edit->setEnabled(!r.disabled);
                const QString key = full(r.inline_key);
                savers.push_back([edit, key](QSettings& st) { st.setValue(key, edit->text()); });
                line->addWidget(edit);
            }
            line->addStretch(1);
            col->addLayout(line);
            if (!r.comment.isEmpty())
            {
                col->addWidget(settings_ui::comment_label(r.comment, w, settings_ui::k_checkbox_indent));
            }
            if (!r.key.isEmpty())
            {
                const QString key = full(r.key);
                savers.push_back([box, key](QSettings& st) { st.setValue(key, box->isChecked()); });
            }
            add(w);
            break;
        }
        case e_row::radios:
        {
            auto* w = new QWidget(page);
            w->setProperty("ts_setting_row", true);
            auto* col = new QVBoxLayout(w);
            col->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            col->setSpacing(4);
            QHBoxLayout* across = nullptr;
            if (r.horizontal)
            {
                across = new QHBoxLayout();
                across->setSpacing(12);
                col->addLayout(across);
            }
            if (!r.label.isEmpty())
            {
                auto* caption = new QLabel(r.label, w);
                if (across)
                {
                    across->addWidget(caption);
                }
                else
                {
                    col->addWidget(caption);
                }
            }
            auto* group = new QButtonGroup(w);
            const int value = r.key.isEmpty() ? r.fallback.toInt() : s.value(full(r.key), r.fallback).toInt();
            const int item_indent = (r.label.isEmpty() || across) ? 0 : k_indent;
            for (int i = 0; i < r.items.size(); ++i)
            {
                auto* rb = new QRadioButton(r.items[i], w);
                rb->setChecked(i == value);
                group->addButton(rb, i);
                auto* holder = new QWidget(w);
                auto* hv = new QVBoxLayout(holder);
                hv->setContentsMargins(item_indent, 0, 0, 0);
                hv->setSpacing(2);
                hv->addWidget(rb);
                if (i < r.comments.size() && !r.comments[i].isEmpty())
                {
                    hv->addWidget(settings_ui::comment_label(r.comments[i], holder, settings_ui::k_checkbox_indent));
                }
                rb->setEnabled(!r.disabled);
                if (across)
                {
                    across->addWidget(holder);
                }
                else
                {
                    col->addWidget(holder);
                }
            }
            if (across)
            {
                across->addStretch(1);
            }
            if (!r.key.isEmpty())
            {
                const QString key = full(r.key);
                savers.push_back([group, key](QSettings& st) { st.setValue(key, qMax(0, group->checkedId())); });
            }
            add(w);
            break;
        }
        case e_row::combo:
        {
            auto* c = new QComboBox();
            c->addItems(r.items);
            c->setCurrentText(r.key.isEmpty() ? r.fallback.toString()
                                              : s.value(full(r.key), r.fallback).toString());
            c->setMinimumWidth(120);
            c->setEditable(r.items.isEmpty());
            if (!r.trailing.isEmpty())
            {
                auto* holder = new QWidget();
                auto* h = new QHBoxLayout(holder);
                h->setContentsMargins(0, 0, 0, 0);
                h->setSpacing(8);
                c->setParent(holder);
                h->addWidget(c);
                auto* t = new QLabel(r.trailing, holder);
                t->setOpenExternalLinks(true);
                h->addWidget(t);
                if (!r.key.isEmpty())
                {
                    const QString key = full(r.key);
                    savers.push_back([c, key](QSettings& st) { st.setValue(key, c->currentText()); });
                }
                add(labelled(page, r, holder, false));
                break;
            }
            if (!r.key.isEmpty())
            {
                const QString key = full(r.key);
                savers.push_back([c, key](QSettings& st) { st.setValue(key, c->currentText()); });
            }
            add(labelled(page, r, c, false));
            break;
        }
        case e_row::field:
        case e_row::browse:
        case e_row::expand:
        case e_row::env:
        {
            QLineEdit* edit = nullptr;
            QWidget* control = nullptr;
            if (r.kind == e_row::browse)
            {
                control = settings_ui::browse_field(&edit, r.label, false);
            }
            else if (r.kind == e_row::expand)
            {
                control = settings_ui::expandable_field(&edit, r.label);
            }
            else if (r.kind == e_row::env)
            {
                auto* holder = new QWidget();
                auto* h = new QHBoxLayout(holder);
                h->setContentsMargins(0, 0, 0, 0);
                h->setSpacing(2);
                edit = new QLineEdit(holder);
                h->addWidget(edit, 1);
                h->addWidget(settings_icons::field_button(holder, QStringLiteral("list_file"),
                                                          QObject::tr("Edit environment variables")));
                control = holder;
            }
            else
            {
                edit = new QLineEdit();
                control = edit;
            }
            edit->setText(r.key.isEmpty() ? r.fallback.toString() : s.value(full(r.key), r.fallback).toString());
            edit->setPlaceholderText(r.placeholder);
            if (!r.key.isEmpty())
            {
                const QString key = full(r.key);
                savers.push_back([edit, key](QSettings& st) { st.setValue(key, edit->text()); });
            }
            add(labelled(page, r, control, true));
            break;
        }
        case e_row::spin:
        {
            auto* edit = new QLineEdit();
            edit->setFixedWidth(70);
            edit->setValidator(nullptr);
            edit->setText(QString::number(
                r.key.isEmpty() ? r.fallback.toInt() : s.value(full(r.key), r.fallback).toInt()));
            if (!r.key.isEmpty())
            {
                const QString key = full(r.key);
                savers.push_back([edit, key](QSettings& st) { st.setValue(key, edit->text().toInt()); });
            }
            add(labelled(page, r, edit, false));
            break;
        }
        case e_row::text:
        {
            auto* l = new QLabel(r.label, page);
            l->setWordWrap(true);
            l->setOpenExternalLinks(true);
            l->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            if (r.muted)
            {
                l->setStyleSheet(muted_css());
                QFont f = l->font();
                f.setPixelSize(qMax(10, f.pixelSize() > 0 ? f.pixelSize() - 1 : 12));
                l->setFont(f);
            }
            add(l);
            break;
        }
        case e_row::link:
        {
            auto* l = new QLabel(page);
            on_theme_changed(l,
                             [=]()
                             {
                                 l->setText(
                                     QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                         .arg(get_palette().link.name(), r.label.toHtmlEscaped()));
                             });
            l->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            add(l);
            break;
        }
        case e_row::button:
        {
            auto* holder = new QWidget(page);
            auto* h = new QHBoxLayout(holder);
            h->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            auto* b = new QPushButton(r.label, holder);
            b->setEnabled(!r.disabled);
            h->addWidget(b);
            h->addStretch(1);
            add(holder);
            break;
        }
        case e_row::list:
        {
            QWidget* box_parent = nullptr;
            QVBoxLayout* body = nullptr;
            QWidget* box = boxed(page, r.toolbar, box_parent, body);
            if (r.items.isEmpty())
            {
                body->addWidget(empty_label(r.label, box_parent), 1);
            }
            else
            {
                auto* lw = new QListWidget(box_parent);
                lw->setFrameShape(QFrame::NoFrame);
                for (QString item : r.items)
                {
                    const bool off = item.startsWith(QLatin1Char('!'));
                    if (off)
                    {
                        item.remove(0, 1);
                    }
                    auto* it = new QListWidgetItem(item, lw);
                    if (r.checkable)
                    {
                        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                        it->setCheckState(off ? Qt::Unchecked : Qt::Checked);
                    }
                }
                lw->setEnabled(!r.disabled);
                body->addWidget(lw, 1);
            }
            box->setMinimumHeight(r.height > 0 ? r.height : 140);
            box->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            add(box);
            break;
        }
        case e_row::table:
        {
            QWidget* box_parent = nullptr;
            QVBoxLayout* body = nullptr;
            QWidget* box = boxed(page, r.toolbar, box_parent, body);
            auto* tree = new QTreeWidget(box_parent);
            tree->setFrameShape(QFrame::NoFrame);
            tree->setRootIsDecorated(false);
            tree->setHeaderLabels(r.items);
            tree->header()->setStretchLastSection(true);
            for (QStringList cells : r.rows)
            {
                const bool off = !cells.isEmpty() && cells.first().startsWith(QLatin1Char('!'));
                if (off)
                {
                    cells.first().remove(0, 1);
                }
                auto* item = new QTreeWidgetItem(tree, cells);
                if (r.checkable)
                {
                    item->setCheckState(0, off ? Qt::Unchecked : Qt::Checked);
                }
            }
            tree->setEnabled(!r.disabled);
            body->addWidget(tree, 1);
            if (r.rows.isEmpty() && !r.label.isEmpty())
            {
                auto* empty = empty_label(r.label, tree->viewport());
                auto* ev = new QVBoxLayout(tree->viewport());
                ev->addWidget(empty, 1);
            }
            box->setMinimumHeight(r.height > 0 ? r.height : 160);
            add(box);
            break;
        }
        case e_row::master:
        {
            auto* holder = new QWidget(page);
            auto* h = new QHBoxLayout(holder);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(0);
            QWidget* box_parent = nullptr;
            QVBoxLayout* body = nullptr;
            QWidget* left = boxed(holder, r.toolbar, box_parent, body);
            left->setFixedWidth(260);
            body->addWidget(empty_label(r.label, box_parent), 1);
            h->addWidget(left);
            h->addWidget(empty_label(r.comment, holder), 1);
            holder->setMinimumHeight(420);
            v->addWidget(holder, 1);
            stretch_added = true;
            break;
        }
        case e_row::editor:
        {
            auto* e = new QPlainTextEdit(page);
            e->setPlainText(r.key.isEmpty() ? r.fallback.toString() : s.value(full(r.key), r.fallback).toString());
            e->setFont(QFont(QStringLiteral("JetBrains Mono")));
            e->setFixedHeight(r.height > 0 ? r.height : 110);
            if (!r.key.isEmpty())
            {
                const QString key = full(r.key);
                savers.push_back([e, key](QSettings& st) { st.setValue(key, e->toPlainText()); });
            }
            add(e);
            break;
        }
        case e_row::value:
        {
            auto* holder = new QWidget(page);
            holder->setProperty("ts_setting_row", true);
            auto* h = new QHBoxLayout(holder);
            h->setContentsMargins(r.indent * k_indent, 0, 0, 0);
            h->setSpacing(12);
            h->addWidget(new QLabel(r.label, holder));
            auto* t = new QLabel(r.placeholder, holder);
            t->setTextInteractionFlags(Qt::TextSelectableByMouse);
            h->addWidget(t);
            h->addStretch(1);
            add(holder);
            break;
        }
        case e_row::split:
        {
            auto* holder = new QWidget(page);
            auto* h = new QHBoxLayout(holder);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(12);
            QWidget* box_parent = nullptr;
            QVBoxLayout* body = nullptr;
            QWidget* left = boxed(holder, r.toolbar, box_parent, body);
            left->setFixedWidth(r.height > 0 ? r.height : 260);
            auto* lw = new QListWidget(box_parent);
            lw->setFrameShape(QFrame::NoFrame);
            lw->addItems(r.items);
            if (lw->count() > 0)
            {
                lw->setCurrentRow(0);
            }
            body->addWidget(lw, 1);
            h->addWidget(left, 0, Qt::AlignTop);
            left->setMinimumHeight(420);
            auto* right = new QWidget(holder);
            auto* rv = new QVBoxLayout(right);
            rv->setContentsMargins(0, 0, 0, 0);
            rv->setSpacing(6);
            build_into(right, rv, scope, r.detail, savers, false);
            h->addWidget(right, 1);
            v->addWidget(holder, 1);
            stretch_added = true;
            break;
        }
        case e_row::centered:
        {
            v->addWidget(empty_label(r.label, page), 1);
            stretch_added = true;
            break;
        }
        }
        if (!r.key.isEmpty() && v->count() > first_widget && v->itemAt(first_widget)->widget() &&
            (r.kind == e_row::radios || r.kind == e_row::check))
        {
            controllers.insert(r.key, v->itemAt(first_widget)->widget());
        }
        QWidget* controller = r.when_key.isEmpty() ? nullptr : controllers.value(r.when_key);
        if (!controller)
        {
            continue;
        }
        QList<QWidget*> dependents;
        for (int i = first_widget; i < v->count(); ++i)
        {
            if (QWidget* w = v->itemAt(i)->widget())
            {
                // Children are listed too: a later alignment pass may move labels and fields out of the row.
                dependents << w;
                if (!r.when_hide)
                {
                    dependents << w->findChildren<QWidget*>();
                }
            }
        }
        auto* group = controller->findChild<QButtonGroup*>();
        auto* box = group ? nullptr : controller->findChild<QCheckBox*>();
        const auto update = [group, box, dependents, values = r.when_values, hide = r.when_hide]()
        {
            const int value = group ? group->checkedId() : (box && box->isChecked() ? 1 : 0);
            const bool active = values.contains(value);
            for (QWidget* w : dependents)
            {
                hide ? w->setVisible(active) : w->setEnabled(active);
            }
        };
        update();
        if (group)
        {
            QObject::connect(group, &QButtonGroup::idToggled, page, update);
        }
        else if (box)
        {
            QObject::connect(box, &QCheckBox::toggled, page, update);
        }
    }
    if (!stretch_added || !top)
    {
        v->addStretch(1);
    }
}

void register_page(c_settings_dialog* dialog, const QString& path, const QString& scope,
                   const std::vector<row_t>& rows, bool project_level, const QStringList& keywords)
{
    auto savers = std::make_shared<std::vector<std::function<void(QSettings&)>>>();
    settings_page_options_t o;
    o.project_level = project_level;
    o.keywords = keywords;
    o.apply_group = QStringLiteral("spec:") + path;
    o.apply = [savers]()
    {
        QSettings s = store();
        for (const auto& saver : *savers)
        {
            saver(s);
        }
    };
    // Built on first use; an unbuilt page has no savers, so Apply leaves its stored values untouched.
    dialog->register_lazy_page(path, [scope, rows, savers]() { return build(scope, rows, *savers); }, o);
}

void register_group(c_settings_dialog* dialog, const QString& path, const QString& description, bool project_level)
{
    settings_page_options_t o;
    o.project_level = project_level;
    o.description = description;
    dialog->register_page(path, nullptr, o);
}

} // namespace ts_ide::spec
