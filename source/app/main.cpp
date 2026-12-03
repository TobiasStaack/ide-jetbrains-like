/**
 * @file app/main.cpp
 * @brief Application entry point for TS IDE.
 */
#include "ts_ide/app/main_window.h"
#include "ts_ide/core/ide_style.h"
#include "ts_ide/core/theme.h"

#include <QApplication>
#include <QFileInfo>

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
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ts-ide"));
    QApplication::setApplicationDisplayName(QStringLiteral("TS IDE"));
    QApplication::setStyle(new ts_ide::c_ide_style()); // Fusion + IntelliJ menu metrics

    ts_ide::load_fonts();
    QApplication::setFont(ts_ide::ui_font());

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

    return QApplication::exec();
}
