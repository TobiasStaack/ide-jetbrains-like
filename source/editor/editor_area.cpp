/**
 * @file editor/editor_area.cpp
 * @brief Implementation of c_editor_area.
 */
#include "editor/editor_area.h"
#include "core/theme.h"
#include "editor/code_editor.h"
#include <QApplication>

#include <QDrag>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QSet>
#include <QSplitter>
#include <QTabBar>
#include <QTimer>

#include "editor/editor_options.h"
#include <QVBoxLayout>

#include <algorithm>

namespace ts_ide
{

/// Mime type of a dragged editor tab; the payload is the UTF-8 file path.
static const QString k_tab_mime = QStringLiteral("application/x-ts-ide-editor-tab");

namespace
{

/// Longest side of the editor snapshot shown while dragging a tab outside the editors (220 px in the reference).
constexpr int c_drag_preview_size = 220;

/// Opacity of the drag image window (the reference sets an alpha mode ratio of 0.1, i.e. 10 % transparency).
constexpr qreal c_drag_window_opacity = 0.9;

/// Interval of the drag image position updates in milliseconds.
constexpr int c_drag_update_interval = 10;

/**
 * @brief Undecorated window that shows the drag image centred on the cursor, like the reference's drag image dialog.
 */
class c_drag_image_window : public QWidget
{
public:
    /**
     * @brief Creates the hidden window.
     */
    c_drag_image_window()
        : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput |
                               Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setWindowOpacity(c_drag_window_opacity);
    }

    /**
     * @brief Sets the shown image and resizes the window to it.
     * @param image Drag image.
     */
    void set_image(const QPixmap& image)
    {
        if (image.cacheKey() == m_image.cacheKey())
        {
            return;
        }
        m_image = image;
        resize(image.deviceIndependentSize().toSize());
        update();
    }

protected:
    /**
     * @brief Paints the image.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, 0, m_image);
    }

private:
    QPixmap m_image; ///< Shown image.
};

/**
 * @brief Finds the editor split that contains a widget.
 * @param widget Widget or nullptr.
 * @return Split, or nullptr when the widget is not inside one.
 */
c_editor_split* split_containing(QWidget* widget)
{
    for (; widget; widget = widget->parentWidget())
    {
        if (auto* split = qobject_cast<c_editor_split*>(widget))
        {
            return split;
        }
    }
    return nullptr;
}

} // namespace

c_editor_area::c_editor_area(QWidget* parent) : c_island(parent)
{
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 8);
    root->setSpacing(0);
    m_host = new QWidget(this);
    auto* host_layout = new QVBoxLayout(m_host);
    host_layout->setContentsMargins(0, 0, 0, 0);
    host_layout->setSpacing(0);
    root->addWidget(m_host, 1);
    m_current = create_split(m_host);
    host_layout->addWidget(m_current);

    connect(qApp, &QApplication::focusChanged, this,
            [this](QWidget*, QWidget* now)
            {
                if (!now)
                {
                    return; // Window deactivated: keep the state, like the reference.
                }
                for (c_editor_split* split : m_splits)
                {
                    const bool active = split->isAncestorOf(now);
                    split->set_active(active);
                    if (active)
                    {
                        set_current_split(split);
                    }
                }
            });
}

c_code_editor* c_editor_area::open_file(const QString& path)
{
    return open_in(m_current, QFileInfo(path).absoluteFilePath(), -1, true);
}

c_code_editor* c_editor_area::current_editor() const
{
    return m_current ? m_current->current_editor() : nullptr;
}

QList<c_code_editor*> c_editor_area::editors() const
{
    QList<c_code_editor*> list;
    for (const c_editor_split* split : m_splits)
    {
        for (int i = 0; i < split->count(); ++i)
        {
            list << split->editor_at(i);
        }
    }
    return list;
}

int c_editor_area::save_all()
{
    int failed = 0;
    for (c_code_editor* editor : editors())
    {
        if (!editor->document()->isModified())
        {
            continue;
        }
        if (editor->save())
        {
            emit file_saved(editor->file_path());
        }
        else
        {
            ++failed;
        }
    }
    return failed;
}

bool c_editor_area::close_tab(int index)
{
    c_code_editor* editor = editors().value(index);
    return editor && close_editor(editor);
}

bool c_editor_area::close_editor(c_code_editor* editor)
{
    c_editor_split* split = split_of(editor);
    if (!split)
    {
        return false;
    }
    // Another view of the same file keeps the document alive, so only the last view asks to save.
    c_code_editor* twin = twin_of(editor);
    if (!twin && editor->document()->isModified())
    {
        const auto answer = QMessageBox::question(
            this, tr("Save Changes"), tr("Save changes to %1?").arg(QFileInfo(editor->file_path()).fileName()),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (answer == QMessageBox::Cancel)
        {
            return false;
        }
        if (answer == QMessageBox::Save && editor->save())
        {
            emit file_saved(editor->file_path());
        }
    }
    split->take_editor(editor);
    if (twin)
    {
        editor->document()->setParent(twin);
    }
    editor->deleteLater();
    remove_empty_splits();
    return true;
}

bool c_editor_area::close_all()
{
    const QList<c_code_editor*> all = editors();
    for (auto it = all.rbegin(); it != all.rend(); ++it)
    {
        if (!close_editor(*it))
        {
            return false;
        }
    }
    return true;
}

void c_editor_area::cycle_tab(bool forward)
{
    const int count = m_current ? m_current->count() : 0;
    if (count > 1)
    {
        m_current->set_current((m_current->tab_bar()->currentIndex() + (forward ? 1 : count - 1)) % count);
    }
}

QStringList c_editor_area::recent_files() const
{
    return m_recent;
}

void c_editor_area::reload_from_disk()
{
    // Views that share a document reload it once.
    QSet<const QTextDocument*> reloaded;
    for (c_code_editor* editor : editors())
    {
        if (editor->document()->isModified() || reloaded.contains(editor->document()))
        {
            continue;
        }
        reloaded.insert(editor->document());
        const int position = editor->textCursor().position();
        editor->load_file(editor->file_path());
        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(qMin(position, static_cast<int>(editor->document()->characterCount()) - 1));
        editor->setTextCursor(cursor);
    }
}

void c_editor_area::zoom_all(int delta)
{
    m_zoom = delta == 0 ? 0 : m_zoom + delta;
    for (c_code_editor* editor : editors())
    {
        editor->zoom(delta);
    }
}

void c_editor_area::apply_options()
{
    m_zoom = 0;
    for (c_code_editor* editor : editors())
    {
        editor->apply_options();
    }
    enforce_tab_limit();
}

void c_editor_area::enforce_tab_limit()
{
    // Settings › Editor › Editor Tabs › Tab limit, per split like the reference: close the oldest unmodified
    // tabs (never the current one).
    const int limit = qMax(1, editor_options_t::current().tab_limit);
    for (c_editor_split* split : QList<c_editor_split*>(m_splits))
    {
        for (int i = 0; split->count() > limit && i < split->count();)
        {
            c_code_editor* editor = split->editor_at(i);
            if (i != split->tab_bar()->currentIndex() && editor && !editor->document()->isModified())
            {
                close_editor(editor);
                continue;
            }
            ++i;
        }
    }
}

void c_editor_area::set_line_numbers_visible(bool visible)
{
    m_line_numbers = visible;
    for (c_code_editor* editor : editors())
    {
        editor->set_line_numbers_visible(visible);
    }
}

bool c_editor_area::line_numbers_visible() const
{
    return m_line_numbers;
}

void c_editor_area::insert_top_widget(QWidget* widget)
{
    m_top_widget = widget;
    if (m_current)
    {
        m_current->set_top_widget(widget);
    }
}

void c_editor_area::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        event->acceptProposedAction();
    }
}

void c_editor_area::dropEvent(QDropEvent* event)
{
    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
        {
            open_file(url.toLocalFile());
        }
    }
}

void c_editor_area::update_tab_title(c_code_editor* editor)
{
    if (c_editor_split* split = split_of(editor))
    {
        split->update_tab_title(editor);
    }
}

c_editor_split* c_editor_area::create_split(QWidget* parent)
{
    auto* split = new c_editor_split(this, parent);
    m_splits << split;
    return split;
}

c_code_editor* c_editor_area::create_editor(const QString& path, c_code_editor* share_with)
{
    auto* editor = new c_code_editor(this);
    editor->hide();
    if (share_with)
    {
        editor->share_document(share_with);
    }
    else if (!editor->load_file(path))
    {
        delete editor;
        return nullptr;
    }
    editor->set_line_numbers_visible(m_line_numbers);
    if (m_zoom != 0)
    {
        editor->zoom(m_zoom);
    }

    connect(editor, &c_code_editor::caret_moved, this,
            [this, editor](int line, int column)
            {
                if (editor == current_editor())
                {
                    emit caret_moved(line, column);
                }
            });
    connect(editor, &c_code_editor::context_menu_requested, this, &c_editor_area::editor_context_menu_requested);
    connect(editor, &c_code_editor::run_marker_clicked, this,
            [this, editor](const QPoint& pos) { emit run_marker_clicked(editor->file_path(), pos); });
    connect(editor->document(), &QTextDocument::modificationChanged, editor,
            [this, editor]() { update_tab_title(editor); });
    // A second view of an open file shares the first view's document, which already has code insight attached.
    if (!share_with)
    {
        emit editor_created(editor);
    }
    return editor;
}

c_code_editor* c_editor_area::open_page(const QString& key, const std::function<QWidget*()>& create, const QString& svg)
{
    for (c_editor_split* split : m_splits)
    {
        if (const int existing = split->index_of_path(key); existing >= 0)
        {
            set_current_split(split);
            split->set_current(existing);
            return split->editor_at(existing);
        }
    }
    QWidget* page = create ? create() : nullptr;
    if (!page)
    {
        return nullptr;
    }
    // A page tab is an empty read-only editor covered by the page, so tab handling stays the same as for files.
    auto* editor = new c_code_editor(this);
    editor->hide();
    editor->set_file_path(key);
    editor->setReadOnly(true);
    editor->setProperty("tab_svg", svg);
    editor->set_line_numbers_visible(false);
    page->setParent(editor);
    page->setGeometry(editor->rect());
    page->show();
    editor->installEventFilter(this);
    m_pages.insert(editor, page);
    connect(editor, &QObject::destroyed, this, [this, editor]() { m_pages.remove(editor); });
    set_current_split(m_current);
    m_current->insert_editor(editor);
    return editor;
}

bool c_editor_area::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize)
    {
        if (QWidget* page = m_pages.value(watched))
        {
            page->setGeometry(static_cast<QWidget*>(watched)->rect());
        }
    }
    return QWidget::eventFilter(watched, event);
}

c_code_editor* c_editor_area::open_in(c_editor_split* split, const QString& path, int index, bool use_open_split)
{
    m_recent.removeAll(path);
    m_recent.prepend(path);
    while (m_recent.size() > 30)
    {
        m_recent.removeLast();
    }

    if (const int existing = split->index_of_path(path); existing >= 0)
    {
        set_current_split(split);
        split->set_current(existing);
        return split->editor_at(existing);
    }
    c_code_editor* other = nullptr;
    for (c_editor_split* candidate : m_splits)
    {
        if (const int existing = candidate->index_of_path(path); existing >= 0)
        {
            other = candidate->editor_at(existing);
            if (use_open_split)
            {
                set_current_split(candidate);
                candidate->set_current(existing);
                other->activateWindow();
                return other;
            }
            break;
        }
    }

    c_code_editor* editor = create_editor(path, other);
    if (!editor)
    {
        return nullptr;
    }
    set_current_split(split);
    split->insert_editor(editor, index);
    enforce_tab_limit();
    return editor;
}

c_editor_split* c_editor_area::split_of(const c_code_editor* editor) const
{
    for (c_editor_split* split : m_splits)
    {
        if (split->index_of(editor) >= 0)
        {
            return split;
        }
    }
    return nullptr;
}

c_code_editor* c_editor_area::twin_of(const c_code_editor* editor) const
{
    for (c_code_editor* other : editors())
    {
        if (other != editor && other->document() == editor->document())
        {
            return other;
        }
    }
    return nullptr;
}

void c_editor_area::set_current_split(c_editor_split* split)
{
    if (!split || split == m_current)
    {
        return;
    }
    m_current = split;
    split->set_top_widget(m_top_widget);
    c_code_editor* editor = split->current_editor();
    emit current_editor_changed(editor);
    if (editor)
    {
        const QTextCursor cursor = editor->textCursor();
        emit caret_moved(cursor.blockNumber() + 1, cursor.positionInBlock() + 1);
    }
}

c_editor_split* c_editor_area::split_at(c_editor_split* target, e_drop_zone zone)
{
    const Qt::Orientation orientation =
        zone == e_drop_zone::left || zone == e_drop_zone::right ? Qt::Horizontal : Qt::Vertical;
    const bool after = zone == e_drop_zone::right || zone == e_drop_zone::bottom;
    c_editor_split* fresh = create_split(nullptr);
    auto* parent = qobject_cast<QSplitter*>(target->parentWidget());
    if (parent && parent->orientation() == orientation)
    {
        // Same direction as the enclosing splitter: halve the target and insert the new split next to it.
        const int index = parent->indexOf(target);
        QList<int> sizes = parent->sizes();
        const int half = sizes[index] / 2;
        sizes[index] -= half;
        sizes.insert(after ? index + 1 : index, half);
        parent->insertWidget(after ? index + 1 : index, fresh);
        parent->setSizes(sizes);
    }
    else
    {
        const int extent = orientation == Qt::Horizontal ? target->width() : target->height();
        auto* splitter = new QSplitter(orientation);
        splitter->setChildrenCollapsible(false);
        splitter->setHandleWidth(1);
        on_theme_changed(
            splitter,
            [=]()
            {
                splitter->setStyleSheet(
                    QStringLiteral("QSplitter::handle { background: %1; }").arg(get_palette().separator.name()));
            });
        replace_node(target, splitter);
        splitter->addWidget(after ? target : fresh);
        splitter->addWidget(after ? fresh : target);
        target->show();
        splitter->setSizes({ extent / 2, extent - extent / 2 });
    }
    fresh->show();
    return fresh;
}

void c_editor_area::replace_node(QWidget* old, QWidget* replacement)
{
    QWidget* parent = old->parentWidget();
    if (auto* splitter = qobject_cast<QSplitter*>(parent))
    {
        const QList<int> sizes = splitter->sizes();
        splitter->replaceWidget(splitter->indexOf(old), replacement);
        splitter->setSizes(sizes);
    }
    else if (parent && parent->layout())
    {
        delete parent->layout()->replaceWidget(old, replacement);
    }
    replacement->show();
}

void c_editor_area::remove_empty_splits()
{
    // Splits disappear when their last tab leaves, like the reference; the main window keeps its last split
    // for the empty state. Nothing is removed while a tab drag runs because the dragged tab bar is on the stack.
    if (m_drag.active)
    {
        return;
    }
    for (c_editor_split* split : QList<c_editor_split*>(m_splits))
    {
        QWidget* parent = split->parentWidget();
        auto* splitter = qobject_cast<QSplitter*>(parent);
        auto* floating = qobject_cast<c_editor_window*>(parent);
        if (split->count() > 0 || (!splitter && !floating))
        {
            continue;
        }
        m_splits.removeOne(split);
        if (m_top_widget && m_top_widget->parentWidget() == split)
        {
            m_top_widget->hide();
            m_top_widget->setParent(this);
        }
        split->hide();
        split->setParent(nullptr);
        split->deleteLater();
        if (splitter && splitter->count() == 1)
        {
            replace_node(splitter, splitter->widget(0));
            splitter->hide();
            splitter->deleteLater();
        }
        if (floating)
        {
            floating->hide();
            floating->deleteLater();
        }
        if (m_current == split)
        {
            m_current = nullptr;
        }
    }
    if (!m_current)
    {
        // Prefer a split of the main window, which always keeps one.
        for (c_editor_split* split : m_splits)
        {
            if (split->window() == window())
            {
                set_current_split(split);
                break;
            }
        }
    }
}

void c_editor_area::move_editor(c_code_editor* editor, c_editor_split* to, int index, bool copy)
{
    c_editor_split* from = split_of(editor);
    if (!from || !to)
    {
        return;
    }
    set_current_split(to);
    if (from == to)
    {
        // Reordering inside one strip; a copy into the same split would be a duplicate tab, so it reorders too.
        const int current = from->index_of(editor);
        if (index >= 0 && index != current && index != current + 1)
        {
            from->tab_bar()->moveTab(current, index > current ? index - 1 : index);
        }
        from->set_current(from->index_of(editor));
        return;
    }
    if (const int existing = to->index_of_path(editor->file_path()); existing >= 0)
    {
        // The target already shows the file (sharing the document): activate it and close the source view.
        to->set_current(existing);
        if (!copy)
        {
            close_editor(editor);
        }
    }
    else if (copy)
    {
        to->insert_editor(create_editor(editor->file_path(), editor), index);
    }
    else
    {
        from->take_editor(editor);
        to->insert_editor(editor, index);
    }
    remove_empty_splits();
    enforce_tab_limit();
}

void c_editor_area::split_editor(c_code_editor* editor, e_drop_zone zone, bool copy)
{
    if (c_editor_split* from = split_of(editor))
    {
        move_editor(editor, split_at(from, zone), -1, copy);
    }
}

void c_editor_area::start_tab_drag(c_editor_split* split, int index)
{
    c_code_editor* editor = split->editor_at(index);
    if (!editor || m_drag.active)
    {
        return;
    }
    auto* mime = new QMimeData();
    mime->setData(k_tab_mime, editor->file_path().toUtf8());
    m_drag = { split, editor, false, true, split->tab_bar()->tabRect(index).width() };

    // The reference shows a snapshot of the editor scaled to 220 px outside the editors, and the tab label while
    // the cursor is over an editor split, both centred on the cursor in a slightly translucent window.
    const QPixmap snapshot = editor->grab();
    const QSize logical = snapshot.deviceIndependentSize().toSize();
    if (!logical.isEmpty())
    {
        const qreal dpr = snapshot.devicePixelRatio();
        const QSize scaled = logical.scaled(c_drag_preview_size, c_drag_preview_size, Qt::KeepAspectRatio);
        m_drag_preview = snapshot.scaled(scaled * dpr, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        m_drag_preview.setDevicePixelRatio(dpr);
    }
    m_drag_label = split->tab_bar()->label_image(index);
    if (!m_drag_window)
    {
        m_drag_window = new c_drag_image_window();
        connect(this, &QObject::destroyed, m_drag_window, &QObject::deleteLater);
    }
    update_drag_image();
    m_drag_window->show();
    QTimer follow;
    follow.setInterval(c_drag_update_interval);
    connect(&follow, &QTimer::timeout, this, &c_editor_area::update_drag_image);
    follow.start();

    // The system drag only carries the data; its own image stays empty because the window above draws it.
    auto* drag = new QDrag(split->tab_bar());
    drag->setMimeData(mime);
    QPixmap empty(1, 1);
    empty.fill(Qt::transparent);
    drag->setPixmap(empty);
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
    follow.stop();
    m_drag_window->hide();
    m_drag_preview = QPixmap();
    m_drag_label = QPixmap();
    const tab_drag_t done = m_drag;
    m_drag = {};
    // Released outside every window of the application: the reference opens the tab in a new editor window.
    if (!done.dropped && done.editor && !QApplication::topLevelAt(QCursor::pos()))
    {
        float_editor(done.editor, QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ControlModifier));
    }
    remove_empty_splits();
}

void c_editor_area::update_drag_image()
{
    if (!m_drag_window || !m_drag.active)
    {
        return;
    }
    const QPoint cursor = QCursor::pos();
    QWidget* under = QApplication::widgetAt(cursor);
    if (under && under->window() == m_drag_window)
    {
        under = nullptr;
    }
    auto* window = static_cast<c_drag_image_window*>(m_drag_window);
    window->set_image(split_containing(under) ? m_drag_label : m_drag_preview);
    window->move(cursor - QPoint(window->width() / 2, window->height() / 2));
}

bool c_editor_area::accepts_drop(const QMimeData* mime) const
{
    if (mime->hasFormat(k_tab_mime))
    {
        return true;
    }
    const QList<QUrl> urls = mime->urls();
    return std::any_of(urls.begin(), urls.end(), [](const QUrl& url) { return url.isLocalFile(); });
}

e_drop_zone c_editor_area::drop_zone(c_editor_split* split, const QPoint& pos, const QMimeData* mime, bool copy) const
{
    const e_drop_zone zone = split->zone_at(pos);
    if (!mime->hasFormat(k_tab_mime) || !m_drag.active || !m_drag.editor)
    {
        return zone;
    }
    // Dropping a tab back onto its own editor changes nothing, and splitting off the only tab of a split
    // would leave an empty split behind.
    if (m_drag.source == split &&
        (zone == e_drop_zone::center || (zone != e_drop_zone::tabs && split->count() == 1 && !copy)))
    {
        return e_drop_zone::none;
    }
    return zone;
}

void c_editor_area::drop(c_editor_split* split, e_drop_zone zone, int index, const QMimeData* mime, bool copy)
{
    c_editor_split* target = split;
    if (zone != e_drop_zone::tabs && zone != e_drop_zone::center)
    {
        target = split_at(split, zone);
    }
    if (zone != e_drop_zone::tabs)
    {
        index = -1;
    }
    if (mime->hasFormat(k_tab_mime) && m_drag.active && m_drag.editor)
    {
        m_drag.dropped = true;
        move_editor(m_drag.editor, target, index, copy);
        return;
    }
    // Files from the project view or other applications (or a tab of another TS IDE instance).
    QStringList paths;
    if (mime->hasFormat(k_tab_mime))
    {
        paths << QString::fromUtf8(mime->data(k_tab_mime));
    }
    for (const QUrl& url : mime->urls())
    {
        if (url.isLocalFile())
        {
            paths << url.toLocalFile();
        }
    }
    for (const QString& path : paths)
    {
        const QFileInfo info(path);
        if (info.isFile() && open_in(target, info.absoluteFilePath(), index, false) && index >= 0)
        {
            ++index;
        }
    }
    remove_empty_splits();
}

void c_editor_area::float_editor(c_code_editor* editor, bool copy)
{
    c_editor_split* from = split_of(editor);
    if (!from)
    {
        return;
    }
    auto* window = new c_editor_window(this);
    c_editor_split* split = create_split(window);
    window->set_root(split);
    window->setWindowTitle(QFileInfo(editor->file_path()).fileName());
    window->resize(from->size());
    window->move(QCursor::pos() - QPoint(40, 20));
    window->show();
    move_editor(editor, split, -1, copy);
    window->activateWindow();
}

bool c_editor_area::close_window(c_editor_window* window)
{
    for (c_editor_split* split : QList<c_editor_split*>(m_splits))
    {
        while (split->window() == window && split->count() > 0)
        {
            if (!close_editor(split->editor_at(split->count() - 1)))
            {
                return false;
            }
        }
    }
    return true;
}

} // namespace ts_ide
