/**
 * @file core/theme.cpp
 * @brief Implementation of font loading and the global style sheet.
 */
#include "core/theme.h"

#include <QFontMetricsF>
#include <QFontDatabase>

namespace ts_ide
{

void load_fonts()
{
    for (const char* path : { ":/fonts/Inter-Regular.otf", ":/fonts/Inter-SemiBold.otf",
                              ":/fonts/JetBrainsMono-Regular.ttf", ":/fonts/JetBrainsMono-Bold.ttf" })
    {
        QFontDatabase::addApplicationFont(QString::fromLatin1(path));
    }
}

QFont ui_font()
{
    // Inter 13 px without hinting. The reference uses subpixel anti-aliasing with a contrast gamma on Linux, which
    // draws light text thinner; Qt gets no subpixel layout on Wayland and blends grey-scale glyphs linearly.
    QFont font(QStringLiteral("Inter"));
    font.setPixelSize(13);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setStyleStrategy(QFont::StyleStrategy(QFont::NoSubpixelAntialias | QFont::PreferAntialias));
    return font;
}

QFont editor_font()
{
    QFont font(QStringLiteral("JetBrains Mono"));
    font.setPixelSize(13);
    font.setStyleHint(QFont::Monospace);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setStyleStrategy(QFont::StyleStrategy(QFont::NoSubpixelAntialias | QFont::PreferAntialias));
    // IntelliJ has "Enable ligatures" off by default: "->" stays two characters.
    font.setFeature(QFont::Tag("calt"), 0);
    font.setFeature(QFont::Tag("liga"), 0);
    // Java2D (IntelliJ) lays out the editor with integer glyph advances: JetBrains Mono 13 px is 8 px per
    // character there, 7.8 px in Qt. Letter spacing closes the gap so columns line up exactly.
    const qreal advance = QFontMetricsF(font).horizontalAdvance(QLatin1Char('m'));
    font.setLetterSpacing(QFont::AbsoluteSpacing, qRound(advance) - advance);
    return font;
}

QString build_style_sheet()
{
    const palette_t& p = get_palette();

    // Named tokens ({accent}, {text} …) are replaced below; this avoids QString::arg() numbering pitfalls.
    QString css = QStringLiteral(R"(
QWidget { color: {text}; }
QToolTip { background: {tooltip_bg}; color: {text}; border: 1px solid {menu_border}; padding: 6px; border-radius: 3px; }

QMenuBar { background: transparent; spacing: 2px; }
QMenuBar::item { padding: 6px 6px; border-radius: 5px; background: transparent; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: rgba(255,255,255,23); }


QTreeView, QListView { background: {island_bg}; border: none; outline: 0; show-decoration-selected: 1; }
QTreeView::item, QListView::item { height: 24px; border-radius: 4px; }
QTreeView::item:selected:active, QListView::item:selected:active { background: {selection}; }
QTreeView::item:selected:!active, QListView::item:selected:!active { background: {selection_idle}; }
QListView::item:hover:!selected { background: rgba(255,255,255,16); }
QTreeView::item:hover:!selected { background: rgba(255,255,255,16); }
QTreeView::branch { background: transparent; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 0px; }
QScrollBar::handle:vertical { background: rgba(128,128,128,89); min-height: 30px; border-radius: 4px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0px; }
QScrollBar::handle:horizontal { background: rgba(128,128,128,89); min-width: 30px; border-radius: 4px; margin: 2px; }
QScrollBar::handle:hover { background: rgba(128,128,128,140); }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QLineEdit { background: {island_bg}; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 8px; min-height: 26px; selection-background-color: {selection}; }
QLineEdit:focus { border: 1px solid {accent}; }

QComboBox { background: {window_bg}; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 8px; min-height: 26px; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 28px; border: none; background: transparent; }
QComboBox::down-arrow { image: url(:/icons/chevron_down.svg); width: 16px; height: 16px; }
QComboBox::down-arrow:disabled { image: none; }
QComboBox QAbstractItemView::item { min-height: 26px; padding: 0px 8px; }
QSpinBox { background: {island_bg}; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 4px; min-height: 26px; }
QAbstractSpinBox[buttonSymbols="NoButtons"]::up-button, QAbstractSpinBox[buttonSymbols="NoButtons"]::down-button { subcontrol-origin: border; width: 0px; border: none; }
QComboBox QAbstractItemView { background: {menu_bg}; border: 1px solid {menu_border}; selection-background-color: {selection}; }

QCheckBox, QRadioButton { spacing: 8px; min-height: 22px; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid #40434a; border-radius: 3px; background: {island_bg}; }
QCheckBox::indicator:checked { background: {accent}; border-color: {accent}; image: url(:/icons/checkmark.svg); }
QRadioButton::indicator { width: 16px; height: 16px; border: 1px solid #5a5d63; border-radius: 8px; background: {island_bg}; }
QRadioButton::indicator:checked { background: {accent}; border-color: {accent}; image: url(:/icons/radio_dot.svg); }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border-color: {menu_border}; background: transparent; }
QCheckBox:disabled, QRadioButton:disabled { color: {text_disabled}; }

QPushButton { background: transparent; border: 1px solid {field_border}; border-radius: 4px; padding: 0px 14px; min-height: 26px; min-width: 72px; }
QPushButton:hover { background: rgba(255,255,255,23); }
QPushButton:default { background: {accent}; border-color: {accent}; color: white; }
QTabWidget::pane { border: none; border-top: 1px solid {menu_border}; top: -1px; }
QTabBar::tab { background: transparent; border: none; padding: 4px 10px; margin: 0 2px 6px 0; border-radius: 4px; }
QTabBar::tab:selected { background: {tab_selected}; border: 1px solid {tab_selected_border}; }
QTabBar::tab:hover:!selected { background: rgba(255,255,255,23); }
QPushButton:disabled { background: transparent; color: {text_disabled}; border-color: {menu_border}; }

QSplitter::handle { background: transparent; }
QPlainTextEdit { selection-background-color: #214283; }
QLabel { background: transparent; }
)");
    const std::pair<const char*, QColor> tokens[] = { { "{window_bg}", p.window_bg },
                                                      { "{island_bg}", p.island_bg },
                                                      { "{text}", p.text },
                                                      { "{menu_bg}", p.menu_bg },
                                                      { "{menu_border}", p.menu_border },
                                                      { "{selection}", p.selection },
                                                      { "{text_disabled}", p.text_disabled },
                                                      { "{separator}", p.separator },
                                                      { "{text_muted}", p.text_muted },
                                                      { "{selection_idle}", p.selection_idle },
                                                      { "{field_border}", p.field_border },
                                                      { "{tooltip_bg}", p.tooltip_bg },
                                                      { "{tab_selected}", p.tab_selected },
                                                      { "{tab_selected_border}", p.tab_selected_border },
                                                      { "{accent}", p.accent } };
    for (const auto& [token, color] : tokens)
    {
        css.replace(QLatin1String(token), color.name());
    }
    return css;
}

} // namespace ts_ide
