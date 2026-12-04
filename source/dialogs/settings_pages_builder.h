/**
 * @file dialogs/settings_pages_builder.h
 * @brief Private helper: builds IDE-style settings pages row by row (labels exactly as captured from reference).
 */
#pragma once

#include "core/theme.h"
#include "dialogs/settings_ui.h"
#include "settings_pages_binder.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <initializer_list>

namespace ts_ide::settings_pages
{

/**
 * @brief Row-oriented page builder bound to a c_settings_binder.
 *
 * Indent levels follow reference: 0 = page edge, 1 = section content / dependent option (24 px), 2 = nested.
 * Every widget that holds a value is bound to a QSettings key so Apply / Revert / change detection work.
 */
class c_page_builder
{
public:
    static constexpr int k_step = 24; ///< Indent step (px).

    explicit c_page_builder(const binder_ptr& binder) : m_binder(binder)
    {
        m_page = new QWidget();
        m_v = new QVBoxLayout(m_page);
        m_v->setContentsMargins(0, 0, 0, 0);
        m_v->setSpacing(6);
    }

    QWidget* page() const { return m_page; }
    QVBoxLayout* layout() const { return m_v; }
    const binder_ptr& binder() const { return m_binder; }

    /** @brief Titled separator ("Commit ─────"). */
    QWidget* section(const QString& title)
    {
        m_v->addSpacing(10);
        QWidget* sep = settings_ui::titled_separator(title, m_page);
        sep->setProperty("ts_section", true);
        m_v->addWidget(sep);
        return sep;
    }

    /** @brief Plain text line (label or description). */
    QLabel* text(const QString& text, int level = 0, bool rich = false)
    {
        auto* label = new QLabel(text, m_page);
        label->setWordWrap(true);
        if (rich)
        {
            label->setTextFormat(Qt::RichText);
            label->setOpenExternalLinks(true);
        }
        add_row(label, level);
        return label;
    }

    /** @brief Grey comment text. */
    QLabel* comment(const QString& text, int level = 0)
    {
        QLabel* label = settings_ui::comment_label(text, m_page, level * k_step);
        label->setOpenExternalLinks(true);
        m_v->addWidget(label);
        return label;
    }

    /** @brief Check box with optional grey comment below and optional link/extra widgets after it. */
    QCheckBox* check(const QString& text, const QString& key, bool fallback, int level = 0,
                     const QString& comment_text = {}, std::initializer_list<QWidget*> after = {})
    {
        auto* row = new QWidget(m_page);
        row->setProperty("ts_setting_row", true);
        auto* v = new QVBoxLayout(row);
        v->setContentsMargins(level * k_step, 0, 0, 0);
        v->setSpacing(2);
        auto* h = new QHBoxLayout();
        h->setSpacing(8);
        auto* box = m_binder->check(new QCheckBox(text, row), key, fallback);
        h->addWidget(box);
        for (QWidget* w : after)
        {
            w->setParent(row);
            h->addWidget(w);
        }
        h->addStretch(1);
        v->addLayout(h);
        if (!comment_text.isEmpty())
        {
            QLabel* c = settings_ui::comment_label(comment_text, row, settings_ui::k_checkbox_indent);
            c->setOpenExternalLinks(true);
            v->addWidget(c);
        }
        m_v->addWidget(row);
        return box;
    }

    /** @brief "Label: [combo]" row (first item = default unless given). */
    QComboBox* combo(const QString& label, const QStringList& items, const QString& key, int level = 0,
                     const QString& fallback = {}, const QString& comment_text = {})
    {
        auto* combo = new QComboBox(m_page);
        combo->addItems(items);
        m_binder->combo(combo, key, fallback.isEmpty() ? items.value(0) : fallback);
        line(label, { combo }, level);
        if (!comment_text.isEmpty())
        {
            comment(comment_text, level);
        }
        return combo;
    }

    /** @brief "Label: ◉ a ◯ b" radio row; fallback is the index of the default choice. */
    std::vector<QRadioButton*> radios(const QString& label, const QStringList& choices, const QString& key,
                                      int fallback, int level = 0, bool vertical = false)
    {
        std::vector<QRadioButton*> buttons;
        for (const QString& choice : choices)
        {
            buttons.push_back(new QRadioButton(choice, m_page));
        }
        m_binder->radios(buttons, key, fallback);
        if (vertical)
        {
            if (!label.isEmpty())
            {
                text(label, level);
            }
            for (QRadioButton* b : buttons)
            {
                add_row(b, level + 1);
            }
        }
        else
        {
            auto* row = new QWidget(m_page);
            row->setProperty("ts_setting_row", true);
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(level * k_step, 0, 0, 0);
            h->setSpacing(16);
            if (!label.isEmpty())
            {
                h->addWidget(new QLabel(label, row));
            }
            for (QRadioButton* b : buttons)
            {
                b->setParent(row);
                h->addWidget(b);
            }
            h->addStretch(1);
            m_v->addWidget(row);
        }
        return buttons;
    }

    /** @brief "Label: [number] suffix" row. */
    QSpinBox* number(const QString& label, const QString& key, int fallback, const QString& suffix = {}, int level = 0,
                     int minimum = 0, int maximum = 1000000)
    {
        auto* spin = new QSpinBox(m_page);
        spin->setRange(minimum, maximum);
        spin->setFixedWidth(80);
        m_binder->number(spin, key, fallback);
        QList<QWidget*> widgets { spin };
        if (!suffix.isEmpty())
        {
            widgets << new QLabel(suffix, m_page);
        }
        line(label, widgets, level);
        return spin;
    }

    /** @brief Check box followed by a number field and a suffix ("Limit history to [1000] rows"). */
    QSpinBox* check_number(const QString& text, const QString& check_key, bool check_fallback, const QString& key,
                           int fallback, const QString& suffix, int level = 0, const QString& comment_text = {})
    {
        auto* spin = new QSpinBox(m_page);
        spin->setRange(0, 1000000);
        spin->setFixedWidth(80);
        m_binder->number(spin, key, fallback);
        auto* suffix_label = new QLabel(suffix, m_page);
        QCheckBox* box = check(text, check_key, check_fallback, level, comment_text, { spin, suffix_label });
        const auto sync = [box, spin]() { spin->setEnabled(box->isChecked()); };
        sync();
        QObject::connect(box, &QCheckBox::toggled, spin, sync);
        return spin;
    }

    /** @brief "Label: [text field]" row. */
    QLineEdit* field(const QString& label, const QString& key, const QString& fallback = {}, int level = 0,
                     const QString& comment_text = {}, int width = 0)
    {
        auto* edit = new QLineEdit(m_page);
        m_binder->text(edit, key, fallback);
        if (width > 0)
        {
            edit->setFixedWidth(width);
        }
        line(label, { edit }, level, width <= 0);
        if (!comment_text.isEmpty())
        {
            comment(comment_text, level);
        }
        return edit;
    }

    /** @brief Push button row (optionally followed by grey text). */
    QPushButton* button(const QString& text, int level = 0, const QString& note = {})
    {
        auto* b = new QPushButton(text, m_page);
        QList<QWidget*> widgets { b };
        if (!note.isEmpty())
        {
            auto* n = new QLabel(note, m_page);
            on_theme_changed(n, [=]()
                             { n->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
            widgets << n;
        }
        line(QString(), widgets, level);
        return b;
    }

    /** @brief Link-styled label (opens url if given). */
    QLabel* link(const QString& text, const QString& url = {})
    {
        auto* l = new QLabel(m_page);
        on_theme_changed(l,
                         [=]()
                         {
                             l->setText(
                                 QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none;\">%3</a>")
                                     .arg(url.isEmpty() ? QStringLiteral("#") : url, get_palette().link.name(),
                                          text.toHtmlEscaped()));
                         });
        l->setOpenExternalLinks(!url.isEmpty());
        return l;
    }

    /** @brief Bordered table / list with an optional toolbar and an empty-state text. */
    QTreeWidget* table(const QStringList& headers, const QString& empty_text = {}, const QStringList& toolbar = {},
                       int level = 0, int height = 0)
    {
        if (!toolbar.isEmpty())
        {
            auto* bar = new QWidget(m_page);
            auto* h = new QHBoxLayout(bar);
            h->setContentsMargins(level * k_step, 0, 0, 0);
            h->setSpacing(2);
            for (const QString& glyph : toolbar)
            {
                auto* b = new QToolButton(bar);
                b->setText(glyph);
                b->setAutoRaise(true);
                b->setFixedSize(24, 24);
                h->addWidget(b);
            }
            h->addStretch(1);
            m_v->addWidget(bar);
        }
        auto* tree = new QTreeWidget(m_page);
        tree->setColumnCount(qMax(1, static_cast<int>(headers.size())));
        tree->setHeaderLabels(headers);
        tree->setHeaderHidden(headers.isEmpty() || (headers.size() == 1 && headers.front().isEmpty()));
        tree->setRootIsDecorated(false);
        tree->header()->setStretchLastSection(true);
        if (height > 0)
        {
            tree->setFixedHeight(height);
        }
        if (!empty_text.isEmpty())
        {
            auto* hint = new QLabel(empty_text, tree->viewport());
            on_theme_changed(
                hint,
                [=]()
                {
                    hint->setStyleSheet(
                        QStringLiteral("color: %1; background: transparent;").arg(get_palette().text_muted.name()));
                });
            hint->setAlignment(Qt::AlignCenter);
            hint->setAttribute(Qt::WA_TransparentForMouseEvents);
            auto place = [hint, tree]() { hint->setGeometry(tree->viewport()->rect()); };
            place();
            QObject::connect(tree->model(), &QAbstractItemModel::rowsInserted, hint, [hint]() { hint->hide(); });
            tree->viewport()->installEventFilter(new c_resize_relay(tree->viewport(), place));
        }
        if (level > 0)
        {
            auto* wrap = new QWidget(m_page);
            auto* h = new QHBoxLayout(wrap);
            h->setContentsMargins(level * k_step, 0, 0, 0);
            h->addWidget(tree);
            m_v->addWidget(wrap, height > 0 ? 0 : 1);
        }
        else
        {
            m_v->addWidget(tree, height > 0 ? 0 : 1);
        }
        return tree;
    }

    /** @brief "Label: widgets…" row at an indent level. */
    QWidget* line(const QString& label, const QList<QWidget*>& widgets, int level = 0, bool stretch = true)
    {
        auto* row = new QWidget(m_page);
        row->setProperty("ts_setting_row", true);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(level * k_step, 0, 0, 0);
        h->setSpacing(8);
        if (!label.isEmpty())
        {
            h->addWidget(new QLabel(label, row));
        }
        for (QWidget* w : widgets)
        {
            w->setParent(row);
            h->addWidget(w, stretch ? 0 : 1);
        }
        if (stretch)
        {
            h->addStretch(1);
        }
        m_v->addWidget(row);
        return row;
    }

    /** @brief Ends the page (pushes content to the top). */
    QWidget* finish()
    {
        m_v->addStretch(1);
        return m_page;
    }

private:
    /** @brief Calls a function whenever the watched widget is resized. */
    class c_resize_relay : public QObject
    {
    public:
        c_resize_relay(QObject* parent, std::function<void()> fn) : QObject(parent), m_fn(std::move(fn)) {}

    protected:
        bool eventFilter(QObject*, QEvent* event) override
        {
            if (event->type() == QEvent::Resize)
            {
                m_fn();
            }
            return false;
        }

    private:
        std::function<void()> m_fn;
    };

    void add_row(QWidget* widget, int level)
    {
        if (level <= 0)
        {
            m_v->addWidget(widget);
            return;
        }
        auto* row = new QWidget(m_page);
        row->setProperty("ts_setting_row", true);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(level * k_step, 0, 0, 0);
        widget->setParent(row);
        h->addWidget(widget, 1);
        m_v->addWidget(row);
    }

    binder_ptr m_binder;
    QWidget* m_page = nullptr;
    QVBoxLayout* m_v = nullptr;
};

/** @brief Page options wired to a builder's binder. */
inline settings_page_options_t builder_options(const c_page_builder& b, bool project_level, QStringList keywords = {},
                                               const QString& description = {})
{
    settings_page_options_t o;
    o.project_level = project_level;
    o.keywords = std::move(keywords);
    o.description = description;
    bind_options(o, b.binder());
    return o;
}

} // namespace ts_ide::settings_pages
