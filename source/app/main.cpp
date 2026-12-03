/**
 * @file app/main.cpp
 * @brief Application entry point for TS IDE.
 */
#include "app/main_window.h"
#include "core/ide_style.h"
#include "core/theme.h"
#include "dialogs/settings_pages_appearance.h"

#include <QApplication>
#include <QDialog>
#include <QScreen>
#include <QFileInfo>

namespace
{

/**
 * @brief Keeps every dialog on the screen it opens on: clamps the size to the available geometry (taskbar
 *        excluded) and pulls the frame back inside it, centred on the parent when it had to move.
 */
class c_dialog_screen_fit : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Show)
        {
            if (auto* dialog = qobject_cast<QDialog*>(watched); dialog && dialog->isWindow())
            {
                fit(dialog);
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    static void fit(QDialog* dialog)
    {
        QWidget* parent = dialog->parentWidget() ? dialog->parentWidget()->window() : nullptr;
        QScreen* screen = parent && parent->screen() ? parent->screen() : dialog->screen();
        if (!screen)
        {
            return;
        }
        const QRect avail = screen->availableGeometry().adjusted(8, 8, -8, -8);
        QSize size = dialog->size().boundedTo(avail.size());
        size = size.expandedTo(dialog->minimumSize().boundedTo(avail.size()));
        if (size != dialog->size())
        {
            dialog->resize(size);
        }
        const QRect frame = dialog->frameGeometry();
        if (!avail.contains(frame))
        {
            QRect target(QPoint(0, 0), frame.size().boundedTo(avail.size()));
            target.moveCenter(parent ? parent->frameGeometry().center() : avail.center());
            target.moveLeft(qBound(avail.left(), target.left(), avail.right() - target.width() + 1));
            target.moveTop(qBound(avail.top(), target.top(), avail.bottom() - target.height() + 1));
            dialog->move(target.topLeft());
        }
    }
};

} // namespace

/**
 * @brief Starts the Qt event loop and shows the main window.
 *
 * An optional command line argument opens a project directory or a file directly.
 * @param argc Argument count forwarded to QApplication.
 * @param argv Argument vector forwarded to QApplication.
 * @return Exit code of the event loop.
 */
int main(int argc, char* argv[])
{
    // Exact per-monitor scaling (125 %, 150 % …) instead of rounding to whole factors; all sizes in the
    // code are logical pixels, so Qt scales fonts, metrics and SVG icons uniformly.
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ts-ide"));
    QApplication::setStyle(new ts_ide::c_ide_style()); // Fusion + IntelliJ menu metrics

    app.installEventFilter(new c_dialog_screen_fit(&app));

    ts_ide::load_fonts();
    QApplication::setFont(ts_ide::ui_font());
    ts_ide::apply_custom_ui_font(); // Settings › Appearance › Use custom font

    // Dark Fusion palette as base for everything the style sheet does not cover.
    const ts_ide::palette_t& pal = ts_ide::get_palette();
    QPalette palette;
    palette.setColor(QPalette::Window, pal.window_bg);
    palette.setColor(QPalette::WindowText, pal.text);
    palette.setColor(QPalette::Base, pal.island_bg);
    palette.setColor(QPalette::AlternateBase, pal.window_bg);
    palette.setColor(QPalette::Text, pal.text);
    palette.setColor(QPalette::Button, pal.window_bg);
    palette.setColor(QPalette::ButtonText, pal.text);
    palette.setColor(QPalette::Highlight, pal.selection);
    palette.setColor(QPalette::HighlightedText, pal.text);
    palette.setColor(QPalette::ToolTipBase, pal.menu_bg);
    palette.setColor(QPalette::ToolTipText, pal.text);
    palette.setColor(QPalette::PlaceholderText, pal.text_muted);
    palette.setColor(QPalette::Link, pal.link);
    palette.setColor(QPalette::Disabled, QPalette::Text, pal.text_disabled);
    palette.setColor(QPalette::Disabled, QPalette::WindowText, pal.text_disabled);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, pal.text_disabled);
    QApplication::setPalette(palette);
    app.setStyleSheet(ts_ide::build_style_sheet());

    ts_ide::c_main_window window;
    window.show();

    const QStringList args = QApplication::arguments();
    if (args.size() > 1)
    {
        window.open_path(QFileInfo(args.at(1)).absoluteFilePath());
    }
    else if (ts_ide::ide_option(QStringLiteral("system/reopen_projects"), true).toBool())
    {
        // Settings › System Settings › Reopen projects on startup: the most recent project that still exists.
        for (const QString& path : ts_ide::ide_option(QStringLiteral("recent_projects")).toStringList())
        {
            if (QFileInfo(path).isDir())
            {
                window.open_path(path);
                break;
            }
        }
    }

    return QApplication::exec();
}
