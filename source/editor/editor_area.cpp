/**
 * @file editor/editor_area.cpp
 * @brief Implementation of c_editor_area.
 */
#include "editor/editor_area.h"
#include <QApplication>
#include "core/icon_painter.h"
#include "editor/code_editor.h"
#include "widgets/flat_button.h"

#include <QClipboard>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QStackedWidget>
#include <QTabBar>

#include "editor/editor_options.h"
#include <QVBoxLayout>

namespace ts_ide
{

/**
 * @brief Builds the empty-editor page with the shortcut hints.
 * @param parent Owner.
 * @return Page widget.
 */
static QWidget* create_empty_page(QWidget* parent)
{
    const palette_t& pal = get_palette();
    auto* page = new QWidget(parent);
    auto* outer = new QVBoxLayout(page);
    outer->addStretch(1);
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(10);
    const std::pair<const char*, const char*> hints[] = { { "Search Everywhere", "Double Shift" },
                                                          { "Go to File", "Ctrl+Shift+N" },
                                                          { "Recent Files", "Ctrl+E" },
                                                          { "Run Current File", "Shift+F10" },
                                                          { "Drop files here to open them", "" } };
    int row = 0;
    for (const auto& [label, keys] : hints)
    {
        auto* name = new QLabel(QString::fromLatin1(label), page);
        name->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
        auto* shortcut = new QLabel(QString::fromLatin1(keys), page);
        shortcut->setStyleSheet(QStringLiteral("color: %1;").arg(pal.link.name()));
        if (*keys)
        {
            grid->addWidget(name, row, 0, Qt::AlignRight);
            grid->addWidget(shortcut, row, 1, Qt::AlignLeft);
        }
        else
        {
            grid->addWidget(name, row, 0, 1, 2, Qt::AlignCenter);
        }
        ++row;
    }
    auto* center = new QHBoxLayout();
    center->addStretch(1);
    center->addLayout(grid);
    center->addStretch(1);
    outer->addLayout(center);
    outer->addStretch(1);
    return page;
}

c_editor_area::c_editor_area(QWidget* parent) : c_island(parent)
{
    const palette_t& pal = get_palette();
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 8);
    root->setSpacing(0);

    m_tab_row = new QWidget(this);
    m_tab_row->setFixedHeight(40);
    auto* row = new QHBoxLayout(m_tab_row);
    row->setContentsMargins(8, 4, 8, 0);
    m_tabs = new QTabBar(m_tab_row);
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setMovable(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideNone);
    m_tabs->setDrawBase(false);
    m_tabs->setIconSize(QSize(16, 16));
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    // EditorTabs of the Islands theme: blue-40 fill / blue-60 border while the editor has focus,
    // gray-30 / gray-50 otherwise (inactiveUnderlinedTab*). The file icon is a left tab button so the
    // icon-text gap is IntelliJ's 4 px.
    m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar { background: transparent; }
        QTabBar::tab { background: transparent; color: %1; padding: 0px 4px 0px 0px; margin: 2px 2px 6px 0px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; }
        QTabBar::tab:selected { background: #26282C; border: 1px solid #40434A; }
        QTabBar[active="true"]::tab:selected { background: #233558; border: 1px solid #2E4D89; }
        QTabBar::tab:hover:!selected { background: %2; }
        QTabBar::close-button { image: url(:/icons/close_small.svg); subcontrol-position: right; }
        QTabBar::close-button:hover { background: rgba(255,255,255,23); border-radius: 3px; }
        QTabBar QToolButton { background: %3; border: none; }
    )")
                              .arg(pal.text.name(), QStringLiteral("rgba(255,255,255,23)"), pal.island_bg.name()));
    m_tabs->setProperty("active", false);
    connect(qApp, &QApplication::focusChanged, m_tabs, [this](QWidget*, QWidget* now) {
        if (!now)
        {
            return; // window deactivated: keep the state, like IntelliJ
        }
        const bool active = isAncestorOf(now);
        if (active != m_tabs->property("active").toBool())
        {
            m_tabs->setProperty("active", active);
            m_tabs->style()->unpolish(m_tabs);
            m_tabs->style()->polish(m_tabs);
            m_tabs->update();
        }
    });
    row->addWidget(m_tabs, 1);
    m_kebab = new c_flat_button(e_icon::dots_v, {}, e_button_style::ghost, m_tab_row);
    m_kebab->setFixedSize(26, 26);
    row->addWidget(m_kebab, 0, Qt::AlignVCenter);
    root->addWidget(m_tab_row);
    m_tab_row->hide();

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(create_empty_page(m_stack));
    root->addWidget(m_stack, 1);

    connect(m_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                c_code_editor* editor = nullptr;
                if (index >= 0)
                {
                    editor = m_tabs->tabData(index).value<c_code_editor*>();
                    // addTab() emits currentChanged before the tab data is set; open_file() re-emits later.
                    if (!editor)
                    {
                        return;
                    }
                    m_stack->setCurrentWidget(editor);
                    editor->setFocus();
                    const QTextCursor cursor = editor->textCursor();
                    emit caret_moved(cursor.blockNumber() + 1, cursor.positionInBlock() + 1);
                }
                else
                {
                    m_stack->setCurrentIndex(0);
                }
                m_tab_row->setVisible(m_tabs->count() > 0);
                emit current_editor_changed(editor);
            });
    connect(m_tabs, &QTabBar::tabCloseRequested, this, [this](int index) { close_tab(index); });
    connect(m_tabs, &QWidget::customContextMenuRequested, this, &c_editor_area::show_tab_menu);
    connect(m_kebab, &QAbstractButton::clicked, this,
            [this]() { show_tab_menu(m_tabs->mapFromGlobal(m_kebab->mapToGlobal(QPoint(0, m_kebab->height())))); });
}

c_code_editor* c_editor_area::open_file(const QString& path)
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    m_recent.removeAll(absolute);
    m_recent.prepend(absolute);
    while (m_recent.size() > 30)
    {
        m_recent.removeLast();
    }

    for (int i = 0; i < m_tabs->count(); ++i)
    {
        auto* editor = m_tabs->tabData(i).value<c_code_editor*>();
        if (editor->file_path() == absolute)
        {
            m_tabs->setCurrentIndex(i);
            return editor;
        }
    }

    auto* editor = new c_code_editor(m_stack);
    if (!editor->load_file(absolute))
    {
        delete editor;
        return nullptr;
    }
    editor->set_line_numbers_visible(m_line_numbers);
    if (m_zoom != 0)
    {
        editor->zoom(m_zoom);
    }
    m_stack->addWidget(editor);
    emit editor_created(editor);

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
    connect(editor->document(), &QTextDocument::modificationChanged, this,
            [this, editor]() { update_tab_title(editor); });

    const QFileInfo info(absolute);
    const int index = m_tabs->addTab(info.fileName());
    if (editor_options_t::current().tab_show_icon)
    {
        // Measured in IntelliJ: icon 8 px inside the tab border, title 4 px after the icon.
        auto* icon = new QLabel(m_tabs);
        QPixmap pixmap(52, 32);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);
        {
            QPainter painter(&pixmap);
            c_icon_painter::file_icon(info.fileName()).paint(&painter, QRect(9, 0, 16, 16));
        }
        icon->setPixmap(pixmap);
        icon->setFixedSize(24, 16);
        icon->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        icon->setAttribute(Qt::WA_TransparentForMouseEvents);
        icon->setStyleSheet(QStringLiteral("background: transparent;"));
        m_tabs->setTabButton(index, QTabBar::LeftSide, icon);
    }
    m_tabs->setTabData(index, QVariant::fromValue(editor));
    m_tabs->setTabToolTip(index, absolute);

    auto* close = new c_flat_button(e_icon::close_small, {}, e_button_style::ghost, m_tabs);
    close->setFixedSize(18, 18);
    close->set_icon_color(get_palette().text_muted);
    connect(close, &QAbstractButton::clicked, this,
            [this, editor]()
            {
                for (int i = 0; i < m_tabs->count(); ++i)
                {
                    if (m_tabs->tabData(i).value<c_code_editor*>() == editor)
                    {
                        close_tab(i);
                    }
                }
            });
    m_tabs->setTabButton(index, QTabBar::RightSide, close);
    update_tab_title(editor);
    if (m_tabs->currentIndex() == index)
    {
        emit m_tabs->currentChanged(index);
    }
    else
    {
        m_tabs->setCurrentIndex(index);
    }
    m_tab_row->show();
    enforce_tab_limit();
    return editor;
}

c_code_editor* c_editor_area::current_editor() const
{
    const int index = m_tabs->currentIndex();
    return index >= 0 ? m_tabs->tabData(index).value<c_code_editor*>() : nullptr;
}

QList<c_code_editor*> c_editor_area::editors() const
{
    QList<c_code_editor*> list;
    for (int i = 0; i < m_tabs->count(); ++i)
    {
        list << m_tabs->tabData(i).value<c_code_editor*>();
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
    if (index < 0 || index >= m_tabs->count())
    {
        return false;
    }
    auto* editor = m_tabs->tabData(index).value<c_code_editor*>();
    if (editor->document()->isModified())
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
    m_tabs->removeTab(index);
    m_stack->removeWidget(editor);
    editor->deleteLater();
    if (m_tabs->count() == 0)
    {
        m_stack->setCurrentIndex(0);
        m_tab_row->hide();
        emit current_editor_changed(nullptr);
    }
    return true;
}

bool c_editor_area::close_all()
{
    while (m_tabs->count() > 0)
    {
        if (!close_tab(m_tabs->count() - 1))
        {
            return false;
        }
    }
    return true;
}

void c_editor_area::cycle_tab(bool forward)
{
    const int count = m_tabs->count();
    if (count > 1)
    {
        m_tabs->setCurrentIndex((m_tabs->currentIndex() + (forward ? 1 : count - 1)) % count);
    }
}

QStringList c_editor_area::recent_files() const
{
    return m_recent;
}

void c_editor_area::reload_from_disk()
{
    for (c_code_editor* editor : editors())
    {
        if (editor->document()->isModified())
        {
            continue;
        }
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
    // Settings › Editor › Editor Tabs › Tab limit: close the oldest unmodified tabs (never the current one).
    const int limit = qMax(1, editor_options_t::current().tab_limit);
    for (int i = 0; m_tabs->count() > limit && i < m_tabs->count();)
    {
        auto* editor = m_tabs->tabData(i).value<c_code_editor*>();
        if (i != m_tabs->currentIndex() && editor && !editor->document()->isModified())
        {
            close_tab(i);
            continue;
        }
        ++i;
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
    auto* box = static_cast<QVBoxLayout*>(layout());
    box->insertWidget(1, widget);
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
    for (int i = 0; i < m_tabs->count(); ++i)
    {
        if (m_tabs->tabData(i).value<c_code_editor*>() != editor)
        {
            continue;
        }
        const editor_options_t& o = editor_options_t::current();
        const QFileInfo info(editor->file_path());
        const QString name = o.tab_show_extension || info.completeBaseName().isEmpty() ? info.fileName()
                                                                                       : info.completeBaseName();
        // Settings › Editor › Editor Tabs › Mark modified.
        m_tabs->setTabText(i, o.tab_mark_modified && editor->document()->isModified() ? QLatin1Char('*') + name : name);
    }
}

void c_editor_area::show_tab_menu(const QPoint& pos)
{
    const int index = m_tabs->tabAt(pos) >= 0 ? m_tabs->tabAt(pos) : m_tabs->currentIndex();
    QMenu menu(this);
    QAction* close = menu.addAction(tr("Close\tCtrl+F4"));
    QAction* others = menu.addAction(tr("Close Other Tabs"));
    QAction* all = menu.addAction(tr("Close All Tabs"));
    menu.addSeparator();
    QAction* copy_path = menu.addAction(tr("Copy Path"));
    close->setEnabled(index >= 0);
    others->setEnabled(m_tabs->count() > 1);
    all->setEnabled(m_tabs->count() > 0);
    copy_path->setEnabled(index >= 0);

    QAction* chosen = menu.exec(m_tabs->mapToGlobal(pos));
    if (!chosen)
    {
        return;
    }
    if (chosen == close)
    {
        close_tab(index);
    }
    else if (chosen == all)
    {
        close_all();
    }
    else if (chosen == copy_path)
    {
        QGuiApplication::clipboard()->setText(m_tabs->tabData(index).value<c_code_editor*>()->file_path());
    }
    else if (chosen == others)
    {
        c_code_editor* keep = m_tabs->tabData(index).value<c_code_editor*>();
        for (int i = m_tabs->count() - 1; i >= 0; --i)
        {
            if (m_tabs->tabData(i).value<c_code_editor*>() != keep)
            {
                close_tab(i);
            }
        }
    }
}

} // namespace ts_ide
