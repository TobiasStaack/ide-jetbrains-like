/**
 * @file ts_ide/views/console_view.h
 * @brief Read-only output console with coloured text and clickable file:line locations.
 */
#pragma once

#include <QPlainTextEdit>

namespace ts_ide
{

/**
 * @brief Output pane used by the Run, Build and Git consoles.
 */
class c_console_view : public QPlainTextEdit
{
    Q_OBJECT

public:
    /**
     * @brief Creates the console.
     * @param parent Owning widget.
     */
    explicit c_console_view(QWidget* parent = nullptr);

    /**
     * @brief Appends text at the end in the given colour.
     * @param text  Text to append (may contain newlines).
     * @param color Text colour; invalid = default editor text colour.
     */
    void append_text(const QString& text, const QColor& color = QColor());

    /**
     * @brief Sets the directory used to resolve relative paths in file:line links.
     * @param directory Base directory.
     */
    void set_base_directory(const QString& directory);

signals:
    /**
     * @brief Double click on a "path:line[:column]" location.
     * @param path   Absolute file path.
     * @param line   1-based line.
     * @param column 1-based column (0 if absent).
     */
    void location_activated(const QString& path, int line, int column);

protected:
    /**
     * @brief Detects file locations under the mouse.
     * @param event Mouse event.
     */
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    QString m_base; ///< Base directory for relative paths.
};

} // namespace ts_ide
