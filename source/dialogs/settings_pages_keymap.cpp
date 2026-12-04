/**
 * @file dialogs/settings_pages_keymap.cpp
 * @brief Settings › Keymap: action tree with keycap badges, search, find-by-shortcut and shortcut editing.
 */
#include "core/icon_painter.h"
#include "core/menu_model.h"
#include "core/theme.h"
#include "core/user_prefs.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_ui.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>

namespace ts_ide::settings_pages
{

namespace
{

enum e_role
{
    role_id = Qt::UserRole + 1, ///< Action id (empty for folders / separators).
    role_default,               ///< Default shortcut from the menu model.
    role_separator,             ///< Row is a separator line.
    role_folder                 ///< Row is a folder.
};

/** @brief Working copy of the keymap edited by the page. */
struct keymap_state_t
{
    QHash<QString, QStringList> overrides; ///< id → shortcuts.
    QHash<QString, QString> defaults;      ///< id → default shortcut.
    QHash<QString, QString> names;         ///< id → display name.

    QStringList shortcuts(const QString& id) const
    {
        const auto it = overrides.constFind(id);
        if (it != overrides.constEnd())
        {
            return it.value();
        }
        const QString d = defaults.value(id);
        return d.isEmpty() ? QStringList() : d.split(QLatin1Char('|'));
    }
};

/** @brief Paints shortcuts right-aligned as keycap badges and separator rows as lines. */
class c_keymap_delegate : public QStyledItemDelegate
{
public:
    c_keymap_delegate(const keymap_state_t* state, QObject* parent) : QStyledItemDelegate(parent), m_state(state) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        if (index.data(role_separator).toBool())
        {
            return QSize(s.width(), 9);
        }
        s.setHeight(22);
        return s;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        if (index.data(role_separator).toBool())
        {
            painter->save();
            painter->setPen(pal.separator);
            const int y = option.rect.center().y();
            painter->drawLine(option.rect.left() - 20, y, option.rect.right(), y);
            painter->restore();
            return;
        }
        QStyleOptionViewItem opt = option;
        const QString id = index.data(role_id).toString();
        const QStringList keys = id.isEmpty() ? QStringList() : m_state->shortcuts(id);
        // Reserve space for the badges so long names elide before them.
        int badges_width = 0;
        QFont badge_font = opt.font;
        badge_font.setPixelSize(qMax(10, opt.font.pixelSize() > 0 ? opt.font.pixelSize() - 1 : 11));
        const QFontMetrics fm(badge_font);
        for (const QString& sc : keys)
        {
            for (const QString& key : split_keys(sc))
            {
                badges_width += fm.horizontalAdvance(key) + 10 + 3;
            }
            badges_width += 10;
        }
        opt.rect.setRight(opt.rect.right() - badges_width);
        QStyledItemDelegate::paint(painter, opt, index);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setFont(badge_font);
        int x = option.rect.right() - 6;
        for (int s = keys.size() - 1; s >= 0; --s)
        {
            const QStringList parts = split_keys(keys[s]);
            for (int k = parts.size() - 1; k >= 0; --k)
            {
                const int w = fm.horizontalAdvance(parts[k]) + 10;
                const QRectF r(x - w, option.rect.center().y() - 9, w, 18);
                QPainterPath path;
                path.addRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
                painter->fillPath(path, QColor(0x2b, 0x2d, 0x30));
                painter->setPen(QColor(0x4e, 0x51, 0x57));
                painter->drawPath(path);
                painter->setPen(pal.text);
                painter->drawText(r, Qt::AlignCenter, parts[k]);
                x -= w + 3;
            }
            x -= 10;
        }
        painter->restore();
    }

    static QStringList split_keys(const QString& shortcut)
    {
        // "Ctrl+Shift+F10, Ctrl+K" → strokes are joined by ", "; '+' as a key is kept.
        QStringList out;
        const QStringList strokes = shortcut.split(QStringLiteral(", "));
        for (int i = 0; i < strokes.size(); ++i)
        {
            QString stroke = strokes[i];
            QStringList keys;
            if (stroke.endsWith(QStringLiteral("++")))
            {
                keys = stroke.left(stroke.size() - 2).split(QLatin1Char('+'));
                keys << QStringLiteral("+");
            }
            else
            {
                keys = stroke.split(QLatin1Char('+'));
            }
            for (QString& key : keys)
            {
                if (key == QLatin1String("Return"))
                {
                    key = QStringLiteral("Enter");
                }
                if (key == QLatin1String("Esc"))
                {
                    key = QStringLiteral("Escape");
                }
            }
            out << keys;
            if (i + 1 < strokes.size())
            {
                out << QStringLiteral(",");
            }
        }
        return out;
    }

private:
    const keymap_state_t* m_state;
};

/** @brief "Keyboard Shortcut" dialog: first / second stroke capture plus live conflict list. */
class c_shortcut_dialog : public QDialog
{
public:
    c_shortcut_dialog(const QString& action_name, const keymap_state_t& state, const QString& id, QWidget* parent)
        : QDialog(parent), m_state(state), m_id(id)
    {
        setWindowTitle(tr("Keyboard Shortcut"));
        setMinimumWidth(420);
        auto* v = new QVBoxLayout(this);
        auto* title = new QLabel(action_name, this);
        QFont f = title->font();
        f.setBold(true);
        title->setFont(f);
        v->addWidget(title);
        auto* form = settings_ui::form_layout();
        m_first = new QKeySequenceEdit(this);
        m_first->setMaximumSequenceLength(1);
        form->addRow(tr("First stroke:"), m_first);
        m_use_second = new QCheckBox(tr("Second stroke:"), this);
        m_second = new QKeySequenceEdit(this);
        m_second->setMaximumSequenceLength(1);
        m_second->setEnabled(false);
        form->addRow(m_use_second, m_second);
        v->addLayout(form);
        m_conflicts = new QLabel(this);
        m_conflicts->setWordWrap(true);
        m_conflicts->setTextFormat(Qt::RichText);
        v->addWidget(m_conflicts);
        v->addStretch(1);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        v->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(m_use_second, &QCheckBox::toggled, m_second, &QWidget::setEnabled);
        connect(m_use_second, &QCheckBox::toggled, this, [this]() { update_conflicts(); });
        connect(m_first, &QKeySequenceEdit::keySequenceChanged, this, [this]() { update_conflicts(); });
        connect(m_second, &QKeySequenceEdit::keySequenceChanged, this, [this]() { update_conflicts(); });
        m_first->setFocus();
        update_conflicts();
    }

    QString shortcut() const
    {
        QString s = m_first->keySequence().toString(QKeySequence::PortableText);
        if (!s.isEmpty() && m_use_second->isChecked() && !m_second->keySequence().isEmpty())
        {
            s += QStringLiteral(", ") + m_second->keySequence().toString(QKeySequence::PortableText);
        }
        return s;
    }

    QStringList conflicts() const
    {
        QStringList ids;
        const QString sc = shortcut();
        if (sc.isEmpty())
        {
            return ids;
        }
        for (auto it = m_state.names.begin(); it != m_state.names.end(); ++it)
        {
            if (it.key() != m_id && m_state.shortcuts(it.key()).contains(sc))
            {
                ids << it.key();
            }
        }
        return ids;
    }

private:
    void update_conflicts()
    {
        const QStringList ids = conflicts();
        if (ids.isEmpty())
        {
            m_conflicts->setText(shortcut().isEmpty() ? QString()
                                                      : QStringLiteral("<span style='color:%1'>%2</span>")
                                                            .arg(get_palette().text_muted.name(), tr("No conflicts")));
            return;
        }
        QString html =
            QStringLiteral("<span style='color:#e06c75'>%1</span><ul style='margin:4px 0'>").arg(tr("Conflicts:"));
        for (const QString& id : ids)
        {
            html += QStringLiteral("<li>%1</li>").arg(m_state.names.value(id).toHtmlEscaped());
        }
        m_conflicts->setText(html + QStringLiteral("</ul>"));
    }

    const keymap_state_t& m_state;
    QString m_id;
    QKeySequenceEdit* m_first = nullptr;
    QKeySequenceEdit* m_second = nullptr;
    QCheckBox* m_use_second = nullptr;
    QLabel* m_conflicts = nullptr;
};

} // namespace

void register_keymap_page(c_settings_dialog* dialog)
{
    const palette_t& pal = get_palette();
    auto* state = new keymap_state_t();
    state->overrides = keymap::overrides();

    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);

    // Row: keymap combo + gear + "Based on" note.
    auto* top = new QHBoxLayout();
    auto* combo = new QComboBox(page);
    combo->addItems({ QStringLiteral("Windows"), QStringLiteral("macOS"), QStringLiteral("Default for XWin"),
                      QStringLiteral("Default for GNOME"), QStringLiteral("Default for KDE"), QStringLiteral("Eclipse"),
                      QStringLiteral("Emacs"), QStringLiteral("NetBeans 6.5"), QStringLiteral("Sublime Text"),
                      QStringLiteral("Visual Studio"), QStringLiteral("VSCode") });
    combo->setCurrentText(keymap::active_keymap());
    combo->setMinimumWidth(190);
    top->addWidget(combo);
    auto* gear = new QToolButton(page);
    gear->setIcon(c_icon_painter::make_icon(e_icon::gear));
    gear->setAutoRaise(true);
    gear->setPopupMode(QToolButton::InstantPopup);
    top->addWidget(gear);
    auto* based = new QLabel(page);
    on_theme_changed(based,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         based->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    top->addWidget(based);
    top->addStretch(1);
    v->addLayout(top);

    auto* more = new QLabel(page);
    on_theme_changed(
        more,
        [=]()
        {
            more->setText(QStringLiteral("<a href='plugins' style='color:%1;text-decoration:none'>%2</a>")
                              .arg(get_palette().link.name(), QObject::tr("Get more keymaps in Settings | Plugins")));
        });
    QObject::connect(more, &QLabel::linkActivated, page, [dialog]() { dialog->select_page(QObject::tr("Plugins")); });
    v->addWidget(more);

    auto* line = new QFrame(page);
    line->setFixedHeight(1);
    on_theme_changed(line,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         line->setStyleSheet(QStringLiteral("background: %1;").arg(pal.separator.name()));
                     });
    v->addWidget(line);

    // Toolbar: expand / collapse / edit · search · find by shortcut.
    auto* bar = new QHBoxLayout();
    auto tool = [page](e_icon icon, const QString& tip)
    {
        auto* b = new QToolButton(page);
        b->setIcon(c_icon_painter::make_icon(icon));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    QToolButton* expand = tool(e_icon::expand_all, QObject::tr("Expand All"));
    QToolButton* collapse = tool(e_icon::collapse_all, QObject::tr("Collapse All"));
    QToolButton* edit = tool(e_icon::edit, QObject::tr("Edit Shortcut"));
    bar->addWidget(expand);
    bar->addWidget(collapse);
    bar->addWidget(edit);
    bar->addStretch(1);
    auto* search = new QLineEdit(page);
    search->setClearButtonEnabled(true);
    search->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    search->setFixedWidth(280);
    bar->addWidget(search);
    QToolButton* by_shortcut = tool(e_icon::search, QObject::tr("Find Actions by Shortcut"));
    by_shortcut->setCheckable(true);
    bar->addWidget(by_shortcut);
    v->addLayout(bar);

    // Shortcut filter row (shown while "Find Actions by Shortcut" is on).
    auto* filter_row = new QWidget(page);
    auto* fr = new QHBoxLayout(filter_row);
    fr->setContentsMargins(0, 0, 0, 0);
    fr->addWidget(new QLabel(QObject::tr("Shortcut:"), filter_row));
    auto* filter_keys = new QKeySequenceEdit(filter_row);
    filter_keys->setMaximumSequenceLength(1);
    fr->addWidget(filter_keys, 1);
    filter_row->hide();
    v->addWidget(filter_row);

    auto* tree = new QTreeWidget(page);
    tree->setHeaderHidden(true);
    tree->setUniformRowHeights(false);
    tree->setIndentation(20);
    tree->setItemDelegate(new c_keymap_delegate(state, tree));
    on_theme_changed(tree,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         tree->setStyleSheet(
                             QStringLiteral("QTreeWidget { border: 1px solid %1; }").arg(pal.separator.name()));
                     });
    v->addWidget(tree, 1);

    // --- Populate ---
    const QIcon folder_icon = c_icon_painter::make_icon(e_icon::folder);
    auto add_folder = [&](QTreeWidgetItem* parent, const QString& title)
    {
        auto* item = parent ? new QTreeWidgetItem(parent, { title }) : new QTreeWidgetItem(tree, { title });
        item->setIcon(0, folder_icon);
        item->setData(0, role_folder, true);
        return item;
    };
    std::function<void(QTreeWidgetItem*, const std::vector<menu_entry_t>&)> add_entries =
        [&](QTreeWidgetItem* parent, const std::vector<menu_entry_t>& entries)
    {
        bool last_was_separator = true;
        for (const menu_entry_t& entry : entries)
        {
            if (entry.text.isEmpty())
            {
                if (!last_was_separator)
                {
                    auto* sep = new QTreeWidgetItem(parent);
                    sep->setData(0, role_separator, true);
                    sep->setFlags(Qt::NoItemFlags);
                    last_was_separator = true;
                }
                continue;
            }
            last_was_separator = false;
            QString label = entry.text;
            label.remove(QLatin1Char('&'));
            if (!entry.children.empty())
            {
                add_entries(add_folder(parent, label), entry.children);
                continue;
            }
            auto* item = new QTreeWidgetItem(parent, { label });
            if (entry.icon != e_icon::none)
            {
                item->setIcon(0, c_icon_painter::make_icon(entry.icon));
            }
            item->setData(0, role_id, entry.id);
            item->setData(0, role_default, entry.shortcut);
            if (!entry.id.isEmpty())
            {
                if (!state->defaults.contains(entry.id) || state->defaults.value(entry.id).isEmpty())
                {
                    state->defaults.insert(entry.id, entry.shortcut);
                }
                state->names.insert(entry.id, label);
            }
        }
        // Drop a trailing separator.
        if (parent->childCount() > 0 && parent->child(parent->childCount() - 1)->data(0, role_separator).toBool())
        {
            delete parent->takeChild(parent->childCount() - 1);
        }
    };
    add_entries(add_folder(nullptr, QObject::tr("Editor Actions")), editor_context_menu());
    QTreeWidgetItem* main_menu = add_folder(nullptr, QObject::tr("Main Menu"));
    for (const top_menu_t& menu_top : main_menus())
    {
        QString title = menu_top.title;
        title.remove(QLatin1Char('&'));
        add_entries(add_folder(main_menu, title), menu_top.entries);
    }
    // Tool Windows: the "view.*" actions bound to Alt+digit.
    QTreeWidgetItem* tool_windows = add_folder(nullptr, QObject::tr("Tool Windows"));
    std::function<void(const std::vector<menu_entry_t>&)> collect_tools = [&](const std::vector<menu_entry_t>& entries)
    {
        for (const menu_entry_t& e : entries)
        {
            if (!e.children.empty())
            {
                collect_tools(e.children);
            }
            else if (e.id.startsWith(QLatin1String("view.")) && e.shortcut.startsWith(QLatin1String("Alt+")))
            {
                QString label = e.text;
                label.remove(QLatin1Char('&'));
                auto* item = new QTreeWidgetItem(tool_windows, { label });
                item->setData(0, role_id, e.id);
                item->setData(0, role_default, e.shortcut);
                if (e.icon != e_icon::none)
                {
                    item->setIcon(0, c_icon_painter::make_icon(e.icon));
                }
            }
        }
    };
    for (const top_menu_t& menu_top : main_menus())
    {
        collect_tools(menu_top.entries);
    }
    QTreeWidgetItem* external = add_folder(nullptr, QObject::tr("External Tools"));
    for (const external_tool_t& t : external_tools::load())
    {
        const QString id = QStringLiteral("external_tool:") + t.name;
        auto* item = new QTreeWidgetItem(external, { t.name });
        item->setData(0, role_id, id);
        state->names.insert(id, t.name);
    }
    QTreeWidgetItem* vcs = add_folder(nullptr, QObject::tr("Version Control Systems"));
    for (const top_menu_t& menu_top : main_menus())
    {
        if (menu_top.title.contains(QLatin1String("Git")))
        {
            add_entries(vcs, menu_top.entries);
        }
    }
    // TODO: only "Editor Actions" and "Main Menu" were visible in the reference capture; the root folders below follow
    // the reference keymap structure but were not verified.
    add_folder(nullptr, QObject::tr("External Build Systems"));
    add_folder(nullptr, QObject::tr("Macros"));
    add_folder(nullptr, QObject::tr("Quick Lists"));
    add_folder(nullptr, QObject::tr("Plugins"));
    add_entries(add_folder(nullptr, QObject::tr("Other")), gear_menu());

    // --- Visual state (modified = blue text, folders inherit) ---
    auto refresh = [tree, state, based, combo, pal]()
    {
        std::function<bool(QTreeWidgetItem*)> walk = [&](QTreeWidgetItem* item) -> bool
        {
            bool modified = false;
            const QString id = item->data(0, role_id).toString();
            if (!id.isEmpty())
            {
                const QString def = item->data(0, role_default).toString();
                const QStringList cur = state->shortcuts(id);
                modified = cur != (def.isEmpty() ? QStringList() : def.split(QLatin1Char('|')));
            }
            for (int i = 0; i < item->childCount(); ++i)
            {
                modified |= walk(item->child(i));
            }
            set_themed_foreground(item, 0, modified ? &palette_t::link : &palette_t::text);
            return modified;
        };
        bool any = false;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            any |= walk(tree->topLevelItem(i));
        }
        based->setText(any ? QObject::tr("Based on %1 keymap").arg(combo->currentText()) : QString());
        tree->viewport()->update();
    };
    refresh();

    // --- Filtering ---
    auto apply_filter = [tree, search, by_shortcut, filter_keys, state]()
    {
        const QString text = search->text().trimmed();
        const QString keys =
            by_shortcut->isChecked() ? filter_keys->keySequence().toString(QKeySequence::PortableText) : QString();
        const bool filtering = !text.isEmpty() || !keys.isEmpty();
        std::function<bool(QTreeWidgetItem*)> walk = [&](QTreeWidgetItem* item) -> bool
        {
            bool visible = false;
            if (item->data(0, role_separator).toBool())
            {
                item->setHidden(filtering);
                return false;
            }
            for (int i = 0; i < item->childCount(); ++i)
            {
                visible |= walk(item->child(i));
            }
            const QString id = item->data(0, role_id).toString();
            if (!id.isEmpty())
            {
                const bool name_ok = text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive);
                bool keys_ok = keys.isEmpty();
                for (const QString& sc : state->shortcuts(id))
                {
                    keys_ok |= sc.startsWith(keys, Qt::CaseInsensitive);
                }
                visible = name_ok && keys_ok;
            }
            item->setHidden(filtering && !visible);
            if (filtering && visible && item->childCount() > 0)
            {
                item->setExpanded(true);
            }
            return visible;
        };
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            walk(tree->topLevelItem(i));
        }
    };
    QObject::connect(search, &QLineEdit::textChanged, page, apply_filter);
    QObject::connect(filter_keys, &QKeySequenceEdit::keySequenceChanged, page, apply_filter);
    QObject::connect(by_shortcut, &QToolButton::toggled, page,
                     [filter_row, filter_keys, apply_filter](bool on)
                     {
                         filter_row->setVisible(on);
                         if (on)
                         {
                             filter_keys->setFocus();
                         }
                         else
                         {
                             filter_keys->clear();
                         }
                         apply_filter();
                     });
    QObject::connect(expand, &QToolButton::clicked, tree, &QTreeWidget::expandAll);
    QObject::connect(collapse, &QToolButton::clicked, tree, &QTreeWidget::collapseAll);

    // --- Editing (double-click / Enter / edit button / right-click) ---
    auto edit_menu = [tree, state, refresh, page](QTreeWidgetItem* item, const QPoint& global)
    {
        if (!item)
        {
            return;
        }
        const QString id = item->data(0, role_id).toString();
        if (id.isEmpty())
        {
            return;
        }
        QMenu menu(tree);
        QAction* add = menu.addAction(QObject::tr("Add Keyboard Shortcut"));
        menu.addAction(QObject::tr("Add Mouse Shortcut"))->setEnabled(false);
        menu.addAction(QObject::tr("Add Abbreviation"))->setEnabled(false);
        menu.addSeparator();
        const QStringList current = state->shortcuts(id);
        QList<QPair<QAction*, QString>> removes;
        for (const QString& sc : current)
        {
            removes.append({ menu.addAction(QObject::tr("Remove %1").arg(sc)), sc });
        }
        QAction* reset = nullptr;
        if (state->overrides.contains(id))
        {
            reset = menu.addAction(QObject::tr("Reset Shortcuts"));
        }
        QAction* chosen = menu.exec(global);
        if (!chosen)
        {
            return;
        }
        if (chosen == add)
        {
            c_shortcut_dialog dlg(item->text(0), *state, id, page);
            if (dlg.exec() != QDialog::Accepted || dlg.shortcut().isEmpty())
            {
                return;
            }
            const QString sc = dlg.shortcut();
            const QStringList clashes = dlg.conflicts();
            if (!clashes.isEmpty())
            {
                QMessageBox box(QMessageBox::Warning, QObject::tr("Warning"),
                                QObject::tr("The shortcut is already assigned to other actions.\n"
                                            "Do you want to remove other assignments?"),
                                QMessageBox::NoButton, page);
                QPushButton* remove = box.addButton(QObject::tr("Remove"), QMessageBox::AcceptRole);
                QPushButton* leave = box.addButton(QObject::tr("Leave"), QMessageBox::DestructiveRole);
                box.addButton(QMessageBox::Cancel);
                box.exec();
                if (box.clickedButton() == remove)
                {
                    for (const QString& other : clashes)
                    {
                        QStringList list = state->shortcuts(other);
                        list.removeAll(sc);
                        state->overrides.insert(other, list);
                    }
                }
                else if (box.clickedButton() != leave)
                {
                    return;
                }
            }
            QStringList list = state->shortcuts(id);
            if (!list.contains(sc))
            {
                list << sc;
            }
            state->overrides.insert(id, list);
        }
        else if (chosen == reset)
        {
            state->overrides.remove(id);
        }
        else
        {
            for (const auto& [action, sc] : removes)
            {
                if (action == chosen)
                {
                    QStringList list = state->shortcuts(id);
                    list.removeAll(sc);
                    state->overrides.insert(id, list);
                }
            }
        }
        // Normalise: an override equal to the default is no override.
        const QString def = state->defaults.value(id);
        if (state->overrides.contains(id) &&
            state->overrides.value(id) == (def.isEmpty() ? QStringList() : def.split(QLatin1Char('|'))))
        {
            state->overrides.remove(id);
        }
        refresh();
    };
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(tree, &QTreeWidget::customContextMenuRequested, page, [tree, edit_menu](const QPoint& pos)
                     { edit_menu(tree->itemAt(pos), tree->viewport()->mapToGlobal(pos)); });
    QObject::connect(tree, &QTreeWidget::itemActivated, page,
                     [tree, edit_menu](QTreeWidgetItem* item)
                     {
                         const QRect r = tree->visualItemRect(item);
                         edit_menu(item, tree->viewport()->mapToGlobal(r.bottomLeft() + QPoint(40, 0)));
                     });
    QObject::connect(edit, &QToolButton::clicked, page,
                     [tree, edit_menu]()
                     {
                         QTreeWidgetItem* item = tree->currentItem();
                         if (item)
                         {
                             const QRect r = tree->visualItemRect(item);
                             edit_menu(item, tree->viewport()->mapToGlobal(r.bottomLeft() + QPoint(40, 0)));
                         }
                     });

    // Gear menu.
    auto* gear_menu_popup = new QMenu(gear);
    gear_menu_popup->addAction(QObject::tr("Duplicate..."))->setEnabled(false);
    gear_menu_popup->addAction(QObject::tr("Rename..."))->setEnabled(false);
    QAction* restore = gear_menu_popup->addAction(QObject::tr("Restore Defaults"));
    gear_menu_popup->addAction(QObject::tr("Delete"))->setEnabled(false);
    gear_menu_popup->addSeparator();
    gear_menu_popup->addAction(QObject::tr("Export..."))->setEnabled(false);
    gear->setMenu(gear_menu_popup);
    QObject::connect(restore, &QAction::triggered, page,
                     [state, refresh]()
                     {
                         state->overrides.clear();
                         refresh();
                     });
    QObject::connect(combo, &QComboBox::currentTextChanged, page, [refresh]() { refresh(); });

    // --- Registration ---
    settings_page_options_t o;
    o.keywords = state->names.values();
    o.keywords << QObject::tr("shortcut") << QObject::tr("keyboard") << QObject::tr("hotkey");
    auto serialize = [state, combo]()
    {
        QStringList parts { combo->currentText() };
        QStringList keys = state->overrides.keys();
        keys.sort();
        for (const QString& k : keys)
        {
            parts << k + QLatin1Char('=') + state->overrides.value(k).join(QLatin1Char('|'));
        }
        return parts.join(QLatin1Char(';'));
    };
    o.fingerprint = serialize;
    o.apply = [state, combo]()
    {
        keymap::set_active_keymap(combo->currentText());
        keymap::set_overrides(state->overrides);
    };
    o.revert = [state, combo, refresh]()
    {
        state->overrides = keymap::overrides();
        combo->setCurrentText(keymap::active_keymap());
        refresh();
    };
    QObject::connect(page, &QObject::destroyed, [state]() { delete state; });
    dialog->register_page(QObject::tr("Keymap"), page, o);
}

} // namespace ts_ide::settings_pages
