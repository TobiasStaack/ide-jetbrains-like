/**
 * @file debug/debug_view.cpp
 * @brief "Debug" tool window, Evaluate dialog and View Breakpoints dialog.
 */
#include "debug/debug_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "debug/debug_service.h"
#include "views/console_view.h"
#include "widgets/flat_button.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Item data role holding the children reference of a variable item.
constexpr int c_reference_role = Qt::UserRole + 1;
/// Item data role marking a watch item (holds the expression).
constexpr int c_watch_role = Qt::UserRole + 2;

/**
 * @brief Creates a 26 px toolbar button showing a reference icon.
 * @param svg     Icon resource name.
 * @param tooltip Tooltip.
 * @param parent  Parent.
 * @return Button.
 */
c_flat_button* make_tool_button(const QString& svg, const QString& tooltip, QWidget* parent)
{
    auto* button = new c_flat_button(e_icon::none, {}, e_button_style::ghost, parent);
    button->set_svg(svg);
    button->setFixedSize(26, 26);
    button->setToolTip(tooltip);
    return button;
}

/**
 * @brief Creates a 1 px separator line.
 * @param vertical True for a vertical line (in a horizontal toolbar).
 * @param parent   Parent.
 * @return Separator.
 */
QWidget* make_separator(bool vertical, QWidget* parent)
{
    auto* line = new QWidget(parent);
    if (vertical)
    {
        line->setFixedSize(1, 16);
    }
    else
    {
        line->setFixedSize(16, 1);
    }
    line->setAutoFillBackground(true);
    on_theme_changed(line,
                     [line]()
                     {
                         QPalette p = line->palette();
                         p.setColor(QPalette::Window, get_palette().separator);
                         line->setPalette(p);
                     });
    return line;
}

/**
 * @brief Removes the frame of an item view (the reference trees are flat).
 * @param view Item view.
 */
void flat(QFrame* view)
{
    view->setFrameShape(QFrame::NoFrame);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// Variable items
// ---------------------------------------------------------------------------------------------------------------

void fill_variable_item(QTreeWidgetItem* item, const debug_variable_t& variable)
{
    // The reference XValueNode presentation: "name = {type} value".
    QString text = variable.name;
    if (variable.error)
    {
        text += QStringLiteral(" = ") + variable.value;
        item->setForeground(0, get_palette().error);
    }
    else
    {
        text += QStringLiteral(" = ");
        if (!variable.type.isEmpty())
        {
            text += QLatin1Char('{') + variable.type + QStringLiteral("} ");
        }
        text += variable.value.isEmpty() && variable.reference > 0 ? QStringLiteral("{...}") : variable.value;
    }
    item->setText(0, text);
    item->setToolTip(0, variable.value);
    item->setData(0, c_reference_role, variable.reference);
    if (item->data(0, c_watch_role).toString().isEmpty())
    {
        const bool array = variable.value.startsWith(QLatin1String("std::vector")) ||
                           variable.value.contains(QLatin1String(" of length ")) || variable.type.contains('[');
        item->setIcon(0, c_icon_painter::svg_icon(variable.reference == 0 ? QStringLiteral("dbg_primitive")
                                                  : array                 ? QStringLiteral("dbg_array")
                                                                          : QStringLiteral("dbg_object")));
    }
    qDeleteAll(item->takeChildren());
    if (variable.reference > 0)
    {
        item->addChild(new QTreeWidgetItem(QStringList { QObject::tr("Collecting data...") }));
    }
}

void expand_variable_item(c_debug_session* session, QTreeWidgetItem* item)
{
    const int reference = item->data(0, c_reference_role).toInt();
    if (reference <= 0 || item->data(0, Qt::UserRole + 3).toBool())
    {
        return;
    }
    item->setData(0, Qt::UserRole + 3, true);
    QTreeWidget* tree = item->treeWidget();
    QPointer<QTreeWidget> guard = tree;
    session->variables(reference,
                       [guard, item](const QList<debug_variable_t>& children)
                       {
                           if (!guard)
                           {
                               return;
                           }
                           // The item may have been removed while the request was pending.
                           bool alive = false;
                           for (QTreeWidgetItemIterator it(guard); *it; ++it)
                           {
                               if (*it == item)
                               {
                                   alive = true;
                                   break;
                               }
                           }
                           if (!alive)
                           {
                               return;
                           }
                           qDeleteAll(item->takeChildren());
                           for (const debug_variable_t& child : children)
                           {
                               auto* child_item = new QTreeWidgetItem(item);
                               fill_variable_item(child_item, child);
                           }
                       });
}

// ---------------------------------------------------------------------------------------------------------------
// c_evaluate_dialog
// ---------------------------------------------------------------------------------------------------------------

c_evaluate_dialog::c_evaluate_dialog(c_debug_session* session, const QString& expression, QWidget* parent)
    : QDialog(parent), m_session(session)
{
    setWindowTitle(tr("Evaluate"));
    resize(640, 420);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Expression:"), this));
    m_expression = new QComboBox(this);
    m_expression->setEditable(true);
    m_expression->setInsertPolicy(QComboBox::NoInsert);
    const QStringList history = QSettings().value(QStringLiteral("debugger/evaluate_history")).toStringList();
    m_expression->addItems(history);
    m_expression->setEditText(expression);
    m_expression->lineEdit()->setPlaceholderText(tr("Expression"));
    layout->addWidget(m_expression);
    layout->addWidget(new QLabel(tr("Result:"), this));
    m_result = new QTreeWidget(this);
    m_result->setHeaderHidden(true);
    m_result->setColumnCount(1);
    layout->addWidget(m_result, 1);
    connect(m_result, &QTreeWidget::itemExpanded, this,
            [this](QTreeWidgetItem* item) { expand_variable_item(m_session, item); });

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* evaluate_button = buttons->addButton(tr("Evaluate"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Close);
    evaluate_button->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &c_evaluate_dialog::evaluate);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_expression->lineEdit(), &QLineEdit::returnPressed, this, &c_evaluate_dialog::evaluate);
    if (!expression.isEmpty())
    {
        evaluate();
    }
}

void c_evaluate_dialog::evaluate()
{
    const QString expression = m_expression->currentText().trimmed();
    if (expression.isEmpty())
    {
        return;
    }
    QStringList history = QSettings().value(QStringLiteral("debugger/evaluate_history")).toStringList();
    history.removeAll(expression);
    history.prepend(expression);
    QSettings().setValue(QStringLiteral("debugger/evaluate_history"), history.mid(0, 50));
    m_result->clear();
    auto* pending = new QTreeWidgetItem(m_result, QStringList { tr("Evaluating...") });
    Q_UNUSED(pending);
    QPointer<c_evaluate_dialog> guard = this;
    m_session->evaluate(expression, QStringLiteral("watch"),
                        [guard](const debug_variable_t& result)
                        {
                            if (!guard)
                            {
                                return;
                            }
                            guard->m_result->clear();
                            auto* item = new QTreeWidgetItem(guard->m_result);
                            fill_variable_item(item, result);
                            if (!result.error)
                            {
                                item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("dbg_value")));
                            }
                        });
}

// ---------------------------------------------------------------------------------------------------------------
// Breakpoints dialog
// ---------------------------------------------------------------------------------------------------------------

namespace
{

/**
 * @brief The reference's Breakpoints dialog, reduced to line breakpoints.
 * @param parent   Parent widget.
 * @param navigate Called to open a breakpoint location.
 */
void show_breakpoints_dialog(QWidget* parent, const std::function<void(const QString&, int)>& navigate)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Breakpoints"));
    dialog.resize(560, 380);
    auto* layout = new QVBoxLayout(&dialog);
    auto* toolbar = new QHBoxLayout();
    auto* remove = make_tool_button(QStringLiteral("remove"), QObject::tr("Remove (Delete)"), &dialog);
    toolbar->addWidget(remove);
    toolbar->addStretch(1);
    layout->addLayout(toolbar);
    auto* tree = new QTreeWidget(&dialog);
    tree->setHeaderHidden(true);
    layout->addWidget(tree, 1);

    const auto fill = [tree]()
    {
        tree->clear();
        auto* group = new QTreeWidgetItem(tree, QStringList { QObject::tr("Line Breakpoints") });
        group->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("dbg_breakpoint")));
        group->setFirstColumnSpanned(true);
        const QMap<QString, QList<int>> all = c_debug_service::instance()->all_breakpoints();
        for (auto it = all.begin(); it != all.end(); ++it)
        {
            for (int line : it.value())
            {
                auto* item = new QTreeWidgetItem(
                    group, QStringList { QStringLiteral("%1:%2").arg(QFileInfo(it.key()).fileName()).arg(line) });
                item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("dbg_breakpoint")));
                item->setToolTip(0, it.key());
                item->setData(0, Qt::UserRole, it.key());
                item->setData(0, Qt::UserRole + 1, line);
            }
        }
        tree->expandAll();
    };
    fill();
    const auto remove_selected = [tree, fill]()
    {
        for (QTreeWidgetItem* item : tree->selectedItems())
        {
            if (item->data(0, Qt::UserRole + 1).toInt() > 0)
            {
                c_debug_service::instance()->remove_breakpoint(item->data(0, Qt::UserRole).toString(),
                                                               item->data(0, Qt::UserRole + 1).toInt());
            }
        }
        fill();
    };
    QObject::connect(remove, &QAbstractButton::clicked, &dialog, remove_selected);
    auto* del = new QShortcut(QKeySequence::Delete, tree);
    QObject::connect(del, &QShortcut::activated, &dialog, remove_selected);
    QObject::connect(tree, &QTreeWidget::itemDoubleClicked, &dialog,
                     [&dialog, navigate](QTreeWidgetItem* item)
                     {
                         if (item->data(0, Qt::UserRole + 1).toInt() > 0)
                         {
                             navigate(item->data(0, Qt::UserRole).toString(), item->data(0, Qt::UserRole + 1).toInt());
                             dialog.accept();
                         }
                     });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// c_debug_page
// ---------------------------------------------------------------------------------------------------------------

c_debug_page::c_debug_page(c_debug_session* session, QWidget* parent) : QWidget(parent), m_session(session)
{
    const QString name = session->launch().name;
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // The reference's left vertical toolbar (XDebugSessionTab "DebugLeftToolbar" in the new UI).
    auto* left = new QVBoxLayout();
    left->setContentsMargins(6, 2, 4, 4);
    left->setSpacing(2);
    const auto add_left = [&](const QString& id, const QString& svg, const QString& tip)
    {
        c_flat_button* b = make_tool_button(svg, tip, this);
        left->addWidget(b);
        m_buttons.insert(id, b);
        connect(b, &QAbstractButton::clicked, this, [this, id]() { emit action_triggered(id); });
        return b;
    };
    add_left(QStringLiteral("debug.rerun"), QStringLiteral("dbg_rerun"), tr("Rerun '%1' (Ctrl+F5)").arg(name));
    add_left(QStringLiteral("debug.resume"), QStringLiteral("dbg_resume"), tr("Resume Program (F9)"));
    add_left(QStringLiteral("debug.pause"), QStringLiteral("dbg_pause"), tr("Pause Program"));
    add_left(QStringLiteral("debug.stop"), QStringLiteral("dbg_stop"), tr("Stop '%1' (Ctrl+F2)").arg(name));
    left->addWidget(make_separator(false, this), 0, Qt::AlignHCenter);
    add_left(QStringLiteral("debug.view_breakpoints"), QStringLiteral("dbg_view_breakpoints"),
             tr("View Breakpoints... (Ctrl+Shift+F8)"));
    c_flat_button* mute = add_left(QStringLiteral("debug.mute_breakpoints"), QStringLiteral("dbg_mute_breakpoints"),
                                   tr("Mute Breakpoints"));
    mute->setCheckable(true);
    mute->setChecked(c_debug_service::instance()->muted());
    connect(c_debug_service::instance(), &c_debug_service::breakpoints_changed, mute,
            [mute]() { mute->setChecked(c_debug_service::instance()->muted()); });
    left->addStretch(1);
    outer->addLayout(left);

    auto* right = new QVBoxLayout();
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    outer->addLayout(right, 1);

    // Top row: content tabs followed by the stepping toolbar (XDebuggerActions.TOOL_WINDOW_TOP_TOOLBAR_3_GROUP).
    auto* top = new QHBoxLayout();
    top->setContentsMargins(0, 2, 4, 2);
    top->setSpacing(2);
    const QStringList tabs { tr("Threads & Variables"), tr("Console"), session->adapter().name };
    for (int i = 0; i < tabs.size(); ++i)
    {
        auto* tab = new c_flat_button(e_icon::none, tabs[i], e_button_style::pill, this);
        tab->setCheckable(true);
        tab->setFixedHeight(26);
        top->addWidget(tab);
        m_content_tabs << tab;
        connect(tab, &QAbstractButton::clicked, this, [this, i]() { show_content(i); });
    }
    top->addSpacing(6);
    top->addWidget(make_separator(true, this));
    top->addSpacing(6);
    const auto add_top = [&](const QString& id, const QString& svg, const QString& tip)
    {
        c_flat_button* b = make_tool_button(svg, tip, this);
        top->addWidget(b);
        m_buttons.insert(id, b);
        connect(b, &QAbstractButton::clicked, this, [this, id]() { emit action_triggered(id); });
    };
    add_top(QStringLiteral("debug.step_over"), QStringLiteral("dbg_step_over"), tr("Step Over (F8)"));
    add_top(QStringLiteral("debug.step_into"), QStringLiteral("dbg_step_into"), tr("Step Into (F7)"));
    add_top(QStringLiteral("debug.force_step_into"), QStringLiteral("dbg_force_step_into"),
            tr("Force Step Into (Alt+Shift+F7)"));
    add_top(QStringLiteral("debug.step_out"), QStringLiteral("dbg_step_out"), tr("Step Out (Shift+F8)"));
    top->addSpacing(4);
    top->addWidget(make_separator(true, this));
    top->addSpacing(4);
    add_top(QStringLiteral("debug.run_to_cursor"), QStringLiteral("dbg_run_to_cursor"), tr("Run to Cursor (Alt+F9)"));
    add_top(QStringLiteral("debug.evaluate"), QStringLiteral("dbg_evaluate"), tr("Evaluate Expression... (Alt+F8)"));
    top->addStretch(1);
    right->addLayout(top);

    m_content = new QStackedWidget(this);
    right->addWidget(m_content, 1);

    // Threads & Variables: frames on the left, variables with inline watches on the right.
    auto* split = new QSplitter(Qt::Horizontal, m_content);
    split->setChildrenCollapsible(false);
    auto* frames_page = new QWidget(split);
    auto* frames_layout = new QVBoxLayout(frames_page);
    frames_layout->setContentsMargins(0, 0, 0, 0);
    frames_layout->setSpacing(0);
    m_threads = new QComboBox(frames_page);
    frames_layout->addWidget(m_threads);
    m_frames = new QListWidget(frames_page);
    flat(m_frames);
    frames_layout->addWidget(m_frames, 1);
    auto* vars_page = new QWidget(split);
    auto* vars_layout = new QVBoxLayout(vars_page);
    vars_layout->setContentsMargins(0, 0, 0, 0);
    vars_layout->setSpacing(0);
    m_evaluate = new QLineEdit(vars_page);
    m_evaluate->setPlaceholderText(tr("Evaluate expression (Enter) or add a watch (Ctrl+Shift+Enter)"));
    m_evaluate->setFrame(false);
    m_evaluate->setMinimumHeight(28);
    m_evaluate->installEventFilter(this);
    vars_layout->addWidget(m_evaluate);
    m_variables = new QTreeWidget(vars_page);
    m_variables->setHeaderHidden(true);
    flat(m_variables);
    m_variables->installEventFilter(this);
    vars_layout->addWidget(m_variables, 1);
    split->addWidget(frames_page);
    split->addWidget(vars_page);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 2);
    m_content->addWidget(split);

    m_console = new c_console_view(m_content);
    m_console->set_base_directory(session->launch().directory);
    m_content->addWidget(m_console);

    auto* debugger_page = new QWidget(m_content);
    auto* debugger_layout = new QVBoxLayout(debugger_page);
    debugger_layout->setContentsMargins(0, 0, 0, 0);
    debugger_layout->setSpacing(0);
    m_debugger_console = new c_console_view(debugger_page);
    auto* command = new QLineEdit(debugger_page);
    command->setPlaceholderText(tr("Type a %1 command (Enter to send)").arg(session->adapter().name));
    debugger_layout->addWidget(m_debugger_console, 1);
    debugger_layout->addWidget(command);
    m_content->addWidget(debugger_page);

    on_theme_changed(this,
                     [this, command]()
                     {
                         const palette_t& p = get_palette();
                         const QString css = QStringLiteral("background: %1; color: %2; border: none;")
                                                 .arg(css_colour(p.island_bg), css_colour(p.text));
                         m_frames->setStyleSheet(QStringLiteral("QListWidget { %1 }").arg(css));
                         m_variables->setStyleSheet(QStringLiteral("QTreeWidget { %1 }").arg(css));
                         m_evaluate->setStyleSheet(
                             QStringLiteral("QLineEdit { background: %1; color: %2; border: none; border-bottom: 1px "
                                            "solid %3; padding-left: 8px; }")
                                 .arg(css_colour(p.island_bg), css_colour(p.text), css_colour(p.separator)));
                         command->setStyleSheet(m_evaluate->styleSheet());
                     });

    m_watches = QSettings().value(QStringLiteral("debugger/watches")).toStringList();

    connect(m_threads, &QComboBox::activated, this,
            [this](int index) { m_session->select_thread(m_threads->itemData(index).toInt()); });
    connect(m_frames, &QListWidget::currentRowChanged, this,
            [this](int row)
            {
                if (!m_updating && row >= 0 && row != m_session->current_frame())
                {
                    m_session->select_frame(row);
                }
            });
    connect(m_frames, &QListWidget::itemActivated, this,
            [this](QListWidgetItem* item)
            {
                const int row = m_frames->row(item);
                if (row >= 0 && row < m_session->frames().size() && !m_session->frames()[row].file.isEmpty())
                {
                    emit location_activated(m_session->frames()[row].file, m_session->frames()[row].line, 1);
                }
            });
    connect(m_variables, &QTreeWidget::itemExpanded, this,
            [this](QTreeWidgetItem* item) { expand_variable_item(m_session, item); });
    connect(m_evaluate, &QLineEdit::returnPressed, this,
            [this]()
            {
                const QString expression = m_evaluate->text().trimmed();
                if (expression.isEmpty())
                {
                    return;
                }
                m_session->evaluate(expression, QStringLiteral("watch"),
                                    [this](const debug_variable_t& result)
                                    {
                                        auto* item = new QTreeWidgetItem();
                                        fill_variable_item(item, result);
                                        item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("dbg_value")));
                                        m_variables->insertTopLevelItem(0, item);
                                        m_variables->setCurrentItem(item);
                                    });
            });
    connect(
        command, &QLineEdit::returnPressed, this,
        [this, command]()
        {
            const QString text = command->text();
            command->clear();
            m_debugger_console->append_text(QStringLiteral("> ") + text + QLatin1Char('\n'), get_palette().text_muted);
            m_session->evaluate(text, QStringLiteral("repl"),
                                [this](const debug_variable_t& result)
                                {
                                    if (!result.value.isEmpty())
                                    {
                                        m_debugger_console->append_text(result.value + QLatin1Char('\n'),
                                                                        result.error ? get_palette().error : QColor());
                                    }
                                });
        });
    connect(m_console, &c_console_view::location_activated, this, &c_debug_page::location_activated);
    connect(session, &c_debug_session::program_output, this, [this](const QString& text, bool error)
            { m_console->append_text(text, error ? get_palette().error : QColor()); });
    connect(session, &c_debug_session::debugger_output, this,
            [this](const QString& text) { m_debugger_console->append_text(text); });
    connect(
        session, &c_debug_session::exited, this, [this](int code)
        { m_console->append_text(tr("\nProcess finished with exit code %1\n").arg(code), get_palette().text_muted); });
    connect(session, &c_debug_session::state_changed, this, &c_debug_page::update_state);
    connect(session, &c_debug_session::frames_changed, this, &c_debug_page::update_frames);
    connect(session, &c_debug_session::frame_selected, this, &c_debug_page::update_variables);

    m_console->append_text(session->launch().program + QLatin1Char(' ') +
                               session->launch().arguments.join(QLatin1Char(' ')) + QLatin1Char('\n'),
                           get_palette().text_muted);
    show_content(0);
    update_state();
    update_frames();
    update_variables();
}

c_debug_session* c_debug_page::session() const
{
    return m_session;
}

void c_debug_page::show_content(int index)
{
    m_content->setCurrentIndex(index);
    for (int i = 0; i < m_content_tabs.size(); ++i)
    {
        m_content_tabs[i]->setChecked(i == index);
    }
}

void c_debug_page::add_watch_from_field()
{
    const QString expression = m_evaluate->text().trimmed();
    if (expression.isEmpty() || m_watches.contains(expression))
    {
        return;
    }
    m_watches.append(expression);
    save_watches();
    m_evaluate->clear();
    update_variables();
}

void c_debug_page::save_watches() const
{
    QSettings().setValue(QStringLiteral("debugger/watches"), m_watches);
}

bool c_debug_page::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress)
    {
        auto* key = static_cast<QKeyEvent*>(event);
        if (watched == m_evaluate && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
            key->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier))
        {
            add_watch_from_field();
            return true;
        }
        if (watched == m_variables && key->key() == Qt::Key_Delete && m_variables->currentItem())
        {
            const QString watch = m_variables->currentItem()->data(0, c_watch_role).toString();
            if (!watch.isEmpty())
            {
                m_watches.removeAll(watch);
                save_watches();
            }
            delete m_variables->currentItem();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void c_debug_page::update_state()
{
    const e_debug_state state = m_session->state();
    const bool suspended = state == e_debug_state::suspended;
    const bool alive = state != e_debug_state::terminated;
    for (const QString& id :
         { QStringLiteral("debug.resume"), QStringLiteral("debug.step_over"), QStringLiteral("debug.step_into"),
           QStringLiteral("debug.force_step_into"), QStringLiteral("debug.step_out"),
           QStringLiteral("debug.run_to_cursor"), QStringLiteral("debug.evaluate") })
    {
        m_buttons.value(id)->setEnabled(suspended);
    }
    m_buttons.value(QStringLiteral("debug.pause"))->setEnabled(state == e_debug_state::running);
    m_buttons.value(QStringLiteral("debug.stop"))->setEnabled(alive);
    m_evaluate->setEnabled(suspended);
}

void c_debug_page::update_frames()
{
    m_updating = true;
    m_threads->clear();
    for (const debug_thread_t& thread : m_session->threads())
    {
        m_threads->addItem(c_icon_painter::svg_icon(thread.id == m_session->current_thread()
                                                        ? QStringLiteral("dbg_thread_at_bp")
                                                        : QStringLiteral("dbg_thread_running")),
                           QStringLiteral("\"%1\"@%2 in group \"%1\": %3")
                               .arg(thread.name)
                               .arg(thread.id)
                               .arg(m_session->state() == e_debug_state::suspended ? tr("SUSPENDED") : tr("RUNNING")),
                           thread.id);
        if (thread.id == m_session->current_thread())
        {
            m_threads->setCurrentIndex(m_threads->count() - 1);
        }
    }
    m_threads->setVisible(m_threads->count() > 0);
    m_frames->clear();
    for (const debug_frame_t& frame : m_session->frames())
    {
        QString text = frame.name;
        if (!frame.file.isEmpty())
        {
            text += QStringLiteral(" %1:%2").arg(QFileInfo(frame.file).fileName()).arg(frame.line);
        }
        auto* item = new QListWidgetItem(c_icon_painter::svg_icon(QStringLiteral("dbg_frame")), text, m_frames);
        if (frame.file.isEmpty() || !QFileInfo::exists(frame.file))
        {
            item->setForeground(get_palette().text_muted);
        }
    }
    if (m_session->frames().isEmpty())
    {
        auto* item = new QListWidgetItem(m_session->state() == e_debug_state::running ? tr("The application is running")
                                                                                      : tr("Frames are not available"),
                                         m_frames);
        item->setFlags(Qt::NoItemFlags);
        item->setForeground(get_palette().text_muted);
    }
    m_frames->setCurrentRow(m_session->current_frame());
    m_updating = false;
}

void c_debug_page::update_variables()
{
    if (m_session->current_frame() >= 0)
    {
        m_updating = true;
        m_frames->setCurrentRow(m_session->current_frame());
        m_updating = false;
    }
    m_variables->clear();
    const bool suspended = m_session->state() == e_debug_state::suspended;
    if (!suspended)
    {
        auto* item = new QTreeWidgetItem(m_variables, QStringList { m_session->state() == e_debug_state::terminated
                                                                        ? tr("Variables are not available")
                                                                        : tr("The application is running") });
        item->setFlags(Qt::NoItemFlags);
        item->setForeground(0, get_palette().text_muted);
        return;
    }
    // Watches are shown inline above the variables (the reference's "Show watches in Variables tab").
    for (const QString& watch : std::as_const(m_watches))
    {
        auto* item = new QTreeWidgetItem(m_variables, QStringList { watch });
        item->setData(0, c_watch_role, watch);
        item->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("dbg_watch")));
        QPointer<QTreeWidget> guard = m_variables;
        m_session->evaluate(watch, QStringLiteral("watch"),
                            [guard, item](const debug_variable_t& result)
                            {
                                if (!guard)
                                {
                                    return;
                                }
                                for (int i = 0; i < guard->topLevelItemCount(); ++i)
                                {
                                    if (guard->topLevelItem(i) == item)
                                    {
                                        fill_variable_item(item, result);
                                        return;
                                    }
                                }
                            });
    }
    const QList<QPair<QString, int>>& scopes = m_session->scopes();
    for (int s = 0; s < scopes.size(); ++s)
    {
        // Arguments and locals are shown flat like the reference; registers and globals are groups.
        QTreeWidgetItem* parent = nullptr;
        if (scopes[s].first.contains(QLatin1String("Register")) || scopes[s].first.contains(QLatin1String("Global")))
        {
            parent = new QTreeWidgetItem(m_variables, QStringList { scopes[s].first });
            parent->setIcon(0, c_icon_painter::svg_icon(QStringLiteral("dbg_variables_tab")));
            parent->setData(0, c_reference_role, scopes[s].second);
            parent->setData(0, Qt::UserRole + 4, true); // Marks a scope group.
            parent->addChild(new QTreeWidgetItem(QStringList { tr("Collecting data...") }));
            continue;
        }
        QPointer<QTreeWidget> guard = m_variables;
        const int frame = m_session->current_frame();
        m_session->variables(scopes[s].second,
                             [this, guard, frame](const QList<debug_variable_t>& vars)
                             {
                                 if (!guard || frame != m_session->current_frame())
                                 {
                                     return;
                                 }
                                 // Before the scope groups (registers), after watches and earlier scopes.
                                 int insert_at = guard->topLevelItemCount();
                                 while (insert_at > 0 &&
                                        guard->topLevelItem(insert_at - 1)->data(0, Qt::UserRole + 4).toBool())
                                 {
                                     --insert_at;
                                 }
                                 for (const debug_variable_t& v : vars)
                                 {
                                     auto* item = new QTreeWidgetItem();
                                     fill_variable_item(item, v);
                                     guard->insertTopLevelItem(qMin(insert_at++, guard->topLevelItemCount()), item);
                                 }
                             });
    }
}

// ---------------------------------------------------------------------------------------------------------------
// c_debug_view
// ---------------------------------------------------------------------------------------------------------------

c_debug_view::c_debug_view(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 4);
    layout->setSpacing(0);
    m_tabs = new QTabBar(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(false);
    on_theme_changed(m_tabs,
                     [this]()
                     {
                         m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 4px 8px; margin: 0px 2px 4px 2px;
                       border: 1px solid transparent; border-radius: 6px; }
        QTabBar::tab:selected { background: %2; }
        QTabBar::tab:hover:!selected { background: %3; }
    )")
                                                   .arg(get_palette().text.name(), get_palette().selection.name(),
                                                        css_colour(get_palette().button_hover)));
                     });
    m_pages = new QStackedWidget(this);
    m_empty = new QLabel(tr("No debug sessions"), m_pages);
    m_empty->setAlignment(Qt::AlignCenter);
    on_theme_changed(m_empty, [this]()
                     { m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name())); });
    m_pages->addWidget(m_empty);
    layout->addWidget(m_tabs);
    layout->addWidget(m_pages, 1);
    m_tabs->hide();

    c_debug_service* service = c_debug_service::instance();
    connect(service, &c_debug_service::session_created, this, &c_debug_view::add_session);
    connect(service, &c_debug_service::session_closing, this,
            [this](c_debug_session* session)
            {
                for (int i = 0; i < m_tabs->count(); ++i)
                {
                    if (m_tabs->tabData(i).value<QObject*>() == session)
                    {
                        QWidget* page = m_pages->widget(i + 1);
                        m_tabs->removeTab(i);
                        m_pages->removeWidget(page);
                        page->deleteLater();
                        break;
                    }
                }
                m_tabs->setVisible(m_tabs->count() > 0);
                m_pages->setCurrentIndex(m_tabs->count() > 0 ? m_tabs->currentIndex() + 1 : 0);
            });
    connect(m_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                m_pages->setCurrentIndex(index + 1);
                c_debug_service::instance()->set_current_session(
                    index >= 0 ? qobject_cast<c_debug_session*>(m_tabs->tabData(index).value<QObject*>()) : nullptr);
            });
    connect(m_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                if (auto* session = qobject_cast<c_debug_session*>(m_tabs->tabData(index).value<QObject*>()))
                {
                    c_debug_service::instance()->close_session(session);
                }
            });
}

void c_debug_view::set_editor_context(const std::function<bool(QString&, int&, QString&)>& provider)
{
    m_editor = provider;
}

c_debug_page* c_debug_view::current_page() const
{
    return qobject_cast<c_debug_page*>(m_pages->currentWidget());
}

void c_debug_view::add_session(c_debug_session* session)
{
    auto* page = new c_debug_page(session, m_pages);
    // The first addTab() makes the tab current before its data is set; the session is made current below.
    const QSignalBlocker blocker(m_tabs);
    const int index = m_tabs->addTab(c_icon_painter::svg_icon(QStringLiteral("dbg_tool")), session->launch().name);
    m_tabs->setTabData(index, QVariant::fromValue<QObject*>(session));
    m_pages->insertWidget(index + 1, page);
    m_tabs->show();
    m_tabs->setCurrentIndex(index);
    c_debug_service::instance()->set_current_session(session);
    m_pages->setCurrentIndex(index + 1);
    connect(page, &c_debug_page::action_triggered, this, [this](const QString& id) { trigger(id); });
    connect(page, &c_debug_page::location_activated, this, &c_debug_view::location_activated);
    emit session_started();
}

bool c_debug_view::trigger(const QString& id)
{
    c_debug_service* service = c_debug_service::instance();
    if (id == QLatin1String("debug.view_breakpoints"))
    {
        show_breakpoints_dialog(this,
                                [this](const QString& file, int line) { emit location_activated(file, line, 1); });
        return true;
    }
    if (id == QLatin1String("debug.mute_breakpoints"))
    {
        service->set_muted(!service->muted());
        return true;
    }
    if (id == QLatin1String("debug.toggle_breakpoint"))
    {
        QString file;
        QString word;
        int line = 0;
        if (m_editor && m_editor(file, line, word) && !file.isEmpty())
        {
            service->toggle_breakpoint(file, line);
        }
        return true;
    }
    c_debug_session* session = service->current_session();
    if (!session)
    {
        return id.startsWith(QLatin1String("debug."));
    }
    if (id == QLatin1String("debug.rerun"))
    {
        session->start();
    }
    else if (id == QLatin1String("debug.resume"))
    {
        session->resume();
    }
    else if (id == QLatin1String("debug.pause"))
    {
        session->pause();
    }
    else if (id == QLatin1String("debug.stop"))
    {
        session->stop();
    }
    else if (id == QLatin1String("debug.step_over"))
    {
        session->step_over();
    }
    else if (id == QLatin1String("debug.step_into"))
    {
        session->step_into();
    }
    else if (id == QLatin1String("debug.force_step_into"))
    {
        session->force_step_into();
    }
    else if (id == QLatin1String("debug.step_out"))
    {
        session->step_out();
    }
    else if (id == QLatin1String("debug.run_to_cursor"))
    {
        QString file;
        QString word;
        int line = 0;
        if (m_editor && m_editor(file, line, word))
        {
            session->run_to_cursor(file, line);
        }
    }
    else if (id == QLatin1String("debug.evaluate"))
    {
        if (session->state() != e_debug_state::suspended)
        {
            return true;
        }
        QString file;
        QString word;
        int line = 0;
        if (m_editor)
        {
            m_editor(file, line, word);
        }
        auto* dialog = new c_evaluate_dialog(session, word, window());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
    }
    else
    {
        return false;
    }
    return true;
}

} // namespace ts_ide
