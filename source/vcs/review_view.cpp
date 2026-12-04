/**
 * @file vcs/review_view.cpp
 * @brief Implementation of c_review_view.
 */
#include "vcs/review_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "vcs/commit_view.h"
#include "widgets/flat_button.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_index_role = Qt::UserRole; ///< Index into m_items.
constexpr int k_row_height = 46;           ///< Two-line list row.

/**
 * @brief Formats an ISO 8601 time as a short date ("Dec 1, 2026").
 * @param iso ISO time.
 * @return Date text.
 */
QString short_date(const QString& iso)
{
    const QDateTime time = QDateTime::fromString(iso, Qt::ISODate);
    return time.isValid() ? QLocale(QLocale::English).toString(time.toLocalTime(), QStringLiteral("MMM d, yyyy")) : iso;
}

/**
 * @brief Returns a stable avatar colour for a login (placeholder for the reference avatar image).
 * @param login Login.
 * @return Colour.
 */
QColor avatar_color(const QString& login)
{
    static const QColor colors[] = { QColor(0x5f, 0x8d, 0xd9), QColor(0x5a, 0xa8, 0x6d), QColor(0xc9, 0x8a, 0x1b),
                                     QColor(0xb8, 0x6c, 0xc9), QColor(0xd9, 0x5f, 0x6f), QColor(0x3f, 0xa7, 0xa8) };
    return colors[qHash(login) % (sizeof(colors) / sizeof(colors[0]))];
}

/**
 * @brief Paints a round avatar placeholder with the login's initial.
 * @param painter Painter.
 * @param rect    Circle bounds.
 * @param login   Login.
 */
void paint_avatar(QPainter* painter, const QRect& rect, const QString& login)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(avatar_color(login));
    painter->drawEllipse(rect);
    QFont font = painter->font();
    font.setPixelSize(rect.height() / 2 + 1);
    font.setBold(true);
    painter->setFont(font);
    painter->setPen(Qt::white);
    painter->drawText(rect, Qt::AlignCenter, login.left(1).toUpper());
    painter->restore();
}

/**
 * @brief Paints a rounded chip and returns its width.
 * @param painter Painter.
 * @param x       Left edge.
 * @param center  Vertical centre.
 * @param text    Chip text.
 * @param fill    Fill colour.
 * @param color   Text colour.
 * @return Chip width.
 */
int paint_chip(QPainter* painter, int x, int center, const QString& text, const QColor& fill, const QColor& color)
{
    const QFontMetrics fm(painter->font());
    const int w = fm.horizontalAdvance(text) + 12;
    const QRectF chip(x, center - fm.height() / 2.0 - 1, w, fm.height() + 2);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(fill);
    painter->drawRoundedRect(chip, 4, 4);
    painter->setPen(color);
    painter->drawText(chip, Qt::AlignCenter, text);
    painter->restore();
    return w;
}

/**
 * @brief List with a centred StatusText when it is empty.
 */
class c_status_list : public QListWidget
{
public:
    using QListWidget::QListWidget;

    QString text;                       ///< Primary empty text.
    QString secondary;                  ///< Link below the text (empty = none).
    std::function<void()> on_secondary; ///< Called when the link is clicked.

protected:
    /**
     * @brief Follows the empty text link.
     * @param event Mouse event.
     */
    void mousePressEvent(QMouseEvent* event) override
    {
        if (count() == 0 && !secondary.isEmpty() && on_secondary)
        {
            const int h = fontMetrics().height();
            const QRect link(0, viewport()->height() / 2, viewport()->width(), h);
            if (link.contains(event->position().toPoint()))
            {
                on_secondary();
                return;
            }
        }
        QListWidget::mousePressEvent(event);
    }

    /**
     * @brief Paints the list and the empty text.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        QListWidget::paintEvent(event);
        if (count() > 0 || text.isEmpty())
        {
            return;
        }
        QPainter painter(viewport());
        const int h = fontMetrics().height();
        QRect rect(0, viewport()->height() / 2 - h, viewport()->width(), h);
        painter.setPen(get_palette().text_muted);
        painter.drawText(rect, Qt::AlignCenter, text);
        if (!secondary.isEmpty())
        {
            painter.setPen(get_palette().link);
            painter.drawText(rect.translated(0, h), Qt::AlignCenter, secondary);
        }
    }
};

/**
 * @brief Paints a review row like the reference ReviewListCellRenderer.
 */
class c_review_delegate : public QStyledItemDelegate
{
public:
    /**
     * @brief Creates the delegate.
     * @param items  Items of the owning view.
     * @param parent Owner.
     */
    c_review_delegate(const std::vector<review_item_t>* items, QObject* parent)
        : QStyledItemDelegate(parent), m_items(items)
    {
    }

    /**
     * @brief Returns the row size.
     * @param option Style option.
     * @param index  Index.
     * @return Size.
     */
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        return { QStyledItemDelegate::sizeHint(option, index).width(), k_row_height };
    }

    /**
     * @brief Paints the row.
     * @param painter Painter.
     * @param option  Style option.
     * @param index   Index.
     */
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const int i = index.data(k_index_role).toInt();
        if (i < 0 || i >= int(m_items->size()))
        {
            return;
        }
        const review_item_t& item = (*m_items)[i];
        const palette_t& pal = get_palette();
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        opt.text.clear();
        const QWidget* widget = opt.widget;
        (widget ? widget->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        painter->save();
        const QRect r = opt.rect.adjusted(12, 4, -12, -4);
        const QFontMetrics fm = opt.fontMetrics;
        const int top_center = r.top() + fm.height() / 2 + 1;
        const int bottom_center = r.bottom() - fm.height() / 2;

        const QRect avatar(r.right() - 20, r.center().y() - 10, 20, 20);
        paint_avatar(painter, avatar, item.author);
        int right = avatar.left() - 8;
        QStringList chips;
        for (const review_label_t& label : item.labels)
        {
            chips << label.name;
        }
        QFont small = opt.font;
        if (small.pixelSize() > 0)
        {
            small.setPixelSize(small.pixelSize() - 1);
        }
        else
        {
            small.setPointSizeF(small.pointSizeF() - 1);
        }
        painter->setFont(small);
        const QFontMetrics sfm(small);
        int chips_width = 0;
        for (const QString& chip : chips)
        {
            chips_width += sfm.horizontalAdvance(chip) + 16;
        }
        int x = right - chips_width;
        const int min_title = 120;
        const bool show_chips = x > r.left() + min_title;
        if (show_chips)
        {
            for (const review_label_t& label : item.labels)
            {
                QColor fill = label.color.isEmpty() ? pal.separator : QColor(QLatin1Char('#') + label.color);
                fill.setAlpha(70);
                x += paint_chip(painter, x, top_center, label.name, fill, pal.text) + 4;
            }
            right -= chips_width;
        }

        QString state;
        if (item.draft)
        {
            state = QObject::tr("DRAFT");
        }
        else if (item.state == QLatin1String("CLOSED"))
        {
            state = QObject::tr("CLOSED");
        }
        else if (item.state == QLatin1String("MERGED"))
        {
            state = QObject::tr("MERGED");
        }
        if (!state.isEmpty())
        {
            const int w = sfm.horizontalAdvance(state) + 12;
            if (right - w > r.left() + min_title)
            {
                right -= w + 4;
                paint_chip(painter, right, top_center, state, pal.separator, pal.text_muted);
            }
        }

        painter->setFont(opt.font);
        const QRect title(r.left(), top_center - fm.height() / 2, right - r.left() - 8, fm.height());
        painter->setPen(
            row_text_color(pal.text, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
        painter->drawText(title, Qt::AlignLeft | Qt::AlignVCenter,
                          fm.elidedText(item.title, Qt::ElideRight, title.width()));
        const QString info =
            QObject::tr("%1 · created %2, by %3")
                .arg(QLatin1Char('#') + QString::number(item.number), short_date(item.created), item.author);
        painter->setFont(small);
        painter->setPen(
            row_text_color(pal.text_muted, (opt.state & QStyle::State_Selected) != 0, view_has_focus(opt.widget)));
        const QRect info_rect(r.left(), bottom_center - sfm.height() / 2, avatar.left() - r.left() - 8, sfm.height());
        painter->drawText(info_rect, Qt::AlignLeft | Qt::AlignVCenter,
                          sfm.elidedText(info, Qt::ElideRight, info_rect.width()));
        painter->restore();
    }

private:
    const std::vector<review_item_t>* m_items; ///< Items of the owning view.
};

/**
 * @brief Builds simple HTML for the comments page.
 * @param comments Comments.
 * @param empty    Text when there are no comments.
 * @return HTML.
 */
QString comments_html(const std::vector<review_comment_t>& comments, const QString& empty)
{
    const palette_t& pal = get_palette();
    if (comments.empty())
    {
        return QStringLiteral("<p style=\"color:%1\">%2</p>").arg(pal.text_muted.name(), empty.toHtmlEscaped());
    }
    QString html;
    for (const review_comment_t& c : comments)
    {
        QString state;
        if (c.state == QLatin1String("APPROVED"))
        {
            state = QObject::tr("approved these changes");
        }
        else if (c.state == QLatin1String("CHANGES_REQUESTED"))
        {
            state = QObject::tr("requested changes");
        }
        else if (!c.state.isEmpty())
        {
            state = QObject::tr("reviewed");
        }
        html += QStringLiteral("<p style=\"margin-top:10px\"><b>%1</b> <span style=\"color:%2\">%3 %4</span></p>")
                    .arg(c.author.toHtmlEscaped(), pal.text_muted.name(), state.toHtmlEscaped(),
                         short_date(c.created).toHtmlEscaped());
        if (!c.body.isEmpty())
        {
            QTextDocument doc;
            doc.setMarkdown(c.body);
            html += QStringLiteral("<div style=\"margin-left:8px\">%1</div>").arg(doc.toHtml());
        }
    }
    return html;
}

} // namespace

/**
 * @brief Details of one review, shown in its own content tab like the reference GHPRViewComponentFactory.
 */
class c_review_details_page : public QWidget
{
public:
    /**
     * @brief Creates the page.
     * @param github True for pull requests (texts).
     * @param parent Owning widget.
     */
    c_review_details_page(bool github, QWidget* parent) : QWidget(parent), m_github(github)
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 8, 12, 8);
        layout->setSpacing(6);
        title = new QLabel(this);
        title->setMinimumWidth(1);
        QFont title_font = title->font();
        if (title_font.pixelSize() > 0)
        {
            title_font.setPixelSize(title_font.pixelSize() + 3);
        }
        else
        {
            title_font.setPointSizeF(title_font.pointSizeF() + 2);
        }
        title_font.setBold(true);
        title->setFont(title_font);
        title->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(title);
        meta = new QLabel(this);
        meta->setWordWrap(true);
        meta->setTextInteractionFlags(Qt::TextBrowserInteraction);
        layout->addWidget(meta);
        description = new QTextBrowser(this);
        description->setOpenExternalLinks(true);
        description->setFrameShape(QFrame::NoFrame);
        description->setMaximumHeight(160);
        layout->addWidget(description);

        auto* actions = new QHBoxLayout;
        actions->setSpacing(6);
        merge = new QPushButton(tr("Merge\u2026"), this);
        merge->setDefault(true);
        ready = new QPushButton(tr("Ready for Review"), this);
        reopen = new QPushButton(tr("Reopen"), this);
        checkout = new QPushButton(tr("Checkout"), this);
        checkout->setToolTip(github ? tr("Fetch and checkout the pull request branch")
                                    : tr("Checkout review request branch"));
        for (QPushButton* b : { merge, ready, reopen, checkout })
        {
            b->setMinimumWidth(0);
            b->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
            actions->addWidget(b);
        }
        actions->addStretch(1);
        layout->addLayout(actions);

        auto* tabs = new QHBoxLayout;
        tabs->setSpacing(2);
        pages = new QStackedWidget(this);
        QList<c_flat_button*> buttons;
        for (const QString& text : { tr("Commits"), tr("Files"), tr("Comments") })
        {
            auto* button = new c_flat_button(e_icon::none, text, e_button_style::pill, this);
            button->setCheckable(true);
            tabs->addWidget(button);
            const int index = int(buttons.size());
            buttons << button;
            connect(button, &QAbstractButton::clicked, this,
                    [this, buttons, index]()
                    {
                        for (int i = 0; i < buttons.size(); ++i)
                        {
                            buttons[i]->setChecked(i == index);
                        }
                        pages->setCurrentIndex(index);
                    });
        }
        buttons.first()->setChecked(true);
        tabs->addStretch(1);
        layout->addLayout(tabs);
        auto make_tree = [this]()
        {
            auto* tree = new QTreeWidget(this);
            tree->setHeaderHidden(true);
            tree->setRootIsDecorated(false);
            tree->setColumnCount(2);
            tree->setFrameShape(QFrame::NoFrame);
            tree->header()->setStretchLastSection(false);
            tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
            tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            return tree;
        };
        commits = make_tree();
        files = make_tree();
        comments = new QTextBrowser(this);
        comments->setOpenExternalLinks(true);
        comments->setFrameShape(QFrame::NoFrame);
        pages->addWidget(commits);
        pages->addWidget(files);
        pages->addWidget(comments);
        layout->addWidget(pages, 1);
        on_theme_changed(this, [this]() { fill(details); });
    }

    /**
     * @brief Fills the page.
     * @param d Details.
     */
    void fill(const review_details_t& d)
    {
        details = d;
        const review_item_t& item = d.item;
        const palette_t& pal = get_palette();
        const QString text = QStringLiteral("%1  #%2").arg(item.title).arg(item.number);
        title->setText(text);
        title->setToolTip(text);
        title->setFixedHeight(QFontMetrics(title->font()).height() + 4);
        const QString state = item.draft ? tr("DRAFT") : item.state;
        meta->setText(QStringLiteral("<span style=\"color:%1\">%2 \u00B7 %3 \u2190 %4 \u00B7 %5</span><br>"
                                     "<a href=\"%6\" style=\"color:%7;text-decoration:none\">%8</a>")
                          .arg(pal.text_muted.name(), state.toHtmlEscaped(), item.base.toHtmlEscaped(),
                               item.head.toHtmlEscaped(),
                               tr("created %1, by %2").arg(short_date(item.created), item.author).toHtmlEscaped(),
                               item.url.toHtmlEscaped(), pal.link.name(),
                               m_github ? tr("View Pull Request in Browser") : tr("Open in Browser")));
        meta->setOpenExternalLinks(true);
        if (item.body.trimmed().isEmpty())
        {
            description->setHtml(QStringLiteral("<span style=\"color:%1\">%2</span>")
                                     .arg(pal.text_muted.name(), tr("No description provided")));
        }
        else
        {
            description->setMarkdown(item.body);
        }
        merge->setVisible(item.state == QLatin1String("OPEN") && !item.draft);
        ready->setVisible(item.state == QLatin1String("OPEN") && item.draft);
        reopen->setVisible(item.state == QLatin1String("CLOSED"));
        commits->clear();
        for (const review_commit_t& c : d.commits)
        {
            auto* row =
                new QTreeWidgetItem(commits, { c.headline, c.author + QStringLiteral("  ") + short_date(c.date) });
            row->setToolTip(0, c.oid);
            set_themed_foreground(row, 1, &palette_t::text_muted);
        }
        if (d.commits.empty())
        {
            auto* row = new QTreeWidgetItem(commits, { m_github ? tr("Pull request does not contain any commits")
                                                                : tr("Merge request does not contain any commits") });
            set_themed_foreground(row, 0, &palette_t::text_muted);
            row->setFlags(Qt::NoItemFlags);
        }
        files->clear();
        for (const review_file_t& f : d.files)
        {
            auto* row = new QTreeWidgetItem(
                files, { f.path, QStringLiteral("+%1 \u2212%2").arg(f.additions).arg(f.deletions) });
            row->setIcon(0, c_icon_painter::file_icon(f.path));
            row->setData(0, Qt::UserRole, f.path);
            set_themed_foreground(row, 1, &palette_t::text_muted);
        }
        if (d.files.empty())
        {
            auto* row = new QTreeWidgetItem(files, { m_github ? tr("Pull request does not contain any changes")
                                                              : tr("Merge request does not contain any changes") });
            set_themed_foreground(row, 0, &palette_t::text_muted);
            row->setFlags(Qt::NoItemFlags);
        }
        comments->setHtml(comments_html(d.comments, tr("No comments yet")));
    }

    QLabel* title = nullptr;             ///< Title and number.
    QLabel* meta = nullptr;              ///< State, branches, author, browser link.
    QTextBrowser* description = nullptr; ///< Description.
    QPushButton* merge = nullptr;        ///< Merge split button.
    QPushButton* checkout = nullptr;     ///< Checkout.
    QPushButton* ready = nullptr;        ///< "Ready for Review" for drafts.
    QPushButton* reopen = nullptr;       ///< "Reopen" for closed, unmerged reviews.
    QStackedWidget* pages = nullptr;     ///< Commits / Files / Comments.
    QTreeWidget* commits = nullptr;      ///< Commits.
    QTreeWidget* files = nullptr;        ///< Changed files.
    QTextBrowser* comments = nullptr;    ///< Comments and reviews.
    review_details_t details;            ///< Shown details.
    QString diff;                        ///< Diff (loaded on demand).
    int generation = 0;                  ///< Discards stale detail loads.

private:
    bool m_github; ///< True for pull requests.
};

c_review_view::c_review_view(e_review_host host, QWidget* parent)
    : QWidget(parent), m_service(new c_review_service(host, this))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    layout->addWidget(m_stack);
    m_stack->addWidget(build_login());
    m_stack->addWidget(build_list());

    m_tabs = new QTabBar(this);
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setTabsClosable(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->addTab(QString());
    m_tabs->setTabButton(0, QTabBar::RightSide, nullptr);
    m_tabs->setTabButton(0, QTabBar::LeftSide, nullptr);
    on_theme_changed(m_tabs,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 0px 4px 0px 8px; margin: 0px 2px;
                       border: 1px solid transparent; border-radius: 6px; height: 26px; max-width: 180px; }
        QTabBar::tab:selected { background: %2; border-color: %3; }
        QTabBar::tab:hover:!selected { background: %4; }
        QTabBar::close-button { image: url(:/icons/close_small%5.svg); subcontrol-position: right; margin-left: 4px; }
    )")
                                                   .arg(pal.text.name(), pal.tab_selected.name(),
                                                        pal.tab_selected_border.name(), css_colour(pal.button_hover),
                                                        pal.dark ? QString() : QStringLiteral("_light")));
                     });
    connect(m_tabs, &QTabBar::currentChanged, this, &c_review_view::sync_tab);
    connect(m_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                if (index <= 0)
                {
                    return;
                }
                auto* page = m_tabs->tabData(index).value<QWidget*>();
                m_tabs->removeTab(index);
                if (page)
                {
                    m_stack->removeWidget(page);
                    page->deleteLater();
                }
                sync_tab();
            });
}

void c_review_view::sync_tab()
{
    const int index = m_tabs->currentIndex();
    if (index <= 0)
    {
        m_stack->setCurrentIndex(m_logged_in ? 1 : 0);
        return;
    }
    if (QWidget* page = m_tabs->tabData(index).value<QWidget*>())
    {
        m_stack->setCurrentWidget(page);
    }
}

QString c_review_view::noun() const
{
    return m_service->host() == e_review_host::github ? tr("pull requests") : tr("merge requests");
}

QWidget* c_review_view::build_login()
{
    auto* page = new QWidget(this);
    auto* outer = new QVBoxLayout(page);
    outer->addStretch(1);
    auto* column = new QVBoxLayout;
    column->setSpacing(8);
    m_login_repo = new QLabel(page);
    m_login_repo->setAlignment(Qt::AlignCenter);
    column->addWidget(m_login_repo);
    const bool github = m_service->host() == e_review_host::github;
    auto add_button = [&](const QString& text, const QStringList& command, bool primary)
    {
        auto* button = new QPushButton(text, page);
        button->setDefault(primary);
        button->setMinimumWidth(220);
        column->addWidget(button, 0, Qt::AlignHCenter);
        connect(button, &QPushButton::clicked, this,
                [this, command]() { emit terminal_requested(command, command.mid(0, 3).join(QLatin1Char(' '))); });
        return button;
    };
    const QString cli = m_service->program();
    if (github)
    {
        add_button(tr("Log In via GitHub…"),
                   { cli, QStringLiteral("auth"), QStringLiteral("login"), QStringLiteral("--hostname"),
                     QStringLiteral("github.com"), QStringLiteral("--web") },
                   true);
        add_button(tr("Log In to GitHub Enterprise…"), { cli, QStringLiteral("auth"), QStringLiteral("login") }, false);
    }
    else
    {
        add_button(tr("Log In to gitlab.com…"),
                   { cli, QStringLiteral("auth"), QStringLiteral("login"), QStringLiteral("--hostname"),
                     QStringLiteral("gitlab.com") },
                   true);
        add_button(tr("Log In to Custom Server…"), { cli, QStringLiteral("auth"), QStringLiteral("login") }, false);
    }
    auto* token = new QLabel(page);
    token->setAlignment(Qt::AlignCenter);
    token->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    column->addWidget(token);
    connect(token, &QLabel::linkActivated, this,
            [this, cli, github]()
            {
                QStringList command = { cli, QStringLiteral("auth"), QStringLiteral("login") };
                command << (github ? QStringLiteral("--with-token") : QStringLiteral("--stdin"));
                emit terminal_requested(command, command.mid(0, 3).join(QLatin1Char(' ')));
            });
    m_login_hint = new QLabel(page);
    m_login_hint->setAlignment(Qt::AlignCenter);
    m_login_hint->setWordWrap(true);
    column->addSpacing(4);
    column->addWidget(m_login_hint);
    outer->addLayout(column);
    outer->addStretch(1);
    on_theme_changed(this,
                     [this, token]()
                     {
                         const palette_t& pal = get_palette();
                         token->setText(QStringLiteral("<a href=\"#\" style=\"color:%1;text-decoration:none\">%2</a>")
                                            .arg(pal.link.name(), tr("Log in with Token…")));
                         m_login_hint->setStyleSheet(QStringLiteral("color:%1").arg(pal.text_muted.name()));
                         m_login_repo->setStyleSheet(QStringLiteral("color:%1").arg(pal.text.name()));
                     });
    return page;
}

QWidget* c_review_view::build_list()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* bar = new QWidget(page);
    auto* bar_layout = new QHBoxLayout(bar);
    bar_layout->setContentsMargins(8, 4, 8, 4);
    bar_layout->setSpacing(4);
    m_search = new QLineEdit(bar);
    m_search->setClearButtonEnabled(true);
    m_search->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    m_search->setPlaceholderText(m_service->host() == e_review_host::github ? QStringLiteral("state:open") : QString());
    bar_layout->addWidget(m_search, 1);
    m_filter = new c_flat_button(e_icon::none, {}, e_button_style::ghost, bar);
    m_filter->set_svg(QStringLiteral("filter"));
    m_filter->setFixedSize(26, 26);
    m_filter->setToolTip(tr("Quick Filters"));
    bar_layout->addWidget(m_filter);
    layout->addWidget(bar);
    connect(m_search, &QLineEdit::returnPressed, this, &c_review_view::reload_list);
    connect(m_filter, &QAbstractButton::clicked, this,
            [this]()
            {
                const bool github = m_service->host() == e_review_host::github;
                QMenu menu(this);
                menu.addSection(tr("Quick Filters"));
                struct quick_t
                {
                    QString text;   ///< Menu text.
                    QString state;  ///< State filter.
                    QString search; ///< Search text.
                };
                const std::vector<quick_t> quick =
                    github ? std::vector<quick_t> { { tr("Open"), QStringLiteral("open"), {} },
                                                    { tr("Your pull requests"), QStringLiteral("open"),
                                                      QStringLiteral("author:@me") },
                                                    { tr("Assigned to you"), QStringLiteral("open"),
                                                      QStringLiteral("assignee:@me") },
                                                    { tr("Review requests"), QStringLiteral("open"),
                                                      QStringLiteral("review-requested:@me") } }
                           : std::vector<quick_t> { { tr("Open"), QStringLiteral("open"), {} },
                                                    { tr("Closed"), QStringLiteral("closed"), {} } };
                for (const quick_t& q : quick)
                {
                    QAction* action = menu.addAction(q.text);
                    action->setCheckable(true);
                    action->setChecked(m_state == q.state && m_search->text() == q.search);
                    connect(action, &QAction::triggered, this,
                            [this, q]()
                            {
                                m_state = q.state;
                                m_search->setText(q.search);
                                reload_list();
                            });
                }
                menu.addSeparator();
                QMenu* state = menu.addMenu(tr("State"));
                const std::pair<QString, QString> states[] = { { tr("Open"), QStringLiteral("open") },
                                                               { tr("Closed"), QStringLiteral("closed") },
                                                               { tr("Merged"), QStringLiteral("merged") },
                                                               { tr("All"), QStringLiteral("all") } };
                for (const auto& [text, value] : states)
                {
                    QAction* action = state->addAction(text);
                    action->setCheckable(true);
                    action->setChecked(m_state == value);
                    connect(action, &QAction::triggered, this,
                            [this, value]()
                            {
                                m_state = value;
                                reload_list();
                            });
                }
                menu.addSeparator();
                QAction* clear = menu.addAction(tr("Clear filters"));
                clear->setEnabled(m_filtered);
                connect(clear, &QAction::triggered, this,
                        [this]()
                        {
                            m_state = QStringLiteral("open");
                            m_search->clear();
                            reload_list();
                        });
                menu.exec(m_filter->mapToGlobal(QPoint(0, m_filter->height())));
            });

    auto* list = new c_status_list(page);
    m_list = list;
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setItemDelegate(new c_review_delegate(&m_items, m_list));
    m_list->setMouseTracking(true);
    m_list->viewport()->setCursor(Qt::ArrowCursor);
    layout->addWidget(m_list, 1);
    connect(m_list, &QListWidget::itemActivated, this,
            [this](QListWidgetItem* item)
            {
                const int i = item->data(k_index_role).toInt();
                if (i >= 0 && i < int(m_items.size()))
                {
                    open_details(m_items[i].number);
                }
            });
    connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) { emit m_list->itemActivated(item); });
    list->on_secondary = [this]()
    {
        m_state = QStringLiteral("open");
        m_search->clear();
        reload_list();
    };
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                QListWidgetItem* item = m_list->itemAt(pos);
                if (!item)
                {
                    return;
                }
                const review_item_t entry = m_items[item->data(k_index_role).toInt()];
                const bool github = m_service->host() == e_review_host::github;
                QMenu menu(this);
                menu.addAction(github ? tr("Show Pull Request in the Tool Window")
                                      : tr("Show Merge Request in Tool Window"),
                               this, [this, entry]() { open_details(entry.number); });
                menu.addAction(
                    tr("Checkout Branch"), this,
                    [this, entry]()
                    {
                        m_service->checkout(
                            entry.number, [this](const QString& error)
                            { emit notify(error.isEmpty() ? tr("Branch checked out") : error, !error.isEmpty()); });
                    });
                menu.addSeparator();
                menu.addAction(github ? tr("View Pull Request in Browser") : tr("Open in Browser"), this,
                               [entry]() { QDesktopServices::openUrl(QUrl(entry.url)); });
                menu.addAction(github ? tr("Copy Pull Request URL") : tr("Copy Link"), this,
                               [entry]() { QApplication::clipboard()->setText(entry.url); });
                menu.exec(m_list->viewport()->mapToGlobal(pos));
            });
    return page;
}

void c_review_view::set_project(const QString& root)
{
    m_service->set_project(root);
    const QString repo = m_service->repository();
    m_tabs->setTabText(
        0, repo.isEmpty() ? (m_service->host() == e_review_host::github ? tr("Pull Requests") : tr("Merge Requests"))
                          : repo.section(QLatin1Char('/'), -1));
    m_tabs->setTabToolTip(0, repo);
    while (m_tabs->count() > 1)
    {
        emit m_tabs->tabCloseRequested(m_tabs->count() - 1);
    }
    refresh();
}

void c_review_view::refresh()
{
    const int generation = ++m_generation;
    m_service->check_auth(
        [this, generation](e_review_auth auth)
        {
            if (generation != m_generation)
            {
                return;
            }
            if (auth != e_review_auth::logged_in)
            {
                show_login();
                if (auth == e_review_auth::cli_missing)
                {
                    m_login_hint->setText(m_service->host() == e_review_host::github
                                              ? tr("Install the GitHub CLI (gh) to log in.")
                                              : tr("Install the GitLab CLI (glab) to log in."));
                }
                return;
            }
            m_logged_in = true;
            sync_tab();
            reload_list();
        });
}

void c_review_view::show_login()
{
    const QString repo = m_service->repository();
    m_login_repo->setText(repo.isEmpty() ? QString() : repo);
    m_login_repo->setVisible(!repo.isEmpty());
    m_login_hint->clear();
    for (QPushButton* button : m_stack->widget(0)->findChildren<QPushButton*>())
    {
        button->setEnabled(true);
    }
    m_logged_in = false;
    m_tabs->setCurrentIndex(0);
    m_stack->setCurrentIndex(0);
}

void c_review_view::reload_list()
{
    const int generation = ++m_generation;
    m_filtered = m_state != QLatin1String("open") || !m_search->text().isEmpty();
    m_items.clear();
    m_empty_text = tr("Loading…");
    fill_list();
    m_service->load_list(m_state, m_search->text(),
                         [this, generation](std::vector<review_item_t> items, const QString& error)
                         {
                             if (generation != m_generation)
                             {
                                 return;
                             }
                             if (!error.isEmpty())
                             {
                                 m_empty_text = m_service->host() == e_review_host::github
                                                    ? tr("Can't load pull requests")
                                                    : tr("Failed to load merge requests.");
                                 emit notify(error, true);
                             }
                             else
                             {
                                 m_empty_text.clear();
                             }
                             m_items = std::move(items);
                             fill_list();
                         });
}

void c_review_view::show_items(const QString& repository, const std::vector<review_item_t>& items)
{
    m_items = items;
    m_empty_text.clear();
    m_logged_in = true;
    m_tabs->setTabText(0, repository.section(QLatin1Char('/'), -1));
    m_tabs->setCurrentIndex(0);
    m_stack->setCurrentIndex(1);
    fill_list();
}

void c_review_view::fill_list()
{
    auto* list = static_cast<c_status_list*>(m_list);
    list->clear();
    for (int i = 0; i < int(m_items.size()); ++i)
    {
        auto* item = new QListWidgetItem(list);
        item->setData(k_index_role, i);
        item->setToolTip(m_items[i].title);
    }
    const bool github = m_service->host() == e_review_host::github;
    const QString repo = m_service->repository();
    list->secondary.clear();
    if (!m_empty_text.isEmpty())
    {
        list->text = m_empty_text;
    }
    else if (m_filtered)
    {
        list->text = github ? tr("No pull requests matching filters") : tr("No merge requests matching filters.");
        list->secondary = tr("Clear filters");
    }
    else
    {
        list->text = (github ? tr("No pull requests in %1") : tr("No merge requests in %1")).arg(repo);
    }
    list->viewport()->update();
}

c_review_details_page* c_review_view::details_page(const review_item_t& item)
{
    for (int i = 1; i < m_tabs->count(); ++i)
    {
        if (m_tabs->tabToolTip(i).startsWith(QStringLiteral("#%1 ").arg(item.number)))
        {
            m_tabs->setCurrentIndex(i);
            return static_cast<c_review_details_page*>(m_tabs->tabData(i).value<QWidget*>());
        }
    }
    const bool github = m_service->host() == e_review_host::github;
    auto* page = new c_review_details_page(github, m_stack);
    m_stack->addWidget(page);
    connect(page->checkout, &QPushButton::clicked, this,
            [this, page]()
            {
                m_service->checkout(
                    page->details.item.number, [this](const QString& error)
                    { emit notify(error.isEmpty() ? tr("Branch checked out") : error, !error.isEmpty()); });
            });
    for (const auto& [button, action] : { std::pair<QPushButton*, QString> { page->ready, QStringLiteral("ready") },
                                          std::pair<QPushButton*, QString> { page->reopen, QStringLiteral("reopen") } })
    {
        connect(button, &QPushButton::clicked, this,
                [this, page, action = action]()
                {
                    m_service->set_state(page->details.item.number, action,
                                         [this, page](const QString& error)
                                         {
                                             emit notify(error.isEmpty() ? tr("Review updated") : error,
                                                         !error.isEmpty());
                                             if (error.isEmpty())
                                             {
                                                 open_details(page->details.item.number);
                                                 reload_list();
                                             }
                                         });
                });
    }
    connect(page->merge, &QPushButton::clicked, this,
            [this, page]()
            {
                QMenu menu(page);
                menu.addAction(tr("Merge\u2026"), this,
                               [this, page]() { merge_review(page->details.item, QStringLiteral("merge")); });
                menu.addAction(tr("Squash and Merge\u2026"), this,
                               [this, page]() { merge_review(page->details.item, QStringLiteral("squash")); });
                menu.addAction(tr("Rebase"), this,
                               [this, page]() { merge_review(page->details.item, QStringLiteral("rebase")); });
                menu.exec(page->merge->mapToGlobal(QPoint(0, page->merge->height())));
            });
    connect(page->files, &QTreeWidget::itemActivated, this,
            [this, page](QTreeWidgetItem* row)
            {
                const QString path = row->data(0, Qt::UserRole).toString();
                if (!path.isEmpty())
                {
                    show_file_diff(page, path);
                }
            });
    const QString tip = QStringLiteral("#%1 %2").arg(item.number).arg(item.title);
    const int index = m_tabs->addTab(QStringLiteral("#%1").arg(item.number));
    m_tabs->setTabToolTip(index, tip);
    m_tabs->setTabData(index, QVariant::fromValue<QWidget*>(page));
    m_tabs->setCurrentIndex(index);
    return page;
}

void c_review_view::open_details(int number)
{
    review_details_t initial;
    for (const review_item_t& item : m_items)
    {
        if (item.number == number)
        {
            initial.item = item;
        }
    }
    initial.item.number = number;
    c_review_details_page* page = details_page(initial.item);
    page->fill(initial);
    const int generation = ++page->generation;
    QPointer<c_review_details_page> guard(page);
    m_service->load_details(number,
                            [this, guard, generation](const review_details_t& details, const QString& error)
                            {
                                if (!guard || generation != guard->generation)
                                {
                                    return;
                                }
                                if (!error.isEmpty())
                                {
                                    emit notify(error, true);
                                    return;
                                }
                                guard->fill(details);
                            });
}

void c_review_view::show_details(const review_details_t& details)
{
    details_page(details.item)->fill(details);
}

void c_review_view::show_file_diff(c_review_details_page* page, const QString& path)
{
    QPointer<c_review_details_page> guard(page);
    auto show = [this, guard, path]()
    {
        for (const auto& [file, section] : c_review_service::split_diff(guard->diff))
        {
            if (file == path)
            {
                show_diff_dialog(this, path, section);
                return;
            }
        }
        emit notify(tr("No diff available for %1").arg(path), true);
    };
    if (!page->diff.isEmpty())
    {
        show();
        return;
    }
    m_service->load_diff(page->details.item.number,
                         [this, guard, show](const QString& diff, const QString& error)
                         {
                             if (!guard)
                             {
                                 return;
                             }
                             if (!error.isEmpty())
                             {
                                 emit notify(error, true);
                                 return;
                             }
                             guard->diff = diff;
                             show();
                         });
}

void c_review_view::merge_review(const review_item_t& item, const QString& method)
{
    if (item.number == 0)
    {
        return;
    }
    const bool github = m_service->host() == e_review_host::github;
    QDialog dialog(this);
    dialog.setWindowTitle(github ? tr("Merge pull request #%1").arg(item.number)
                                 : tr("Merge %1").arg(QLatin1Char('!') + QString::number(item.number)));
    auto* layout = new QVBoxLayout(&dialog);
    auto* description = new QLabel(tr("Merge changes from %1 into %2").arg(item.head, item.base), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);
    QCheckBox* squash = nullptr;
    QCheckBox* remove = nullptr;
    auto* message = new QPlainTextEdit(&dialog);
    if (method != QLatin1String("rebase"))
    {
        const bool squashing = method == QLatin1String("squash");
        layout->addWidget(new QLabel(squashing ? tr("Squash commit message:") : tr("Merge commit message:"), &dialog));
        message->setPlaceholderText(squashing ? tr("Leave empty to use the default squash commit message")
                                              : tr("Leave empty to use the default merge commit message"));
        message->setMinimumHeight(90);
        layout->addWidget(message);
    }
    else
    {
        message->hide();
    }
    remove = new QCheckBox(tr("Delete source branch"), &dialog);
    remove->setToolTip(tr("Delete the source branch %1 after merging").arg(item.head));
    layout->addWidget(remove);
    if (!github && method == QLatin1String("merge"))
    {
        squash = new QCheckBox(tr("Squash commits"), &dialog);
        squash->setToolTip(tr("Squash all commits into a single commit when merging"));
        layout->addWidget(squash);
    }
    auto* buttons = new QDialogButtonBox(&dialog);
    QPushButton* ok = buttons->addButton(method == QLatin1String("rebase")   ? tr("Rebase")
                                         : method == QLatin1String("squash") ? tr("Squash and Merge")
                                                                             : tr("Merge"),
                                         QDialogButtonBox::AcceptRole);
    ok->setDefault(true);
    buttons->addButton(QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    const QString effective = squash && squash->isChecked() ? QStringLiteral("squash") : method;
    m_service->merge(item.number, effective, message->toPlainText().trimmed(), remove->isChecked(),
                     [this](const QString& error)
                     {
                         emit notify(error.isEmpty() ? tr("Merged") : error, !error.isEmpty());
                         if (error.isEmpty())
                         {
                             reload_list();
                         }
                     });
}

} // namespace ts_ide
