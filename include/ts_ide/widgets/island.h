/**
 * @file ts_ide/widgets/island.h
 * @brief Rounded dark panel ("island") that hosts tool windows and the editor.
 */
#pragma once

#include <QWidget>

namespace ts_ide
{

/**
 * @brief Plain container widget painting a rounded palette_t::island_bg rectangle.
 */
class c_island : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the island.
     * @param parent Owning widget.
     */
    explicit c_island(QWidget* parent = nullptr);

protected:
    /**
     * @brief Paints the rounded background.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* event) override;
};

} // namespace ts_ide
