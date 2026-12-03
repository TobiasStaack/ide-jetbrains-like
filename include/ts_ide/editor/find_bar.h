/**
 * @file ts_ide/editor/find_bar.h
 * @brief In-editor find / replace bar (Ctrl+F / Ctrl+R).
 */
#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief Search bar that highlights matches in the active editor and optionally replaces them.
 */
class c_find_bar : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the (hidden) bar.
     * @param parent Owning widget.
     */
    explicit c_find_bar(QWidget* parent = nullptr);

    /**
     * @brief Sets the editor to search in.
     * @param editor Active editor (nullptr hides the bar).
     */
    void set_editor(c_code_editor* editor);

    /**
     * @brief Shows the bar, pre-filled with the editor selection.
     * @param replace True to also show the replace row.
     */
    void open(bool replace);

    /**
     * @brief Jumps to the next / previous match.
     * @param backward True to search backwards.
     */
    void find_next(bool backward);

protected:
    /**
     * @brief Escape closes the bar; Enter / Shift+Enter navigate.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Highlights all matches and updates the counter. */
    void highlight_all();

    /** @brief Replaces the current match and moves on. */
    void replace_one();

    /** @brief Replaces every match. */
    void replace_all();

    c_code_editor* m_editor = nullptr; ///< Searched editor.
    QLineEdit* m_find = nullptr;       ///< Search text.
    QLineEdit* m_replace = nullptr;    ///< Replacement text.
    QWidget* m_replace_row = nullptr;  ///< Replace row.
    QCheckBox* m_case = nullptr;       ///< Match case.
    QCheckBox* m_regex = nullptr;      ///< Regular expression.
    QLabel* m_count = nullptr;         ///< "3 results".
};

} // namespace ts_ide
