/**
 * @file ts_ide/views/structure_view.h
 * @brief "Structure" tool window: classes, functions and other symbols of the active file.
 */
#pragma once

#include <QTreeWidget>

namespace ts_ide
{

class c_code_editor;

/**
 * @brief Regex-based outline of the current editor's file for all supported languages.
 */
class c_structure_view : public QTreeWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_structure_view(QWidget* parent = nullptr);

    /**
     * @brief Shows the outline of an editor (nullptr shows "No structure").
     * @param editor Active editor.
     */
    void set_editor(c_code_editor* editor);

    /**
     * @brief Re-parses the current editor's text.
     */
    void rebuild();

protected:
    /**
     * @brief Paints the "No structure" placeholder when empty.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;

private:
    c_code_editor* m_editor = nullptr; ///< Editor being outlined.
};

} // namespace ts_ide
