/**
 * @file widgets/status_bar.cpp
 * @brief Implementation of c_status_bar.
 */
#include "widgets/status_bar.h"
#include "core/icon_painter.h"
#include "widgets/flat_button.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QMouseEvent>
#include <QTimer>
#include <QFile>
#include <QMenu>
#include <QMessageBox>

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
     * @brief Invokes the callback.
     * @param event Mouse event.
     */
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_on_click)
        {
            m_on_click();
        }
    }

private:
    std::function<void()> m_on_click; ///< Click callback.
};

} // namespace

c_status_bar::c_status_bar(QWidget* parent) : QWidget(parent)
{
    const palette_t& pal = get_palette();
    setFixedHeight(32);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 0, 14, 0);
    layout->setSpacing(18);

    m_crumbs = new QHBoxLayout();
    m_crumbs->setSpacing(4);
    layout->addLayout(m_crumbs);

    m_message = new QLabel(this);
    m_message->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    layout->addWidget(m_message);
    layout->addStretch(1);

    m_branch = new c_click_label(QString(), [this]() { emit branch_clicked(); }, this);
    m_caret = new c_click_label(QStringLiteral("1:1"), [this]() { emit caret_clicked(); }, this);
    m_line_sep = new QLabel(QStringLiteral("LF"), this);
    m_encoding = new QLabel(QStringLiteral("UTF-8"), this);
    m_indent = new QLabel(QStringLiteral("4 spaces"), this);
    m_language = new QLabel(this);
    m_tidy = new c_click_label(QStringLiteral(".clang-tidy"), [this]() { show_tidy_menu(); }, this);
    m_tidy->setToolTip(tr("Clang-Tidy"));
    for (QLabel* label : { m_branch, m_language, m_tidy, m_caret, m_line_sep, m_encoding, m_indent })
    {
        label->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
        layout->addWidget(label);
    }
    m_branch->hide();
    // Read/write status of the file (IntelliJ's padlock widget at the right end).
    m_lock = new QLabel(this);
    {
        QPixmap pixmap(32, 32);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), QStringLiteral("unlocked"));
        painter.end();
        m_lock->setPixmap(pixmap);
        m_lock->setToolTip(tr("File is writable"));
    }
    layout->addWidget(m_lock);
    set_file_info_visible(false);

    m_message_timer = new QTimer(this);
    m_message_timer->setSingleShot(true);
    connect(m_message_timer, &QTimer::timeout, m_message, &QLabel::clear);
}

void c_status_bar::set_location(const QString& project_root, const QString& file_path)
{
    m_root = project_root;
    m_file = file_path;
    // Line separator of the file, as the reference status bar widget shows it.
    {
        QFile file(file_path);
        if (!file_path.isEmpty() && file.open(QIODevice::ReadOnly))
        {
            const QByteArray head = file.read(1 << 16);
            m_line_sep->setText(head.contains("\r\n")                          ? QStringLiteral("CRLF")
                                : head.contains('\r') && !head.contains('\n') ? QStringLiteral("CR")
                                                                              : QStringLiteral("LF"));
        }
    }
    while (QLayoutItem* item = m_crumbs->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    if (project_root.isEmpty() && file_path.isEmpty())
    {
        return;
    }

    const palette_t& pal = get_palette();
    auto* icon = new QLabel(this);
    {
        QPixmap pixmap(32, 32);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        if (project_root.isEmpty())
        {
            c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), QStringLiteral("folder"));
        }
        else
        {
            c_icon_painter::draw_svg(painter, QRectF(4, 4, 8, 8), QStringLiteral("node_module8"));
        }
        painter.end();
        icon->setPixmap(pixmap);
    }
    m_crumbs->addWidget(icon);

    QStringList segments;
    QString base = project_root;
    if (!project_root.isEmpty())
    {
        segments << QFileInfo(project_root).fileName();
        if (!file_path.isEmpty() && file_path.startsWith(project_root))
        {
            segments += file_path.mid(project_root.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        }
    }
    else
    {
        base = QFileInfo(file_path).absolutePath();
        segments << QFileInfo(file_path).fileName();
    }

    QString path = project_root.isEmpty() ? base : QFileInfo(project_root).absolutePath();
    for (int i = 0; i < segments.size(); ++i)
    {
        path += QLatin1Char('/') + segments.at(i);
        if (i > 0)
        {
            auto* chevron = new QLabel(this);
            chevron->setPixmap(c_icon_painter::make_icon(e_icon::chevron_right, pal.text_muted, 12).pixmap(12, 12));
            m_crumbs->addWidget(chevron);
        }
        if (i == segments.size() - 1 && !file_path.isEmpty())
        {
            auto* file_icon = new QLabel(this);
            file_icon->setPixmap(c_icon_painter::file_icon(segments.at(i), 14).pixmap(14, 14));
            m_crumbs->addWidget(file_icon);
        }
        const QString target = path;
        auto* label = new c_click_label(segments.at(i), [this, target]() { emit breadcrumb_clicked(target); }, this);
        label->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text.name()));
        m_crumbs->addWidget(label);
    }
}

void c_status_bar::set_caret(int line, int column)
{
    m_caret->setText(QStringLiteral("%1:%2").arg(line).arg(column));
}

void c_status_bar::set_file_info_visible(bool visible, const QString& language)
{
    static const QStringList cpp_suffixes = { QStringLiteral("c"),   QStringLiteral("cc"), QStringLiteral("cpp"),
                                              QStringLiteral("cxx"), QStringLiteral("h"),  QStringLiteral("hh"),
                                              QStringLiteral("hpp"), QStringLiteral("hxx"), QStringLiteral("inl") };
    m_tidy->setVisible(visible && cpp_suffixes.contains(QFileInfo(m_file).suffix().toLower()));
    for (QLabel* label : { m_caret, m_line_sep, m_encoding, m_indent, m_lock })
    {
        label->setVisible(visible);
    }
    // IntelliJ's new UI shows neither the language nor the branch in the status bar.
    m_language->setText(language);
    m_language->hide();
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
    m_branch->hide(); // branch lives in the main toolbar (VCS widget), as in IntelliJ's new UI
}

void c_status_bar::show_tidy_menu()
{
    // the reference Clang-Tidy status bar popup.
    QMenu* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(tr("Clang-Tidy"));
    const QString config = m_root.isEmpty() ? QString() : QDir(m_root).filePath(QStringLiteral(".clang-tidy"));
    const bool exists = !config.isEmpty() && QFileInfo::exists(config);
    QAction* create = menu->addAction(exists ? tr("Open .clang-tidy File") : tr("Create .clang-tidy File"), this,
                                      [this, config, exists]()
                                      {
                                          if (!exists)
                                          {
                                              QFile file(config);
                                              if (file.open(QIODevice::WriteOnly | QIODevice::Text))
                                              {
                                                  // Same defaults reference writes for a new .clang-tidy file.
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

} // namespace ts_ide
