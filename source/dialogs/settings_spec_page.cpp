/**
 * @file dialogs/settings_spec_page.cpp
 * @brief Implementation of spec_page::build.
 */
#include "dialogs/settings_spec_page.h"

#include "core/theme.h"
#include "dialogs/settings_icons.h"
#include "dialogs/settings_ui.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QRegularExpression>
#include <QStackedLayout>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace ts_ide::spec_page
{

namespace
{

constexpr int k_indent = settings_ui::k_checkbox_indent;
const QString k_sep = QStringLiteral(" ¦ "); // " ¦ "

struct builder_t
{
    QVBoxLayout* v = nullptr;    ///< Layout rows go into (the root or the current section).
    QVBoxLayout* root = nullptr; ///< Page layout.
    QString prefix;
    binder_t bind;
    QButtonGroup* group = nullptr; ///< Current radio group (reset by any non-radio line).
    int group_indent = -1;
    QTableWidget* table = nullptr; ///< Last table, for `row:` lines.
    QPlainTextEdit* code = nullptr; ///< Current code block.
    QString section;               ///< Current section title (part of keys).

    QString key(const QString& label) const
    {
        QString k = label;
        k.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9]+")));
        return prefix + QLatin1Char('/') + section + QLatin1Char('/') + k.left(48);
    }

    QButtonGroup* radio_group(int indent)
    {
        if (!group || group_indent != indent)
        {
            group = new QButtonGroup(v);
            group_indent = indent;
        }
        return group;
    }

    /** @brief Builds one inline segment; returns nullptr for empty segments. */
    QWidget* segment(QString s, int indent, bool* is_radio)
    {
        s = s.trimmed();
        *is_radio = false;
        if (s.isEmpty())
        {
            return nullptr;
        }
        if (s.startsWith(QLatin1String("[x] ")) || s.startsWith(QLatin1String("[ ] ")))
        {
            auto* c = new QCheckBox(s.mid(4));
            c->setChecked(s[1] == QLatin1Char('x'));
            bind(c, key(s.mid(4)));
            return c;
        }
        if (s.startsWith(QLatin1String("(o) ")) || s.startsWith(QLatin1String("( ) ")))
        {
            auto* r = new QRadioButton(s.mid(4));
            r->setChecked(s[1] == QLatin1Char('o'));
            radio_group(indent)->addButton(r);
            bind(r, key(s.mid(4)));
            *is_radio = true;
            return r;
        }
        if (s.startsWith(QLatin1String("[[")) && s.endsWith(QLatin1String("]]")))
        {
            auto* e = new QLineEdit(s.mid(2, s.size() - 4));
            e->setMinimumWidth(160);
            bind(e, key(QStringLiteral("field") + QString::number(v->count())));
            return e;
        }
        if (s.startsWith(QLatin1Char('<')) && s.endsWith(QLatin1Char('>')))
        {
            auto* c = new QComboBox();
            int current = 0;
            const QStringList items = s.mid(1, s.size() - 2).split(QLatin1Char('|'));
            for (int i = 0; i < items.size(); ++i)
            {
                QString item = items[i];
                if (item.startsWith(QLatin1Char('*')))
                {
                    item = item.mid(1);
                    current = i;
                }
                // "Value~hint~" shows a grey hint after the value (e.g. "reference default").
                const int t = item.indexOf(QLatin1Char('~'));
                c->addItem(t > 0 ? item.left(t) + QStringLiteral("  ") + item.mid(t).remove(QLatin1Char('~')) : item);
            }
            c->setCurrentIndex(current);
            bind(c, key(QStringLiteral("combo") + QString::number(v->count())));
            return c;
        }
        if (s.startsWith(QLatin1Char('{')) && s.endsWith(QLatin1Char('}')))
        {
            auto* e = new QLineEdit(s.mid(1, s.size() - 2));
            e->setFixedWidth(56);
            bind(e, key(QStringLiteral("num") + QString::number(v->count())));
            return e;
        }
        if (s.startsWith(QLatin1Char('~')) && s.endsWith(QLatin1Char('~')))
        {
            auto* l = settings_ui::comment_label(s.mid(1, s.size() - 2));
            l->setWordWrap(false);
            return l;
        }
        if (s.startsWith(QLatin1Char('@')) && s.endsWith(QLatin1Char('@')))
        {
            auto* l = new QLabel(QStringLiteral("<a href=\"#\" style=\"color:#71A1FE;text-decoration:none\">%1</a>")
                                     .arg(s.mid(1, s.size() - 2).toHtmlEscaped()));
            l->setCursor(Qt::PointingHandCursor);
            return l;
        }
        if (s == QLatin1String("?"))
        {
            auto* b = new QLabel();
            on_theme_changed(b,
                             [b]() { b->setPixmap(settings_icons::icon(QStringLiteral("help"), 14).pixmap(14, 14)); });
            if (b->pixmap().isNull())
            {
                b->setText(QStringLiteral("ⓘ"));
                on_theme_changed(
                    b, [=]() { b->setStyleSheet(QStringLiteral("color:%1;").arg(get_palette().text_muted.name())); });
            }
            return b;
        }
        return new QLabel(s);
    }

    void add_row(const QString& line, int indent)
    {
        auto* h = new QHBoxLayout();
        h->setContentsMargins(indent * k_indent, 0, 0, 0);
        h->setSpacing(8);
        bool any_radio = false;
        const QStringList parts = line.split(k_sep);
        for (const QString& p : parts)
        {
            bool radio = false;
            if (QWidget* w = segment(p, indent, &radio))
            {
                h->addWidget(w);
                any_radio |= radio;
            }
        }
        h->addStretch();
        v->addLayout(h);
        if (!any_radio)
        {
            group = nullptr;
        }
    }

    void add_grid(const QString& line, int indent)
    {
        const int colon = line.indexOf(QLatin1Char(':'));
        const int columns = qMax(1, line.mid(5, colon - 5).trimmed().toInt());
        const QStringList cells = line.mid(colon + 1).split(k_sep);
        auto* g = new QGridLayout();
        g->setContentsMargins(indent * k_indent, 0, 0, 0);
        g->setHorizontalSpacing(24);
        g->setVerticalSpacing(4);
        const int rows = (static_cast<int>(cells.size()) + columns - 1) / columns;
        for (int i = 0; i < cells.size(); ++i)
        {
            bool radio = false;
            // Column-major like the reference check box grids.
            if (QWidget* w = segment(cells[i], indent, &radio))
            {
                g->addWidget(w, i % rows, i / rows);
            }
        }
        g->setColumnStretch(columns, 1);
        v->addLayout(g);
    }

    void add_table(const QString& line, int indent)
    {
        const QString body = line.mid(6);
        const int semi = body.indexOf(QLatin1Char(';'));
        const QStringList columns = (semi >= 0 ? body.left(semi) : body).split(k_sep, Qt::SkipEmptyParts);
        const QString empty = semi >= 0 ? body.mid(semi + 1).trimmed() : QString();
        auto* box = new QWidget();
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(indent * k_indent, 0, 0, 0);
        bv->setSpacing(0);
        auto* tools = new QHBoxLayout();
        tools->setSpacing(2);
        for (const QString& glyph : { QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("✎") })
        {
            auto* b = new QToolButton();
            b->setText(glyph);
            b->setAutoRaise(true);
            b->setFixedSize(24, 24);
            settings_icons::apply_glyph_icon(b);
            b->setEnabled(glyph == QLatin1String("+"));
            tools->addWidget(b);
        }
        tools->addStretch();
        bv->addLayout(tools);
        auto* t = new QTableWidget(0, qMax<int>(1, static_cast<int>(columns.size())));
        if (columns.isEmpty() || (columns.size() == 1 && columns[0].trimmed() == QLatin1String("-")))
        {
            t->horizontalHeader()->hide();
        }
        else
        {
            QStringList headers;
            for (const QString& c : columns)
            {
                headers << c.trimmed();
            }
            t->setHorizontalHeaderLabels(headers);
        }
        t->horizontalHeader()->setStretchLastSection(true);
        t->verticalHeader()->hide();
        t->setShowGrid(false);
        t->setMinimumHeight(110);
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        bv->addWidget(t);
        if (!empty.isEmpty())
        {
            auto* placeholder = settings_ui::comment_label(empty, t->viewport());
            placeholder->setAlignment(Qt::AlignCenter);
            placeholder->setWordWrap(false);
            auto* overlay = new QVBoxLayout(t->viewport());
            overlay->addWidget(placeholder, 0, Qt::AlignCenter);
            t->setProperty("ts_empty_label", QVariant::fromValue<QObject*>(placeholder));
        }
        v->addWidget(box);
        table = t;
    }

    void add_table_row(const QString& line)
    {
        if (!table)
        {
            return;
        }
        const QStringList cells = line.mid(4).split(k_sep);
        const int r = table->rowCount();
        table->insertRow(r);
        for (int c = 0; c < cells.size() && c < table->columnCount(); ++c)
        {
            table->setItem(r, c, new QTableWidgetItem(cells[c].trimmed()));
        }
        if (auto* placeholder = qobject_cast<QWidget*>(table->property("ts_empty_label").value<QObject*>()))
        {
            placeholder->hide();
        }
    }

    void add_code(const QString& text, int indent)
    {
        if (!code)
        {
            code = new QPlainTextEdit();
            code->setReadOnly(true);
            code->setLineWrapMode(QPlainTextEdit::NoWrap);
            code->setFont(editor_font());
            code->setMinimumHeight(120);
            auto* holder = new QWidget();
            auto* hv = new QVBoxLayout(holder);
            hv->setContentsMargins(indent * k_indent, 0, 0, 0);
            hv->addWidget(code);
            v->addWidget(holder);
            code->setPlainText(text);
            return;
        }
        code->appendPlainText(text);
    }

    void line(const QString& raw)
    {
        if (raw.trimmed().isEmpty())
        {
            return;
        }
        int spaces = 0;
        while (spaces < raw.size() && raw[spaces] == QLatin1Char(' '))
        {
            ++spaces;
        }
        const int indent = spaces / 2;
        const QString s = raw.mid(spaces);
        if (!s.startsWith(QLatin1String("code:")))
        {
            code = nullptr;
        }
        if (s.startsWith(QLatin1String("## ")))
        {
            section = s.mid(3).trimmed();
            // Rows of a titled section are indented one level (reference layout).
            QWidget* sep = settings_ui::titled_separator(section);
            sep->setContentsMargins(indent * k_indent, 0, 0, 0);
            root->addWidget(sep);
            auto* inner = new QVBoxLayout();
            inner->setContentsMargins((indent + 1) * k_indent, 0, 0, 0);
            inner->setSpacing(root->spacing());
            root->addLayout(inner);
            v = inner;
            group = nullptr;
            return;
        }
        if (s.startsWith(QLatin1String("text: ")))
        {
            auto* l = new QLabel(s.mid(6));
            l->setWordWrap(true);
            l->setContentsMargins(indent * k_indent, 0, 0, 0);
            l->setOpenExternalLinks(false);
            v->addWidget(l);
            group = nullptr;
            return;
        }
        if (s.startsWith(QLatin1String("center: ")))
        {
            // Centered group title between two lines (Gutter Icons, Inspections-style lists).
            auto* h = new QHBoxLayout();
            h->setContentsMargins(indent * k_indent, 6, 0, 2);
            h->setSpacing(8);
            const QString line_css = QStringLiteral("background: %1;").arg(get_palette().separator.name());
            auto* left = new QFrame();
            left->setFixedHeight(1);
            left->setStyleSheet(line_css);
            auto* right = new QFrame();
            right->setFixedHeight(1);
            right->setStyleSheet(line_css);
            auto* title = settings_ui::comment_label(s.mid(8));
            title->setWordWrap(false);
            h->addWidget(left, 1, Qt::AlignVCenter);
            h->addWidget(title);
            h->addWidget(right, 1, Qt::AlignVCenter);
            v->addLayout(h);
            section = s.mid(8);
            group = nullptr;
            return;
        }
        if (s.startsWith(QLatin1String("-- ")))
        {
            v->addWidget(settings_ui::comment_label(s.mid(3), nullptr, indent * k_indent));
            return;
        }
        if (s.startsWith(QLatin1String("grid ")))
        {
            add_grid(s, indent);
            group = nullptr;
            return;
        }
        if (s.startsWith(QLatin1String("table:")))
        {
            add_table(s, indent);
            group = nullptr;
            return;
        }
        if (s.startsWith(QLatin1String("row:")))
        {
            add_table_row(s);
            return;
        }
        if (s.startsWith(QLatin1String("code:")))
        {
            add_code(s.mid(s.size() > 5 && s[5] == QLatin1Char(' ') ? 6 : 5), indent);
            return;
        }
        add_row(s, indent);
    }
};

} // namespace

QWidget* build(const QString& spec, const QString& key_prefix, const binder_t& bind)
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 8, 16, 16);
    v->setSpacing(6);
    builder_t b;
    b.v = v;
    b.root = v;
    b.prefix = key_prefix;
    b.bind = bind;
    for (const QString& line : spec.split(QLatin1Char('\n')))
    {
        b.line(line);
    }
    v->setAlignment(Qt::AlignTop);
    return w;
}

} // namespace ts_ide::spec_page
