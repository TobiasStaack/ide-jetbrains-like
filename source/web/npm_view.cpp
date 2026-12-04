/**
 * @file web/npm_view.cpp
 * @brief Implementation of the npm tool window (texts from the reference build tools bundle).
 */
#include "web/npm_view.h"

#include "core/icon_painter.h"
#include "core/theme.h"
#include "web/web_tooling.h"
#include "widgets/action_state.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QTextDocument>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_path_role = Qt::UserRole + 1;   ///< package.json path of an item.
constexpr int k_script_role = Qt::UserRole + 2; ///< Script name (scripts only).
constexpr int k_line_role = Qt::UserRole + 3;   ///< 1-based line of the item in package.json.

/** @brief Settings store. */
QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

/**
 * @brief Tree that paints the reference empty text while it has no items.
 */
class c_npm_tree : public QTreeWidget
{
public:
    /**
     * @brief Creates the tree.
     * @param parent Owning widget.
     */
    explicit c_npm_tree(QWidget* parent) : QTreeWidget(parent) {}

protected:
    /**
     * @brief Paints the items or the empty text.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        QTreeWidget::paintEvent(event);
        if (topLevelItemCount() > 0)
        {
            return;
        }
        QPainter painter(viewport());
        painter.setPen(get_palette().text_muted);
        painter.drawText(viewport()->rect().adjusted(16, 0, -16, 0), Qt::AlignCenter | Qt::TextWordWrap,
                         QObject::tr("No files added"));
    }
};

/**
 * @brief Reads the scripts of a package.json in definition order.
 * @param path package.json path.
 * @return Pairs of script name and 1-based line.
 */
QList<QPair<QString, int>> read_scripts(const QString& path)
{
    QList<QPair<QString, int>> scripts;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return scripts;
    }
    QTextDocument document(QString::fromUtf8(file.readAll()));
    for (int i = 0; i < document.blockCount(); ++i)
    {
        const web_marker_t marker = web_tooling::marker_at(path, &document, i);
        if (marker.kind == e_web_marker::npm_script)
        {
            scripts.append({ marker.name, i + 1 });
        }
    }
    return scripts;
}

} // namespace

c_npm_view::c_npm_view(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tree = new c_npm_tree(this);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(m_tree);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { run_item(item); });
    connect(m_tree, &QWidget::customContextMenuRequested, this, &c_npm_view::show_menu);
}

c_npm_view::~c_npm_view()
{
    release_view_states(this);
}

bool c_npm_view::applies(const QString& root)
{
    return !root.isEmpty() && QFileInfo::exists(QDir(root).filePath(QStringLiteral("package.json")));
}

void c_npm_view::set_project(const QString& root)
{
    m_root = root;
    m_sort_by_name = store().value(QStringLiteral("npm/sort_by_name"), false).toBool();
    reload();
}

QStringList c_npm_view::files() const
{
    QStringList result;
    if (m_root.isEmpty())
    {
        return result;
    }
    const QString key = QStringLiteral("npm/files/") + QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|'));
    const QStringList removed = store().value(key + QStringLiteral("/removed")).toStringList();
    const QString detected = QDir(m_root).filePath(QStringLiteral("package.json"));
    if (QFileInfo::exists(detected) && !removed.contains(detected))
    {
        result << detected;
    }
    for (const QString& added : store().value(key + QStringLiteral("/added")).toStringList())
    {
        if (QFileInfo::exists(added) && !result.contains(added))
        {
            result << added;
        }
    }
    return result;
}

void c_npm_view::store_files(const QStringList& added, const QStringList& removed)
{
    const QString key = QStringLiteral("npm/files/") + QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|'));
    QSettings s = store();
    s.setValue(key + QStringLiteral("/added"), added);
    s.setValue(key + QStringLiteral("/removed"), removed);
}

void c_npm_view::reload()
{
    m_tree->clear();
    const QStringList paths = files();
    for (const QString& path : paths)
    {
        auto* file_item = new QTreeWidgetItem(m_tree);
        const QString relative = QDir(m_root).relativeFilePath(path);
        file_item->setText(0, relative);
        file_item->setToolTip(0, QDir::toNativeSeparators(path));
        file_item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("npm")));
        file_item->setData(0, k_path_role, path);
        file_item->setData(0, k_line_role, 1);
        QList<QPair<QString, int>> scripts = read_scripts(path);
        if (m_sort_by_name)
        {
            std::sort(scripts.begin(), scripts.end(),
                      [](const auto& a, const auto& b) { return a.first.compare(b.first, Qt::CaseInsensitive) < 0; });
        }
        if (scripts.isEmpty())
        {
            auto* none = new QTreeWidgetItem(file_item);
            none->setText(0, tr("No scripts found"));
            none->setForeground(0, get_palette().text_muted);
            none->setFlags(Qt::ItemIsEnabled);
        }
        for (const auto& [name, line] : scripts)
        {
            auto* item = new QTreeWidgetItem(file_item);
            item->setText(0, name);
            item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("run")));
            item->setData(0, k_path_role, path);
            item->setData(0, k_script_role, name);
            item->setData(0, k_line_role, line);
        }
        file_item->setExpanded(true);
    }
}

void c_npm_view::install_actions(c_tool_window* window)
{
    connect(window->add_action(e_icon::plus, tr("Add %1").arg(QStringLiteral("package.json"))),
            &QAbstractButton::clicked, this,
            [this]()
            {
                const QString path = QFileDialog::getOpenFileName(
                    this, tr("Choose %1").arg(QStringLiteral("package.json")), m_root, QStringLiteral("package.json"));
                if (path.isEmpty())
                {
                    return;
                }
                const QString key =
                    QStringLiteral("npm/files/") + QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|'));
                QStringList added = store().value(key + QStringLiteral("/added")).toStringList();
                QStringList removed = store().value(key + QStringLiteral("/removed")).toStringList();
                removed.removeAll(path);
                if (!added.contains(path))
                {
                    added << path;
                }
                store_files(added, removed);
                reload();
            });
    c_flat_button* remove = window->add_action(e_icon::remove, tr("Remove %1").arg(QStringLiteral("package.json")));
    connect(remove, &QAbstractButton::clicked, this,
            [this]()
            {
                QTreeWidgetItem* item = m_tree->currentItem();
                while (item && item->parent())
                {
                    item = item->parent();
                }
                if (!item)
                {
                    return;
                }
                const QString path = item->data(0, k_path_role).toString();
                const QString key =
                    QStringLiteral("npm/files/") + QString(m_root).replace(QLatin1Char('/'), QLatin1Char('|'));
                QStringList added = store().value(key + QStringLiteral("/added")).toStringList();
                QStringList removed = store().value(key + QStringLiteral("/removed")).toStringList();
                added.removeAll(path);
                if (!removed.contains(path))
                {
                    removed << path;
                }
                store_files(added, removed);
                reload();
            });
    connect(window->add_action(e_icon::refresh, tr("Reload Scripts")), &QAbstractButton::clicked, this,
            &c_npm_view::reload);
    c_flat_button* collapse = window->add_action(e_icon::collapse_all, tr("Collapse All"));
    connect(collapse, &QAbstractButton::clicked, m_tree, &QTreeView::collapseAll);
    bind_view_state(m_tree,
                    [this, remove]()
                    {
                        const QList<QTreeWidgetItem*> selected = m_tree->selectedItems();
                        remove->setEnabled(selected.size() != 1 || selected.front()->parent() == nullptr);
                    });
    bind_tree_expander(m_tree, nullptr, collapse);
}

void c_npm_view::run_item(QTreeWidgetItem* item)
{
    if (item && !item->data(0, k_script_role).toString().isEmpty())
    {
        emit run_requested(item->data(0, k_path_role).toString(), item->data(0, k_script_role).toString());
    }
}

void c_npm_view::show_menu(const QPoint& pos)
{
    QTreeWidgetItem* item = m_tree->itemAt(pos);
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (item && !item->data(0, k_script_role).toString().isEmpty())
    {
        const QString path = item->data(0, k_path_role).toString();
        const QString script = item->data(0, k_script_role).toString();
        menu->addAction(c_icon_painter::make_icon(e_icon::run), tr("Run '%1'").arg(script), this,
                        [this, item]() { run_item(item); });
        menu->addAction(c_icon_painter::make_icon(e_icon::edit), tr("Edit '%1' Settings...").arg(script), this,
                        [this, path, script]() { emit edit_requested(path, script); });
        menu->addSeparator();
    }
    if (item)
    {
        const QString path = item->data(0, k_path_role).toString();
        const int line = item->data(0, k_line_role).toInt();
        menu->addAction(tr("Jump to Source") + QStringLiteral("\tF4"), this,
                        [this, path, line]() { emit location_requested(path, line); });
        menu->addSeparator();
    }
    QMenu* sort = menu->addMenu(tr("Sort by"));
    QAction* order = sort->addAction(tr("Definition Order"));
    QAction* name = sort->addAction(tr("Name"));
    order->setCheckable(true);
    name->setCheckable(true);
    order->setChecked(!m_sort_by_name);
    name->setChecked(m_sort_by_name);
    const auto set_sort = [this](bool by_name)
    {
        m_sort_by_name = by_name;
        store().setValue(QStringLiteral("npm/sort_by_name"), by_name);
        reload();
    };
    connect(order, &QAction::triggered, this, [set_sort]() { set_sort(false); });
    connect(name, &QAction::triggered, this, [set_sort]() { set_sort(true); });
    menu->popup(m_tree->viewport()->mapToGlobal(pos));
}

} // namespace ts_ide
