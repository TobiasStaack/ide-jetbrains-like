/**
 * @file dialogs/settings_dialog.cpp
 * @brief Implementation of ide_settings_t and c_settings_dialog (reference "Settings" chrome).
 */
#include "dialogs/settings_dialog.h"
#include "cmake/cmake_settings_pages.h"
#include "core/icon_painter.h"
#include "core/menu_model.h"
#include "core/theme.h"
#include "dialogs/cpp_settings_pages.h"
#include "dialogs/settings_pages_appearance.h"
#include "dialogs/settings_pages_editor.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_ui.h"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_role_record = Qt::UserRole;       ///< Index into m_records (-1 = none yet).
constexpr int k_role_project = Qt::UserRole + 1;  ///< Project-level node.
constexpr int k_role_modified = Qt::UserRole + 2; ///< Modified page.
constexpr int k_role_match = Qt::UserRole + 3;    ///< Search text to highlight in the label.
constexpr int k_tree_row_height = 25;             ///< Tree row height.
const QColor k_search_hit(0x5f, 0x55, 0x22);      ///< Search match background (dark theme).

/**
 * @brief Converts a project root into a QSettings-safe key.
 */
QString project_key(const QString& root)
{
    return QStringLiteral("projects/") + QString::fromLatin1(root.toUtf8().toBase64(QByteArray::Base64UrlEncoding));
}

/**
 * @brief Paints the reference small "project-level" icon (a window outline) into a rectangle.
 */
void paint_project_icon(QPainter& p, const QRectF& r, const QColor& color)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPen pen(color, 1.0);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const QRectF box(r.center().x() - 5.5, r.center().y() - 4.5, 11, 9);
    p.drawRoundedRect(box, 1.5, 1.5);
    p.drawLine(QPointF(box.left(), box.top() + 2.5), QPointF(box.right(), box.top() + 2.5));
    p.restore();
}

/**
 * @brief Small pixmap of the project-level icon.
 */
QPixmap project_icon_pixmap(const QColor& color, qreal dpr)
{
    QPixmap pm(QSize(16, 16) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    paint_project_icon(p, QRectF(0, 0, 16, 16), color);
    return pm;
}

/**
 * @brief Builds the rich text of the page breadcrumb.
 * @param path Escaped tree path of the page.
 * @return Rich text with muted separators.
 */
QString breadcrumb_html(const QStringList& path)
{
    return path.join(QStringLiteral("<span style=\"color:%1; font-weight:400;\">&nbsp;&nbsp;›&nbsp;&nbsp;</span>")
                         .arg(get_palette().text_muted.name()));
}

/**
 * @brief Chevron arrow icon (left / right) for the history buttons.
 */
QIcon arrow_icon(bool left, const QColor& color)
{
    QIcon icon;
    for (const qreal dpr : { 1.0, 2.0 })
    {
        QPixmap pm(QSize(16, 16) * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath path;
        if (left)
        {
            path.moveTo(9.5, 3.5);
            path.lineTo(5, 8);
            path.lineTo(9.5, 12.5);
            path.moveTo(5, 8);
            path.lineTo(13, 8);
        }
        else
        {
            path.moveTo(6.5, 3.5);
            path.lineTo(11, 8);
            path.lineTo(6.5, 12.5);
            path.moveTo(11, 8);
            path.lineTo(3, 8);
        }
        p.drawPath(path);
        p.end();
        icon.addPixmap(pm, QIcon::Normal);
        QPixmap disabled = pm;
        QPainter dp(&disabled);
        dp.setCompositionMode(QPainter::CompositionMode_SourceIn);
        dp.fillRect(disabled.rect(), get_palette().text_disabled);
        dp.end();
        icon.addPixmap(disabled, QIcon::Disabled);
    }
    return icon;
}

/**
 * @brief Item delegate of the settings tree: text (modified = link colour), search match highlight and the
 *        project-level icon at the right edge. Backgrounds are painted by the tree (full width).
 */
class c_settings_tree_delegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(k_tree_row_height);
        return size;
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        p->save();
        QFont font = ui_font(); // 13 px like the reference, regardless of the tree style sheet
        if (!index.parent().isValid())
        {
            font.setWeight(QFont::Bold);
        }
        p->setFont(font);
        const QString text = index.data(Qt::DisplayRole).toString();
        const bool modified = index.data(k_role_modified).toBool();
        QRect text_rect = option.rect.adjusted(4, 0, -26, 0);
        const QFontMetrics fm(font);

        // Search match: background behind the matched part of the label.
        const QString match = index.data(k_role_match).toString();
        if (!match.isEmpty())
        {
            const int at = text.indexOf(match, 0, Qt::CaseInsensitive);
            if (at >= 0)
            {
                const int x = text_rect.left() + fm.horizontalAdvance(text.left(at));
                const int w = fm.horizontalAdvance(text.mid(at, match.size()));
                const QRect hit(x - 1, option.rect.center().y() - fm.height() / 2, w + 2, fm.height());
                p->setRenderHint(QPainter::Antialiasing);
                p->setPen(Qt::NoPen);
                p->setBrush(k_search_hit);
                p->drawRoundedRect(hit, 2, 2);
            }
        }
        p->setPen(modified ? pal.link : pal.text);
        p->drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft,
                    fm.elidedText(text, Qt::ElideRight, text_rect.width()));

        if (index.data(k_role_project).toBool())
        {
            const QAbstractItemView* view = qobject_cast<const QAbstractItemView*>(option.widget);
            const int right = view ? view->viewport()->width() : option.rect.right();
            paint_project_icon(*p, QRectF(right - 24, option.rect.top(), 16, option.rect.height()), pal.text_muted);
        }
        p->restore();
    }
};

/**
 * @brief Settings tree: full-width selection / hover rows and reference chevrons.
 */
class c_settings_tree : public QTreeWidget
{
public:
    explicit c_settings_tree(QWidget* parent) : QTreeWidget(parent)
    {
        setMouseTracking(true);
        setHeaderHidden(true);
        setFrameShape(QFrame::NoFrame);
        setIndentation(16);
        setUniformRowHeights(true);
        setRootIsDecorated(true);
        setExpandsOnDoubleClick(true);
        setItemDelegate(new c_settings_tree_delegate(this));
        setFocusPolicy(Qt::StrongFocus);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // Row backgrounds are painted in drawRow(); keep the style from painting its own highlight.
        on_theme_changed(this,
                         [this]()
                         {
                             QPalette pal = palette();
                             pal.setColor(QPalette::Highlight, Qt::transparent);
                             pal.setColor(QPalette::HighlightedText, get_palette().text);
                             setPalette(pal);
                         });
    }

protected:
    void drawRow(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const palette_t& pal = get_palette();
        const QRect row(0, option.rect.y(), viewport()->width(), option.rect.height());
        if (selectionModel()->isSelected(index))
        {
            // The reference keeps the selection blue while the dialog is active, wherever the focus is.
            p->fillRect(row, isActiveWindow() ? pal.selection : pal.selection_idle);
        }
        else if (index == m_hover)
        {
            p->fillRect(row, pal.button_hover);
        }
        QTreeWidget::drawRow(p, option, index);
    }

    void drawBranches(QPainter* p, const QRect& rect, const QModelIndex& index) const override
    {
        if (!model()->hasChildren(index))
        {
            return;
        }
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(get_palette().icon, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF c(rect.right() - 8.0, rect.center().y() + 0.5);
        QPainterPath path;
        if (isExpanded(index))
        {
            path.moveTo(c.x() - 3.5, c.y() - 1.8);
            path.lineTo(c.x(), c.y() + 1.8);
            path.lineTo(c.x() + 3.5, c.y() - 1.8);
        }
        else
        {
            path.moveTo(c.x() - 1.8, c.y() - 3.5);
            path.lineTo(c.x() + 1.8, c.y());
            path.lineTo(c.x() - 1.8, c.y() + 3.5);
        }
        p->drawPath(path);
        p->restore();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        const QModelIndex hover = indexAt(event->pos());
        if (hover != m_hover)
        {
            m_hover = hover;
            viewport()->update();
        }
        QTreeWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent* event) override
    {
        m_hover = QModelIndex();
        viewport()->update();
        QTreeWidget::leaveEvent(event);
    }

    void focusInEvent(QFocusEvent* event) override
    {
        viewport()->update();
        QTreeWidget::focusInEvent(event);
    }

    void focusOutEvent(QFocusEvent* event) override
    {
        viewport()->update();
        QTreeWidget::focusOutEvent(event);
    }

private:
    QPersistentModelIndex m_hover; ///< Row under the mouse.
};

/**
 * @brief Page scroll area with cached size hints.
 *
 * The page stack asks every page for its size hints on each page switch; a scroll area computes them from its
 * scroll bars through the style sheet, which made switching cost grow with the number of visited pages.
 */
class c_page_scroll_area : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;

    QSize sizeHint() const override
    {
        if (!m_size_hint.isValid())
        {
            m_size_hint = QScrollArea::sizeHint();
        }
        return m_size_hint;
    }

    QSize minimumSizeHint() const override
    {
        if (!m_minimum_size_hint.isValid())
        {
            m_minimum_size_hint = QScrollArea::minimumSizeHint();
        }
        return m_minimum_size_hint;
    }

private:
    mutable QSize m_size_hint;         ///< First computed size hint.
    mutable QSize m_minimum_size_hint; ///< First computed minimum size hint.
};

/**
 * @brief Creates a page with a reference form layout.
 */
QWidget* make_form_page(QFormLayout*& form)
{
    auto* page = new QWidget();
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    form = settings_ui::form_layout();
    outer->addLayout(form);
    outer->addStretch(1);
    return page;
}

/**
 * @brief Widgets whose values form the generic page state (in creation order).
 */
QList<QWidget*> value_widgets(QWidget* page)
{
    QList<QWidget*> out;
    for (QWidget* w : page->findChildren<QWidget*>())
    {
        if (auto* plain = qobject_cast<QPlainTextEdit*>(w))
        {
            if (!plain->isReadOnly()) // Code previews are output, not input.
            {
                out << w;
            }
        }
        else if (qobject_cast<QComboBox*>(w) || qobject_cast<QAbstractSpinBox*>(w))
        {
            out << w;
        }
        else if (auto* edit = qobject_cast<QLineEdit*>(w))
        {
            if (!qobject_cast<QComboBox*>(edit->parentWidget()) &&
                !qobject_cast<QAbstractSpinBox*>(edit->parentWidget()))
            {
                out << w;
            }
        }
        else if (auto* text = qobject_cast<QTextEdit*>(w))
        {
            if (!text->isReadOnly())
            {
                out << w;
            }
        }
        else if (auto* button = qobject_cast<QAbstractButton*>(w))
        {
            if (button->isCheckable() && (qobject_cast<QCheckBox*>(w) || qobject_cast<QRadioButton*>(w)))
            {
                out << w;
            }
        }
    }
    return out;
}

/**
 * @brief Current value of a value widget.
 */
QVariant widget_value(QWidget* w)
{
    if (auto* combo = qobject_cast<QComboBox*>(w))
    {
        return combo->isEditable() ? QVariant(combo->currentText()) : QVariant(combo->currentIndex());
    }
    if (auto* spin = qobject_cast<QSpinBox*>(w))
    {
        return spin->value();
    }
    if (auto* spin = qobject_cast<QAbstractSpinBox*>(w))
    {
        return spin->text();
    }
    if (auto* edit = qobject_cast<QLineEdit*>(w))
    {
        return edit->text();
    }
    if (auto* plain = qobject_cast<QPlainTextEdit*>(w))
    {
        return plain->toPlainText();
    }
    if (auto* text = qobject_cast<QTextEdit*>(w))
    {
        return text->toPlainText();
    }
    if (auto* button = qobject_cast<QAbstractButton*>(w))
    {
        return button->isChecked();
    }
    return {};
}

/**
 * @brief Restores a value captured by widget_value().
 */
void set_widget_value(QWidget* w, const QVariant& value)
{
    if (auto* combo = qobject_cast<QComboBox*>(w))
    {
        if (combo->isEditable())
        {
            combo->setCurrentText(value.toString());
        }
        else
        {
            combo->setCurrentIndex(value.toInt());
        }
    }
    else if (auto* spin = qobject_cast<QSpinBox*>(w))
    {
        spin->setValue(value.toInt());
    }
    else if (auto* edit = qobject_cast<QLineEdit*>(w))
    {
        edit->setText(value.toString());
    }
    else if (auto* plain = qobject_cast<QPlainTextEdit*>(w))
    {
        plain->setPlainText(value.toString());
    }
    else if (auto* text = qobject_cast<QTextEdit*>(w))
    {
        text->setPlainText(value.toString());
    }
    else if (auto* button = qobject_cast<QAbstractButton*>(w))
    {
        button->setChecked(value.toBool());
    }
}

/**
 * @brief Plain text of a label / button (rich text stripped, mnemonics removed).
 */
QString widget_label(QWidget* w)
{
    QString text;
    if (auto* label = qobject_cast<QLabel*>(w))
    {
        text = label->text();
        if (Qt::mightBeRichText(text))
        {
            QTextDocument doc;
            doc.setHtml(text);
            text = doc.toPlainText();
        }
    }
    else if (auto* button = qobject_cast<QAbstractButton*>(w))
    {
        text = button->text();
    }
    else if (auto* box = qobject_cast<QGroupBox*>(w))
    {
        text = box->title();
    }
    text.remove(QLatin1Char('&'));
    return text;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// ide_settings_t

ide_settings_t ide_settings_t::load(const QString& project_root)
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    ide_settings_t s;
    s.font_size = store.value(QStringLiteral("editor/font_size"), 13).toInt();
    s.line_numbers = store.value(QStringLiteral("editor/line_numbers"), true).toBool();
    s.autosave = store.value(QStringLiteral("general/autosave"), true).toBool();
    s.status_bar = store.value(QStringLiteral("view/status_bar"), true).toBool();
    s.tool_strips = store.value(QStringLiteral("view/tool_strips"), true).toBool();
    if (!project_root.isEmpty())
    {
        s.build_override = store.value(project_key(project_root) + QStringLiteral("/build")).toString();
    }
    return s;
}

void ide_settings_t::save(const QString& project_root) const
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.setValue(QStringLiteral("editor/font_size"), font_size);
    store.setValue(QStringLiteral("editor/line_numbers"), line_numbers);
    store.setValue(QStringLiteral("general/autosave"), autosave);
    store.setValue(QStringLiteral("view/status_bar"), status_bar);
    store.setValue(QStringLiteral("view/tool_strips"), tool_strips);
    if (!project_root.isEmpty())
    {
        store.setValue(project_key(project_root) + QStringLiteral("/build"), build_override);
    }
}

namespace
{

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// c_settings_dialog

c_settings_dialog::c_settings_dialog(const ide_settings_t& settings, const QString& project_root, QWidget* parent)
    : QDialog(parent), m_root(project_root)
{
    setWindowTitle(tr("Settings"));
    setSizeGripEnabled(true);
    resize(980, 700);
    setFont(ui_font()); // reference: 13 px UI font everywhere in the dialog
    // reference form controls: 28 px combos / fields with a 4 px rounded #40434A border, 16 px check boxes.
    on_theme_changed(
        this,
        [=]()
        {
            const palette_t& pal = get_palette();
            setStyleSheet(
                QStringLiteral("QDialog { background: %1; }"
                               "QDialog QComboBox, QDialog QSpinBox { min-height: 20px; border: 1px solid #40434A;"
                               " border-radius: 4px; padding: 3px 8px; }"
                               "QDialog QComboBox:focus, QDialog QSpinBox:focus { border-color: %2; }"
                               // Editors embedded in tree rows (24 px) must not exceed the row height.
                               "QDialog QAbstractItemView QSpinBox, QDialog QAbstractItemView QLineEdit"
                               " { min-height: 0px; padding: 0px 4px; }"
                               "QDialog QCheckBox::indicator { width: 16px; height: 16px; border-radius: 3px; }")
                    .arg(pal.window_bg.name(), pal.accent.name()));
        });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto* splitter = new QSplitter(this);
    splitter->setHandleWidth(1);
    splitter->setChildrenCollapsible(false);
    on_theme_changed(splitter,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         splitter->setStyleSheet(
                             QStringLiteral("QSplitter::handle { background: %1; }").arg(pal.separator.name()));
                     });
    root->addWidget(splitter, 1);

    // --- Left: search + tree ---
    auto* left = new QWidget(splitter);
    auto* left_layout = new QVBoxLayout(left);
    left_layout->setContentsMargins(8, 8, 0, 0);
    left_layout->setSpacing(6);
    m_search = new QLineEdit(left);
    m_search->setClearButtonEnabled(true);
    m_search->setFixedHeight(28);
    m_search->addAction(c_icon_painter::themed_icon(
                            [dpr = devicePixelRatioF()]()
                            {
                                QPixmap pm(QSize(16, 16) * dpr);
                                pm.setDevicePixelRatio(dpr);
                                pm.fill(Qt::transparent);
                                QPainter p(&pm);
                                p.setRenderHint(QPainter::Antialiasing);
                                p.setPen(QPen(get_palette().text_muted, 1.3));
                                p.drawEllipse(QRectF(3, 3, 7.5, 7.5));
                                p.drawLine(QPointF(9.5, 9.5), QPointF(13, 13));
                                p.end();
                                return QIcon(pm);
                            }),
                        QLineEdit::LeadingPosition);
    left_layout->addWidget(m_search);
    m_tree = new c_settings_tree(left);
    on_theme_changed(m_tree,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_tree->setStyleSheet(
                             QStringLiteral("QTreeView { background: %1; border: none; }").arg(pal.window_bg.name()));
                     });
    left_layout->addWidget(m_tree, 1);

    // --- Right: header + pages ---
    auto* right = new QWidget(splitter);
    auto* right_layout = new QVBoxLayout(right);
    right_layout->setContentsMargins(16, 8, 12, 0);
    right_layout->setSpacing(8);
    auto* header = new QHBoxLayout();
    header->setSpacing(6);
    m_breadcrumb = new QLabel(right);
    m_breadcrumb->setTextFormat(Qt::RichText);
    QFont bold = m_breadcrumb->font();
    bold.setWeight(QFont::DemiBold);
    m_breadcrumb->setFont(bold);
    // The separators of the breadcrumb carry a palette colour.
    connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, m_breadcrumb,
            [this]() { m_breadcrumb->setText(breadcrumb_html(m_breadcrumb->property("ts_path").toStringList())); });
    header->addWidget(m_breadcrumb);
    m_project_icon = new QLabel(right);
    on_theme_changed(
        m_project_icon,
        [this]() { m_project_icon->setPixmap(project_icon_pixmap(get_palette().text_muted, devicePixelRatioF())); });
    m_project_icon->setToolTip(tr("This setting applies to the current project only"));
    header->addWidget(m_project_icon);
    header->addSpacing(6);
    m_revert = new QLabel(right);
    on_theme_changed(m_revert,
                     [this]()
                     {
                         m_revert->setText(
                             QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                 .arg(get_palette().link.name(), tr("Revert changes")));
                     });
    m_revert->setCursor(Qt::PointingHandCursor);
    m_revert->setVisible(false);
    header->addWidget(m_revert);
    header->addStretch(1);
    auto make_arrow = [&](bool left_arrow, const QString& tip)
    {
        auto* button = new QToolButton(right);
        button->setIcon(
            c_icon_painter::themed_icon([left_arrow]() { return arrow_icon(left_arrow, get_palette().icon); }));
        button->setToolTip(tip);
        button->setAutoRaise(true);
        button->setFixedSize(24, 24);
        button->setEnabled(false);
        header->addWidget(button);
        return button;
    };
    m_back = make_arrow(true, tr("Back (Ctrl+Alt+Left)"));
    m_forward = make_arrow(false, tr("Forward (Ctrl+Alt+Right)"));
    right_layout->addLayout(header);
    // Pages share one grid cell and are switched by hiding / showing them: QStackedWidget toggles updatesEnabled
    // on the whole stack on every switch, which walks every widget of every page.
    m_pages = new QWidget(right);
    auto* pages_layout = new QGridLayout(m_pages);
    pages_layout->setContentsMargins(0, 0, 0, 0);
    right_layout->addWidget(m_pages, 1);
    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 250, 730 });

    // --- Built-in pages ---
    QFormLayout* form = nullptr;
    auto* appearance_pages = new c_appearance_pages(settings, this);
    m_status_bar = appearance_pages->status_bar();
    m_tool_strips = appearance_pages->tool_strips();
    m_autosave = appearance_pages->autosave();

    m_editor = new c_editor_settings_pages(project_root, this);

    QWidget* build_page = make_form_page(form);
    m_build = new QLineEdit(settings.build_override, build_page);
    m_build->setPlaceholderText(
        tr("Detected automatically (CMake, Make, Cargo, Maven, Gradle, npm, Go, .NET, Python)"));
    m_build->setEnabled(!project_root.isEmpty());
    form->addRow(tr("Build command:"), m_build);
    form->addRow(settings_ui::comment_label(
        tr("Runs with bash in the project directory. What gets run is defined per project in\n"
           "Run › Edit Configurations… (stored in .tside/run_configurations.json)."),
        build_page));

    // --- Registration (reference order) ---
    const QString core_group = QStringLiteral("core");
    auto core = [this, core_group](bool project_level = false, QStringList keywords = {})
    {
        settings_page_options_t o;
        o.project_level = project_level;
        o.keywords = std::move(keywords);
        o.apply_group = core_group;
        o.apply = [this]() { emit applied(this->settings()); };
        return o;
    };
    const QString bed = tr("Build, Execution, Deployment");
    const QString lf = tr("Languages & Frameworks");

    appearance_pages->register_pages(*this, [&core](bool project_level, QStringList keywords)
                                     { return core(project_level, std::move(keywords)); });
    settings_pages::register_keymap_page(this);
    m_editor->register_pages(this);
    settings_pages::register_plugins_page(this);
    settings_pages::register_vcs_pages(this, project_root);
    register_page(bed, nullptr,
                  { false,
                    {},
                    tr("Configure the project Execution settings, set up Deployment options, and customize the "
                       "Debugger behavior") });

    m_toolchains = new c_toolchains_page();
    m_cmake = new c_cmake_profiles_page(project_root, m_toolchains);
    connect(m_cmake, &c_cmake_profiles_page::manage_toolchains, this, [this]() { select_page(tr("Toolchains")); });
    connect(m_toolchains, &c_toolchains_page::changed, m_cmake, &c_cmake_profiles_page::refresh_toolchains);
    {
        settings_page_options_t o;
        o.keywords = { QStringLiteral("MinGW"), QStringLiteral("Visual Studio"), QStringLiteral("WSL"),
                       QStringLiteral("compiler"), QStringLiteral("debugger") };
        o.fingerprint = [this]() { return m_toolchains->fingerprint(); };
        o.revert = [this]() { m_toolchains->revert(); };
        o.apply = [this]() { m_toolchains->save(); };
        o.apply_group = QStringLiteral("toolchains");
        register_page(bed + QStringLiteral("|") + tr("Toolchains"), m_toolchains, o);
    }
    m_cpp = new c_cpp_settings_pages(project_root, this);
    connect(m_cpp, &c_cpp_settings_pages::open_page, this, &c_settings_dialog::select_page);
    // C/C++ pages register themselves in the reference order; CMake and Build Tools are slotted in at their positions.
    m_cpp->register_build_pages(
        this,
        [this, bed]()
        {
            {
                settings_page_options_t o;
                o.project_level = true;
                o.keywords = { QStringLiteral("profile"), QStringLiteral("generator"),
                               QStringLiteral("CMAKE_BUILD_TYPE"), QStringLiteral("cache") };
                o.fingerprint = [this]() { return m_cmake->fingerprint(); };
                o.revert = [this]() { m_cmake->revert(); };
                o.apply = [this]() { m_cmake->save(); };
                o.apply_group = QStringLiteral("cmake");
                register_page(bed + QStringLiteral("|") + tr("CMake"), m_cmake, o);
            }
        },
        nullptr);
    // the reference Build Tools page replaces the old "Build command" form (build_override keeps its stored value).
    build_page->setParent(this);
    build_page->hide();
    {
        settings_page_options_t o;
        o.description = tr("Configure the settings related to specific frameworks and technologies used in your "
                           "project");
        register_page(lf, nullptr, o);
    }
    m_cpp->register_language_pages(this);
    settings_pages::register_ai_pages(this);
    settings_pages::register_tools_pages(this, project_root);
    settings_pages::register_backup_page(this);
    settings_pages::register_advanced_page(this);

    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
    {
        m_tree->topLevelItem(i)->setExpanded(i == 0);
    }
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        if ((*it)->text(0) == bed || (*it)->text(0) == lf)
        {
            (*it)->setExpanded(true);
        }
    }

    // --- Behaviour ---
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { show_item(item, true); });
    // Typing is debounced; clearing the field applies at once.
    auto* search_delay = new QTimer(this);
    search_delay->setSingleShot(true);
    search_delay->setInterval(150);
    connect(search_delay, &QTimer::timeout, this, [this]() { apply_search(m_search->text()); });
    connect(m_search, &QLineEdit::textChanged, this,
            [this, search_delay](const QString& text)
            {
                if (text.trimmed().isEmpty())
                {
                    search_delay->stop();
                    apply_search(text);
                }
                else
                {
                    search_delay->start();
                }
            });
    connect(m_revert, &QLabel::linkActivated, this,
            [this]()
            {
                page_t* page = page_of(m_tree->currentItem());
                if (!page)
                {
                    return;
                }
                if (page->options.revert)
                {
                    page->options.revert();
                }
                else
                {
                    for (auto& [widget, value] : page->snapshot)
                    {
                        if (widget)
                        {
                            set_widget_value(widget, value);
                        }
                    }
                }
                page->forced = false;
                refresh_modified();
            });
    connect(m_back, &QToolButton::clicked, this,
            [this]()
            {
                if (m_history_pos > 0)
                {
                    --m_history_pos;
                    m_tree->blockSignals(true);
                    m_tree->setCurrentItem(m_history[static_cast<size_t>(m_history_pos)]);
                    m_tree->blockSignals(false);
                    show_item(m_history[static_cast<size_t>(m_history_pos)], false);
                }
            });
    connect(m_forward, &QToolButton::clicked, this,
            [this]()
            {
                if (m_history_pos + 1 < static_cast<int>(m_history.size()))
                {
                    ++m_history_pos;
                    m_tree->blockSignals(true);
                    m_tree->setCurrentItem(m_history[static_cast<size_t>(m_history_pos)]);
                    m_tree->blockSignals(false);
                    show_item(m_history[static_cast<size_t>(m_history_pos)], false);
                }
            });

    // --- Bottom bar: ? ... OK Cancel Apply ---
    auto* bottom = new QWidget(this);
    bottom->setObjectName(QStringLiteral("settings_bottom"));
    on_theme_changed(
        bottom,
        [=]()
        {
            const palette_t& pal = get_palette();
            bottom->setStyleSheet(
                QStringLiteral("#settings_bottom { border-top: 1px solid %1; }").arg(pal.separator.name()));
        });
    auto* buttons = new QHBoxLayout(bottom);
    buttons->setContentsMargins(12, 10, 12, 10);
    buttons->setSpacing(8);
    auto* help = new QToolButton(bottom);
    help->setText(QStringLiteral("?"));
    help->setToolTip(tr("Help"));
    help->setFixedSize(24, 24);
    on_theme_changed(
        help,
        [=]()
        {
            const palette_t& pal = get_palette();
            help->setStyleSheet(
                QStringLiteral("QToolButton { border: 1px solid %1; border-radius: 12px; color: %2; }"
                               "QToolButton:hover { background: %3; }")
                    .arg(pal.separator.lighter(150).name(), pal.text.name(), pal.button_hover.name(QColor::HexArgb)));
        });
    buttons->addWidget(help);
    connect(help, &QToolButton::clicked, this,
            [this]()
            {
                // No online help yet: show the page's description instead.
                QToolTip::showText(QCursor::pos(), tr("No help is available for this page yet."), this);
            });
    buttons->addStretch(1);
    auto* ok = new QPushButton(tr("OK"), bottom);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), bottom);
    m_apply = new QPushButton(tr("Apply"), bottom);
    m_apply->setEnabled(false);
    for (QPushButton* b : { ok, cancel, m_apply })
    {
        b->setMinimumWidth(72);
        buttons->addWidget(b);
    }
    root->addWidget(bottom);
    connect(ok, &QPushButton::clicked, this,
            [this]()
            {
                if (apply_all())
                {
                    emit cmake_settings_changed();
                }
                accept();
            });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this,
            [this]()
            {
                if (apply_all())
                {
                    emit cmake_settings_changed();
                }
            });

    // --- Baselines, polling, restore geometry / last page ---
    for (page_t& page : m_records)
    {
        take_baseline(page);
    }
    auto* poll = new QTimer(this);
    connect(poll, &QTimer::timeout, this, &c_settings_dialog::refresh_modified);
    poll->start(400);
    // Lazily registered pages are built one per event loop pass once the dialog is up, so searching rarely has to
    // wait for them.
    QTimer::singleShot(300, this, &c_settings_dialog::build_next_pending);

    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    const QByteArray geometry = store.value(QStringLiteral("settings_dialog/geometry")).toByteArray();
    if (!geometry.isEmpty())
    {
        restoreGeometry(geometry);
    }
    const QString last = store.value(QStringLiteral("settings_dialog/last_page")).toString();
    m_tree->setCurrentItem(m_tree->topLevelItem(0)->child(0));
    if (!last.isEmpty())
    {
        select_page(last);
    }
}

ide_settings_t c_settings_dialog::settings() const
{
    ide_settings_t s;
    s.font_size = m_editor->font_size();
    s.line_numbers = m_editor->line_numbers();
    s.autosave = m_autosave->isChecked();
    s.status_bar = m_status_bar->isChecked();
    s.tool_strips = m_tool_strips->isChecked();
    s.build_override = m_build->text().trimmed();
    return s;
}

void c_settings_dialog::select_page(const QString& title)
{
    const QStringList wanted = title.split(QLatin1Char('|'));
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
    {
        QStringList path;
        for (QTreeWidgetItem* p = *it; p; p = p->parent())
        {
            path.prepend(p->text(0));
        }
        const bool match = wanted.size() > 1 ? path == wanted : (*it)->text(0) == title;
        if (match)
        {
            for (QTreeWidgetItem* p = (*it)->parent(); p; p = p->parent())
            {
                p->setExpanded(true);
            }
            m_tree->setCurrentItem(*it);
            m_tree->scrollToItem(*it);
            return;
        }
    }
    // A missing child page (e.g. "Code Style|Plain text") falls back to its parent page.
    if (wanted.size() > 1)
    {
        select_page(wanted.mid(0, wanted.size() - 1).join(QLatin1Char('|')));
    }
}

void c_settings_dialog::register_page(const QString& path, QWidget* page, const settings_page_options_t& options)
{
    const QStringList parts = path.split(QLatin1Char('|'));
    QTreeWidgetItem* item = node_for(parts, options.project_level);
    page_t record;
    record.path = parts;
    record.options = options;
    record.item = item;
    if (page)
    {
        page->setAutoFillBackground(false);
        settings_ui::normalize_metrics(page);
        record.widget = page;
    }
    else
    {
        record.group = true;
    }
    item->setData(0, k_role_record, static_cast<int>(m_records.size()));
    m_records.push_back(std::move(record));
    if (page && page->parentWidget())
    {
        // Pages created with a parent are moved into the dialog right away; parentless pages stay detached until
        // first shown, because re-parenting re-resolves the dialog style sheet for every child widget.
        attach_page(m_records.back());
    }
}

void c_settings_dialog::register_lazy_page(const QString& path, std::function<QWidget*()> build,
                                           const settings_page_options_t& options)
{
    register_page(path, nullptr, options);
    page_t& record = m_records.back();
    record.group = false;
    record.build = std::move(build);
}

void c_settings_dialog::ensure_built(page_t& page)
{
    if (!page.build)
    {
        return;
    }
    const std::function<QWidget*()> build = std::move(page.build);
    page.build = nullptr;
    QWidget* widget = build();
    if (!widget)
    {
        page.group = true;
        return;
    }
    widget->setAutoFillBackground(false);
    settings_ui::normalize_metrics(widget);
    page.widget = widget;
    page.text = QString();
    page.highlighted.clear();
    take_baseline(page);
    if (widget->parentWidget())
    {
        attach_page(page);
    }
}

void c_settings_dialog::build_next_pending()
{
    for (page_t& page : m_records)
    {
        if (page.build)
        {
            ensure_built(page);
            QTimer::singleShot(0, this, &c_settings_dialog::build_next_pending);
            return;
        }
    }
}

QScrollArea* c_settings_dialog::attach_page(page_t& page)
{
    if (!page.scroll && page.widget)
    {
        // Pages scroll vertically like the reference' configurables.
        auto* scroll = new c_page_scroll_area(m_pages);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
        page.widget->setParent(scroll);
        scroll->setWidget(page.widget);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->hide();
        static_cast<QGridLayout*>(m_pages->layout())->addWidget(scroll, 0, 0);
        page.scroll = scroll;
    }
    return page.scroll;
}

c_settings_dialog::~c_settings_dialog()
{
    // Pages that were never shown have no parent and are deleted here.
    for (page_t& page : m_records)
    {
        if (page.widget && !page.scroll)
        {
            delete page.widget;
        }
    }
}

void c_settings_dialog::mark_modified(QWidget* page, bool modified)
{
    if (page_t* record = page_of(page))
    {
        record->forced = modified;
        refresh_modified();
    }
}

void c_settings_dialog::done(int result)
{
    QSettings store(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
    store.setValue(QStringLiteral("settings_dialog/geometry"), saveGeometry());
    if (QTreeWidgetItem* item = m_tree->currentItem())
    {
        QStringList path;
        for (QTreeWidgetItem* p = item; p; p = p->parent())
        {
            path.prepend(p->text(0));
        }
        store.setValue(QStringLiteral("settings_dialog/last_page"), path.join(QLatin1Char('|')));
    }
    QDialog::done(result);
}

QTreeWidgetItem* c_settings_dialog::node_for(const QStringList& path, bool project_level)
{
    QTreeWidgetItem* parent = nullptr;
    for (int i = 0; i < path.size(); ++i)
    {
        QTreeWidgetItem* found = nullptr;
        const int count = parent ? parent->childCount() : m_tree->topLevelItemCount();
        for (int c = 0; c < count; ++c)
        {
            QTreeWidgetItem* child = parent ? parent->child(c) : m_tree->topLevelItem(c);
            if (child->text(0) == path[i])
            {
                found = child;
                break;
            }
        }
        if (!found)
        {
            found = parent ? new QTreeWidgetItem(parent, { path[i] }) : new QTreeWidgetItem(m_tree, { path[i] });
            found->setData(0, k_role_record, -1);
        }
        parent = found;
    }
    if (project_level)
    {
        parent->setData(0, k_role_project, true);
    }
    return parent;
}

c_settings_dialog::page_t* c_settings_dialog::page_of(QTreeWidgetItem* item)
{
    if (!item)
    {
        return nullptr;
    }
    const int index = item->data(0, k_role_record).toInt();
    return index >= 0 && index < static_cast<int>(m_records.size()) ? &m_records[static_cast<size_t>(index)] : nullptr;
}

c_settings_dialog::page_t* c_settings_dialog::page_of(QWidget* widget)
{
    for (page_t& page : m_records)
    {
        if (page.widget == widget)
        {
            return &page;
        }
    }
    return nullptr;
}

QString c_settings_dialog::fingerprint(page_t& page) const
{
    if (!page.widget)
    {
        return {};
    }
    if (page.options.fingerprint)
    {
        return page.options.fingerprint();
    }
    QStringList parts;
    for (QWidget* w : value_widgets(page.widget))
    {
        parts << widget_value(w).toString();
    }
    return parts.join(QChar(0x1f));
}

void c_settings_dialog::take_baseline(page_t& page)
{
    page.baseline = fingerprint(page);
    page.forced = false;
    page.snapshot.clear();
    if (page.widget && !page.options.revert)
    {
        for (QWidget* w : value_widgets(page.widget))
        {
            page.snapshot.emplace_back(QPointer<QWidget>(w), widget_value(w));
        }
    }
}

void c_settings_dialog::refresh_modified()
{
    bool any = false;
    for (page_t& page : m_records)
    {
        if (!page.widget)
        {
            continue;
        }
        bool modified = page.forced;
        if (!modified && !page.options.fingerprint && !page.snapshot.empty())
        {
            // Compare widget by widget: the child order changes when item views re-parent their cell widgets on
            // first show, so the joined fingerprint would flag untouched pages as modified.
            for (const auto& [widget, value] : page.snapshot)
            {
                if (widget && widget_value(widget) != value)
                {
                    modified = true;
                    break;
                }
            }
        }
        else if (!modified)
        {
            modified = fingerprint(page) != page.baseline;
        }
        if (modified != page.modified)
        {
            page.modified = modified;
            page.item->setData(0, k_role_modified, modified);
        }
        any |= modified;
    }
    m_apply->setEnabled(any);
    const page_t* current = page_of(m_tree->currentItem());
    m_revert->setVisible(current && current->modified);
}

void c_settings_dialog::show_item(QTreeWidgetItem* item, bool record_history)
{
    if (!item)
    {
        return;
    }
    page_t* page = page_of(item);
    if (page)
    {
        ensure_built(*page);
    }
    QWidget* target = nullptr;
    if (page && page->widget)
    {
        target = attach_page(*page);
    }
    else
    {
        target = group_page(item);
    }
    if (target)
    {
        if (target != m_current_page)
        {
            target->show();
            if (m_current_page)
            {
                m_current_page->hide();
            }
            m_current_page = target;
        }
    }

    QStringList path;
    for (QTreeWidgetItem* p = item; p; p = p->parent())
    {
        path.prepend(p->text(0).toHtmlEscaped());
    }
    m_breadcrumb->setProperty("ts_path", path);
    m_breadcrumb->setText(breadcrumb_html(path));
    m_project_icon->setVisible(item->data(0, k_role_project).toBool());

    if (record_history)
    {
        if (m_history_pos >= 0 && m_history_pos < static_cast<int>(m_history.size()) &&
            m_history[static_cast<size_t>(m_history_pos)] == item)
        {
            // Same node again.
        }
        else
        {
            m_history.resize(static_cast<size_t>(m_history_pos + 1));
            m_history.push_back(item);
            m_history_pos = static_cast<int>(m_history.size()) - 1;
        }
    }
    m_back->setEnabled(m_history_pos > 0);
    m_forward->setEnabled(m_history_pos + 1 < static_cast<int>(m_history.size()));
    refresh_modified();
    if (page && page->widget && page->highlighted != m_search_text)
    {
        // Hidden pages are highlighted lazily, when they are shown.
        highlight_page(page->widget, m_search_text);
        page->highlighted = m_search_text;
    }
}

QWidget* c_settings_dialog::group_page(QTreeWidgetItem* item)
{
    const QString key = QStringLiteral("ts_group_page");
    if (QWidget* existing = item->data(0, Qt::UserRole + 10).value<QWidget*>())
    {
        return existing;
    }
    auto* page = new QWidget(m_pages);
    page->setObjectName(key);
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    const page_t* record = page_of(item);
    const QString description = record ? record->options.description : QString();
    if (!description.isEmpty()) // reference shows no text on groups without a description (e.g. C/C++)
    {
        auto* text = new QLabel(description, page);
        text->setWordWrap(true);
        v->addWidget(text);
        v->addSpacing(6);
    }
    for (int i = 0; i < item->childCount(); ++i)
    {
        QTreeWidgetItem* child = item->child(i);
        auto* link = new QLabel(page);
        on_theme_changed(link,
                         [=]()
                         {
                             link->setText(
                                 QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                                     .arg(get_palette().link.name(), child->text(0).toHtmlEscaped()));
                         });
        link->setCursor(Qt::PointingHandCursor);
        link->setContentsMargins(18, 0, 0, 0);
        connect(link, &QLabel::linkActivated, this,
                [this, child]()
                {
                    for (QTreeWidgetItem* p = child->parent(); p; p = p->parent())
                    {
                        p->setExpanded(true);
                    }
                    m_tree->setCurrentItem(child);
                });
        v->addWidget(link);
    }
    v->addStretch(1);
    page->hide();
    static_cast<QGridLayout*>(m_pages->layout())->addWidget(page, 0, 0);
    item->setData(0, Qt::UserRole + 10, QVariant::fromValue(page));
    return page;
}

QString c_settings_dialog::page_text(const page_t& page) const
{
    if (!page.text.isNull())
    {
        return page.text;
    }
    QStringList parts = page.options.keywords;
    parts << page.options.description;
    if (page.widget)
    {
        for (QWidget* w : page.widget->findChildren<QWidget*>())
        {
            const QString text = widget_label(w);
            if (!text.isEmpty())
            {
                parts << text;
            }
        }
    }
    page.text = parts.join(QLatin1Char('\n'));
    return page.text;
}

void c_settings_dialog::apply_search(const QString& raw)
{
    const QString text = raw.trimmed();
    m_search_text = text;
    if (!text.isEmpty())
    {
        // Content search needs every page's labels.
        for (page_t& page : m_records)
        {
            ensure_built(page);
        }
    }
    if (text.isEmpty())
    {
        // Page labels can change between searches; the next search re-reads them.
        for (page_t& page : m_records)
        {
            page.text = QString();
        }
    }
    // Post-order: an item is visible if it matches, an ancestor's title matches, or a descendant is visible.
    std::function<bool(QTreeWidgetItem*, bool)> filter = [&](QTreeWidgetItem* item, bool ancestor_match) -> bool
    {
        const bool title_match = text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive);
        const page_t* page = page_of(item);
        const bool content_match = !text.isEmpty() && page && page_text(*page).contains(text, Qt::CaseInsensitive);
        bool child_visible = false;
        for (int i = 0; i < item->childCount(); ++i)
        {
            child_visible |= filter(item->child(i), ancestor_match || (title_match && !text.isEmpty()));
        }
        const bool visible = text.isEmpty() || title_match || content_match || child_visible || ancestor_match;
        item->setHidden(!visible);
        item->setData(0, k_role_match, title_match && !text.isEmpty() ? text : QString());
        if (!text.isEmpty() && child_visible)
        {
            item->setExpanded(true);
        }
        return visible;
    };
    QTreeWidgetItem* first_hit = nullptr;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
    {
        filter(m_tree->topLevelItem(i), false);
    }
    if (!text.isEmpty())
    {
        // Select the first matching page (title or content) if the current one is hidden or does not match.
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        {
            const page_t* page = page_of(*it);
            if ((*it)->isHidden() || !page || !page->widget)
            {
                continue;
            }
            if ((*it)->text(0).contains(text, Qt::CaseInsensitive) ||
                page_text(*page).contains(text, Qt::CaseInsensitive))
            {
                first_hit = *it;
                break;
            }
        }
        QTreeWidgetItem* current = m_tree->currentItem();
        const page_t* current_page = page_of(current);
        const bool current_matches = current && !current->isHidden() && current_page &&
                                     (current->text(0).contains(text, Qt::CaseInsensitive) ||
                                      page_text(*current_page).contains(text, Qt::CaseInsensitive));
        if (!current_matches && first_hit)
        {
            m_tree->setCurrentItem(first_hit);
        }
    }
    m_tree->viewport()->update();
    // Only the shown page is highlighted now; show_item() catches up the others when they are selected.
    if (page_t* page = page_of(m_tree->currentItem()); page && page->widget && page->highlighted != text)
    {
        highlight_page(page->widget, text);
        page->highlighted = text;
    }
}

void c_settings_dialog::highlight_page(QWidget* page, const QString& text)
{
    const QString style = QStringLiteral("background-color: %1; border-radius: 2px;").arg(k_search_hit.name());
    for (QWidget* w : page->findChildren<QWidget*>())
    {
        if (!qobject_cast<QLabel*>(w) && !qobject_cast<QCheckBox*>(w) && !qobject_cast<QRadioButton*>(w) &&
            !qobject_cast<QGroupBox*>(w))
        {
            continue;
        }
        const bool hit = !text.isEmpty() && widget_label(w).contains(text, Qt::CaseInsensitive);
        const bool marked = w->property("ts_search_hit").toBool();
        if (hit == marked)
        {
            continue;
        }
        if (hit)
        {
            w->setProperty("ts_search_orig_style", w->styleSheet());
            // Labels get the match background; option controls also get the reference orange "spotlight" outline.
            const bool control = qobject_cast<QAbstractButton*>(w) || qobject_cast<QGroupBox*>(w);
            w->setStyleSheet(w->styleSheet() + QLatin1Char(';') + style +
                             (control
                                  ? QStringLiteral("border: 1px solid #C77D3A; border-radius: 4px; padding: 1px 3px;")
                                  : QString()));
        }
        else
        {
            w->setStyleSheet(w->property("ts_search_orig_style").toString());
        }
        w->setProperty("ts_search_hit", hit);
    }
    filter_page_rows(page, text);
}

void c_settings_dialog::filter_page_rows(QWidget* page, const QString& text)
{
    const auto has_hit = [&text](QWidget* w)
    {
        if (widget_label(w).contains(text, Qt::CaseInsensitive))
        {
            return true;
        }
        for (QWidget* child : w->findChildren<QWidget*>())
        {
            if (widget_label(child).contains(text, Qt::CaseInsensitive))
            {
                return true;
            }
        }
        return false;
    };
    const auto set_filtered = [](QWidget* w, bool hide)
    {
        if (hide && !w->isHidden())
        {
            w->setProperty("ts_filter_hidden", true);
            w->hide();
        }
        else if (!hide && w->property("ts_filter_hidden").toBool())
        {
            w->setProperty("ts_filter_hidden", false);
            w->show();
        }
    };
    // Restore everything first; filter only when the page itself contains a match (like the reference).
    for (QWidget* w : page->findChildren<QWidget*>())
    {
        set_filtered(w, false);
    }
    for (QFormLayout* form : page->findChildren<QFormLayout*>())
    {
        // Only rows hidden by the filter are restored (pages hide rows themselves, e.g. VS-only fields).
        for (const QVariant& r : form->property("ts_filter_rows").toList())
        {
            form->setRowVisible(r.toInt(), true);
        }
        form->setProperty("ts_filter_rows", QVariantList());
    }
    if (text.isEmpty() || !has_hit(page))
    {
        return;
    }

    // QFormLayout rows: keep rows whose label or field matches; section rows stay if a later row matches.
    for (QFormLayout* form : page->findChildren<QFormLayout*>())
    {
        QVariantList hidden;
        const auto hide_row = [&](int r)
        {
            if (form->isRowVisible(r))
            {
                form->setRowVisible(r, false);
                hidden << r;
            }
        };
        bool section_hit = false;
        int section_row = -1;
        const auto close_section = [&]()
        {
            if (section_row >= 0 && !section_hit)
            {
                hide_row(section_row);
            }
        };
        for (int r = 0; r < form->rowCount(); ++r)
        {
            QWidget* label =
                form->itemAt(r, QFormLayout::LabelRole) ? form->itemAt(r, QFormLayout::LabelRole)->widget() : nullptr;
            QLayoutItem* field_item = form->itemAt(r, QFormLayout::FieldRole);
            if (!field_item)
            {
                field_item = form->itemAt(r, QFormLayout::SpanningRole);
            }
            QWidget* field = field_item ? field_item->widget() : nullptr;
            if (field && field->property("ts_section").toBool())
            {
                close_section();
                section_row = r;
                section_hit = false;
                continue;
            }
            const bool hit = (label && has_hit(label)) || (field && has_hit(field));
            section_hit |= hit;
            if (!hit && (label || field))
            {
                hide_row(r);
            }
        }
        close_section();
        form->setProperty("ts_filter_rows", hidden);
    }

    // Vertical pages built from option rows ("ts_setting_row") and titled separators ("ts_section").
    for (QWidget* row : page->findChildren<QWidget*>())
    {
        if (row->property("ts_setting_row").toBool())
        {
            set_filtered(row, !has_hit(row));
        }
    }
    if (QLayout* top = page->layout())
    {
        QWidget* section = nullptr;
        bool section_hit = false;
        const auto close_section = [&]()
        {
            if (section && !section_hit)
            {
                set_filtered(section, true);
            }
        };
        for (int i = 0; i < top->count(); ++i)
        {
            QWidget* w = top->itemAt(i)->widget();
            if (!w)
            {
                continue;
            }
            if (w->property("ts_section").toBool())
            {
                close_section();
                section = w;
                section_hit = false;
                continue;
            }
            bool visible_row = false;
            bool any_row = w->property("ts_setting_row").toBool();
            if (any_row)
            {
                visible_row = !w->isHidden();
            }
            for (QWidget* child : w->findChildren<QWidget*>())
            {
                if (child->property("ts_setting_row").toBool())
                {
                    any_row = true;
                    visible_row |= !child->isHidden();
                }
            }
            const bool keep = any_row ? visible_row : has_hit(w);
            set_filtered(w, !keep);
            section_hit |= keep;
        }
        close_section();
    }
}

bool c_settings_dialog::apply_all()
{
    refresh_modified();
    QStringList done_groups;
    bool cmake_changed = false;
    for (page_t& page : m_records)
    {
        if (!page.widget || !page.modified)
        {
            continue;
        }
        const QString group = page.options.apply_group;
        if (page.options.apply && (group.isEmpty() || !done_groups.contains(group)))
        {
            page.options.apply();
            if (!group.isEmpty())
            {
                done_groups << group;
            }
        }
        cmake_changed |= group == QLatin1String("toolchains") || group == QLatin1String("cmake");
    }
    for (page_t& page : m_records)
    {
        take_baseline(page);
    }
    refresh_modified();
    return cmake_changed;
}

} // namespace ts_ide
