/**
 * @file views/search_everywhere.cpp
 * @brief Implementation of c_search_everywhere.
 */
#include "views/search_everywhere.h"
#include "core/icon_painter.h"
#include "core/menu_model.h"
#include "lsp/completion_popup.h"
#include "lsp/lsp_client.h"
#include "widgets/flat_button.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Result role: kind (0 = file, 1 = action).
constexpr int k_kind_role = Qt::UserRole + 1;
/// Result role: payload (path or action id).
constexpr int k_payload_role = Qt::UserRole + 2;
/// Result role: line number for text hits.
constexpr int k_line_role = Qt::UserRole + 3;
/// Item role: grey location text painted after the name.
constexpr int k_secondary_role = Qt::UserRole + 4;
/// Tab order of the reference: All, Classes, Files, Symbols, Actions, Text.
constexpr e_search_scope k_tab_order[] = { e_search_scope::all,     e_search_scope::classes, e_search_scope::files,
                                           e_search_scope::symbols, e_search_scope::actions, e_search_scope::text };
/// Number of tabs.
constexpr int k_tab_count = 6;

/**
 * @brief Flattens a menu tree into "Path | Label" action entries.
 * @param entries Entries to walk.
 * @param prefix  Breadcrumb of parent menus.
 * @param out     Receives (label, id, shortcut) tuples.
 */
void collect_actions(const std::vector<menu_entry_t>& entries, const QString& prefix,
                     QList<std::tuple<QString, QString, QString, int>>& out)
{
    for (const menu_entry_t& entry : entries)
    {
        QString label = entry.text;
        label.remove(QLatin1Char('&'));
        if (!entry.children.empty())
        {
            collect_actions(entry.children, prefix + label + QStringLiteral(" | "), out);
        }
        else if (!entry.id.isEmpty())
        {
            out.append({ label, entry.id, prefix, static_cast<int>(entry.state) });
        }
    }
}

/**
 * @brief Directories skipped by the file index.
 * @param name Directory name.
 * @return True if it should be skipped.
 */
bool skip_directory(const QString& name)
{
    static const QStringList skipped = {
        QStringLiteral(".git"),  QStringLiteral("node_modules"), QStringLiteral("build"),    QStringLiteral("target"),
        QStringLiteral(".idea"), QStringLiteral("__pycache__"),  QStringLiteral(".venv"),    QStringLiteral("venv"),
        QStringLiteral("dist"),  QStringLiteral("out"),          QStringLiteral("builddir"), QStringLiteral(".gradle")
    };
    return skipped.contains(name);
}

/**
 * @brief Delegate painting "name  location" with the location in the grey of the reference renderers
 *        (SimpleTextAttributes.GRAYED_ATTRIBUTES), which keep the grey on a selected row.
 */
class c_search_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /** @copydoc QStyledItemDelegate::paint */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString secondary = index.data(k_secondary_role).toString();
        if (secondary.isEmpty())
        {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        const QString text = opt.text;
        opt.text.clear();
        QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);
        const QRect text_rect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);
        const bool selected = (opt.state & QStyle::State_Selected) != 0;
        const bool focused = view_has_focus(opt.widget);
        const palette_t& pal = get_palette();
        painter->save();
        painter->setFont(opt.font);
        painter->setPen(row_text_color(pal.text, selected, focused));
        const QFontMetrics fm(opt.font);
        const QString shown = fm.elidedText(text, Qt::ElideRight, text_rect.width());
        painter->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft, shown);
        const int x = text_rect.left() + fm.horizontalAdvance(shown + QStringLiteral("  "));
        if (shown == text && x < text_rect.right())
        {
            painter->setPen(row_text_color(pal.text_muted, selected, focused));
            painter->drawText(QRect(x, text_rect.top(), text_rect.right() - x, text_rect.height()),
                              Qt::AlignVCenter | Qt::AlignLeft,
                              fm.elidedText(secondary, Qt::ElideRight, text_rect.right() - x));
        }
        painter->restore();
    }
};

} // namespace

c_search_everywhere::c_search_everywhere(QWidget* parent) : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("search_everywhere"));
    on_theme_changed(
        this,
        [=]()
        {
            const palette_t& pal = get_palette();
            setStyleSheet(
                QStringLiteral("#search_everywhere { background: %1; border: 1px solid %2; border-radius: 10px; }")
                    .arg(pal.menu_bg.name(), pal.menu_border.name()));
        });
    resize(700, 460);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto* tabs = new QHBoxLayout();
    tabs->setSpacing(4);
    m_scopes = new QButtonGroup(this);
    const char* const names[] = { "All", "Classes", "Files", "Symbols", "Actions", "Text" };
    for (int i = 0; i < k_tab_count; ++i)
    {
        auto* tab = new c_flat_button(e_icon::none, QString::fromLatin1(names[i]), e_button_style::pill, this);
        tab->setFixedHeight(28);
        tab->set_padding(10);
        tab->set_checked_role(&palette_t::tab_selected);
        m_scopes->addButton(tab, static_cast<int>(k_tab_order[i]));
        tabs->addWidget(tab);
    }
    tabs->addStretch(1);
    m_everywhere = new QCheckBox(tr("Include non-project items"), this);
    tabs->addWidget(m_everywhere);
    auto* filter = new c_flat_button(e_icon::none, QString(), e_button_style::ghost, this);
    filter->set_svg(QStringLiteral("filter"));
    filter->setFixedSize(26, 26);
    filter->setCheckable(true);
    filter->setToolTip(tr("Filter"));
    m_filter = filter;
    tabs->addWidget(filter);
    root->addLayout(tabs);
    connect(m_everywhere, &QCheckBox::toggled, this, [this]() { update_results(); });
    connect(filter, &QAbstractButton::clicked, this, &c_search_everywhere::show_filter_menu);
    connect(m_scopes, &QButtonGroup::idClicked, this,
            [this]()
            {
                update_tab_controls();
                update_results();
                m_query->setFocus();
            });

    m_query = new QLineEdit(this);
    m_query->setPlaceholderText(tr("Type / to see commands"));
    m_query->setMinimumHeight(32);
    m_query->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    m_query->installEventFilter(this);
    root->addWidget(m_query);

    m_results = new QListWidget(this);
    m_results->setProperty("ts_always_focused", true);
    m_results->setFrameShape(QFrame::NoFrame);
    m_results->setIconSize(QSize(16, 16));
    m_results->setItemDelegate(new c_search_delegate(m_results));
    on_theme_changed(m_results,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_results->setStyleSheet(
                             QStringLiteral("QListWidget { background: %1; }").arg(pal.menu_bg.name()));
                     });
    root->addWidget(m_results, 1);
    connect(m_results, &QListWidget::itemActivated, this, [this]() { activate_current(); });
    connect(m_results, &QListWidget::itemClicked, this, [this]() { activate_current(); });

    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(150);
    connect(m_debounce, &QTimer::timeout, this, &c_search_everywhere::update_results);
    connect(m_query, &QLineEdit::textChanged, m_debounce, qOverload<>(&QTimer::start));
}

void c_search_everywhere::set_root(const QString& root)
{
    m_root = root;
    m_files_loaded = false;
}

void c_search_everywhere::popup(e_search_scope scope, const QString& initial)
{
    m_files_loaded = false;
    m_scopes->button(static_cast<int>(scope))->setChecked(true);
    m_all_files_loaded = false;
    update_tab_controls();
    m_query->setText(initial);
    m_query->selectAll();
    QWidget* window = parentWidget()->window();
    const QPoint top_left = window->mapToGlobal(QPoint((window->width() - width()) / 2, 160));
    move(top_left);
    show();
    raise();
    m_query->setFocus();
    update_results();
}

bool c_search_everywhere::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_query && event->type() == QEvent::KeyPress)
    {
        auto* key = static_cast<QKeyEvent*>(event);
        switch (key->key())
        {
        case Qt::Key_Down:
            m_results->setCurrentRow(qMin(m_results->currentRow() + 1, m_results->count() - 1));
            return true;
        case Qt::Key_Up:
            m_results->setCurrentRow(qMax(m_results->currentRow() - 1, 0));
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            activate_current();
            return true;
        case Qt::Key_Escape:
            hide();
            return true;
        case Qt::Key_Tab:
        {
            int index = 0;
            while (index < k_tab_count && static_cast<int>(k_tab_order[index]) != m_scopes->checkedId())
            {
                ++index;
            }
            m_scopes->button(static_cast<int>(k_tab_order[(index + 1) % k_tab_count]))->click();
        }
            return true;
        default:
            break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void c_search_everywhere::set_symbol_provider(symbol_provider_t provider)
{
    m_symbols = std::move(provider);
}

void c_search_everywhere::request_symbols(const QString& query, bool classes, int limit)
{
    if (!m_symbols || query.isEmpty())
    {
        return;
    }
    const int generation = m_generation;
    m_symbols(query,
              [this, generation, classes, limit](const QJsonArray& result)
              {
                  if (generation != m_generation || !isVisible())
                  {
                      return;
                  }
                  static const QList<int> c_class_kinds = { 5, 10, 11, 23 };
                  const bool select_first = m_results->count() == 0;
                  int row = 0;
                  int shown = 0;
                  for (const QJsonValue& value : result)
                  {
                      const QJsonObject symbol = value.toObject();
                      const int kind = symbol.value(QStringLiteral("kind")).toInt();
                      if (classes && !c_class_kinds.contains(kind))
                      {
                          continue;
                      }
                      const QJsonObject location = symbol.value(QStringLiteral("location")).toObject();
                      const QString path = c_lsp_client::path(location.value(QStringLiteral("uri")).toString());
                      if ((!m_everywhere->isChecked() && !m_root.isEmpty() &&
                           !path.startsWith(m_root + QLatin1Char('/'))) ||
                          !accepts_type(path))
                      {
                          continue;
                      }
                      const int line = location.value(QStringLiteral("range"))
                                           .toObject()
                                           .value(QStringLiteral("start"))
                                           .toObject()
                                           .value(QStringLiteral("line"))
                                           .toInt();
                      QPixmap pixmap(32, 32);
                      pixmap.setDevicePixelRatio(2.0);
                      pixmap.fill(Qt::transparent);
                      QPainter painter(&pixmap);
                      c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16),
                                               c_completion_popup::kind_icon(kind, true));
                      painter.end();
                      auto* item = new QListWidgetItem(QIcon(pixmap), symbol.value(QStringLiteral("name")).toString());
                      item->setData(k_secondary_role, QStringLiteral("%1   %2:%3")
                                                          .arg(symbol.value(QStringLiteral("containerName")).toString(),
                                                               QFileInfo(path).fileName())
                                                          .arg(line + 1));
                      item->setData(k_kind_role, 0);
                      item->setData(k_payload_role, path);
                      item->setData(k_line_role, line + 1);
                      m_results->insertItem(row++, item);
                      if (++shown >= limit)
                      {
                          break;
                      }
                  }
                  if (select_first && m_results->count() > 0)
                  {
                      m_results->setCurrentRow(0);
                  }
              });
}

void c_search_everywhere::update_results()
{
    m_results->clear();
    ++m_generation;
    const QString query = m_query->text().trimmed();
    const auto scope = static_cast<e_search_scope>(m_scopes->checkedId());
    const QDir root(m_root);
    const bool all = scope == e_search_scope::all;
    const auto shows = [&](e_search_scope contributor)
    { return scope == contributor || (all && !m_hidden_contributors.contains(static_cast<int>(contributor))); };
    if (shows(e_search_scope::classes) || shows(e_search_scope::symbols))
    {
        request_symbols(query, !shows(e_search_scope::symbols), all ? 8 : 200);
    }

    auto add_file = [&](const QString& path, int line, const QString& detail)
    {
        auto* item = new QListWidgetItem(m_results);
        const QFileInfo info(path);
        item->setText(line > 0 ? detail : info.fileName());
        item->setData(k_secondary_role, line > 0 ? QStringLiteral("%1:%2").arg(info.fileName()).arg(line)
                                                 : root.relativeFilePath(info.absolutePath()));
        item->setIcon(c_icon_painter::file_icon(info.fileName()));
        item->setData(k_kind_role, 0);
        item->setData(k_payload_role, path);
        item->setData(k_line_role, line);
    };

    const auto searched_files = [this]() -> const QStringList&
    {
        if (!m_everywhere->isChecked() || m_root.isEmpty())
        {
            return project_files();
        }
        if (!m_all_files_loaded)
        {
            m_all_files.clear();
            m_all_files_loaded = true;
            QDirIterator it(m_root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext() && m_all_files.size() < 100000)
            {
                const QString path = it.next();
                if (!path.contains(QLatin1String("/.git/")))
                {
                    m_all_files << path;
                }
            }
        }
        return m_all_files;
    };
    if (shows(e_search_scope::files) && !m_root.isEmpty())
    {
        int shown = 0;
        for (const QString& path : searched_files())
        {
            if (!accepts_type(path))
            {
                continue;
            }
            const QString name = QFileInfo(path).fileName();
            int pos = 0;
            bool match = true;
            for (QChar c : query)
            {
                pos = static_cast<int>(name.indexOf(c, pos, Qt::CaseInsensitive));
                if (pos < 0)
                {
                    match = false;
                    break;
                }
                ++pos;
            }
            if (!match)
            {
                continue;
            }
            add_file(path, 0, QString());
            if (++shown >= (scope == e_search_scope::all ? 12 : 200))
            {
                break;
            }
        }
    }

    if (shows(e_search_scope::actions))
    {
        QList<std::tuple<QString, QString, QString, int>> actions;
        for (const top_menu_t& top : main_menus())
        {
            QString title = top.title;
            title.remove(QLatin1Char('&'));
            collect_actions(top.entries, title + QStringLiteral(" | "), actions);
        }
        QSet<QString> seen;
        const bool disabled_too = scope == e_search_scope::actions && m_everywhere->isChecked();
        for (const auto& [label, id, path, state] : actions)
        {
            if (seen.contains(label) || (!query.isEmpty() && !label.contains(query, Qt::CaseInsensitive)) ||
                (!disabled_too && m_action_state && !m_action_state(state)))
            {
                continue;
            }
            seen.insert(label);
            auto* item = new QListWidgetItem(m_results);
            item->setText(label);
            item->setData(k_secondary_role, path.chopped(3));
            item->setIcon(c_icon_painter::make_icon(e_icon::sparkle, &palette_t::text_muted));
            item->setData(k_kind_role, 1);
            item->setData(k_payload_role, id);
        }
    }

    if (scope == e_search_scope::text && query.size() >= 2 && !m_root.isEmpty())
    {
        int hits = 0;
        for (const QString& path : project_files())
        {
            if (!accepts_type(path))
            {
                continue;
            }
            QFile file(path);
            if (file.size() > 2 * 1024 * 1024 || !file.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                continue;
            }
            int line_number = 0;
            while (!file.atEnd() && hits < 300)
            {
                const QString line = QString::fromUtf8(file.readLine());
                ++line_number;
                if (line.contains(QChar(0)))
                {
                    break;
                }
                if (line.contains(query, Qt::CaseInsensitive))
                {
                    add_file(path, line_number, line.trimmed().left(90));
                    ++hits;
                }
            }
        }
    }

    if (m_results->count() > 0)
    {
        m_results->setCurrentRow(0);
    }
}

void c_search_everywhere::set_action_state_provider(std::function<bool(int)> provider)
{
    m_action_state = std::move(provider);
}

void c_search_everywhere::update_tab_controls()
{
    const auto scope = static_cast<e_search_scope>(m_scopes->checkedId());
    m_everywhere->setVisible(scope != e_search_scope::text);
    m_everywhere->setText(scope == e_search_scope::actions ? tr("Include disabled actions")
                                                           : tr("Include non-project items"));
    m_filter->setVisible(scope != e_search_scope::actions);
    const bool active = scope == e_search_scope::all ? !m_hidden_contributors.isEmpty() : !m_hidden_types.isEmpty();
    m_filter->setChecked(active);
}

bool c_search_everywhere::accepts_type(const QString& path) const
{
    const auto scope = static_cast<e_search_scope>(m_scopes->checkedId());
    if (scope == e_search_scope::all || m_hidden_types.isEmpty())
    {
        return true;
    }
    const QString suffix = QFileInfo(path).suffix().toLower();
    return !m_hidden_types.contains(suffix.isEmpty() ? QStringLiteral("(none)") : suffix);
}

void c_search_everywhere::show_filter_menu()
{
    const auto scope = static_cast<e_search_scope>(m_scopes->checkedId());
    QMenu menu(this);
    if (scope == e_search_scope::all)
    {
        const std::pair<e_search_scope, QString> contributors[] = { { e_search_scope::classes, tr("Classes") },
                                                                    { e_search_scope::files, tr("Files") },
                                                                    { e_search_scope::symbols, tr("Symbols") },
                                                                    { e_search_scope::actions, tr("Actions") } };
        for (const auto& [contributor, text] : contributors)
        {
            QAction* action = menu.addAction(text);
            action->setCheckable(true);
            action->setChecked(!m_hidden_contributors.contains(static_cast<int>(contributor)));
            const int id = static_cast<int>(contributor);
            connect(action, &QAction::toggled, this,
                    [this, id](bool on)
                    {
                        if (on)
                        {
                            m_hidden_contributors.remove(id);
                        }
                        else
                        {
                            m_hidden_contributors.insert(id);
                        }
                    });
        }
    }
    else
    {
        QStringList types;
        for (const QString& path : project_files())
        {
            const QString suffix = QFileInfo(path).suffix().toLower();
            const QString type = suffix.isEmpty() ? QStringLiteral("(none)") : suffix;
            if (!types.contains(type))
            {
                types << type;
            }
        }
        types.sort();
        QAction* all = menu.addAction(tr("All"));
        connect(all, &QAction::triggered, this, [this]() { m_hidden_types.clear(); });
        QAction* none = menu.addAction(tr("None"));
        connect(none, &QAction::triggered, this,
                [this, types]()
                {
                    for (const QString& type : types)
                    {
                        m_hidden_types.insert(type);
                    }
                });
        menu.addSeparator();
        for (const QString& type : types)
        {
            QAction* action = menu.addAction(type);
            action->setCheckable(true);
            action->setChecked(!m_hidden_types.contains(type));
            connect(action, &QAction::toggled, this,
                    [this, type](bool on)
                    {
                        if (on)
                        {
                            m_hidden_types.remove(type);
                        }
                        else
                        {
                            m_hidden_types.insert(type);
                        }
                    });
        }
    }
    menu.exec(m_filter->mapToGlobal(QPoint(0, m_filter->height())));
    update_tab_controls();
    update_results();
}

void c_search_everywhere::activate_current()
{
    QListWidgetItem* item = m_results->currentItem();
    if (!item)
    {
        return;
    }
    hide();
    if (item->data(k_kind_role).toInt() == 0)
    {
        emit file_chosen(item->data(k_payload_role).toString(), item->data(k_line_role).toInt());
    }
    else
    {
        emit action_chosen(item->data(k_payload_role).toString());
    }
}

const QStringList& c_search_everywhere::project_files()
{
    if (m_files_loaded)
    {
        return m_files;
    }
    m_files.clear();
    m_files_loaded = true;
    if (m_root.isEmpty())
    {
        return m_files;
    }

    QStringList pending = { m_root };
    while (!pending.isEmpty() && m_files.size() < 50000)
    {
        const QDir dir(pending.takeLast());
        for (const QFileInfo& info :
             dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name))
        {
            if (info.isDir())
            {
                if (!skip_directory(info.fileName()) && !info.isSymLink())
                {
                    pending << info.absoluteFilePath();
                }
            }
            else
            {
                m_files << info.absoluteFilePath();
            }
        }
    }
    return m_files;
}

} // namespace ts_ide
