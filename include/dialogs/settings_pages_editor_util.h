/**
 * @file dialogs/settings_pages_editor_util.h
 * @brief Small layout helpers shared by the Editor settings pages (reference form conventions).
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QRadioButton;
class QSpinBox;
class QVBoxLayout;
class QWidget;

namespace ts_ide::ed
{

/** @brief Vertical page with reference paddings; returns the page and its layout. */
QWidget* page(QVBoxLayout** layout);

/** @brief Titled separator ("Mouse Control") with spacing above. */
void section(QVBoxLayout*& v, const QString& title);

/** @brief Checkbox row, optionally indented. */
QCheckBox* check(QVBoxLayout* v, const QString& text, bool on, int indent = 0);

/** @brief "Label: [widget] suffix" row. */
QHBoxLayout* row(QVBoxLayout* v, const QString& label, QWidget* widget, const QString& suffix = {}, int indent = 0);

/** @brief Grey inline comment. */
QLabel* inline_comment(const QString& text);

/** @brief Combo with items, selecting @p current if present. */
QComboBox* combo(const QStringList& items, const QString& current);

/** @brief Compact spin box without arrows. */
QSpinBox* spin(int min, int max, int value, int width = 64);

/** @brief Exclusive radio buttons (horizontal or stacked + indented). */
QList<QRadioButton*> radios(QVBoxLayout* v, const QString& label, const QStringList& items, int checked,
                            bool horizontal, int indent = 0);

/** @brief Enables @p children only while @p master is checked. */
void depends(QCheckBox* master, const QList<QWidget*>& children);

/** @brief Page with only a description label. */
QWidget* description_page(const QString& text);

} // namespace ts_ide::ed
