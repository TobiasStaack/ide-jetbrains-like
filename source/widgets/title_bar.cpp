/**
 * @file widgets/title_bar.cpp
 * @brief Implementation of c_title_bar.
 */
#include "widgets/title_bar.h"
#include "widgets/flat_button.h"

#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QApplication>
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

} // namespace

c_title_bar::c_title_bar(QWidget* parent) : QWidget(parent)
{
    setFixedHeight(44); // MainToolbar height of the Islands theme

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 5, 0, 5); // window controls end flush with the window edge
    layout->setSpacing(4);

    auto* logo = new c_flat_button(e_icon::app_logo, {}, e_button_style::ghost, this);
    logo->setFixedWidth(30);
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

    // Run toolbar.
    m_run_widgets = new QWidget(this);
    auto* run_layout = new QHBoxLayout(m_run_widgets);
    run_layout->setContentsMargins(0, 0, 0, 0);
    run_layout->setSpacing(4);
    m_run_config = new c_flat_button(e_icon::none, tr("Current File"), e_button_style::ghost, m_run_widgets);
    m_run_config->set_chevron(true);
    m_run_config->set_icon_gap(4);
    m_run_config->set_padding(8);
    m_run = new c_flat_button(e_icon::run, {}, e_button_style::ghost, m_run_widgets);
    m_run->setFixedWidth(34);
    m_run->setToolTip(tr("Run (Shift+F10)"));
    m_run->set_icon_color(get_palette().success);
    auto* build = new c_flat_button(e_icon::hammer, {}, e_button_style::ghost, m_run_widgets);
    build->setFixedWidth(34);
    build->setToolTip(tr("Build Project (Ctrl+F9)"));
    auto* more = new c_flat_button(e_icon::dots_v, {}, e_button_style::ghost, m_run_widgets);
    more->setFixedWidth(30);
    run_layout->addWidget(m_run_config);
    run_layout->addWidget(m_run);
    run_layout->addWidget(build);
    run_layout->addWidget(more);
    layout->addWidget(m_run_widgets);
    layout->addSpacing(12);
    connect(m_run_config, &QAbstractButton::clicked, this,
            [this]() { emit run_config_menu_requested(below(m_run_config)); });
    connect(m_run, &QAbstractButton::clicked, this, &c_title_bar::run_requested);
    connect(build, &QAbstractButton::clicked, this, &c_title_bar::build_requested);
    connect(more, &QAbstractButton::clicked, this, [this, more]() { emit more_requested(below(more)); });

    auto* search = new c_flat_button(e_icon::search, {}, e_button_style::ghost, this);
    search->set_icon_size(20);
    search->setToolTip(tr("Search Everywhere (Double Shift)"));
    auto* settings = new c_flat_button(e_icon::gear, {}, e_button_style::ghost, this);
    settings->set_icon_size(20);
    settings->setToolTip(tr("IDE and Project Settings"));
    auto* minimize = new c_flat_button(e_icon::chevron_down, {}, e_button_style::ghost, this);
    auto* maximize = new c_flat_button(e_icon::chevron_up, {}, e_button_style::ghost, this);
    auto* close = new c_flat_button(e_icon::close, {}, e_button_style::ghost, this);
    close->set_icon_color(QColor(0xf0, 0xf0, 0xf0));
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
    for (c_flat_button* button : { minimize, maximize, close })
    {
        button->setFixedWidth(40);
        button->set_icon_size(button == close ? 20 : 26); // IntelliJ's title-pane chevrons are drawn larger
        controls->addWidget(button);
    }
    layout->addSpacing(4);
    layout->addLayout(controls);

    connect(search, &QAbstractButton::clicked, this, &c_title_bar::search_requested);
    connect(settings, &QAbstractButton::clicked, this, [this, settings]() { emit gear_requested(below(settings)); });
    connect(minimize, &QAbstractButton::clicked, this, &c_title_bar::minimize_requested);
    connect(maximize, &QAbstractButton::clicked, this, &c_title_bar::maximize_requested);
    connect(close, &QAbstractButton::clicked, this, &c_title_bar::close_requested);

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
    m_project->setText(project_name);
    m_project->updateGeometry();
    static_cast<c_project_badge*>(m_badge)->set_name(project_name);
    update();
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
}

void c_title_bar::set_run_configuration_icon(const QString& icon_name)
{
    m_run_config->set_svg(icon_name);
    m_run_config->updateGeometry();
}

void c_title_bar::set_running(bool running)
{
    m_run->set_icon(running ? e_icon::stop : e_icon::run);
    m_run->set_icon_color(running ? QColor(0xe5, 0x5b, 0x4b) : get_palette().success);
    m_run->setToolTip(running ? tr("Stop (Ctrl+F2)") : tr("Run (Shift+F10)"));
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

void c_title_bar::paintEvent(QPaintEvent* /*event*/)
{
    // IntelliJ's project-coloured toolbar gradient (RecentProject.ColorN.MainToolbarGradientStart, 600x300 ellipse
    // centred ~100 px from the left edge), faded in over the first 100 px. Values measured against the real IDE.
    if (width() <= 0 || height() <= 0)
    {
        return;
    }
    const QColor start = m_project_name.isEmpty() ? QColor(0x3a, 0x36, 0x30) : QColor(0x58, 0x43, 0x25);
    QImage glow(size(), QImage::Format_ARGB32_Premultiplied);
    glow.fill(Qt::transparent);
    {
        QPainter p(&glow);
        p.scale(1.0, 0.5); // 600 x 300 ellipse
        QRadialGradient radial(QPointF(100, 0), 600);
        radial.setColorAt(0, start);
        QColor end = start;
        end.setAlpha(0);
        radial.setColorAt(1, end);
        p.fillRect(QRectF(0, 0, width(), height() * 2.0), radial);
        p.resetTransform();
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        QLinearGradient fade(0, 0, 100, 0);
        fade.setColorAt(0, QColor(0, 0, 0, 0));
        fade.setColorAt(1, QColor(0, 0, 0, 255));
        p.fillRect(glow.rect(), fade);
    }
    QPainter painter(this);
    painter.drawImage(0, 0, glow);
}

} // namespace ts_ide
