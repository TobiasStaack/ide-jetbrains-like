/**
 * @file widgets/title_bar.cpp
 * @brief Implementation of c_title_bar.
 */
#include "widgets/title_bar.h"
#include "core/icon_painter.h"
#include "widgets/flat_button.h"

#include <QAbstractButton>
#include <QApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QTimer>
#include <QWindow>

namespace ts_ide
{

namespace
{

/**
 * @brief Coloured rounded square with the project initials ("TI").
 */
class c_project_badge : public QWidget
{
public:
    /**
     * @brief Creates the badge.
     * @param parent Owner.
     */
    explicit c_project_badge(QWidget* parent) : QWidget(parent) { setFixedSize(20, 20); }

    /**
     * @brief Sets the initials derived from the project name.
     * @param name Project name.
     */
    void set_name(const QString& name)
    {
        const QStringList parts = name.split(QRegularExpression(QStringLiteral("[-_ .]")), Qt::SkipEmptyParts);
        m_initials = parts.size() >= 2 ? QString(parts[0].at(0)) + parts[1].at(0) : name.left(2);
        m_initials = m_initials.toUpper();
        update();
    }

protected:
    /**
     * @brief Paints the badge.
     * @param event Unused.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(get_palette().project_badge);
        painter.drawRoundedRect(QRectF(rect()), 4, 4);
        // IntelliJ's project icon: Inter 11 px, regular weight, slightly spaced capitals.
        QFont font = ui_font();
        font.setPixelSize(12);
        font.setWeight(QFont::Normal);
        font.setLetterSpacing(QFont::AbsoluteSpacing, 2.0);
        painter.setFont(font);
        painter.setPen(QColor(0xff, 0xff, 0xff, 230));
        painter.drawText(rect(), Qt::AlignCenter, m_initials);
    }

private:
    QString m_initials; ///< Displayed initials.
};

/**
 * @brief Global position right below a widget.
 * @param widget Anchor widget.
 * @return Global position.
 */
QPoint below(const QWidget* widget)
{
    return widget->mapToGlobal(QPoint(0, widget->height() + 2));
}

/** @brief RunWidget.runningBackground of the reference theme (run button while running). */
const QColor c_run_widget_running_bg(0x33, 0x85, 0x55);
/** @brief RunWidget.stopBackground of the reference theme. */
const QColor c_run_widget_stop_bg(0xc5, 0x4e, 0x58);
/** @brief RunWidget.hoverBackground of the reference theme, blended over a filled button. */
const QColor c_run_widget_hover(0, 0, 0, 0x19);
/** @brief RunWidget.pressedBackground of the reference theme, blended over a filled button. */
const QColor c_run_widget_pressed(0, 0, 0, 0x28);
/** @brief RunWidget.runningIconColor of the reference theme (icons on a filled button). */
const QColor c_run_widget_running_icon(0xff, 0xff, 0xff);
/** @brief RunWidget.actionButtonWidth / toolbarHeight of the reference (30 x 30). */
constexpr int c_run_widget_button_size = 30;

/**
 * @brief Run widget action button that can carry a solid background, like the reference's RunWidgetButtonLook.
 */
class c_run_widget_button : public c_flat_button
{
public:
    using c_flat_button::c_flat_button;

    /**
     * @brief Sets the solid background (invalid colour = plain ghost button).
     * @param color Background colour.
     */
    void set_fill(const QColor& color)
    {
        m_fill = color;
        set_hover_color(color.isValid() ? QColor(Qt::transparent) : QColor());
        update();
    }

protected:
    /**
     * @brief Paints the solid background with the reference's hover / pressed blending, then the button.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        // The reference RunWidgetButtonLook paints no running or stop fill while the action is disabled.
        if (m_fill.isValid() && isEnabled())
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(Qt::NoPen);
            painter.setBrush(m_fill);
            painter.drawRoundedRect(QRectF(rect()), c_radius, c_radius);
            if (isDown() || underMouse())
            {
                painter.setBrush(isDown() ? c_run_widget_pressed : c_run_widget_hover);
                painter.drawRoundedRect(QRectF(rect()), c_radius, c_radius);
            }
        }
        c_flat_button::paintEvent(event);
    }

private:
    static constexpr qreal c_radius = 6.0; ///< Same corner radius as the other main toolbar buttons.
    QColor m_fill;                         ///< Solid background, invalid when not running.
};

/**
 * @brief Product icon at the left of the header: a plain image (no hover) whose press opens the window menu below
 *        it, like the reference CustomHeader.createProductIcon / FrameHeader.addMenuItems.
 */
class c_product_icon : public QWidget
{
public:
    /**
     * @brief Creates the icon.
     * @param parent Title bar.
     */
    explicit c_product_icon(QWidget* parent) : QWidget(parent)
    {
        setFixedWidth(30);
        setAccessibleName(QObject::tr("Application icon"));
    }

protected:
    /**
     * @brief Paints the 16 px product icon centred.
     * @param event Unused paint event.
     */
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        c_icon_painter::draw_svg(painter, QRectF((width() - 16) / 2, (height() - 16) / 2, 16, 16),
                                 QStringLiteral("app_logo"));
    }

    /**
     * @brief Shows the window menu (Restore, Minimize, Maximize, Close) below the icon.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            QWidget::mousePressEvent(event);
            return;
        }
        QWidget* frame = window();
        const bool maximized = frame->isMaximized() || frame->isFullScreen();
        QMenu menu(this);
        const auto icon = [this](const QString& name)
        {
            const qreal dpr = devicePixelRatioF();
            QPixmap pixmap(QSize(16, 16) * dpr);
            pixmap.setDevicePixelRatio(dpr);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            c_icon_painter::draw_svg(painter, QRectF(0, 0, 16, 16), name);
            return QIcon(pixmap);
        };
        // Texts and order of the reference FrameHeader; Restore and Maximize follow the window state.
        QAction* restore = menu.addAction(icon(QStringLiteral("window_restore_small")), QObject::tr("Restore"), frame,
                                          &QWidget::showNormal);
        restore->setEnabled(maximized);
        menu.addAction(icon(QStringLiteral("window_minimize_small")), QObject::tr("Minimize"), frame,
                       &QWidget::showMinimized);
        QAction* maximize = menu.addAction(icon(QStringLiteral("window_maximize_small")), QObject::tr("Maximize"),
                                           frame, &QWidget::showMaximized);
        maximize->setEnabled(!maximized);
        menu.addSeparator();
        QAction* close =
            menu.addAction(icon(QStringLiteral("window_close_small")), QObject::tr("Close"), frame, &QWidget::close);
        QFont bold = close->font();
        bold.setBold(true);
        close->setFont(bold);
        menu.exec(mapToGlobal(QPoint(0, height())));
    }
};

/**
 * @brief Window control of the reference's Linux custom frame (LinuxFrameButton): no background of its own, the
 *        icon pack of the desktop (KDE or GNOME, dark header variants) carries the normal, hover, pressed and
 *        inactive states.
 */
class c_frame_button : public QAbstractButton
{
public:
    /** @brief Window control kinds of the reference (LinuxFrameButton.Type). */
    enum class e_kind
    {
        minimize, ///< Minimizes the window.
        maximize, ///< Maximizes the window, shown as Restore while maximized.
        close     ///< Closes the window.
    };

    /**
     * @brief Creates a window control.
     * @param kind Window control kind.
     * @param parent Parent widget.
     */
    c_frame_button(e_kind kind, QWidget* parent) : QAbstractButton(parent), m_kind(kind)
    {
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover, true);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        // The reference picks the KDE pack on KDE and the GNOME pack everywhere else (getDefaultIconPack).
        m_kde = qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QStringLiteral("KDE"), Qt::CaseInsensitive);
        setToolTip(kind == e_kind::minimize ? tr("Minimize") : kind == e_kind::close ? tr("Close") : tr("Maximize"));
    }

    /**
     * @brief Returns the preferred size; QAbstractButton has none, which collapsed the controls to zero height.
     * @return 40 px wide (TitlePane.Button.preferredSize of the reference) and as tall as the native icon allows.
     */
    QSize sizeHint() const override { return QSize(40, 30); }

    /**
     * @brief Returns the minimum size so the icon of the pack is never clipped.
     * @return Minimum size of the control.
     */
    QSize minimumSizeHint() const override { return QSize(40, m_kde ? 20 : 24); }

protected:
    /**
     * @brief Paints the state icon of the pack centred at its native size (20 px KDE, 24 px GNOME).
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        const bool maximized = window() && window()->isMaximized();
        QString name = QStringLiteral("frame_%1_%2")
                           .arg(m_kde ? QStringLiteral("kde") : QStringLiteral("gnome"),
                                m_kind == e_kind::minimize ? QStringLiteral("minimize")
                                : m_kind == e_kind::close  ? QStringLiteral("close")
                                : maximized                ? QStringLiteral("restore")
                                                           : QStringLiteral("maximize"));
        // State order of the reference's updateStyle(): inactive frame, then pressed, then hovered.
        if (!isActiveWindow())
        {
            name += QStringLiteral("_inactive");
        }
        else if (isDown())
        {
            name += QStringLiteral("_pressed");
        }
        else if (underMouse())
        {
            name += QStringLiteral("_hover");
        }
        const int side = m_kde ? 20 : 24;
        QPainter painter(this);
        c_icon_painter::draw_svg(painter, QRectF((width() - side) / 2, (height() - side) / 2, side, side), name);
    }

    /**
     * @brief Repaints when the window gets activated or deactivated, which switches to the inactive icons.
     * @param event Change event.
     */
    void changeEvent(QEvent* event) override
    {
        if (event->type() == QEvent::ActivationChange)
        {
            update();
        }
        QAbstractButton::changeEvent(event);
    }

private:
    e_kind m_kind; ///< Window control kind.
    bool m_kde;    ///< True for the KDE icon pack, false for the GNOME pack.
};

} // namespace

c_title_bar::c_title_bar(QWidget* parent) : QWidget(parent)
{
    setFixedHeight(44); // MainToolbar height of the Islands theme

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 5, 0, 5); // window controls end flush with the window edge
    layout->setSpacing(4);

    auto* logo = new c_product_icon(this);
    auto* menu = new c_flat_button(e_icon::hamburger, {}, e_button_style::ghost, this);
    menu->setFixedWidth(40);
    menu->setToolTip(tr("Main Menu"));
    layout->addWidget(logo);
    layout->addWidget(menu);
    connect(menu, &QAbstractButton::clicked, this, &c_title_bar::show_main_menu);

    m_menu_bar = new QMenuBar(this);
    m_menu_bar->setNativeMenuBar(false);
    m_menu_bar->hide();
    layout->addWidget(m_menu_bar);

    m_home = new c_flat_button(e_icon::home, QStringLiteral("TS IDE Home"), e_button_style::ghost, this);
    m_home->set_chevron(true);
    m_home->set_padding(8);
    layout->addWidget(m_home);

    // Project mode: badge + name, VCS widget.
    m_project_widgets = new QWidget(this);
    auto* project_layout = new QHBoxLayout(m_project_widgets);
    project_layout->setContentsMargins(0, 0, 0, 0);
    project_layout->setSpacing(4);
    auto* badge_holder = new QWidget(m_project_widgets);
    auto* badge_layout = new QHBoxLayout(badge_holder);
    badge_layout->setContentsMargins(0, 0, 0, 0);
    auto* badge = new c_project_badge(badge_holder);
    m_badge = badge;
    badge_layout->addWidget(badge);
    m_project = new c_flat_button(e_icon::none, QString(), e_button_style::ghost, m_project_widgets);
    m_project->set_chevron(true);
    m_project->set_padding(4);
    m_vcs = new c_flat_button(e_icon::none, tr("Version Control"), e_button_style::ghost, m_project_widgets);
    m_vcs->set_chevron(true);
    m_vcs->set_icon_gap(4);
    m_vcs->set_padding(8);
    // Offsets measured against IntelliJ's main toolbar (badge at x=95, VCS widget 41 px after the project chevron).
    project_layout->addSpacing(10);
    project_layout->addWidget(badge_holder);
    project_layout->addWidget(m_project);
    project_layout->addSpacing(13);
    project_layout->addWidget(m_vcs);
    layout->addWidget(m_project_widgets);
    connect(m_project, &QAbstractButton::clicked, this, [this]() { emit project_menu_requested(below(m_project)); });
    connect(m_vcs, &QAbstractButton::clicked, this, [this]() { emit vcs_menu_requested(below(m_vcs)); });

    layout->addStretch(1);

    // CMake profile switcher. The reference places its ExecutionTargetsToolbarGroup (the profile combo box) in the main
    // toolbar right before the run widget; it is only visible while a CMake configuration is selected and shows the
    // selected profile name without an icon (a warning icon only for a broken profile).
    m_profile = new c_flat_button(e_icon::none, QString(), e_button_style::ghost, this);
    m_profile->set_chevron(true);
    m_profile->set_icon_gap(6);
    m_profile->set_padding(10);
    m_profile->set_text_color(&palette_t::run_widget_fg);
    m_profile->setFixedHeight(c_run_widget_button_size);
    m_profile->hide();
    layout->addWidget(m_profile, 0, Qt::AlignVCenter);
    connect(m_profile, &QAbstractButton::clicked, this, [this]() { emit profile_menu_requested(below(m_profile)); });

    // Run widget. Order and metrics follow the reference's RunToolbarMainActionGroup: the configuration selector
    // (margins 10 / 6, chevron), Build (the reference CidrRunToolbarBuildTargetAction, inserted before the resume
    // group and only visible while enabled), Run, Debug, Stop (only while running) and More; 30x30 buttons with a 2 px
    // directional gap on each side, toolbar insets 12 left and 16 right (RedesignedRunWidget.kt).
    m_run_widgets = new QWidget(this);
    auto* run_layout = new QHBoxLayout(m_run_widgets);
    run_layout->setContentsMargins(0, 0, 0, 0);
    run_layout->setSpacing(4);
    m_build = new c_flat_button(e_icon::hammer, {}, e_button_style::ghost, m_run_widgets);
    m_build->setFixedSize(c_run_widget_button_size, c_run_widget_button_size);
    m_build->set_icon_color(&palette_t::run_widget_icon);
    m_run_config = new c_flat_button(e_icon::none, tr("Current File"), e_button_style::ghost, m_run_widgets);
    m_run_config->set_chevron(true);
    m_run_config->set_icon_gap(6);
    m_run_config->set_padding(10);
    m_run_config->set_text_color(&palette_t::run_widget_fg);
    m_run_config->setFixedHeight(c_run_widget_button_size);
    auto make_button = [this](e_icon icon)
    {
        auto* button = new c_run_widget_button(icon, {}, e_button_style::ghost, m_run_widgets);
        button->setFixedSize(c_run_widget_button_size, c_run_widget_button_size);
        return button;
    };
    m_run = make_button(e_icon::run);
    m_run->set_icon_color(&palette_t::run_widget_run);
    m_debug = make_button(e_icon::debug);
    m_debug->set_icon_color(&palette_t::run_widget_icon);
    m_stop = make_button(e_icon::stop);
    m_stop->set_icon_color(c_run_widget_running_icon);
    static_cast<c_run_widget_button*>(m_stop)->set_fill(c_run_widget_stop_bg);
    m_stop->hide();
    auto* more = make_button(e_icon::dots_v);
    more->set_icon_color(&palette_t::run_widget_icon);
    more->setToolTip(tr("More Actions"));
    run_layout->addWidget(m_run_config);
    run_layout->addWidget(m_build);
    run_layout->addWidget(m_run);
    run_layout->addWidget(m_debug);
    run_layout->addWidget(m_stop);
    run_layout->addWidget(more);
    layout->addSpacing(12);
    layout->addWidget(m_run_widgets);
    layout->addSpacing(16);
    connect(m_run_config, &QAbstractButton::clicked, this,
            [this]() { emit run_config_menu_requested(below(m_run_config)); });
    connect(m_run, &QAbstractButton::clicked, this,
            [this]()
            {
                if (m_running)
                {
                    emit rerun_requested();
                }
                else
                {
                    emit run_requested();
                }
            });
    connect(m_debug, &QAbstractButton::clicked, this, &c_title_bar::debug_requested);
    connect(m_stop, &QAbstractButton::clicked, this, &c_title_bar::stop_requested);
    connect(m_build, &QAbstractButton::clicked, this, &c_title_bar::build_requested);
    connect(more, &QAbstractButton::clicked, this, [this, more]() { emit more_requested(below(more)); });
    set_run_configuration(tr("Current File"));

    auto* search = new c_flat_button(e_icon::search, {}, e_button_style::ghost, this);
    search->set_icon_size(20);
    search->setToolTip(tr("Search Everywhere (Double Shift)"));
    auto* settings = new c_flat_button(e_icon::gear, {}, e_button_style::ghost, this);
    settings->set_icon_size(20);
    settings->setToolTip(tr("IDE and Project Settings"));
    auto* minimize = new c_frame_button(c_frame_button::e_kind::minimize, this);
    auto* maximize = new c_frame_button(c_frame_button::e_kind::maximize, this);
    auto* close = new c_frame_button(c_frame_button::e_kind::close, this);
    // Main toolbar action buttons are 30x30 on a 40 px pitch; window controls are 40 px wide
    // (TitlePane.Button.preferredSize), as measured in IntelliJ.
    for (c_flat_button* button : { search, settings })
    {
        button->setFixedSize(30, 30);
        layout->addSpacing(3);
        layout->addWidget(button, 0, Qt::AlignVCenter);
        layout->addSpacing(3);
    }
    auto* controls = new QHBoxLayout();
    controls->setSpacing(0);
    for (c_frame_button* button : { minimize, maximize, close })
    {
        button->setFixedWidth(40); // TitlePane.Button.preferredSize of the reference
        controls->addWidget(button);
    }
    layout->addSpacing(4);
    layout->addLayout(controls);

    connect(search, &QAbstractButton::clicked, this, &c_title_bar::search_requested);
    connect(settings, &QAbstractButton::clicked, this, [this, settings]() { emit gear_requested(below(settings)); });
    connect(minimize, &QAbstractButton::clicked, this, &c_title_bar::minimize_requested);
    connect(maximize, &QAbstractButton::clicked, this, &c_title_bar::maximize_requested);
    connect(close, &QAbstractButton::clicked, this, &c_title_bar::close_requested);

    // Every main toolbar button uses the reference HeaderToolbarButtonLook.
    for (c_flat_button* button : findChildren<c_flat_button*>())
    {
        button->set_header_look(true);
    }

    set_project(QString());
}

QMenuBar* c_title_bar::menu_bar() const
{
    return m_menu_bar;
}

void c_title_bar::set_project(const QString& project_name)
{
    m_project_name = project_name;
    const bool project = !project_name.isEmpty();
    m_home->setVisible(!project && !m_menu_bar->isVisible());
    m_project_widgets->setVisible(project && !m_menu_bar->isVisible());
    m_run_widgets->setVisible(project);
    m_profile->setVisible(project && !m_profile->text().isEmpty());
    m_project->setText(project_name);
    m_project->updateGeometry();
    static_cast<c_project_badge*>(m_badge)->set_name(project_name);
    update();
    // The project gradient is painted by the window behind all frame widgets.
    if (window())
    {
        window()->update();
    }
}

void c_title_bar::set_branch(const QString& branch)
{
    m_vcs->set_icon(branch.isEmpty() ? e_icon::none : e_icon::branch);
    m_vcs->setText(branch.isEmpty() ? tr("Version Control") : branch);
    m_vcs->updateGeometry();
}

void c_title_bar::set_run_configuration(const QString& name)
{
    m_run_config->setText(name);
    m_run_config->updateGeometry();
    // Without a configuration the reference turns the selector into an "Add Configuration" button without chevron.
    const bool add = name == tr("Add Configuration");
    m_run_config->set_chevron(!add);
    m_run_config->setToolTip(add ? tr("Open 'Edit Run/Debug configurations' dialog") : QString());
    // Tooltips name the selected configuration like the reference's executor actions.
    const bool current_file = name == tr("Current File") || add;
    const QString target = current_file ? tr("Current File") : QStringLiteral("'%1'").arg(name);
    m_run->setToolTip(m_running ? tr("Rerun %1 (Ctrl+F5)").arg(target) : tr("Run %1 (Shift+F10)").arg(target));
    m_debug->setToolTip(tr("Debug %1 (Shift+F9)").arg(target));
    m_stop->setToolTip(tr("Stop %1 (Ctrl+F2)").arg(target));
    m_build->setToolTip(current_file ? tr("Build (Ctrl+F9)") : tr("Build %1 (Ctrl+F9)").arg(target));
}

void c_title_bar::set_profile(const QString& profile, bool warning)
{
    // The reference trims the profile name in the middle to 20 characters.
    const QString text = profile.size() > 20 ? profile.left(9) + QStringLiteral("…") + profile.right(10) : profile;
    m_profile->setText(text);
    m_profile->setToolTip(text != profile ? profile : QString());
    m_profile->set_svg(warning ? QStringLiteral("warning") : QString());
    m_profile->updateGeometry();
    m_profile->setVisible(!profile.isEmpty() && !m_project_name.isEmpty());
}

void c_title_bar::set_build_visible(bool visible)
{
    m_build->setVisible(visible);
}

void c_title_bar::set_run_configuration_icon(const QString& icon_name)
{
    m_run_config->set_svg(icon_name);
    m_run_config->updateGeometry();
}

void c_title_bar::set_running(bool running)
{
    m_running = running;
    // While running, the reference replaces Run with a green-filled Rerun button and shows a red-filled Stop button.
    m_run->set_icon(running ? e_icon::rerun : e_icon::run);
    if (running)
    {
        m_run->set_icon_color(c_run_widget_running_icon);
    }
    else
    {
        m_run->set_icon_color(&palette_t::run_widget_run);
    }
    static_cast<c_run_widget_button*>(m_run)->set_fill(running ? c_run_widget_running_bg : QColor());
    m_stop->setVisible(running);
    set_run_configuration(m_run_config->text());
}

void c_title_bar::show_main_menu()
{
    if (m_menu_bar->actions().isEmpty())
    {
        return;
    }
    m_home->hide();
    m_project_widgets->hide();
    m_menu_bar->show();
    // Hide the bar again once every menu is closed (IntelliJ shows the inline menu bar only while a menu is open).
    // Note: Qt::UniqueConnection does not work with lambdas, so connect once per menu and remember it.
    for (QAction* action : m_menu_bar->actions())
    {
        QMenu* menu = action->menu();
        if (menu && !menu->property("ts_hide_hooked").toBool())
        {
            menu->setProperty("ts_hide_hooked", true);
            connect(menu, &QMenu::aboutToHide, this,
                    [this]() { QTimer::singleShot(150, this, &c_title_bar::hide_menu_bar_if_idle); });
        }
    }
    QTimer::singleShot(0, this,
                       [this]()
                       {
                           QAction* first = m_menu_bar->actions().constFirst();
                           m_menu_bar->setActiveAction(first);
                       });
}

void c_title_bar::hide_menu_bar_if_idle()
{
    // Still navigating (another top-level menu opened)?
    if (QApplication::activePopupWidget())
    {
        return;
    }
    m_menu_bar->hide();
    set_project(m_project_name);
}

void c_title_bar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && window()->windowHandle())
    {
        window()->windowHandle()->startSystemMove();
    }
    QWidget::mousePressEvent(event);
}

void c_title_bar::mouseDoubleClickEvent(QMouseEvent* event)
{
    emit maximize_requested();
    QWidget::mouseDoubleClickEvent(event);
}

int c_title_bar::gradient_center_x() const
{
    if (m_project_name.isEmpty() || !m_badge->isVisibleTo(this))
    {
        return -1;
    }
    return m_badge->mapTo(this, m_badge->rect().center()).x();
}

} // namespace ts_ide
