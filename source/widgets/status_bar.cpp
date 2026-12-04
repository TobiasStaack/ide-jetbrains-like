/**
 * @file widgets/status_bar.cpp
 * @brief Implementation of c_status_bar.
 */
#include "widgets/status_bar.h"
#include "core/icon_painter.h"
#include "editor/code_editor.h"
#include "editor/editor_options.h"
#include "lsp/lsp_manager.h"
#include "widgets/flat_button.h"
#include "widgets/list_popup.h"
#include "widgets/nav_bar.h"
#include "widgets/progress_bar.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStringConverter>
#include <QStringDecoder>
#include <QStyle>

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolButton>
#include <algorithm>

namespace ts_ide
{

namespace
{

/**
 * @brief Label that emits clicked() on mouse release.
 */
class c_click_label : public QLabel
{
public:
    /**
     * @brief Creates the label.
     * @param text     Text.
     * @param on_click Callback.
     * @param parent   Owner.
     */
    c_click_label(const QString& text, std::function<void()> on_click, QWidget* parent)
        : QLabel(text, parent), m_on_click(std::move(on_click))
    {
        setCursor(Qt::PointingHandCursor);
    }

protected:
    /**
     * @brief Shows the pressed state (StatusBar.Widget.pressedBackground).
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            set_pressed(true);
        }
        QLabel::mousePressEvent(event);
    }

    /**
     * @brief Ends the pressed state and invokes the callback.
     * @param event Mouse event.
     */
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        set_pressed(false);
        if (event->button() == Qt::LeftButton && m_on_click && rect().contains(event->position().toPoint()))
        {
            m_on_click();
        }
    }

private:
    /**
     * @brief Switches the "pressed" property the style sheet selects on.
     * @param pressed True while the left button is held on the label.
     */
    void set_pressed(bool pressed)
    {
        if (property("pressed").toBool() != pressed)
        {
            setProperty("pressed", pressed);
            style()->unpolish(this);
            style()->polish(this);
            update();
        }
    }

    std::function<void()> m_on_click; ///< Click callback.
};

/**
 * @brief Renders a 16x16 status bar icon, optionally with the reference error mark badge.
 * @param name  Icon resource name.
 * @param tint  Colour the icon is recoloured with (invalid = original colours).
 * @param error True to overlay the red error mark (the reference AllIcons.Nodes.ErrorMark).
 * @return Pixmap at device pixel ratio 2.
 */
QPixmap status_icon(const QString& name, const QColor& tint = QColor(), bool error = false)
{
    QPixmap pixmap(32, 32);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), name, tint);
    if (error)
    {
        c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), QStringLiteral("error_mark"));
    }
    painter.end();
    return pixmap;
}

/**
 * @brief Returns the style sheet of a status bar widget.
 *
 * The reference uses StatusBar.Widget.foreground (text-muted), StatusBar.Widget.hoverForeground (text-default),
 * StatusBar.Widget.hoverBackground / pressedBackground (toolbar-bg-hovered) and JBUI.CurrentTheme.StatusBar.Widget
 * border insets of 6,8 in the new UI.
 * @param clickable True if the widget reacts to the mouse (hover highlight).
 * @return Style sheet.
 */
QString widget_style(bool clickable)
{
    const palette_t& pal = get_palette();
    QString style =
        QStringLiteral("QLabel { color: %1; padding: 0px 8px; border-radius: 4px; }").arg(pal.status_widget_fg.name());
    if (clickable)
    {
        style += QStringLiteral("QLabel:hover { color: %1; background: %2; }")
                     .arg(pal.status_widget_hover_fg.name(), pal.status_widget_hover_bg.name(QColor::HexArgb));
        style += QStringLiteral("QLabel[pressed=\"true\"] { color: %1; background: %2; }")
                     .arg(pal.status_widget_hover_fg.name(), pal.status_widget_pressed_bg.name(QColor::HexArgb));
    }
    return style;
}

/**
 * @brief Returns the encodings offered by the encoding popup (the reference CharsetToolkit.getAvailableCharsets).
 * @return Encoding names sorted case-insensitively.
 */
QStringList available_encodings()
{
    QStringList names;
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    names = QStringConverter::availableCodecs();
#endif
    if (names.isEmpty())
    {
        for (int i = 0; i <= static_cast<int>(QStringConverter::LastEncoding); ++i)
        {
            if (i != static_cast<int>(QStringConverter::System))
            {
                names << QString::fromLatin1(
                    QStringConverter::nameForEncoding(static_cast<QStringConverter::Encoding>(i)));
            }
        }
    }
    names.removeAll(QStringLiteral("Locale"));
    names.removeDuplicates();
    std::sort(names.begin(), names.end(),
              [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return names;
}

/**
 * @brief Returns the favourite encodings listed above "More" (EncodingProjectManagerImpl.widelyKnownCharsets).
 * @return Encoding names in the reference Charset order.
 */
QStringList favorite_encodings()
{
    QStringList names;
    for (const char* name : { "ISO-8859-1", "US-ASCII", "UTF-16", "UTF-8" })
    {
        if (QStringDecoder(name).isValid())
        {
            names << QString::fromLatin1(name);
        }
    }
    return names;
}

/**
 * @brief Returns the reference status bar text of an indent ("Tab", "1 space", "4 spaces").
 * @param tabs True for tab characters.
 * @param size Indent size.
 * @return Text (CodeStyleBundle indent.status.bar.tab / indent.status.bar.spaces).
 */
QString indent_info(bool tabs, int size)
{
    return tabs ? QObject::tr("Tab") : size == 1 ? QObject::tr("1 space") : QObject::tr("%1 spaces").arg(size);
}

/**
 * @brief Tells whether indent detection is enabled (CodeStyleSettings.AUTODETECT_INDENTS).
 * @return True if "Detect and use existing file indents for editing" is on.
 */
bool indent_detection_enabled()
{
    return QSettings().value(QStringLiteral("editor_stored/detect_indents"), true).toBool();
}

} // namespace

c_status_bar::c_status_bar(QWidget* parent) : QWidget(parent)
{
    setFixedHeight(32);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 0, 6, 0);
    layout->setSpacing(18);

    m_nav = new c_nav_bar(this);
    connect(m_nav, &c_nav_bar::activated, this, &c_status_bar::breadcrumb_clicked);
    layout->addWidget(m_nav);

    m_message = new QLabel(this);
    on_theme_changed(m_message,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_message->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    layout->addWidget(m_message);
    layout->addStretch(1);

    m_progress = new QWidget(this);
    auto* progress_layout = new QHBoxLayout(m_progress);
    progress_layout->setContentsMargins(0, 0, 0, 0);
    progress_layout->setSpacing(0);
    m_progress_text = new QLabel(m_progress);
    m_progress_text->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    progress_layout->addWidget(m_progress_text);
    progress_layout->addSpacing(8);
    m_progress_bar = new c_progress_bar(m_progress);
    m_progress_bar->setFixedWidth(104);
    progress_layout->addWidget(m_progress_bar);
    progress_layout->addSpacing(4);
    m_progress_stop = new QToolButton(m_progress);
    m_progress_stop->setAutoRaise(true);
    m_progress_stop->setFixedSize(16, 16);
    m_progress_stop->setIconSize(QSize(16, 16));
    m_progress_stop->setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
    m_progress_stop->installEventFilter(this);
    progress_layout->addWidget(m_progress_stop);
    connect(m_progress_stop, &QToolButton::clicked, this, &c_status_bar::progress_cancel_requested);
    on_theme_changed(m_progress,
                     [this]()
                     {
                         m_progress_text->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text.name()));
                         m_progress_stop->setIcon(c_icon_painter::svg_icon(m_progress_stop->underMouse()
                                                                               ? QStringLiteral("progress_stop_hovered")
                                                                               : QStringLiteral("progress_stop")));
                     });
    m_progress->hide();
    layout->addWidget(m_progress);

    m_branch = new c_click_label(QString(), [this]() { emit branch_clicked(); }, this);
    m_caret = new c_click_label(QStringLiteral("1:1"), [this]() { emit caret_clicked(); }, this);
    m_line_sep = new c_click_label(QStringLiteral("LF"), [this]() { show_line_separator_popup(); }, this);
    m_encoding = new c_click_label(QStringLiteral("UTF-8"), [this]() { show_encoding_popup(); }, this);
    m_indent = new c_click_label(QStringLiteral("4 spaces"), [this]() { show_indent_popup(); }, this);
    m_language = new QLabel(this);
    m_tidy = new c_click_label(QStringLiteral(".clang-tidy"), [this]() { show_tidy_menu(); }, this);
    m_tidy->setToolTip(tr("Clang-Tidy"));
    m_service = new c_click_label(QString(), [this]() { show_service_menu(); }, this);
    m_lock = new c_click_label(QString(), [this]() { toggle_read_only(); }, this);
    m_caret->setToolTip(tr("Go to Line:Column"));
    auto* widgets = new QHBoxLayout();
    widgets->setSpacing(0);
    layout->addLayout(widgets);
    for (QLabel* label : { m_branch, m_language, m_tidy, m_caret, m_service, m_line_sep, m_encoding, m_indent, m_lock })
    {
        on_theme_changed(label, [this, label]() { label->setStyleSheet(widget_style(label != m_language)); });
        label->setFixedHeight(24);
        widgets->addWidget(label);
    }
    connect(c_theme_notifier::instance(), &c_theme_notifier::theme_changed, this,
            [this]()
            {
                update_lock();
                update_service();
            });
    m_branch->hide();
    set_file_info_visible(false);

    m_message_timer = new QTimer(this);
    m_message_timer->setSingleShot(true);
    connect(m_message_timer, &QTimer::timeout, m_message, &QLabel::clear);
}

void c_status_bar::set_location(const QString& project_root, const QString& file_path)
{
    m_root = project_root;
    m_file = file_path;
    {
        QFile file(file_path);
        if (!file_path.isEmpty() && file.open(QIODevice::ReadOnly))
        {
            const QByteArray head = file.read(1 << 16);
            m_line_sep->setText(head.contains("\r\n")                         ? QStringLiteral("CRLF")
                                : head.contains('\r') && !head.contains('\n') ? QStringLiteral("CR")
                                                                              : QStringLiteral("LF"));
        }
    }
    update_lock();
    update_service();
    m_nav->set_location(project_root, file_path);
}

void c_status_bar::set_caret(int line, int column)
{
    m_caret->setText(QStringLiteral("%1:%2").arg(line).arg(column));
}

void c_status_bar::set_file_info_visible(bool visible, const QString& language)
{
    static const QStringList cpp_suffixes = { QStringLiteral("c"),   QStringLiteral("cc"),  QStringLiteral("cpp"),
                                              QStringLiteral("cxx"), QStringLiteral("h"),   QStringLiteral("hh"),
                                              QStringLiteral("hpp"), QStringLiteral("hxx"), QStringLiteral("inl") };
    m_tidy->setVisible(visible && cpp_suffixes.contains(QFileInfo(m_file).suffix().toLower()));
    m_file_visible = visible;
    for (QLabel* label : { m_caret, m_line_sep, m_encoding, m_indent, m_lock })
    {
        label->setVisible(visible);
    }
    update_lock();
    update_service();
    m_language->setText(language);
    m_language->hide();
    m_language_name = language;
    update_format();
}

void c_status_bar::set_editor(c_code_editor* editor)
{
    if (m_editor == editor)
    {
        return;
    }
    if (m_editor)
    {
        disconnect(m_editor, &c_code_editor::file_format_changed, this, &c_status_bar::update_format);
    }
    m_editor = editor;
    if (m_editor)
    {
        connect(m_editor, &c_code_editor::file_format_changed, this, &c_status_bar::update_format);
    }
    update_format();
}

void c_status_bar::update_format()
{
    if (!m_editor)
    {
        return;
    }
    const QString separator = m_editor->line_separator();
    m_line_sep->setText(separator == QLatin1String("\r\n") ? QStringLiteral("CRLF")
                        : separator == QLatin1String("\r") ? QStringLiteral("CR")
                                                           : QStringLiteral("LF"));
    QString escaped = separator;
    escaped.replace(QLatin1Char('\r'), QLatin1String("\\r")).replace(QLatin1Char('\n'), QLatin1String("\\n"));
    m_line_sep->setToolTip(tr("Line Separator: %1").arg(escaped));

    m_encoding->setText(m_editor->encoding());
    m_encoding->setToolTip(tr("File Encoding: %1").arg(m_editor->encoding()));

    const QString info = indent_info(m_editor->indent_uses_tabs(), m_editor->indent_size());
    m_indent->setText(info);
    QString tooltip = QStringLiteral("<html>%1 %2").arg(tr("Indent:"), info.toHtmlEscaped());
    if (m_editor->indent_detected())
    {
        tooltip += QStringLiteral("&nbsp;&nbsp;<span style=\"color:%1\">%2</span>")
                       .arg(get_palette().text_muted.name(), tr("Detected"));
    }
    m_indent->setToolTip(tooltip + QStringLiteral("</html>"));
    m_indent->setEnabled(QFileInfo(m_editor->file_path()).isWritable());
}

void c_status_bar::show_line_separator_popup()
{
    if (!m_editor)
    {
        return;
    }
    struct separator_t
    {
        QString value;
        QString text;
    };
    const separator_t separators[] = {
        { QStringLiteral("\r\n"), QStringLiteral("CRLF - ") + tr("Windows (\\r\\n)") },
        { QStringLiteral("\n"), QStringLiteral("LF - ") + tr("Unix and macOS (\\n)") },
        { QStringLiteral("\r"), QStringLiteral("CR - ") + tr("Classic Mac OS (\\r)") },
    };
    std::vector<list_popup_item_t> items;
    const bool writable = QFileInfo(m_editor->file_path()).isWritable();
    for (const separator_t& separator : separators)
    {
        list_popup_item_t item;
        item.text = separator.text;
        item.enabled = writable && separator.value != m_editor->line_separator();
        QPointer<c_code_editor> editor = m_editor;
        const QString value = separator.value;
        item.on_triggered = [editor, value]()
        {
            if (editor)
            {
                editor->set_line_separator(value);
            }
        };
        items.push_back(std::move(item));
    }
    (new c_list_popup(tr("Line Separator"), std::move(items), false, this))->show_above(m_line_sep);
}

void c_status_bar::show_encoding_popup()
{
    if (!m_editor)
    {
        return;
    }
    QPointer<c_code_editor> editor = m_editor;
    std::vector<list_popup_item_t> items;
    const bool utf8 = m_editor->encoding().compare(QLatin1String("UTF-8"), Qt::CaseInsensitive) == 0;
    if (m_editor->has_bom() || utf8)
    {
        list_popup_item_t bom;
        bom.text = m_editor->has_bom() ? tr("Remove BOM") : tr("Add BOM");
        const bool add = !m_editor->has_bom();
        bom.on_triggered = [editor, add]()
        {
            if (editor)
            {
                editor->set_bom(add);
            }
        };
        items.push_back(std::move(bom));
        items.push_back(list_popup_item_t::make_separator());
    }
    const auto make_item = [this](const QString& name)
    {
        list_popup_item_t item;
        item.text = name;
        item.on_triggered = [this, name]() { choose_encoding(name); };
        return item;
    };
    for (const QString& name : favorite_encodings())
    {
        if (name.compare(m_editor->encoding(), Qt::CaseInsensitive) != 0)
        {
            items.push_back(make_item(name));
        }
    }
    list_popup_item_t more;
    more.text = tr("More");
    more.children = [make_item]()
    {
        std::vector<list_popup_item_t> all;
        for (const QString& name : available_encodings())
        {
            all.push_back(make_item(name));
        }
        return all;
    };
    items.push_back(std::move(more));
    (new c_list_popup(tr("File Encoding"), std::move(items), true, this))->show_above(m_encoding);
}

void c_status_bar::choose_encoding(const QString& encoding)
{
    if (!m_editor)
    {
        return;
    }
    using safety_t = c_code_editor::e_encoding_safety;
    const safety_t convert = m_editor->safe_to_convert_to(encoding);
    const safety_t reload = m_editor->safe_to_reload_in(encoding);
    const QString file = QFileInfo(m_editor->file_path()).fileName();
    if (convert == safety_t::absolutely && reload == safety_t::absolutely)
    {
        m_editor->reload_in_encoding(encoding);
        return;
    }
    QMessageBox box(
        QMessageBox::Question, tr("%1: Reload or Convert to %2").arg(file, encoding),
        tr("<html>The encoding you've chosen ('%1') may change the contents of '%2'.<br>Do you want to<br>"
           "1. <b>Reload</b> the file from disk in the new encoding '%1' and overwrite editor contents or<br>"
           "2. <b>Convert</b> the text and overwrite file in the new encoding?</html>")
            .arg(encoding, file),
        QMessageBox::NoButton, this);
    QPushButton* reload_button = box.addButton(tr("Reload"), QMessageBox::AcceptRole);
    QPushButton* convert_button = box.addButton(tr("Convert"), QMessageBox::AcceptRole);
    QPushButton* cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.exec();
    if (!m_editor)
    {
        return;
    }
    const QString title = tr("Incompatible Encoding: %1").arg(encoding);
    if (box.clickedButton() == reload_button)
    {
        if (reload == safety_t::no_way)
        {
            QString explanation = QStringLiteral("<br><br>");
            if (m_editor->has_bom())
            {
                explanation += tr("Why: %1").arg(tr("charset is auto-detected by BOM")) + QStringLiteral("<br>");
            }
            explanation += tr("Current encoding: '%1'").arg(m_editor->encoding());
            if (m_editor->has_bom())
            {
                QMessageBox::critical(this, title,
                                      QStringLiteral("<html>%1</html>")
                                          .arg(tr("File '%1' can't be reloaded in the '%2' encoding.%3")
                                                   .arg(file, encoding, explanation)));
                return;
            }
            QMessageBox warning(QMessageBox::Warning, title,
                                QStringLiteral("<html>%1</html>")
                                    .arg(tr("File '%1' most likely isn't stored in the '%2' encoding.%3")
                                             .arg(file, encoding, explanation)),
                                QMessageBox::NoButton, this);
            QPushButton* anyway = warning.addButton(tr("Reload Anyway"), QMessageBox::AcceptRole);
            warning.setDefaultButton(warning.addButton(tr("Cancel"), QMessageBox::RejectRole));
            warning.exec();
            if (warning.clickedButton() != anyway || !m_editor)
            {
                return;
            }
        }
        m_editor->reload_in_encoding(encoding);
    }
    else if (box.clickedButton() == convert_button)
    {
        if (convert == safety_t::no_way)
        {
            QMessageBox warning(
                QMessageBox::Warning, title,
                QStringLiteral("<html>%1<br><br>%2</html>")
                    .arg(tr("Please do not convert to '%1'.").arg(encoding),
                         tr("Encoding '%1' does not support some characters from the text.").arg(encoding)),
                QMessageBox::NoButton, this);
            QPushButton* anyway = warning.addButton(tr("Convert Anyway"), QMessageBox::AcceptRole);
            warning.setDefaultButton(warning.addButton(tr("Cancel"), QMessageBox::RejectRole));
            warning.exec();
            if (warning.clickedButton() != anyway || !m_editor)
            {
                return;
            }
        }
        m_editor->convert_to_encoding(encoding);
    }
}

void c_status_bar::show_indent_popup()
{
    if (!m_editor)
    {
        return;
    }
    QPointer<c_code_editor> editor = m_editor;
    const editor_options_t& options = editor_options_t::current();
    QStringList words = indent_info(options.use_tabs, options.indent_size).split(QLatin1Char(' '));
    for (QString& word : words)
    {
        word[0] = word.at(0).toUpper();
    }
    const QString project_tip = words.join(QLatin1Char(' '));
    const QString language = m_language_name.isEmpty() ? tr("Plain text") : m_language_name;
    const bool detection = indent_detection_enabled();
    std::vector<list_popup_item_t> items;
    const bool contributor = detection && (m_editor->indent_detected() || m_editor->indent_discarded());
    if (contributor && m_editor->indent_detected())
    {
        list_popup_item_t reject;
        reject.text = tr("Indent New Lines with %1").arg(project_tip);
        reject.on_triggered = [editor]()
        {
            if (editor)
            {
                editor->reject_detected_indent();
            }
        };
        items.push_back(std::move(reject));
        list_popup_item_t reindent;
        reindent.text = tr("Reindent File with %1").arg(project_tip);
        reindent.on_triggered = [editor]()
        {
            if (editor)
            {
                editor->reindent_with_code_style();
            }
        };
        items.push_back(std::move(reindent));
        items.push_back(list_popup_item_t::make_separator());
    }
    else if (contributor)
    {
        list_popup_item_t apply;
        apply.text = tr("Indent New Lines with %1").arg(m_editor->discarded_indent_info());
        apply.hint = tr("detected");
        apply.on_triggered = [editor]()
        {
            if (editor)
            {
                editor->apply_discarded_indent();
            }
        };
        items.push_back(std::move(apply));
        items.push_back(list_popup_item_t::make_separator());
    }
    list_popup_item_t configure;
    configure.text = tr("Configure Indents for %1…").arg(language);
    configure.on_triggered = [this, language]()
    { emit settings_page_requested(QStringLiteral("Editor|Code Style|") + language); };
    items.push_back(std::move(configure));
    list_popup_item_t toggle;
    if (contributor)
    {
        toggle.text = tr("Disable Indents Detection");
    }
    else if (!detection)
    {
        toggle.text = tr("Enable Indents Detection");
    }
    if (!toggle.text.isEmpty())
    {
        const bool enable = !detection;
        toggle.on_triggered = [this, enable]()
        {
            QSettings().setValue(QStringLiteral("editor_stored/detect_indents"), enable);
            emit indent_detection_changed();
        };
        items.push_back(std::move(toggle));
    }
    const QString title = contributor ? tr("Indents Detection") : tr("%1 Code Style").arg(language);
    (new c_list_popup(title, std::move(items), false, this))->show_above(m_indent);
}

void c_status_bar::show_progress(const QString& title, const QString& text, double fraction)
{
    m_progress_text->setText(text.isEmpty() ? title : text);
    m_progress_stop->setToolTip(tr("Cancel"));
    if (fraction < 0)
    {
        m_progress_bar->set_indeterminate(true);
    }
    else
    {
        m_progress_bar->set_fraction(fraction);
    }
    m_progress->show();
}

void c_status_bar::hide_progress()
{
    m_progress->hide();
}

bool c_status_bar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_progress_stop && (event->type() == QEvent::Enter || event->type() == QEvent::Leave))
    {
        m_progress_stop->setIcon(c_icon_painter::svg_icon(event->type() == QEvent::Enter
                                                              ? QStringLiteral("progress_stop_hovered")
                                                              : QStringLiteral("progress_stop")));
    }
    return QWidget::eventFilter(watched, event);
}

void c_status_bar::show_message(const QString& text, int timeout)
{
    m_message->setText(text);
    if (timeout > 0)
    {
        m_message_timer->start(timeout);
    }
    else
    {
        m_message_timer->stop();
    }
}

void c_status_bar::set_branch(const QString& branch)
{
    m_branch->setText(branch.isEmpty() ? QString() : QStringLiteral("⎇ ") + branch);
    m_branch->hide();
}

void c_status_bar::show_tidy_menu()
{
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(tr("Clang-Tidy"));
    const QString config = m_root.isEmpty() ? QString() : QDir(m_root).filePath(QStringLiteral(".clang-tidy"));
    const bool exists = !config.isEmpty() && QFileInfo::exists(config);
    QAction* create =
        menu->addAction(exists ? tr("Open .clang-tidy File") : tr("Create .clang-tidy File"), this,
                        [this, config, exists]()
                        {
                            if (!exists)
                            {
                                QFile file(config);
                                if (file.open(QIODevice::WriteOnly | QIODevice::Text))
                                {
                                    file.write("---\n"
                                               "Checks: '-*,bugprone-*,clang-analyzer-*,cppcoreguidelines-*,"
                                               "modernize-*,performance-*,readability-*,"
                                               "-modernize-use-trailing-return-type,"
                                               "-readability-magic-numbers,"
                                               "-cppcoreguidelines-avoid-magic-numbers'\n"
                                               "WarningsAsErrors: ''\n"
                                               "HeaderFilterRegex: ''\n"
                                               "FormatStyle: none\n");
                                }
                            }
                            emit breadcrumb_clicked(config);
                        });
    create->setEnabled(!config.isEmpty());
    menu->addAction(tr("Configure Inspection Settings"))->setEnabled(false);
    const QSize hint = menu->sizeHint();
    menu->popup(m_tidy->mapToGlobal(QPoint(0, -hint.height() - 4)));
}

void c_status_bar::update_lock()
{
    const QFileInfo info(m_file);
    const bool writable = m_file.isEmpty() || !info.exists() || info.isWritable();
    m_lock->setPixmap(status_icon(writable ? QStringLiteral("unlocked") : QStringLiteral("locked")));
    m_lock->setToolTip(writable ? tr("Make file read-only") : tr("Make file writable"));
    m_lock->setVisible(m_file_visible && !m_file.isEmpty());
}

void c_status_bar::toggle_read_only()
{
    if (m_file.isEmpty() || !QFileInfo::exists(m_file))
    {
        return;
    }
    const bool writable = QFileInfo(m_file).isWritable();
    constexpr QFileDevice::Permissions write_bits =
        QFileDevice::WriteOwner | QFileDevice::WriteUser | QFileDevice::WriteGroup | QFileDevice::WriteOther;
    QFileDevice::Permissions permissions = QFile::permissions(m_file);
    permissions =
        writable ? (permissions & ~write_bits) : (permissions | QFileDevice::WriteOwner | QFileDevice::WriteUser);
    if (!QFile::setPermissions(m_file, permissions))
    {
        QMessageBox::warning(this, tr("Error"), tr("Cannot change the read-only attribute of %1").arg(m_file));
        return;
    }
    update_lock();
    emit read_only_changed(m_file, writable);
}

void c_status_bar::update_service()
{
    const QString suffix = QFileInfo(m_file).suffix().toLower();
    const lsp_server_t* server = nullptr;
    if (!suffix.isEmpty())
    {
        for (const lsp_server_t& candidate : c_lsp_manager::servers())
        {
            if (candidate.extensions.contains(suffix))
            {
                server = &candidate;
                break;
            }
        }
    }
    if (!m_file_visible || !server)
    {
        m_service->hide();
        return;
    }
    const bool installed = !c_lsp_manager::resolve_command(*server).isEmpty();
    m_service->setPixmap(status_icon(QStringLiteral("json_object"), get_palette().text_muted, !installed));
    m_service->setToolTip(
        installed ? server->display_name
                  : tr("%1 is not installed. Install with: %2").arg(server->display_name, server->install_hint));
    m_service->setProperty("server", server->display_name);
    m_service->setProperty("installed", installed);
    m_service->show();
}

void c_status_bar::show_service_menu()
{
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(tr("Language Services"));
    const QString name = m_service->property("server").toString();
    const bool installed = m_service->property("installed").toBool();
    menu->addAction(installed ? name : tr("%1 (not installed)").arg(name))->setEnabled(false);
    const QSize hint = menu->sizeHint();
    menu->popup(m_service->mapToGlobal(QPoint(0, -hint.height() - 4)));
}

} // namespace ts_ide
