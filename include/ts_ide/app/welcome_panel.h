/**
 * @file ts_ide/app/welcome_panel.h
 * @brief Right-hand island with quick actions and the settings footer.
 */
#pragma once

#include <QWidget>

namespace ts_ide
{

/**
 * @brief Empty editor area showing "New Markdown File", "Open File", "Open Terminal"
 *        and a footer with plugins / theme / keymap shortcuts.
 */
class c_welcome_panel : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Builds the panel content.
     * @param parent Owning widget.
     */
    explicit c_welcome_panel(QWidget* parent = nullptr);

signals:
    /// Emitted when "Open File" is clicked.
    void open_file_requested();
    /// Emitted when "New Markdown File" is clicked.
    void new_markdown_requested();
    /// Emitted when "Open Terminal" is clicked.
    void open_terminal_requested();
    /// Emitted when "Plugins" is clicked.
    void plugins_requested();
    /**
     * @brief Emitted when the theme selector is clicked.
     * @param global_pos Position for the drop-down.
     */
    void theme_requested(const QPoint& global_pos);
    /**
     * @brief Emitted when the keymap selector is clicked.
     * @param global_pos Position for the drop-down.
     */
    void keymap_requested(const QPoint& global_pos);

protected:
    /**
     * @brief Paints the rounded island background.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* event) override;
};

} // namespace ts_ide
