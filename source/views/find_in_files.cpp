/**
 * @file views/find_in_files.cpp
 * @brief Implementation of c_find_in_files.
 */
#include "views/find_in_files.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/flat_button.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/// Maximum number of matches the popup collects (the reference stops the popup search at 1000 usages too).
constexpr int c_max_hits = 1000;

/**
 * @brief Directories the search never descends into.
 * @param name Directory name.
 * @return True if skipped.
 */
bool skip_directory(const QString& name)
{
    static const QStringList skipped = { QStringLiteral(".git"),   QStringLiteral("node_modules"),
                                         QStringLiteral(".idea"),  QStringLiteral("__pycache__"),
                                         QStringLiteral(".venv"),  QStringLiteral(".gradle"),
                                         QStringLiteral(".cache"), QStringLiteral("target") };
    return skipped.contains(name) || name.startsWith(QLatin1String("build")) ||
           name.startsWith(QLatin1String("cmake-build"));
}

/**
 * @brief Creates a toggle button of the search field (match case, words, regex).
 * @param text    Button text.
 * @param tooltip Reference tooltip.
 * @param parent  Parent.
 * @return Button.
 */
QToolButton* make_toggle(const QString& text, const QString& tooltip, QWidget* parent)
{
    auto* button = new QToolButton(parent);
    button->setText(text);
    button->setToolTip(tooltip);
    button->setCheckable(true);
    button->setAutoRaise(true);
    button->setFixedSize(26, 24);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

} // namespace

c_find_in_files::c_find_in_files(QWidget* parent) : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("find_in_files"));
    setAttribute(Qt::WA_DeleteOnClose, false);
    resize(860, 640);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(6);

    // Header: title, scope tabs, file mask.
    auto* header = new QHBoxLayout();
    m_title = new QLabel(tr("Find in Files"), this);
    QFont bold = m_title->font();
    bold.setBold(true);
    m_title->setFont(bold);
    header->addWidget(m_title);
    m_count = new QLabel(this);
    header->addWidget(m_count);
    header->addStretch(1);
    m_scopes = new QButtonGroup(this);
    const QStringList scopes = { tr("In Project"), tr("Directory"), tr("Open Files") };
    for (int i = 0; i < scopes.size(); ++i)
    {
        auto* tab = new c_flat_button(e_icon::none, scopes.at(i), e_button_style::pill, this);
        tab->setFixedHeight(26);
        tab->set_padding(8);
        m_scopes->addButton(tab, i);
        header->addWidget(tab);
    }
    m_scopes->button(0)->setChecked(true);
    m_mask_check = new QCheckBox(tr("File mask:"), this);
    header->addSpacing(8);
    header->addWidget(m_mask_check);
    m_mask = new QLineEdit(QStringLiteral("*.cpp, *.h"), this);
    m_mask->setFixedWidth(130);
    m_mask->setEnabled(false);
    header->addWidget(m_mask);
    root->addLayout(header);

    m_directory = new QLineEdit(this);
    m_directory->setPlaceholderText(tr("Directory"));
    m_directory->hide();
    root->addWidget(m_directory);

    // Search field with the match case / words / regex toggles at its right end.
    auto* query_row = new QHBoxLayout();
    m_query = new QLineEdit(this);
    m_query->setMinimumHeight(30);
    m_query->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    query_row->addWidget(m_query, 1);
    m_case = make_toggle(QStringLiteral("Cc"), tr("Match case"), this);
    m_words = make_toggle(QStringLiteral("W"), tr("Words"), this);
    m_regex = make_toggle(QStringLiteral(".*"), tr("Regex"), this);
    query_row->addWidget(m_case);
    query_row->addWidget(m_words);
    query_row->addWidget(m_regex);
    root->addLayout(query_row);

    m_replace_row = new QWidget(this);
    auto* replace_row = new QHBoxLayout(m_replace_row);
    replace_row->setContentsMargins(0, 0, 0, 0);
    m_replace = new QLineEdit(m_replace_row);
    m_replace->setMinimumHeight(30);
    m_replace->addAction(c_icon_painter::make_icon(e_icon::replace), QLineEdit::LeadingPosition);
    replace_row->addWidget(m_replace, 1);
    root->addWidget(m_replace_row);

    // Results above the preview, like the reference splitter.
    auto* splitter = new QSplitter(Qt::Vertical, this);
    m_results = new QTreeWidget(splitter);
    m_results->setRootIsDecorated(false);
    m_results->setHeaderHidden(true);
    m_results->setColumnCount(2);
    m_results->setUniformRowHeights(true);
    m_results->header()->setStretchLastSection(false);
    m_results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_results->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_results->setFrameShape(QFrame::NoFrame);
    auto* preview_box = new QWidget(splitter);
    auto* preview_layout = new QVBoxLayout(preview_box);
    preview_layout->setContentsMargins(0, 4, 0, 0);
    preview_layout->setSpacing(2);
    m_preview_path = new QLabel(preview_box);
    preview_layout->addWidget(m_preview_path);
    m_preview = new QPlainTextEdit(preview_box);
    m_preview->setReadOnly(true);
    m_preview->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_preview->setFont(editor_font());
    preview_layout->addWidget(m_preview, 1);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    auto* footer = new QHBoxLayout();
    footer->addStretch(1);
    m_replace_all = new QPushButton(tr("Replace All"), this);
    footer->addWidget(m_replace_all);
    root->addLayout(footer);

    on_theme_changed(this,
                     [this]()
                     {
                         const palette_t& pal = get_palette();
                         setStyleSheet(QStringLiteral("#find_in_files { background: %1; border: 1px solid %2; "
                                                      "border-radius: 10px; } QTreeWidget, QPlainTextEdit { "
                                                      "background: %3; }")
                                           .arg(pal.menu_bg.name(), pal.menu_border.name(), pal.editor_bg.name()));
                         m_count->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                         m_preview_path->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });

    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(200);
    connect(m_debounce, &QTimer::timeout, this, &c_find_in_files::update_results);
    for (QLineEdit* field : { m_query, m_mask, m_directory })
    {
        connect(field, &QLineEdit::textChanged, m_debounce, qOverload<>(&QTimer::start));
        field->installEventFilter(this);
    }
    m_replace->installEventFilter(this);
    for (QToolButton* toggle : { m_case, m_words, m_regex })
    {
        connect(toggle, &QToolButton::toggled, this, &c_find_in_files::update_results);
    }
    connect(m_mask_check, &QCheckBox::toggled, this,
            [this](bool on)
            {
                m_mask->setEnabled(on);
                update_results();
            });
    connect(m_scopes, &QButtonGroup::idClicked, this,
            [this](int id)
            {
                m_directory->setVisible(id == static_cast<int>(e_find_scope::directory));
                update_results();
            });
    connect(m_results, &QTreeWidget::currentItemChanged, this, &c_find_in_files::update_preview);
    connect(m_results, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                const int index = item->data(0, Qt::UserRole).toInt();
                if (index >= 0 && index < m_hits.size())
                {
                    hide();
                    emit open_requested(m_hits.at(index).path, m_hits.at(index).line, m_hits.at(index).column + 1);
                }
            });
    connect(m_replace_all, &QPushButton::clicked, this,
            [this]()
            {
                replace_all();
                update_results();
            });
}

void c_find_in_files::popup(const QString& root, bool replace, const QString& initial, const QStringList& open_files)
{
    m_root = root;
    m_open_files = open_files;
    if (m_directory->text().isEmpty())
    {
        m_directory->setText(root);
    }
    m_title->setText(replace ? tr("Replace in Files") : tr("Find in Files"));
    m_replace_row->setVisible(replace);
    m_replace_all->setVisible(replace);
    if (!initial.isEmpty() && !initial.contains(QChar::ParagraphSeparator))
    {
        m_query->setText(initial);
    }
    m_query->selectAll();
    QWidget* window = parentWidget()->window();
    move(window->mapToGlobal(QPoint((window->width() - width()) / 2, 100)));
    show();
    raise();
    m_query->setFocus();
    update_results();
}

void c_find_in_files::set_document_reader(std::function<bool(const QString&, QString&)> reader)
{
    m_reader = std::move(reader);
}

void c_find_in_files::set_document_writer(std::function<bool(const QString&, const QString&)> writer)
{
    m_writer = std::move(writer);
}

QRegularExpression c_find_in_files::pattern() const
{
    const QString query = m_query->text();
    if (query.isEmpty())
    {
        return QRegularExpression(QStringLiteral("(?!)"));
    }
    QString source = m_regex->isChecked() ? query : QRegularExpression::escape(query);
    if (m_words->isChecked())
    {
        source = QStringLiteral("\\b(?:%1)\\b").arg(source);
    }
    return QRegularExpression(source, m_case->isChecked() ? QRegularExpression::NoPatternOption
                                                          : QRegularExpression::CaseInsensitiveOption);
}

QStringList c_find_in_files::candidate_files() const
{
    QStringList files;
    const auto scope = static_cast<e_find_scope>(m_scopes->checkedId());
    if (scope == e_find_scope::open_files)
    {
        files = m_open_files;
    }
    else
    {
        QStringList pending = { scope == e_find_scope::directory ? m_directory->text() : m_root };
        while (!pending.isEmpty() && files.size() < 50000)
        {
            const QDir dir(pending.takeLast());
            if (dir.path().isEmpty())
            {
                continue;
            }
            for (const QFileInfo& info :
                 dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name))
            {
                if (info.isDir())
                {
                    if (!skip_directory(info.fileName()) && !info.isSymLink())
                    {
                        pending << info.absoluteFilePath();
                    }
                }
                else
                {
                    files << info.absoluteFilePath();
                }
            }
        }
    }
    if (!m_mask_check->isChecked() || m_mask->text().trimmed().isEmpty())
    {
        return files;
    }
    // The reference file mask: comma separated wildcards, "!" excludes.
    QList<QRegularExpression> include;
    QList<QRegularExpression> exclude;
    for (QString part : m_mask->text().split(QLatin1Char(','), Qt::SkipEmptyParts))
    {
        part = part.trimmed();
        const bool negative = part.startsWith(QLatin1Char('!'));
        const QRegularExpression wildcard(
            QRegularExpression::wildcardToRegularExpression(negative ? part.mid(1) : part),
            QRegularExpression::CaseInsensitiveOption);
        (negative ? exclude : include).append(wildcard);
    }
    QStringList filtered;
    for (const QString& path : files)
    {
        const QString name = QFileInfo(path).fileName();
        const auto matches = [&name](const QRegularExpression& re) { return re.match(name).hasMatch(); };
        if ((include.isEmpty() || std::any_of(include.begin(), include.end(), matches)) &&
            std::none_of(exclude.begin(), exclude.end(), matches))
        {
            filtered << path;
        }
    }
    return filtered;
}

QString c_find_in_files::read(const QString& path) const
{
    QString text;
    if (m_reader && m_reader(path, text))
    {
        return text;
    }
    QFile file(path);
    if (file.size() > 4 * 1024 * 1024 || !file.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    const QByteArray data = file.readAll();
    if (data.left(8000).contains('\0'))
    {
        return QString(); // Binary file.
    }
    return QString::fromUtf8(data);
}

QList<find_hit_t> c_find_in_files::search()
{
    QList<find_hit_t> hits;
    const QRegularExpression re = pattern();
    if (!re.isValid() || m_query->text().isEmpty())
    {
        return hits;
    }
    for (const QString& path : candidate_files())
    {
        const QString text = read(path);
        if (text.isEmpty())
        {
            continue;
        }
        const QStringList lines = text.split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size() && hits.size() < c_max_hits; ++i)
        {
            QRegularExpressionMatchIterator it = re.globalMatch(lines.at(i));
            while (it.hasNext() && hits.size() < c_max_hits)
            {
                const QRegularExpressionMatch match = it.next();
                if (match.capturedLength() == 0)
                {
                    continue;
                }
                hits.append(find_hit_t { path, i + 1, static_cast<int>(match.capturedStart()),
                                         static_cast<int>(match.capturedLength()), lines.at(i) });
            }
        }
        if (hits.size() >= c_max_hits)
        {
            break;
        }
    }
    return hits;
}

int c_find_in_files::replace_all()
{
    const QRegularExpression re = pattern();
    if (!re.isValid() || m_query->text().isEmpty())
    {
        return 0;
    }
    int count = 0;
    QStringList done;
    for (const find_hit_t& hit : search())
    {
        if (done.contains(hit.path))
        {
            continue;
        }
        done << hit.path;
        QString text = read(hit.path);
        const int before = static_cast<int>(text.count(re));
        // With Regex on, "$1" in the replacement refers to groups like the reference; otherwise it is literal.
        if (m_regex->isChecked())
        {
            QString replacement = m_replace->text();
            replacement.replace(QRegularExpression(QStringLiteral("\\$(\\d)")), QStringLiteral("\\\\1"));
            text.replace(re, replacement);
        }
        else
        {
            QString replacement = m_replace->text();
            replacement.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
            text.replace(re, replacement);
        }
        if (m_writer && m_writer(hit.path, text))
        {
            count += before;
            continue;
        }
        QSaveFile file(hit.path);
        if (file.open(QIODevice::WriteOnly))
        {
            file.write(text.toUtf8());
            if (file.commit())
            {
                count += before;
            }
        }
    }
    return count;
}

void c_find_in_files::update_results()
{
    m_hits = search();
    m_results->clear();
    QSet<QString> files;
    const QDir root(m_root);
    for (int i = 0; i < m_hits.size(); ++i)
    {
        const find_hit_t& hit = m_hits.at(i);
        files.insert(hit.path);
        auto* item = new QTreeWidgetItem(m_results);
        item->setText(0, hit.text.trimmed().left(160));
        item->setText(1, QStringLiteral("%1 %2").arg(QFileInfo(hit.path).fileName()).arg(hit.line));
        item->setToolTip(1, root.relativeFilePath(hit.path));
        item->setIcon(0, c_icon_painter::file_icon(QFileInfo(hit.path).fileName()));
        item->setData(0, Qt::UserRole, i);
        item->setForeground(1, get_palette().text_muted);
    }
    // "N matches in M files" (the reference shows "1000+" when the limit was hit).
    m_count->setText(m_query->text().isEmpty() ? QString()
                                               : tr("%1%2 matches in %3 files")
                                                     .arg(m_hits.size())
                                                     .arg(m_hits.size() >= c_max_hits ? QStringLiteral("+") : QString())
                                                     .arg(files.size()));
    if (m_results->topLevelItemCount() > 0)
    {
        m_results->setCurrentItem(m_results->topLevelItem(0));
    }
    else
    {
        m_preview->clear();
        m_preview_path->clear();
    }
}

void c_find_in_files::update_preview()
{
    QTreeWidgetItem* item = m_results->currentItem();
    const int index = item ? item->data(0, Qt::UserRole).toInt() : -1;
    if (index < 0 || index >= m_hits.size())
    {
        return;
    }
    const find_hit_t& hit = m_hits.at(index);
    if (m_preview->property("path").toString() != hit.path || m_preview->document()->isEmpty())
    {
        m_preview->setPlainText(read(hit.path));
        m_preview->setProperty("path", hit.path);
    }
    m_preview_path->setText(QDir(m_root).relativeFilePath(hit.path));
    // Highlight every match of the file and centre the current one.
    const QRegularExpression re = pattern();
    QList<QTextEdit::ExtraSelection> selections;
    QTextCharFormat format;
    format.setBackground(get_palette().search_bg);
    for (const find_hit_t& other : m_hits)
    {
        if (other.path != hit.path)
        {
            continue;
        }
        const QTextBlock block = m_preview->document()->findBlockByNumber(other.line - 1);
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(block);
        selection.cursor.setPosition(block.position() + other.column);
        selection.cursor.setPosition(block.position() + other.column + other.length, QTextCursor::KeepAnchor);
        selection.format = format;
        selections << selection;
    }
    m_preview->setExtraSelections(selections);
    QTextCursor cursor(m_preview->document()->findBlockByNumber(hit.line - 1));
    m_preview->setTextCursor(cursor);
    m_preview->centerCursor();
}

bool c_find_in_files::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress)
    {
        auto* key = static_cast<QKeyEvent*>(event);
        const int row = m_results->currentIndex().row();
        switch (key->key())
        {
        case Qt::Key_Down:
            if (row + 1 < m_results->topLevelItemCount())
            {
                m_results->setCurrentItem(m_results->topLevelItem(row + 1));
            }
            return true;
        case Qt::Key_Up:
            if (row > 0)
            {
                m_results->setCurrentItem(m_results->topLevelItem(row - 1));
            }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (QTreeWidgetItem* item = m_results->currentItem())
            {
                emit m_results->itemActivated(item, 0);
            }
            return true;
        case Qt::Key_Escape:
            hide();
            return true;
        default:
            break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace ts_ide
