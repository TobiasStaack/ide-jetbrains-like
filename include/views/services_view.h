/**
 * @file views/services_view.h
 * @brief "Services" tool window content: the reference ServiceView with no contributors.
 */
#pragma once

#include <QWidget>

namespace ts_ide
{

/**
 * @brief Shows the reference empty state "No services configured." (no service contributors exist yet).
 */
class c_services_view : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief Creates the view.
     * @param parent Owning widget.
     */
    explicit c_services_view(QWidget* parent = nullptr);

protected:
    /**
     * @brief Paints the empty text and the disabled "Add service" link.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override;
};

} // namespace ts_ide
