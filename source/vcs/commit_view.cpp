/**
 * @file vcs/commit_view.cpp
 * @brief Implementation of c_commit_view and the diff viewer.
 */
#include "vcs/commit_view.h"
#include "core/check_icons.h"
#include "core/icon_painter.h"
#include "core/user_prefs.h"
#include "vcs/git_service.h"
#include "widgets/diff_viewer.h"
#include "widgets/flat_button.h"
#include "widgets/help_tooltip.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QTextCursor>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <functional>

namespace ts_ide
{

/// Item role storing the repository-relative path (files only).
static constexpr int k_rel_role = Qt::UserRole + 1;
/// Item role storing the grey suffix (path hint of a file, file count of a group node).
static constexpr int k_hint_role = Qt::UserRole + 2;

/// Tree.rowHeight of the reference theme.
static constexpr int k_row_height = 24;
/// Settings keys of the commit options.
static const char* const k_key_sign_off = "commit/sign_off";
static const char* const k_key_run_hooks = "commit/run_hooks";
static const char* const k_key_group_directory = "commit/group_directory";

/**
 * @brief Returns the settings store shared with the Settings dialog.
 * @return Settings object.
 */
static QSettings commit_store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

/**
 * @brief Formats the grey node count like the reference "changes.nodetitle.changecount".
 * @param count Number of files.
 * @return "1 file" / "N files", empty for zero (the reference then shows no count).
 */
static QString count_text(int count)
{
    if (count == 0)
    {
        return {};
    }
    return count == 1 ? QObject::tr("1 file") : QObject::tr("%1 files").arg(count);
}

/**
 * @brief Tree delegate laying out a row like the reference ChangesTreeCellRenderer: the ThreeStateCheckBox cell
 *        (CheckBox.iconSize, no border in a renderer), then the ColoredTreeCellRenderer with its 2 px left ipad, the
 *        16 px icon, the 2 px icon text gap, the name and the GRAYED hint.
 */
class c_change_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /**
     * @brief Paints the row background by the style, then the check box, icon and text segments.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Model index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString text = opt.text;
        const QString hint = index.data(k_hint_role).toString();
        const QIcon icon = opt.icon;
        const bool checkable = opt.features & QStyleOptionViewItem::HasCheckIndicator;
        const Qt::CheckState state = opt.checkState;
        const bool enabled = opt.state & QStyle::State_Enabled;
        opt.text.clear();
        opt.icon = QIcon();
        opt.features &= ~(QStyleOptionViewItem::HasCheckIndicator | QStyleOptionViewItem::HasDecoration |
                          QStyleOptionViewItem::HasDisplay);
        const QWidget* widget = opt.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        const QRect row = option.rect;
        int x = row.left();
        if (checkable)
        {
            paint_check_icon(*painter, check_cell(row), e_check_kind::check_box, state, false, enabled);
            x += check_metrics(e_check_kind::check_box).cell;
        }
        x += k_renderer_ipad;
        if (!icon.isNull())
        {
            icon.paint(painter, QRect(x, row.top() + (row.height() - 16) / 2, 16, 16), Qt::AlignCenter,
                       enabled ? QIcon::Normal : QIcon::Disabled);
            x += 16 + k_icon_text_gap;
        }

        const QRect rect(x, row.top(), qMax(0, row.right() + 1 - x), row.height());
        painter->save();
        painter->setFont(opt.font);
        const QVariant fg = index.data(Qt::ForegroundRole);
        const bool selected = (opt.state & QStyle::State_Selected) != 0;
        const bool focused = view_has_focus(opt.widget);
        painter->setPen(
            row_text_color(fg.isValid() ? fg.value<QBrush>().color() : get_palette().text, selected, focused));
        const QFontMetrics metrics(opt.font);
        const QString shown = metrics.elidedText(text, Qt::ElideRight, rect.width());
        painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft, shown);
        if (!hint.isEmpty() && shown == text)
        {
            const int hint_x = rect.left() + metrics.horizontalAdvance(text);
            QFont regular = opt.font;
            regular.setWeight(QFont::Normal);
            painter->setFont(regular);
            painter->setPen(row_text_color(get_palette().text_muted, selected, focused));
            const QFontMetrics hint_metrics(regular);
            painter->drawText(
                QRect(hint_x, rect.top(), rect.right() - hint_x, rect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                hint_metrics.elidedText(QStringLiteral("  ") + hint, Qt::ElideRight, qMax(0, rect.right() - hint_x)));
        }
        painter->restore();
    }

    /**
     * @brief Toggles the inclusion on a click into the check box cell (ChangesTree.getPathIfCheckBoxClicked: the
     *        whole cell is the hit area); keys are handled by the base class.
     * @param event  Event.
     * @param model  Model.
     * @param option Style option.
     * @param index  Model index.
     * @return True when the event was consumed.
     */
    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
                     const QModelIndex& index) override
    {
        const QEvent::Type type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease &&
            type != QEvent::MouseButtonDblClick)
        {
            return QStyledItemDelegate::editorEvent(event, model, option, index);
        }
        const Qt::ItemFlags flags = model->flags(index);
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (!(flags & Qt::ItemIsUserCheckable) || !(flags & Qt::ItemIsEnabled) ||
            !(option.state & QStyle::State_Enabled) || mouse->button() != Qt::LeftButton ||
            !check_cell(option.rect).contains(mouse->position().toPoint()))
        {
            return false;
        }
        if (type != QEvent::MouseButtonRelease)
        {
            return true;
        }
        const auto state = static_cast<Qt::CheckState>(index.data(Qt::CheckStateRole).toInt());
        Qt::CheckState next = state == Qt::Checked ? Qt::Unchecked : Qt::Checked;
        if (flags & Qt::ItemIsUserTristate)
        {
            next = static_cast<Qt::CheckState>((state + 1) % 3);
        }
        return model->setData(index, next, Qt::CheckStateRole);
    }

    /**
     * @brief Returns the row size with the reference row height.
     * @param option Style option.
     * @param index  Model index.
     * @return Size hint.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(k_row_height);
        return size;
    }

private:
    static constexpr int k_renderer_ipad = 2; ///< SimpleColoredComponent ipad left.
    static constexpr int k_icon_text_gap = 2; ///< SimpleColoredComponent icon text gap.

    /**
     * @brief Returns the check box cell of a row.
     * @param row Row rectangle.
     * @return Cell at the start of the row.
     */
    static QRect check_cell(const QRect& row)
    {
        return { row.left(), row.top(), check_metrics(e_check_kind::check_box).cell, row.height() };
    }
};

/**
 * @brief Plain text editor of the commit message with the reference CommitInputBorder (rounded outline, focus ring).
 */
class c_commit_message_edit : public QPlainTextEdit
{
public:
    using QPlainTextEdit::QPlainTextEdit;

protected:
    /**
     * @brief Repaints the frame when the focus changes.
     * @param event Focus event.
     */
    void focusInEvent(QFocusEvent* event) override
    {
        QPlainTextEdit::focusInEvent(event);
        if (parentWidget())
        {
            parentWidget()->update();
        }
    }

    /**
     * @brief Repaints the frame when the focus changes.
     * @param event Focus event.
     */
    void focusOutEvent(QFocusEvent* event) override
    {
        QPlainTextEdit::focusOutEvent(event);
        if (parentWidget())
        {
            parentWidget()->update();
        }
    }
};

/**
 * @brief Frame around the commit message painting the rounded field border of the reference.
 */
class c_commit_message_frame : public QWidget
{
public:
    using QWidget::QWidget;

    QPlainTextEdit* m_edit = nullptr; ///< Framed editor.

protected:
    /**
     * @brief Paints the editor background and the 1 px border (accent while focused).
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        const palette_t& pal = get_palette();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool focused = m_edit && m_edit->hasFocus();
        const QRectF rect = QRectF(this->rect()).adjusted(1, 1, -1, -1);
        painter.setBrush(pal.island_bg);
        painter.setPen(QPen(focused ? pal.accent : pal.field_border, focused ? 2.0 : 1.0));
        painter.drawRoundedRect(rect, 4, 4);
    }
};

void show_diff_dialog(QWidget* parent, const QString& title, const QString& diff)
{
    if (diff.contains(QLatin1String("\n@@ ")) || diff.startsWith(QLatin1String("@@ ")))
    {
        show_unified_diff_dialog(parent, title, diff);
        return;
    }
    const palette_t& pal = get_palette();
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Diff: %1").arg(title));
    dialog.resize(1000, 700);
    dialog.setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));
    auto* layout = new QVBoxLayout(&dialog);
    auto* view = new QPlainTextEdit(&dialog);
    view->setReadOnly(true);
    view->setFont(editor_font());
    view->setLineWrapMode(QPlainTextEdit::NoWrap);
    on_theme_changed(
        view,
        [=]()
        {
            const palette_t& pal = get_palette();
            view->setStyleSheet(
                QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: none; border-radius: 8px; }")
                    .arg(pal.island_bg.name(), pal.editor_text.name()));
        });
    layout->addWidget(view);

    QTextCursor cursor(view->document());
    for (const QString& line : diff.split(QLatin1Char('\n')))
    {
        QTextCharFormat text;
        text.setForeground(pal.editor_text);
        QTextBlockFormat block;
        if (line.startsWith(QLatin1String("+++")) || line.startsWith(QLatin1String("---")) ||
            line.startsWith(QLatin1String("diff ")) || line.startsWith(QLatin1String("index ")))
        {
            text.setForeground(pal.text_muted);
        }
        else if (line.startsWith(QLatin1Char('+')))
        {
            block.setBackground(get_palette().diff_added_bg);
        }
        else if (line.startsWith(QLatin1Char('-')))
        {
            block.setBackground(get_palette().diff_deleted_bg);
        }
        else if (line.startsWith(QLatin1String("@@")))
        {
            text.setForeground(pal.syn_number);
        }
        cursor.insertBlock(block, text);
        cursor.insertText(line, text);
    }
    view->moveCursor(QTextCursor::Start);

    auto* close = new QPushButton(QObject::tr("Close"), &dialog);
    close->setDefault(true);
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    dialog.exec();
}

c_commit_view::c_commit_view(c_git_service* git, QWidget* parent) : QWidget(parent), m_git(git)
{
    {
        QSettings settings = commit_store();
        m_sign_off = settings.value(QLatin1String(k_key_sign_off), false).toBool();
        m_run_hooks = settings.value(QLatin1String(k_key_run_hooks), true).toBool();
        m_group_directory = settings.value(QLatin1String(k_key_group_directory), false).toBool();
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack);

    auto* empty = new QWidget(m_stack);
    auto* empty_layout = new QVBoxLayout(empty);
    empty_layout->addStretch(1);
    auto* create = new QLabel(empty);
    on_theme_changed(
        create,
        [this, create]()
        {
            const QString link_style =
                QStringLiteral("color: %1; text-decoration: none;").arg(get_palette().link.name());
            create->setText(
                tr("To commit changes, <a href=\"create\" style=\"%1\">Create Git repository…</a>").arg(link_style));
        });
    auto* history = new QLabel(tr("For recent changes, see Local History…"), empty);
    for (QLabel* label : { create, history })
    {
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        on_theme_changed(label,
                         [=]()
                         {
                             const palette_t& pal = get_palette();
                             label->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                         });
        empty_layout->addWidget(label);
    }
    empty_layout->addStretch(1);
    m_stack->addWidget(empty);
    connect(create, &QLabel::linkActivated, m_git, &c_git_service::init);

    auto* page = new QWidget(m_stack);
    auto* page_layout = new QVBoxLayout(page);
    page_layout->setContentsMargins(0, 0, 0, 0);
    page_layout->setSpacing(0);
    m_splitter = new QSplitter(Qt::Vertical, page);
    m_splitter->setHandleWidth(1);
    m_splitter->setChildrenCollapsible(false);
    on_theme_changed(m_splitter,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_splitter->setStyleSheet(
                             QStringLiteral("QSplitter::handle { background: %1; }").arg(pal.separator.name()));
                     });
    page_layout->addWidget(m_splitter);

    auto* changes = new QWidget(m_splitter);
    auto* changes_layout = new QVBoxLayout(changes);
    changes_layout->setContentsMargins(0, 0, 0, 0);
    changes_layout->setSpacing(0);

    auto* toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(6, 2, 6, 2);
    toolbar->setSpacing(2);
    auto add_tool = [&](const QString& svg, const QString& text, const QString& shortcut)
    {
        auto* button = new c_flat_button(e_icon::refresh, {}, e_button_style::ghost, changes);
        button->set_svg(svg);
        button->setFixedSize(26, 26);
        c_help_tooltip::install(button, text, shortcut);
        toolbar->addWidget(button);
        return button;
    };
    auto add_separator = [&]()
    {
        auto* line = new QFrame(changes);
        line->setFixedSize(1, 16);
        on_theme_changed(line,
                         [=]()
                         {
                             const palette_t& pal = get_palette();
                             line->setStyleSheet(QStringLiteral("background: %1;").arg(pal.separator.name()));
                         });
        toolbar->addSpacing(3);
        toolbar->addWidget(line);
        toolbar->addSpacing(3);
    };
    c_flat_button* refresh = add_tool(QStringLiteral("refresh"), tr("Refresh"), QStringLiteral("Ctrl+F5"));
    c_flat_button* rollback = add_tool(QStringLiteral("revert"), tr("Rollback…"), QStringLiteral("Ctrl+Alt+Z"));
    c_flat_button* diff = add_tool(QStringLiteral("diff"), tr("Show Diff"), QStringLiteral("Ctrl+D"));
    m_rollback = rollback;
    m_diff = diff;
    m_view_options = add_tool(QStringLiteral("show"), tr("View Options"), {});
    m_view_options->set_dropdown_corner(true);
    add_separator();
    c_flat_button* expand = add_tool(QStringLiteral("expand_all"), tr("Expand All"), QStringLiteral("Ctrl+NumPad +"));
    c_flat_button* collapse =
        add_tool(QStringLiteral("collapse_all"), tr("Collapse All"), QStringLiteral("Ctrl+NumPad -"));
    m_expand = expand;
    m_collapse = collapse;
    toolbar->addStretch(1);
    changes_layout->addLayout(toolbar);
    connect(refresh, &QAbstractButton::clicked, m_git, &c_git_service::refresh);
    connect(rollback, &QAbstractButton::clicked, this, &c_commit_view::rollback_checked);
    connect(diff, &QAbstractButton::clicked, this, &c_commit_view::show_selected_diff);
    connect(m_view_options, &QAbstractButton::clicked, this, &c_commit_view::show_view_options);

    m_tree = new QTreeWidget(changes);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(16);
    m_tree->setUniformRowHeights(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setItemDelegate(new c_change_delegate(m_tree));
    changes_layout->addWidget(m_tree, 1);
    connect(expand, &QAbstractButton::clicked, m_tree, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_tree, &QTreeWidget::collapseAll);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item)
            {
                if (!item->data(0, k_rel_role).toString().isEmpty())
                {
                    show_selected_diff();
                }
            });

    auto* panel = new QWidget(m_splitter);
    panel->setMinimumHeight(120);
    auto* panel_layout = new QVBoxLayout(panel);
    panel_layout->setContentsMargins(0, 0, 0, 0);
    panel_layout->setSpacing(0);

    auto* status_row = new QHBoxLayout();
    status_row->setContentsMargins(8, 2, 12, 2);
    status_row->setSpacing(2);
    m_amend = new QCheckBox(tr("Amend"), panel);
    c_help_tooltip::install(m_amend, tr("Amend Commit"), {}, tr("Modify the latest commit of the current branch"));
    m_history = new c_flat_button(e_icon::history, {}, e_button_style::ghost, panel);
    m_history->setFixedSize(26, 26);
    c_help_tooltip::install(m_history, tr("Commit Message History"), QStringLiteral("Ctrl+M"));
    status_row->addWidget(m_amend);
    status_row->addSpacing(4);
    status_row->addWidget(m_history);
    status_row->addStretch(1);
    panel_layout->addLayout(status_row);
    connect(m_history, &QAbstractButton::clicked, this, &c_commit_view::show_message_history);

    auto* message_row = new QHBoxLayout();
    message_row->setContentsMargins(11, 3, 11, 3);
    auto* frame = new c_commit_message_frame(panel);
    auto* frame_layout = new QVBoxLayout(frame);
    frame_layout->setContentsMargins(3, 3, 3, 3);
    m_message = new c_commit_message_edit(frame);
    frame->m_edit = m_message;
    m_message->setPlaceholderText(tr("Commit Message"));
    m_message->setFont(editor_font());
    m_message->setFrameShape(QFrame::NoFrame);
    on_theme_changed(m_message,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_message->setStyleSheet(
                             QStringLiteral("QPlainTextEdit { background: transparent; border: none; "
                                            "padding-left: 6px; color: %1; }")
                                 .arg(pal.editor_text.name()));
                     });
    frame_layout->addWidget(m_message);
    message_row->addWidget(frame);
    panel_layout->addLayout(message_row, 1);
    connect(m_amend, &QCheckBox::toggled, this,
            [this](bool on)
            {
                if (on && m_message->toPlainText().isEmpty())
                {
                    m_git->run(
                        { QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--pretty=%B") },
                        [this](int, const QString& out) { m_message->setPlainText(out.trimmed()); }, false);
                }
            });
    connect(m_message, &QPlainTextEdit::textChanged, this, [this]() { set_status({}); });

    m_status = new QLabel(panel);
    m_status->setContentsMargins(12, 4, 12, 0);
    on_theme_changed(m_status, [=]()
                     { m_status->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().vcs_unknown.name())); });
    m_status->hide();
    panel_layout->addWidget(m_status);

    auto* buttons = new QHBoxLayout();
    buttons->setContentsMargins(9, 3, 12, 6);
    buttons->setSpacing(6);
    m_commit = new QPushButton(tr("Commit"), panel);
    m_commit->setDefault(true);
    m_commit->setAutoDefault(false);
    m_commit_push = new QPushButton(tr("Commit and Push…"), panel);
    m_commit_push->setAutoDefault(false);
    m_commit_push->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_commit_push->setMaximumWidth(m_commit_push->sizeHint().width());
    c_help_tooltip::install(m_commit, tr("Commit"), QStringLiteral("Ctrl+Enter"));
    c_help_tooltip::install(m_commit_push, tr("Commit and Push…"), QStringLiteral("Ctrl+Alt+K"));
    m_options = new c_flat_button(e_icon::gear, {}, e_button_style::ghost, panel);
    m_options->setFixedSize(26, 26);
    c_help_tooltip::install(m_options, tr("Show Commit Options"));
    buttons->addWidget(m_commit);
    buttons->addWidget(m_commit_push, 1);
    buttons->addStretch(0);
    buttons->addWidget(m_options);
    panel_layout->addLayout(buttons);
    connect(m_commit, &QPushButton::clicked, this, [this]() { do_commit(false); });
    connect(m_commit_push, &QPushButton::clicked, this, [this]() { do_commit(true); });
    connect(m_options, &QAbstractButton::clicked, this, &c_commit_view::show_commit_options);

    m_splitter->addWidget(changes);
    m_splitter->addWidget(panel);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 0);
    m_splitter->setSizes({ 400, 160 });
    m_stack->addWidget(page);

    auto add_shortcut = [this](const QString& keys, auto slot)
    {
        auto* shortcut = new QShortcut(QKeySequence(keys), this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, slot);
    };
    add_shortcut(QStringLiteral("Ctrl+Return"), [this]() { do_commit(false); });
    add_shortcut(QStringLiteral("Ctrl+Enter"), [this]() { do_commit(false); });
    add_shortcut(QStringLiteral("Ctrl+Alt+K"), [this]() { do_commit(true); });
    add_shortcut(QStringLiteral("Ctrl+F5"), [this]() { m_git->refresh(); });
    add_shortcut(QStringLiteral("Ctrl+D"), [this]() { show_selected_diff(); });
    add_shortcut(QStringLiteral("Ctrl+Alt+Z"), [this]() { rollback_checked(); });
    add_shortcut(QStringLiteral("F4"), [this]() { jump_to_source(); });
    add_shortcut(QStringLiteral("Ctrl+M"), [this]() { show_message_history(); });

    connect(m_git, &c_git_service::state_changed, this, &c_commit_view::reload);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &c_commit_view::update_action_states);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &c_commit_view::show_tree_menu);
    reload();
}

void c_commit_view::update_action_states()
{
    const bool ready = m_git->is_repository() && !m_git->is_commit_running();
    m_commit->setEnabled(ready);
    m_commit_push->setEnabled(ready);
    m_amend->setEnabled(ready);
    m_rollback->setEnabled(m_git->has_tracked_changes());
    QTreeWidgetItem* current = m_tree->currentItem();
    m_diff->setEnabled(current && !current->data(0, k_rel_role).toString().isEmpty());
    const bool has_rows = m_tree->topLevelItemCount() > 0;
    m_expand->setEnabled(has_rows);
    m_collapse->setEnabled(has_rows);
}

void c_commit_view::reload()
{
    m_stack->setCurrentIndex(m_git->is_repository() ? 1 : 0);
    update_action_states();
    if (!m_git->is_repository())
    {
        return;
    }

    QStringList unchecked;
    QStringList checked_unversioned;
    QStringList collapsed;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        const QString rel = (*it)->data(0, k_rel_role).toString();
        if (!rel.isEmpty() && (*it)->checkState(0) == Qt::Unchecked)
        {
            unchecked << rel;
        }
        else if (!rel.isEmpty() && (*it)->checkState(0) == Qt::Checked)
        {
            checked_unversioned << rel;
        }
        if ((*it)->childCount() > 0 && !(*it)->isExpanded())
        {
            collapsed << (*it)->text(0);
        }
    }

    const QSignalBlocker blocker(m_tree);
    m_tree->clear();
    QFont bold = m_tree->font();
    bold.setWeight(QFont::Bold);

    auto* changes = new QTreeWidgetItem(m_tree);
    changes->setText(0, tr("Changes"));
    changes->setFont(0, bold);
    auto* unversioned = new QTreeWidgetItem(m_tree);
    unversioned->setText(0, tr("Unversioned Files"));
    QTreeWidgetItem* ignored = nullptr;

    QMap<QTreeWidgetItem*, QMap<QString, QTreeWidgetItem*>> directories;
    auto parent_for = [&](QTreeWidgetItem* group, const QString& dir) -> QTreeWidgetItem*
    {
        if (!m_group_directory || dir.isEmpty())
        {
            return group;
        }
        QTreeWidgetItem*& node = directories[group][dir];
        if (!node)
        {
            node = new QTreeWidgetItem(group);
            node->setText(0, QDir::toNativeSeparators(dir));
            node->setIcon(0, c_icon_painter::make_icon(e_icon::folder));
            node->setFlags(node->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
        }
        return node;
    };

    int tracked_count = 0;
    int untracked_count = 0;
    for (const git_change_t& change : m_git->changes())
    {
        const bool untracked = change.kind == e_change_kind::untracked;
        const QString name = change.path.section(QLatin1Char('/'), -1);
        const QString dir =
            change.path.contains(QLatin1Char('/')) ? change.path.section(QLatin1Char('/'), 0, -2) : QString();
        auto* item = new QTreeWidgetItem(parent_for(untracked ? unversioned : changes, dir));
        item->setText(0, name);
        if (!m_group_directory && !dir.isEmpty())
        {
            item->setData(0, k_hint_role, QDir::toNativeSeparators(dir));
        }
        item->setData(0, k_rel_role, change.path);
        item->setIcon(0, c_icon_painter::file_icon(name));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        const bool include = untracked ? checked_unversioned.contains(change.path) : !unchecked.contains(change.path);
        item->setCheckState(0, include ? Qt::Checked : Qt::Unchecked);
        QColor palette_t::* color = &palette_t::vcs_modified;
        switch (change.kind)
        {
        case e_change_kind::untracked:
            color = &palette_t::vcs_unknown;
            break;
        case e_change_kind::added:
            color = &palette_t::vcs_added;
            break;
        case e_change_kind::deleted:
            color = &palette_t::vcs_deleted;
            break;
        case e_change_kind::conflicted:
            color = &palette_t::vcs_merged;
            break;
        default:
            break;
        }
        set_themed_foreground(item, 0, color);
        item->setToolTip(0, QDir::toNativeSeparators(change.path));
        (untracked ? untracked_count : tracked_count)++;
    }

    if (m_show_ignored && !m_git->ignored().isEmpty())
    {
        ignored = new QTreeWidgetItem(m_tree);
        ignored->setText(0, tr("Ignored Files"));
        for (const QString& path : m_git->ignored())
        {
            auto* item = new QTreeWidgetItem(ignored);
            const QString clean = path.endsWith(QLatin1Char('/')) ? path.chopped(1) : path;
            const QString name = clean.section(QLatin1Char('/'), -1);
            item->setText(0, name);
            if (clean.contains(QLatin1Char('/')))
            {
                item->setData(0, k_hint_role, QDir::toNativeSeparators(clean.section(QLatin1Char('/'), 0, -2)));
            }
            item->setIcon(0, path.endsWith(QLatin1Char('/')) ? c_icon_painter::make_icon(e_icon::folder)
                                                             : c_icon_painter::file_icon(name));
            set_themed_foreground(item, 0, &palette_t::vcs_ignored);
        }
        ignored->setData(0, k_hint_role, count_text(ignored->childCount()));
    }

    changes->setData(0, k_hint_role, count_text(tracked_count));
    unversioned->setData(0, k_hint_role, count_text(untracked_count));
    for (auto group_it = directories.begin(); group_it != directories.end(); ++group_it)
    {
        for (QTreeWidgetItem* node : group_it.value())
        {
            node->setData(0, k_hint_role, count_text(node->childCount()));
        }
    }
    for (QTreeWidgetItem* group : { changes, unversioned })
    {
        group->setFlags(group->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
    }
    unversioned->setHidden(untracked_count == 0);
    if (changes->childCount() == 0)
    {
        changes->setCheckState(0, Qt::Unchecked);
    }
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->childCount() > 0)
        {
            (*it)->setExpanded(!collapsed.contains((*it)->text(0)));
        }
    }
    if (ignored)
    {
        ignored->setExpanded(false);
    }
    set_status({});
    update_action_states();
}

void c_commit_view::show_view_options()
{
    QMenu menu(this);
    menu.addSection(tr("Group By"));
    QAction* directory = menu.addAction(tr("Directory"));
    directory->setCheckable(true);
    directory->setChecked(m_group_directory);
    QAction* module = menu.addAction(tr("Module"));
    module->setCheckable(true);
    module->setEnabled(false);
    QAction* repository = menu.addAction(tr("Repository"));
    repository->setCheckable(true);
    repository->setEnabled(false);
    menu.addSection(tr("Show"));
    QAction* show_ignored = menu.addAction(tr("Ignored Files"));
    show_ignored->setCheckable(true);
    show_ignored->setChecked(m_show_ignored);
    QAction* chosen = menu.exec(m_view_options->mapToGlobal(QPoint(0, m_view_options->height())));
    if (chosen == directory)
    {
        m_group_directory = directory->isChecked();
        commit_store().setValue(QLatin1String(k_key_group_directory), m_group_directory);
        reload();
    }
    else if (chosen == show_ignored)
    {
        m_show_ignored = show_ignored->isChecked();
        reload();
    }
}

void c_commit_view::show_commit_options()
{
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setObjectName(QStringLiteral("commit_options"));
    on_theme_changed(popup,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         popup->setStyleSheet(
                             QStringLiteral("QFrame#commit_options { background: %1; border: 1px solid %2; }")
                                 .arg(pal.menu_bg.name(), pal.menu_border.name()));
                     });
    popup->setMinimumWidth(300);
    auto* layout = new QVBoxLayout(popup);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(4);
    auto add_title = [&](const QString& text)
    {
        auto* label = new QLabel(text, popup);
        QFont font = label->font();
        font.setWeight(QFont::Bold);
        label->setFont(font);
        if (layout->count() > 0)
        {
            layout->addSpacing(8);
        }
        layout->addWidget(label);
    };
    auto add_check = [&](const QString& text, bool checked)
    {
        auto* box = new QCheckBox(text, popup);
        box->setChecked(checked);
        layout->addWidget(box);
        return box;
    };

    add_title(tr("Git"));
    auto* author_row = new QHBoxLayout();
    author_row->addWidget(new QLabel(tr("Author:"), popup));
    auto* author = new QLineEdit(m_author, popup);
    author->setPlaceholderText(tr("Name <email>"));
    author_row->addWidget(author, 1);
    layout->addLayout(author_row);
    QCheckBox* sign_off = add_check(tr("Sign-off commit"), m_sign_off);
    QCheckBox* hooks = add_check(tr("Run Git hooks"), m_run_hooks);

    QSettings settings = commit_store();
    add_title(tr("Commit Checks"));
    QCheckBox* reformat =
        add_check(tr("Reformat code"), settings.value(QStringLiteral("commit/reformat"), false).toBool());
    QCheckBox* rearrange = add_check(tr("Rearrange code"), false);
    QCheckBox* optimize = add_check(tr("Optimize imports"), false);
    QCheckBox* analyze = add_check(tr("Analyze code"), false);
    QCheckBox* todo = add_check(tr("Check TODO"), commit_prefs::check_todo());
    QCheckBox* cleanup = add_check(tr("Cleanup"), false);
    for (QCheckBox* box : { rearrange, optimize, analyze, cleanup })
    {
        box->setEnabled(false);
    }

    connect(author, &QLineEdit::textChanged, this, [this](const QString& text) { m_author = text.trimmed(); });
    connect(sign_off, &QCheckBox::toggled, this,
            [this](bool on)
            {
                m_sign_off = on;
                commit_store().setValue(QLatin1String(k_key_sign_off), on);
            });
    connect(hooks, &QCheckBox::toggled, this,
            [this](bool on)
            {
                m_run_hooks = on;
                commit_store().setValue(QLatin1String(k_key_run_hooks), on);
            });
    connect(reformat, &QCheckBox::toggled, this,
            [](bool on) { commit_store().setValue(QStringLiteral("commit/reformat"), on); });
    connect(todo, &QCheckBox::toggled, this,
            [](bool on) { commit_store().setValue(QStringLiteral("commit/check_todo"), on); });

    popup->adjustSize();
    const QPoint anchor = m_options->mapToGlobal(QPoint(m_options->width(), 0));
    popup->move(anchor.x() - popup->width(), anchor.y() - popup->height() - 2);
    popup->show();
}

void c_commit_view::show_message_history()
{
    m_git->run(
        { QStringLiteral("log"), QStringLiteral("-20"), QStringLiteral("--pretty=%s") },
        [this](int code, const QString& output)
        {
            QStringList messages = m_recent_messages;
            if (code == 0)
            {
                for (const QString& line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                {
                    if (!messages.contains(line.trimmed()))
                    {
                        messages << line.trimmed();
                    }
                }
            }
            QMenu menu(this);
            if (messages.isEmpty())
            {
                menu.addAction(tr("Nothing to show"))->setEnabled(false);
            }
            for (const QString& message : messages)
            {
                QString title = message.section(QLatin1Char('\n'), 0, 0);
                QAction* action = menu.addAction(title);
                connect(action, &QAction::triggered, this, [this, message]() { m_message->setPlainText(message); });
            }
            menu.exec(m_history->mapToGlobal(QPoint(0, m_history->height())));
        },
        false);
}

void c_commit_view::set_status(const QString& text)
{
    m_status->setText(text);
    m_status->setVisible(!text.isEmpty());
}

void c_commit_view::set_commit_message(const QString& message)
{
    m_message->setPlainText(message);
    m_message->setFocus();
    m_message->moveCursor(QTextCursor::End);
}

void c_commit_view::show_tree_menu(const QPoint& pos)
{
    if (QTreeWidgetItem* item = m_tree->itemAt(pos); item && !item->isSelected())
    {
        m_tree->setCurrentItem(item);
    }
    const QStringList files = selected_files();
    QStringList untracked;
    for (const git_change_t& change : m_git->changes())
    {
        if (change.kind == e_change_kind::untracked && files.contains(change.path))
        {
            untracked << change.path;
        }
    }
    const QDir root(m_git->root());
    bool any_exists = false;
    for (const QString& file : files)
    {
        any_exists = any_exists || QFileInfo::exists(root.filePath(file));
    }
    QMenu menu(this);
    QAction* commit =
        menu.addAction(c_icon_painter::svg_icon(QStringLiteral("commit")), tr("Commit File…"), this,
                       [this, files]()
                       {
                           for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
                           {
                               const QString rel = (*it)->data(0, k_rel_role).toString();
                               if ((*it)->childCount() == 0 && !rel.isEmpty())
                               {
                                   (*it)->setCheckState(0, files.contains(rel) ? Qt::Checked : Qt::Unchecked);
                               }
                           }
                           m_message->setFocus();
                       });
    commit->setEnabled(!files.isEmpty());
    QAction* rollback = menu.addAction(c_icon_painter::svg_icon(QStringLiteral("revert")), tr("Rollback…"), this,
                                       &c_commit_view::rollback_checked);
    rollback->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+Z")));
    rollback->setEnabled(m_git->has_tracked_changes());
    menu.addSeparator();
    QAction* diff = menu.addAction(c_icon_painter::svg_icon(QStringLiteral("diff")), tr("Show Diff"), this,
                                   &c_commit_view::show_selected_diff);
    diff->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    QTreeWidgetItem* current = m_tree->currentItem();
    diff->setEnabled(current && !current->data(0, k_rel_role).toString().isEmpty());
    QAction* jump = menu.addAction(tr("Jump to Source"), this, &c_commit_view::jump_to_source);
    jump->setShortcut(QKeySequence(Qt::Key_F4));
    jump->setEnabled(any_exists);
    menu.addSeparator();
    QAction* add =
        menu.addAction(c_icon_painter::svg_icon(QStringLiteral("add")), tr("Add to VCS"), this,
                       [this, untracked]()
                       {
                           m_git->run(QStringList { QStringLiteral("add"), QStringLiteral("--") } + untracked,
                                      [this](int, const QString&) { m_git->refresh(); });
                       });
    add->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+A")));
    add->setVisible(!untracked.isEmpty());
    QAction* ignore = menu.addAction(tr("Add to .gitignore"), this,
                                     [this, untracked]()
                                     {
                                         QFile file(QDir(m_git->root()).filePath(QStringLiteral(".gitignore")));
                                         if (file.open(QIODevice::Append | QIODevice::Text))
                                         {
                                             for (const QString& path : untracked)
                                             {
                                                 file.write((QLatin1Char('/') + path + QLatin1Char('\n')).toUtf8());
                                             }
                                         }
                                         m_git->refresh();
                                     });
    ignore->setVisible(!untracked.isEmpty());
    QAction* remove =
        menu.addAction(tr("Delete…"), this,
                       [this, files]()
                       {
                           if (QMessageBox::question(this, tr("Delete"),
                                                     tr("Delete %n file(s)?", nullptr,
                                                        static_cast<int>(files.size()))) != QMessageBox::Yes)
                           {
                               return;
                           }
                           for (const QString& file : files)
                           {
                               QFile::remove(QDir(m_git->root()).filePath(file));
                           }
                           m_git->refresh();
                       });
    remove->setShortcut(QKeySequence(QKeySequence::Delete));
    remove->setEnabled(any_exists);
    menu.addSeparator();
    QAction* refresh = menu.addAction(c_icon_painter::svg_icon(QStringLiteral("refresh")), tr("Refresh"), m_git,
                                      &c_git_service::refresh);
    refresh->setShortcut(QKeySequence(QStringLiteral("Ctrl+F5")));
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void c_commit_view::jump_to_source()
{
    const QStringList files = selected_files();
    if (!files.isEmpty())
    {
        emit open_file_requested(QDir(m_git->root()).filePath(files.first()));
    }
}

void c_commit_view::show_selected_diff()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    if (!item || item->data(0, k_rel_role).toString().isEmpty())
    {
        return;
    }
    const QString rel = item->data(0, k_rel_role).toString();
    m_git->diff(rel, [this, rel](const QString& diff) { show_diff_dialog(this, rel, diff); });
}

void c_commit_view::rollback_checked()
{
    QStringList files = selected_files();
    if (files.isEmpty())
    {
        files = checked_files();
    }
    if (files.isEmpty())
    {
        return;
    }
    const auto answer = QMessageBox::warning(
        this, tr("Rollback Changes"),
        tr("Discard local changes in %n file(s)?\n\nThis cannot be undone.", nullptr, static_cast<int>(files.size())),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer == QMessageBox::Yes)
    {
        m_git->rollback(files);
    }
}

QStringList c_commit_view::checked_files() const
{
    QStringList files;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->childCount() == 0 && (*it)->checkState(0) == Qt::Checked &&
            !(*it)->data(0, k_rel_role).toString().isEmpty())
        {
            files << (*it)->data(0, k_rel_role).toString();
        }
    }
    return files;
}

QStringList c_commit_view::selected_files() const
{
    QStringList files;
    std::function<void(QTreeWidgetItem*)> collect = [&](QTreeWidgetItem* item)
    {
        const QString rel = item->data(0, k_rel_role).toString();
        if (!rel.isEmpty() && !files.contains(rel))
        {
            files << rel;
        }
        for (int i = 0; i < item->childCount(); ++i)
        {
            collect(item->child(i));
        }
    };
    for (QTreeWidgetItem* item : m_tree->selectedItems())
    {
        collect(item);
    }
    return files;
}

void c_commit_view::do_commit(bool push)
{
    const QStringList files = checked_files();
    const QString message = m_message->toPlainText().trimmed();
    if (files.isEmpty() || message.isEmpty())
    {
        set_status(files.isEmpty() && message.isEmpty() ? tr("Select files to commit and specify commit message")
                   : files.isEmpty()                    ? tr("Select files to commit")
                                                        : tr("Specify commit message"));
        if (message.isEmpty())
        {
            m_message->setFocus();
        }
        return;
    }
    if (commit_prefs::check_todo())
    {
        QProcess diff;
        diff.setWorkingDirectory(m_git->root());
        diff.start(vcs::git_executable(), QStringList { QStringLiteral("diff"), QStringLiteral("HEAD"),
                                                        QStringLiteral("--unified=0"), QStringLiteral("--") } +
                                              files);
        int todos = 0;
        if (diff.waitForFinished(5000))
        {
            for (const QString& line : QString::fromUtf8(diff.readAllStandardOutput()).split(QLatin1Char('\n')))
            {
                if (line.startsWith(QLatin1Char('+')) && !line.startsWith(QLatin1String("+++")) &&
                    (line.contains(QLatin1String("TODO")) || line.contains(QLatin1String("FIXME"))))
                {
                    ++todos;
                }
            }
        }
        if (todos > 0)
        {
            QMessageBox box(QMessageBox::Question, tr("TODO"),
                            tr("%n TODO item(s) found in the changes to be committed.", nullptr, todos),
                            QMessageBox::NoButton, this);
            QPushButton* commit = box.addButton(push ? tr("Commit and Push") : tr("Commit"), QMessageBox::AcceptRole);
            box.addButton(tr("Cancel"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() != commit)
            {
                return;
            }
        }
    }
    QStringList extra;
    if (m_sign_off)
    {
        extra << QStringLiteral("--signoff");
    }
    if (!m_run_hooks)
    {
        extra << QStringLiteral("--no-verify");
    }
    if (!m_author.isEmpty())
    {
        extra << QStringLiteral("--author=%1").arg(m_author);
    }
    m_git->commit(files, message, m_amend->isChecked(), push, extra);
    m_recent_messages.removeAll(message);
    m_recent_messages.prepend(message);
    m_message->clear();
    m_amend->setChecked(false);
    set_status({});
}

void c_commit_view::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    const int needed =
        9 + m_commit->sizeHint().width() + 6 + m_commit_push->sizeHint().width() + 6 + m_options->width() + 12;
    m_commit_push->setVisible(width() >= needed);
}

} // namespace ts_ide
