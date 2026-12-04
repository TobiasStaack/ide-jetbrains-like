/**
 * @file core/icon_painter.cpp
 * @brief Implementation of c_icon_painter.
 */
#include "core/icon_painter.h"

#include <QtMath>
#include <cmath>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QIconEngine>
#include <QImage>
#include <QPainterPath>
#include <QPixmap>
#include <QScreen>
#include <QSvgRenderer>
#include <QtMath>

namespace ts_ide
{

/**
 * @brief Device pixel ratio icons are rasterised at: at least 2x, and the highest ratio of any screen
 *        (e.g. 2.5 at 250 %), so cached icons stay crisp on every monitor.
 */
static qreal icon_render_dpr()
{
    qreal dpr = 2.0;
    for (const QScreen* screen : QGuiApplication::screens())
    {
        dpr = qMax(dpr, screen->devicePixelRatio());
    }
    return qCeil(dpr * 2.0) / 2.0;
}

/**
 * @brief Icon engine that builds its icon with the active palette and rebuilds it after a theme switch.
 *
 * Widgets keep the QIcon they were given; its pixmaps follow the theme without the widget doing anything.
 */
class c_themed_icon_engine : public QIconEngine
{
public:
    /**
     * @brief Creates the engine.
     * @param build Builds the pixmap icon with the active palette.
     */
    explicit c_themed_icon_engine(std::function<QIcon()> build) : m_build(std::move(build)) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        icon().paint(painter, rect, Qt::AlignCenter, mode, state);
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return icon().pixmap(size, mode, state);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        return icon().pixmap(size, scale, mode, state);
    }

    QSize actualSize(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return icon().actualSize(size, mode, state);
    }

    QList<QSize> availableSizes(QIcon::Mode mode, QIcon::State state) override
    {
        return icon().availableSizes(mode, state);
    }

    QIconEngine* clone() const override { return new c_themed_icon_engine(m_build); }

    QString key() const override { return QStringLiteral("ts_ide_themed"); }

private:
    /** @return The icon of the active theme, rebuilt when the theme changed since it was built. */
    const QIcon& icon()
    {
        const palette_t* palette = &get_palette();
        if (m_generation != theme_generation() || m_palette != palette)
        {
            m_icon = m_build();
            m_generation = theme_generation();
            m_palette = palette;
        }
        return m_icon;
    }

    std::function<QIcon()> m_build;       ///< Builds the icon with the active palette.
    QIcon m_icon;                         ///< Icon of m_generation.
    int m_generation = -1;                ///< Theme generation m_icon was built for.
    const palette_t* m_palette = nullptr; ///< Palette (main or header) m_icon was built with.
};

/**
 * @brief Draws a small file sheet with a folded corner (base of most file icons).
 * @param painter Painter in the 16x16 icon coordinate system.
 */
static void draw_file_sheet(QPainter& painter)
{
    QPainterPath path;
    path.moveTo(3, 1.5);
    path.lineTo(9.5, 1.5);
    path.lineTo(13, 5);
    path.lineTo(13, 14.5);
    path.lineTo(3, 14.5);
    path.closeSubpath();
    painter.drawPath(path);
}

/**
 * @brief Draws a centred text badge, e.g. "C" or "{}".
 * @param painter Painter in the 16x16 icon coordinate system.
 * @param rect    Badge area.
 * @param text    Badge text.
 * @param color   Text colour.
 * @param px      Pixel size of the text.
 */
static void draw_badge_text(QPainter& painter, const QRectF& rect, const QString& text, const QColor& color, int px)
{
    QFont font = painter.font();
    font.setPixelSize(px);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(rect, Qt::AlignCenter, text);
}

QString c_icon_painter::svg_name(e_icon icon)
{
    switch (icon)
    {
    case e_icon::app_logo:
        return QStringLiteral("app_logo");
    case e_icon::hamburger:
        return QStringLiteral("menu");
    case e_icon::home:
        return QStringLiteral("home");
    case e_icon::folder:
        return QStringLiteral("folder");
    case e_icon::project_root:
        return QStringLiteral("folder");
    case e_icon::plus:
        return QStringLiteral("add");
    case e_icon::branch:
        return QStringLiteral("vcs");
    case e_icon::search:
        return QStringLiteral("search");
    case e_icon::gear:
        return QStringLiteral("settings");
    case e_icon::chevron_down:
        return QStringLiteral("chevron_down");
    case e_icon::chevron_up:
        return QStringLiteral("chevron_up");
    case e_icon::chevron_right:
        return QStringLiteral("chevron_right");
    case e_icon::close_small:
        return QStringLiteral("close_small");
    case e_icon::bell:
        return QStringLiteral("notifications");
    case e_icon::dots_h:
        return QStringLiteral("more_horizontal");
    case e_icon::dots_v:
        return QStringLiteral("more_vertical");
    case e_icon::minus:
        return QStringLiteral("hide");
    case e_icon::terminal:
        return QStringLiteral("terminal");
    case e_icon::markdown:
        return QStringLiteral("markdown");
    case e_icon::plugin:
        return QStringLiteral("plugin");
    case e_icon::keyboard:
        return QStringLiteral("keyboard");
    case e_icon::run:
        return QStringLiteral("run");
    case e_icon::debug:
        return QStringLiteral("debug");
    case e_icon::structure:
        return QStringLiteral("structure");
    case e_icon::services:
        return QStringLiteral("run_tool");
    case e_icon::problems:
        return QStringLiteral("problems");
    case e_icon::locate:
        return QStringLiteral("locate");
    case e_icon::expand_all:
        return QStringLiteral("expand_all");
    case e_icon::collapse_all:
        return QStringLiteral("collapse_all");
    case e_icon::info:
        return QStringLiteral("info");
    case e_icon::check:
        return QStringLiteral("commit");
    case e_icon::file_cpp:
        return QStringLiteral("ft_cpp");
    case e_icon::file_h:
        return QStringLiteral("ft_h");
    case e_icon::file_text:
        return QStringLiteral("ft_text");
    case e_icon::file_json:
        return QStringLiteral("ft_json");
    case e_icon::file_ignore:
        return QStringLiteral("ft_gitignore");
    case e_icon::file_generic:
        return QStringLiteral("ft_unknown");
    case e_icon::library:
        return QStringLiteral("library");
    case e_icon::scratch:
        return QStringLiteral("ft_scratches");
    case e_icon::hammer:
        return QStringLiteral("build");
    case e_icon::stop:
        return QStringLiteral("stop");
    case e_icon::reformat:
        return QStringLiteral("reformat");
    case e_icon::rerun:
        return QStringLiteral("rerun");
    case e_icon::rebuild:
        return QStringLiteral("rebuild");
    case e_icon::push:
        return QStringLiteral("push");
    case e_icon::update:
        return QStringLiteral("update");
    case e_icon::fetch:
        return QStringLiteral("fetch");
    case e_icon::diff:
        return QStringLiteral("diff");
    case e_icon::revert:
        return QStringLiteral("revert");
    case e_icon::refresh:
        return QStringLiteral("refresh");
    case e_icon::add_file:
        return QStringLiteral("add_file");
    case e_icon::new_folder:
        return QStringLiteral("new_folder");
    case e_icon::copy:
        return QStringLiteral("copy");
    case e_icon::cut:
        return QStringLiteral("cut");
    case e_icon::paste:
        return QStringLiteral("paste");
    case e_icon::remove:
        return QStringLiteral("delete");
    case e_icon::undo:
        return QStringLiteral("undo");
    case e_icon::redo:
        return QStringLiteral("redo");
    case e_icon::history:
        return QStringLiteral("history");
    case e_icon::edit:
        return QStringLiteral("edit");
    case e_icon::error:
        return QStringLiteral("error");
    case e_icon::warning:
        return QStringLiteral("warning");
    case e_icon::find:
        return QStringLiteral("find");
    case e_icon::replace:
        return QStringLiteral("replace");
    case e_icon::save:
        return QStringLiteral("save");
    case e_icon::help:
        return QStringLiteral("help");
    case e_icon::exit:
        return QStringLiteral("exit");
    case e_icon::split:
        return QStringLiteral("split");
    case e_icon::symbol_class:
        return QStringLiteral("class");
    case e_icon::symbol_method:
        return QStringLiteral("method");
    case e_icon::symbol_function:
        return QStringLiteral("function");
    case e_icon::symbol_field:
        return QStringLiteral("field");
    case e_icon::symbol_enum:
        return QStringLiteral("enum");
    case e_icon::symbol_interface:
        return QStringLiteral("interface");
    case e_icon::symbol_package:
        return QStringLiteral("package");
    default:
        return {};
    }
}

bool c_icon_painter::draw_svg(QPainter& painter, const QRectF& rect, const QString& base_name, const QColor& tint)
{
    // The bundled SVGs are the reference's dark variants ("name_dark.svg"); light themes use "<name>_light.svg",
    // the reference's plain "name.svg", when it exists.
    QString name = base_name;
    if (!get_palette().dark && !name.endsWith(QLatin1String("_light")))
    {
        static QHash<QString, bool> has_light;
        auto it = has_light.find(name);
        if (it == has_light.end())
        {
            it = has_light.insert(name, QFile::exists(QStringLiteral(":/icons/%1_light.svg").arg(name)));
        }
        if (it.value())
        {
            name += QStringLiteral("_light");
        }
    }
    static QHash<QString, QSvgRenderer*> cache;
    QSvgRenderer* renderer = cache.value(name);
    if (!renderer)
    {
        renderer = new QSvgRenderer(QStringLiteral(":/icons/%1.svg").arg(name));
        if (!renderer->isValid())
        {
            delete renderer;
            return false;
        }
        cache.insert(name, renderer);
    }

    // Icons are designed for 16x16; keep them square and centred.
    const qreal side = qMin(rect.width(), rect.height());
    const QRectF target(rect.center().x() - side / 2.0, rect.center().y() - side / 2.0, side, side);

    // Like the reference, the icon is rasterised once at the exact device size and blitted onto whole device pixels.
    // Rendering the vector paths straight onto the painter would place them at fractional device offsets on
    // fractional scale factors (125 %, 150 % ...) and blur every 1 px stroke across two pixel rows.
    const QTransform device = painter.deviceTransform();
    const bool axis_aligned = device.type() <= QTransform::TxScale && qFuzzyCompare(device.m11(), device.m22());
    if (!axis_aligned || device.m11() <= 0.0)
    {
        if (!tint.isValid())
        {
            renderer->render(&painter, target);
            return true;
        }
    }
    const qreal scale = axis_aligned && device.m11() > 0.0 ? device.m11() : icon_render_dpr();
    const int pixels = qMax(1, qRound(side * scale));

    static QHash<QString, QImage> images;
    const QString key = QStringLiteral("%1|%2|%3").arg(name).arg(pixels).arg(tint.isValid() ? tint.rgba() : 0u);
    QImage image = images.value(key);
    if (image.isNull())
    {
        image = QImage(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing, true);
        renderer->render(&p, QRectF(0, 0, pixels, pixels));
        if (tint.isValid())
        {
            // Recolour every pixel while keeping the alpha channel.
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            p.fillRect(image.rect(), tint);
        }
        p.end();
        images.insert(key, image);
    }

    if (!axis_aligned)
    {
        image.setDevicePixelRatio(pixels / side);
        painter.drawImage(target.topLeft(), image);
        return true;
    }

    // Snap the icon's top-left corner to a device pixel and draw it 1:1 in device space. Like the reference's integer
    // centring ((size - icon) / 2), a half-pixel offset is floored rather than rounded up, so an icon centred in an
    // odd-sized box sits up/left by the remainder instead of drifting down/right.
    const QPointF origin = device.map(target.topLeft());
    painter.save();
    painter.resetTransform();
    painter.setWorldTransform(painter.deviceTransform().inverted());
    painter.drawImage(QPointF(qFloor(origin.x() + 0.01), qFloor(origin.y() + 0.01)), image);
    painter.restore();
    return true;
}

QString c_icon_painter::file_svg(const QString& file_name)
{
    const QFileInfo info(file_name);
    const QString name = info.fileName();
    const QString lower = name.toLower();
    const QString suffix = info.suffix().toLower();
    if (name == QLatin1String("CMakeLists.txt") || suffix == QLatin1String("cmake"))
    {
        return QStringLiteral("ft_cmake");
    }
    if (lower == QLatin1String("dockerfile") || lower.startsWith(QLatin1String("docker-compose")))
    {
        return QStringLiteral("ft_docker");
    }
    if (lower == QLatin1String("pom.xml"))
    {
        return QStringLiteral("ft_maven");
    }
    if (lower.startsWith(QLatin1String("build.gradle")) || lower.startsWith(QLatin1String("settings.gradle")))
    {
        return QStringLiteral("ft_gradle");
    }
    if (lower == QLatin1String(".gitignore") || lower.endsWith(QLatin1String("ignore")))
    {
        return QStringLiteral("ft_gitignore");
    }
    if (lower == QLatin1String(".editorconfig"))
    {
        return QStringLiteral("ft_editorconfig");
    }
    if (lower == QLatin1String("makefile") || lower == QLatin1String("gnumakefile"))
    {
        return QStringLiteral("ft_config");
    }
    static const QHash<QString, QString> by_suffix = { { QStringLiteral("cpp"), QStringLiteral("ft_cpp") },
                                                       { QStringLiteral("cc"), QStringLiteral("ft_cpp") },
                                                       { QStringLiteral("cxx"), QStringLiteral("ft_cpp") },
                                                       { QStringLiteral("c"), QStringLiteral("ft_c") },
                                                       { QStringLiteral("h"), QStringLiteral("ft_h") },
                                                       { QStringLiteral("hpp"), QStringLiteral("ft_h") },
                                                       { QStringLiteral("hh"), QStringLiteral("ft_h") },
                                                       { QStringLiteral("hxx"), QStringLiteral("ft_h") },
                                                       { QStringLiteral("java"), QStringLiteral("ft_java") },
                                                       { QStringLiteral("kt"), QStringLiteral("ft_kotlin") },
                                                       { QStringLiteral("kts"), QStringLiteral("ft_kotlin") },
                                                       { QStringLiteral("js"), QStringLiteral("ft_javascript") },
                                                       { QStringLiteral("mjs"), QStringLiteral("ft_javascript") },
                                                       { QStringLiteral("cjs"), QStringLiteral("ft_javascript") },
                                                       { QStringLiteral("jsx"), QStringLiteral("ft_javascript") },
                                                       { QStringLiteral("ts"), QStringLiteral("ft_typescript") },
                                                       { QStringLiteral("tsx"), QStringLiteral("ft_typescript") },
                                                       { QStringLiteral("py"), QStringLiteral("ft_python") },
                                                       { QStringLiteral("go"), QStringLiteral("ft_go") },
                                                       { QStringLiteral("rs"), QStringLiteral("ft_rust") },
                                                       { QStringLiteral("cs"), QStringLiteral("ft_csharp") },
                                                       { QStringLiteral("rb"), QStringLiteral("ft_ruby") },
                                                       { QStringLiteral("php"), QStringLiteral("ft_php") },
                                                       { QStringLiteral("lua"), QStringLiteral("ft_lua") },
                                                       { QStringLiteral("pl"), QStringLiteral("ft_perl") },
                                                       { QStringLiteral("swift"), QStringLiteral("ft_swift") },
                                                       { QStringLiteral("sh"), QStringLiteral("ft_shell") },
                                                       { QStringLiteral("bash"), QStringLiteral("ft_shell") },
                                                       { QStringLiteral("zsh"), QStringLiteral("ft_shell") },
                                                       { QStringLiteral("json"), QStringLiteral("ft_json") },
                                                       { QStringLiteral("md"), QStringLiteral("markdown") },
                                                       { QStringLiteral("html"), QStringLiteral("ft_html") },
                                                       { QStringLiteral("htm"), QStringLiteral("ft_html") },
                                                       { QStringLiteral("css"), QStringLiteral("ft_css") },
                                                       { QStringLiteral("xml"), QStringLiteral("ft_xml") },
                                                       { QStringLiteral("qrc"), QStringLiteral("ft_xml") },
                                                       { QStringLiteral("yml"), QStringLiteral("ft_yaml") },
                                                       { QStringLiteral("yaml"), QStringLiteral("ft_yaml") },
                                                       { QStringLiteral("toml"), QStringLiteral("ft_toml") },
                                                       { QStringLiteral("sql"), QStringLiteral("ft_sql") },
                                                       { QStringLiteral("csv"), QStringLiteral("ft_csv") },
                                                       { QStringLiteral("properties"),
                                                         QStringLiteral("ft_properties") },
                                                       { QStringLiteral("ini"), QStringLiteral("ft_config") },
                                                       { QStringLiteral("cfg"), QStringLiteral("ft_config") },
                                                       { QStringLiteral("conf"), QStringLiteral("ft_config") },
                                                       { QStringLiteral("patch"), QStringLiteral("ft_patch") },
                                                       { QStringLiteral("diff"), QStringLiteral("ft_patch") },
                                                       { QStringLiteral("png"), QStringLiteral("ft_image") },
                                                       { QStringLiteral("jpg"), QStringLiteral("ft_image") },
                                                       { QStringLiteral("jpeg"), QStringLiteral("ft_image") },
                                                       { QStringLiteral("gif"), QStringLiteral("ft_image") },
                                                       { QStringLiteral("svg"), QStringLiteral("ft_image") },
                                                       { QStringLiteral("ico"), QStringLiteral("ft_image") },
                                                       { QStringLiteral("zip"), QStringLiteral("ft_archive") },
                                                       { QStringLiteral("jar"), QStringLiteral("ft_archive") },
                                                       { QStringLiteral("gz"), QStringLiteral("ft_archive") },
                                                       { QStringLiteral("tar"), QStringLiteral("ft_archive") },
                                                       { QStringLiteral("ttf"), QStringLiteral("ft_font") },
                                                       { QStringLiteral("otf"), QStringLiteral("ft_font") },
                                                       { QStringLiteral("txt"), QStringLiteral("ft_text") },
                                                       { QStringLiteral("log"), QStringLiteral("ft_text") },
                                                       { QStringLiteral("o"), QStringLiteral("ft_binary") },
                                                       { QStringLiteral("so"), QStringLiteral("ft_binary") },
                                                       { QStringLiteral("a"), QStringLiteral("ft_binary") },
                                                       { QStringLiteral("class"), QStringLiteral("ft_binary") } };
    return by_suffix.value(suffix, suffix.isEmpty() ? QStringLiteral("ft_text") : QStringLiteral("ft_unknown"));
}

QIcon c_icon_painter::file_icon(const QString& file_name, int size)
{
    static QHash<QString, QIcon> cache;
    const QString name = file_svg(file_name);
    const QString key = name + QLatin1Char('@') + QString::number(size);
    auto it = cache.constFind(key);
    if (it == cache.constEnd())
    {
        it = cache.insert(key, svg_icon(name, size));
    }
    return *it;
}

QIcon c_icon_painter::svg_icon(const QString& name, int size, qreal opacity)
{
    return themed_icon(
        [name, opacity](QPainter& painter, const QRectF& rect)
        {
            painter.setOpacity(opacity);
            draw_svg(painter, rect, name);
        },
        size);
}

QIcon c_icon_painter::themed_icon(std::function<void(QPainter&, const QRectF&)> paint, int size)
{
    return themed_icon(
        [paint = std::move(paint), size]()
        {
            const qreal dpr = icon_render_dpr();
            QPixmap pixmap(qRound(size * dpr), qRound(size * dpr));
            pixmap.setDevicePixelRatio(dpr);
            pixmap.fill(Qt::transparent);
            {
                QPainter painter(&pixmap);
                painter.setRenderHint(QPainter::Antialiasing);
                paint(painter, QRectF(0, 0, size, size));
            }
            QIcon icon;
            icon.addPixmap(pixmap, QIcon::Normal);
            icon.addPixmap(pixmap, QIcon::Selected);
            icon.addPixmap(pixmap, QIcon::Active);
            return icon;
        });
}

QIcon c_icon_painter::themed_icon(std::function<QIcon()> build)
{
    return QIcon(new c_themed_icon_engine(std::move(build)));
}

void c_icon_painter::draw(QPainter& painter, const QRectF& rect, e_icon icon, const QColor& color)
{
    if (icon == e_icon::none)
    {
        return;
    }

    // Prefer the IntelliJ SVG; recolour only for "inverted" (white) or disabled states.
    QString svg = svg_name(icon);
    // Tool window stripes and the main toolbar use IntelliJ's dedicated 20x20 icon variants.
    if (!svg.isEmpty() && rect.width() >= 19 && QFile::exists(QStringLiteral(":/icons/%1@20.svg").arg(svg)))
    {
        svg += QStringLiteral("@20");
    }
    if (!svg.isEmpty())
    {
        const palette_t& p = get_palette();
        const bool tint =
            color.isValid() && (color == QColor(Qt::white) || color == p.text_disabled || color == p.text_muted);
        if (draw_svg(painter, rect, svg, tint ? color : QColor()))
        {
            return;
        }
    }

    const palette_t& pal = get_palette();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Work in a normalised 16x16 coordinate system centred in rect.
    const qreal side = qMin(rect.width(), rect.height());
    painter.translate(std::floor(rect.center().x() - side / 2.0 + 0.01),
                      std::floor(rect.center().y() - side / 2.0 + 0.01));
    painter.scale(side / 16.0, side / 16.0);

    const QPen pen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    switch (icon)
    {
    case e_icon::app_logo:
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRect(QRectF(1, 1, 14, 14));
        painter.setBrush(Qt::white);
        painter.drawRect(QRectF(3, 11.5, 6, 1.4));
        draw_badge_text(painter, QRectF(2, 1.5, 10, 8), QStringLiteral("TS"), Qt::white, 6);
        painter.setPen(QPen(pal.accent, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(0.5, 0.5, 15, 15));
        break;
    }
    case e_icon::hamburger:
        for (int i = 0; i < 4; ++i)
        {
            painter.drawLine(QPointF(2, 3.5 + i * 3), QPointF(14, 3.5 + i * 3));
        }
        break;
    case e_icon::home:
    {
        QPainterPath path;
        path.moveTo(2, 8);
        path.lineTo(8, 2.5);
        path.lineTo(14, 8);
        painter.drawPath(path);
        painter.drawRect(QRectF(4, 7, 8, 7));
        break;
    }
    case e_icon::folder:
    case e_icon::project_root:
    {
        QPainterPath path;
        path.moveTo(1.5, 3.5);
        path.lineTo(6, 3.5);
        path.lineTo(7.5, 5);
        path.lineTo(14.5, 5);
        path.lineTo(14.5, 13);
        path.lineTo(1.5, 13);
        path.closeSubpath();
        painter.drawPath(path);
        if (icon == e_icon::project_root)
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(pal.accent);
            painter.drawRect(QRectF(9, 9.5, 5.5, 5.5));
        }
        break;
    }
    case e_icon::plus:
        painter.drawLine(QPointF(8, 2), QPointF(8, 14));
        painter.drawLine(QPointF(2, 8), QPointF(14, 8));
        break;
    case e_icon::branch:
        painter.drawEllipse(QPointF(4, 3.5), 1.6, 1.6);
        painter.drawEllipse(QPointF(4, 12.5), 1.6, 1.6);
        painter.drawEllipse(QPointF(12, 4.5), 1.6, 1.6);
        painter.drawLine(QPointF(4, 5.1), QPointF(4, 10.9));
        painter.drawArc(QRectF(4, 2, 8, 8), 270 * 16, 90 * 16);
        break;
    case e_icon::remote:
        painter.drawPoint(QPointF(3, 13));
        painter.drawArc(QRectF(-3, 7, 12, 12), 0, 90 * 16);
        painter.drawArc(QRectF(-7, 3, 20, 20), 0, 90 * 16);
        painter.drawArc(QRectF(-11, -1, 28, 28), 0, 90 * 16);
        break;
    case e_icon::search:
        painter.drawEllipse(QPointF(7, 7), 4.5, 4.5);
        painter.drawLine(QPointF(10.3, 10.3), QPointF(14, 14));
        break;
    case e_icon::gear:
        painter.drawEllipse(QPointF(8, 8), 2.2, 2.2);
        for (int i = 0; i < 8; ++i)
        {
            painter.save();
            painter.translate(8, 8);
            painter.rotate(i * 45.0);
            painter.drawLine(QPointF(0, -4.5), QPointF(0, -6.5));
            painter.restore();
        }
        painter.drawEllipse(QPointF(8, 8), 4.5, 4.5);
        break;
    case e_icon::chevron_down:
        painter.drawPolyline(QPolygonF({ QPointF(4, 6), QPointF(8, 10), QPointF(12, 6) }));
        break;
    case e_icon::chevron_up:
        painter.drawPolyline(QPolygonF({ QPointF(4, 10), QPointF(8, 6), QPointF(12, 10) }));
        break;
    case e_icon::chevron_right:
        painter.drawPolyline(QPolygonF({ QPointF(6, 4), QPointF(10, 8), QPointF(6, 12) }));
        break;
    case e_icon::close:
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(QPointF(8, 8), 7, 7);
        painter.setPen(QPen(pal.window_bg, 1.6, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(5.5, 5.5), QPointF(10.5, 10.5));
        painter.drawLine(QPointF(10.5, 5.5), QPointF(5.5, 10.5));
        break;
    case e_icon::close_small:
        painter.drawLine(QPointF(5, 5), QPointF(11, 11));
        painter.drawLine(QPointF(11, 5), QPointF(5, 11));
        break;
    case e_icon::bell:
    {
        QPainterPath path;
        path.moveTo(3, 12);
        path.lineTo(4, 10.5);
        path.lineTo(4, 7);
        path.arcTo(QRectF(4, 2.5, 8, 8), 180, -180);
        path.lineTo(12, 10.5);
        path.lineTo(13, 12);
        path.closeSubpath();
        painter.drawPath(path);
        painter.drawLine(QPointF(7, 14), QPointF(9, 14));
        break;
    }
    case e_icon::dots_h:
    case e_icon::dots_v:
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        for (int i = 0; i < 3; ++i)
        {
            const qreal offset = 3.5 + i * 4.5;
            const QPointF center = icon == e_icon::dots_h ? QPointF(offset, 8) : QPointF(8, offset);
            painter.drawEllipse(center, 1.1, 1.1);
        }
        break;
    }
    case e_icon::minus:
        painter.drawLine(QPointF(3, 8), QPointF(13, 8));
        break;
    case e_icon::terminal:
        painter.drawRoundedRect(QRectF(1.5, 2.5, 13, 11), 1.5, 1.5);
        painter.drawPolyline(QPolygonF({ QPointF(4, 6), QPointF(6, 8), QPointF(4, 10) }));
        painter.drawLine(QPointF(7.5, 10), QPointF(11, 10));
        break;
    case e_icon::markdown:
        draw_badge_text(painter, QRectF(0, 0, 16, 16), QStringLiteral("M↓"), pal.accent, 8);
        break;
    case e_icon::plugin:
        painter.drawRoundedRect(QRectF(4, 5, 7, 6), 1, 1);
        painter.drawLine(QPointF(1, 8), QPointF(4, 8));
        painter.drawLine(QPointF(11, 6.5), QPointF(14, 6.5));
        painter.drawLine(QPointF(11, 9.5), QPointF(14, 9.5));
        break;
    case e_icon::moon:
    {
        QPainterPath outer;
        outer.addEllipse(QPointF(8, 8), 6, 6);
        QPainterPath inner;
        inner.addEllipse(QPointF(11, 5.5), 5, 5);
        painter.drawPath(outer.subtracted(inner));
        break;
    }
    case e_icon::keyboard:
        painter.drawRoundedRect(QRectF(1.5, 4, 13, 8.5), 1.2, 1.2);
        for (int i = 0; i < 4; ++i)
        {
            painter.drawPoint(QPointF(4 + i * 2.7, 7));
        }
        painter.drawLine(QPointF(5, 10), QPointF(11, 10));
        break;
    case e_icon::run:
    {
        QPainterPath path;
        path.moveTo(4, 2.5);
        path.lineTo(13, 8);
        path.lineTo(4, 13.5);
        path.closeSubpath();
        painter.drawPath(path);
        break;
    }
    case e_icon::debug:
        painter.drawEllipse(QRectF(5, 4.5, 6, 9));
        painter.drawLine(QPointF(5, 9), QPointF(11, 9));
        for (qreal y : { 6.0, 9.0, 12.0 })
        {
            painter.drawLine(QPointF(2.5, y), QPointF(5, y));
            painter.drawLine(QPointF(11, y), QPointF(13.5, y));
        }
        painter.drawLine(QPointF(6, 3), QPointF(7, 4.5));
        painter.drawLine(QPointF(10, 3), QPointF(9, 4.5));
        break;
    case e_icon::sparkle:
        for (int i = 0; i < 8; ++i)
        {
            const qreal angle = qDegreesToRadians(i * 45.0);
            const qreal len = i % 2 == 0 ? 6.5 : 4.5;
            painter.drawLine(QPointF(8, 8), QPointF(8 + std::cos(angle) * len, 8 + std::sin(angle) * len));
        }
        break;
    case e_icon::database:
        painter.drawEllipse(QRectF(3, 1.5, 10, 4));
        painter.drawLine(QPointF(3, 3.5), QPointF(3, 12.5));
        painter.drawLine(QPointF(13, 3.5), QPointF(13, 12.5));
        painter.drawArc(QRectF(3, 6, 10, 4), 180 * 16, 180 * 16);
        painter.drawArc(QRectF(3, 10.5, 10, 4), 180 * 16, 180 * 16);
        break;
    case e_icon::structure:
        painter.drawRect(QRectF(2, 2, 4, 4));
        painter.drawRect(QRectF(8, 7, 6, 3));
        painter.drawRect(QRectF(8, 11.5, 6, 3));
        painter.drawPolyline(QPolygonF({ QPointF(4, 6), QPointF(4, 13), QPointF(8, 13) }));
        painter.drawLine(QPointF(4, 8.5), QPointF(8, 8.5));
        break;
    case e_icon::services:
    {
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        QPainterPath path;
        path.moveTo(6.5, 5.5);
        path.lineTo(10.5, 8);
        path.lineTo(6.5, 10.5);
        path.closeSubpath();
        painter.drawPath(path);
        break;
    }
    case e_icon::problems:
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        painter.drawLine(QPointF(8, 4.5), QPointF(8, 8.5));
        painter.drawPoint(QPointF(8, 11));
        break;
    case e_icon::agent:
        draw_badge_text(painter, QRectF(0, 0, 16, 16), QStringLiteral("a"), color, 13);
        break;
    case e_icon::locate:
        painter.drawEllipse(QPointF(8, 8), 5, 5);
        painter.drawLine(QPointF(8, 1.5), QPointF(8, 4));
        painter.drawLine(QPointF(8, 12), QPointF(8, 14.5));
        painter.drawLine(QPointF(1.5, 8), QPointF(4, 8));
        painter.drawLine(QPointF(12, 8), QPointF(14.5, 8));
        break;
    case e_icon::expand_all:
        painter.drawPolyline(QPolygonF({ QPointF(5, 5.5), QPointF(8, 2.5), QPointF(11, 5.5) }));
        painter.drawPolyline(QPolygonF({ QPointF(5, 10.5), QPointF(8, 13.5), QPointF(11, 10.5) }));
        break;
    case e_icon::collapse_all:
        painter.drawPolyline(QPolygonF({ QPointF(5, 2.5), QPointF(8, 5.5), QPointF(11, 2.5) }));
        painter.drawPolyline(QPolygonF({ QPointF(5, 13.5), QPointF(8, 10.5), QPointF(11, 13.5) }));
        break;
    case e_icon::info:
        painter.setPen(Qt::NoPen);
        painter.setBrush(pal.accent);
        painter.drawEllipse(QPointF(8, 8), 6.5, 6.5);
        draw_badge_text(painter, QRectF(0, 0, 16, 16), QStringLiteral("i"), Qt::white, 10);
        break;
    case e_icon::check:
        painter.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF({ QPointF(3, 8.5), QPointF(6.5, 12), QPointF(13, 4.5) }));
        break;
    case e_icon::file_cpp:
        painter.setPen(QPen(QColor(0x95, 0x7f, 0xe0), 1.3));
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        draw_badge_text(painter, QRectF(0, 0, 16, 16), QStringLiteral("C"), QColor(0x95, 0x7f, 0xe0), 8);
        break;
    case e_icon::file_h:
        painter.setPen(QPen(QColor(0xc6, 0x7c, 0x3d), 1.2));
        draw_file_sheet(painter);
        draw_badge_text(painter, QRectF(7, 8, 9, 8), QStringLiteral("h"), QColor(0xc6, 0x7c, 0x3d), 7);
        break;
    case e_icon::file_text:
        for (int i = 0; i < 4; ++i)
        {
            painter.drawLine(QPointF(3, 4 + i * 2.8), QPointF(i == 3 ? 9 : 13, 4 + i * 2.8));
        }
        break;
    case e_icon::file_json:
        draw_badge_text(painter, QRectF(0, 0, 16, 16), QStringLiteral("{}"), QColor(0x95, 0x7f, 0xe0), 10);
        break;
    case e_icon::file_ignore:
        painter.drawEllipse(QPointF(8, 8), 5.5, 5.5);
        painter.drawLine(QPointF(4.2, 11.8), QPointF(11.8, 4.2));
        break;
    case e_icon::file_generic:
        draw_file_sheet(painter);
        break;
    case e_icon::library:
        painter.drawRect(QRectF(2, 3, 3, 11));
        painter.drawRect(QRectF(6, 3, 3, 11));
        painter.save();
        painter.translate(11, 3);
        painter.rotate(-15);
        painter.drawRect(QRectF(0, 0.5, 3, 11));
        painter.restore();
        break;
    case e_icon::scratch:
        for (int i = 0; i < 3; ++i)
        {
            painter.drawLine(QPointF(2, 5 + i * 3.5), QPointF(i == 2 ? 8 : 11, 5 + i * 3.5));
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(pal.accent);
        painter.drawEllipse(QPointF(12.5, 3.5), 2.5, 2.5);
        break;
    case e_icon::hammer:
        painter.drawLine(QPointF(3, 13), QPointF(9.5, 6.5));
        painter.drawPolygon(QPolygonF({ QPointF(7, 4), QPointF(10, 1.5), QPointF(14.5, 6), QPointF(12, 8.5) }));
        break;
    case e_icon::stop:
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(3.5, 3.5, 9, 9), 1.5, 1.5);
        break;
    default:
        // Every other icon is an IntelliJ SVG rendered above.
        break;
    }

    painter.restore();
}

QIcon c_icon_painter::make_icon(e_icon icon, const QColor& color, int size)
{
    if (color.isValid())
    {
        // A fixed colour does not depend on the theme, but SVG-backed icons still pick their light variants.
        return themed_icon([icon, color](QPainter& painter, const QRectF& rect) { draw(painter, rect, icon, color); },
                           size);
    }
    return make_icon(icon, &palette_t::icon, size);
}

QIcon c_icon_painter::make_icon(e_icon icon, QColor palette_t::* role, int size)
{
    return themed_icon([icon, role](QPainter& painter, const QRectF& rect)
                       { draw(painter, rect, icon, get_palette().*role); }, size);
}

e_icon c_icon_painter::icon_for_file(const QString& file_name)
{
    const QString suffix = QFileInfo(file_name).suffix().toLower();
    if (suffix == QLatin1String("cpp") || suffix == QLatin1String("cc") || suffix == QLatin1String("cxx") ||
        suffix == QLatin1String("c"))
    {
        return e_icon::file_cpp;
    }
    if (suffix == QLatin1String("h") || suffix == QLatin1String("hpp") || suffix == QLatin1String("hh"))
    {
        return e_icon::file_h;
    }
    if (suffix == QLatin1String("json"))
    {
        return e_icon::file_json;
    }
    if (suffix == QLatin1String("md"))
    {
        return e_icon::markdown;
    }
    if (file_name.startsWith(QLatin1Char('.')) && file_name.endsWith(QLatin1String("ignore")))
    {
        return e_icon::file_ignore;
    }
    if (suffix == QLatin1String("txt") || suffix == QLatin1String("cmake") || suffix.isEmpty())
    {
        return e_icon::file_text;
    }
    return e_icon::file_generic;
}

namespace
{

/**
 * @brief Maps one ARGB pixel through the reference GrayFilter.
 * @param rgb        Source pixel (not premultiplied).
 * @param brightness Brightness in [-100, 100].
 * @param contrast   Contrast in [-100, 100].
 * @param alpha      Alpha in [0, 100].
 * @return The filtered pixel.
 */
QRgb gray_filter_pixel(QRgb rgb, int brightness, int contrast, int alpha)
{
    const float b = static_cast<float>(std::pow(brightness, 3) / 10000.0);
    const float c = contrast / 100.0f;
    int gray = static_cast<int>(0.30 * qRed(rgb) + 0.59 * qGreen(rgb) + 0.11 * qBlue(rgb));
    gray = b >= 0 ? static_cast<int>((gray + b * 255) / (1 + b)) : static_cast<int>(gray / (1 - b));
    if (c >= 0)
    {
        gray = gray >= 127 ? static_cast<int>(gray + (255 - gray) * c) : static_cast<int>(gray - gray * c);
    }
    else
    {
        gray = static_cast<int>(127 + (gray - 127) * (c + 1));
    }
    gray = qBound(0, gray, 255);
    return qRgba(gray, gray, gray, qAlpha(rgb) * alpha / 100);
}

} // namespace

QColor c_icon_painter::disabled_color(const QColor& color, bool dark)
{
    // Darcula sets "grayFilter" to -70,-70,100; IntelliJ (and every light theme) to 33,-35,100.
    return QColor::fromRgba(gray_filter_pixel(color.rgba(), dark ? -70 : 33, dark ? -70 : -35, 100));
}

bool c_icon_painter::draw_svg_disabled(QPainter& painter, const QRectF& rect, const QString& name, bool dark,
                                       const QColor& tint)
{
    const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
    QImage image(QSize(qCeil(rect.width() * dpr), qCeil(rect.height() * dpr)), QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    bool found = false;
    {
        QPainter image_painter(&image);
        image_painter.setRenderHint(QPainter::Antialiasing, true);
        found = draw_svg(image_painter, QRectF(QPointF(0, 0), QSizeF(image.size())), name, tint);
    }
    for (int y = 0; y < image.height(); ++y)
    {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x)
        {
            line[x] = gray_filter_pixel(line[x], dark ? -70 : 33, dark ? -70 : -35, 100);
        }
    }
    image.setDevicePixelRatio(dpr);
    painter.drawImage(rect.topLeft(), image);
    return found;
}

} // namespace ts_ide
