/**
 * @file views/typescript_view.cpp
 * @brief Implementation of c_typescript_view.
 */
#include "views/typescript_view.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "widgets/flat_button.h"
#include "widgets/tool_window.h"

#include <QDir>
#include <QFileInfo>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <map>

namespace ts_ide
{

namespace
{

constexpr int k_line_role = Qt::UserRole + 1;   ///< 1-based line.
constexpr int k_column_role = Qt::UserRole + 2; ///< 1-based column.
constexpr int k_file_role = Qt::UserRole + 3;   ///< Absolute file.

/**
 * @brief Tree that paints a status text while it has no items.
 */
class c_status_tree : public QTreeWidget
{
public:
    using QTreeWidget::QTreeWidget;

    QString status; ///< Text shown while empty.

protected:
    /**
     * @brief Paints the items or the status text.
     * @param event Paint event.
     */
    void paintEvent(QPaintEvent* event) override
    {
        QTreeWidget::paintEvent(event);
        if (topLevelItemCount() > 0)
        {
            return;
        }
        QPainter painter(viewport());
        painter.setPen(get_palette().text_muted);
        painter.drawText(viewport()->rect().adjusted(16, 0, -16, 0), Qt::AlignCenter | Qt::TextWordWrap, status);
    }
};

} // namespace

c_typescript_view::c_typescript_view(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tree = new c_status_tree(this);
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(16);
    layout->addWidget(m_tree);
    connect(m_tree, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                const QString file = item->data(0, k_file_role).toString();
                if (!file.isEmpty())
                {
                    emit location_activated(file, item->data(0, k_line_role).toInt(),
                                            item->data(0, k_column_role).toInt());
                }
            });
    m_status = tr("Press Compile to check the project with tsc");
    rebuild();
}

c_typescript_view::~c_typescript_view()
{
    if (m_process)
    {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

bool c_typescript_view::applies(const QString& root)
{
    return !root.isEmpty() && QFileInfo::exists(QDir(root).filePath(QStringLiteral("tsconfig.json")));
}

std::vector<ts_error_t> c_typescript_view::parse(const QString& output, const QString& root)
{
    // "src/a.ts(3,7): error TS2322: Type 'string' is not assignable to type 'number'."; continuation lines are
    // indented and belong to the previous message.
    static const QRegularExpression c_line(
        QStringLiteral("^(.+?)\\((\\d+),(\\d+)\\): (error|warning) (TS\\d+): (.*)$"));
    std::vector<ts_error_t> errors;
    const QDir dir(root);
    for (const QString& line : output.split(QLatin1Char('\n')))
    {
        const QString trimmed = line.trimmed();
        if (const QRegularExpressionMatch match = c_line.match(trimmed); match.hasMatch())
        {
            ts_error_t error;
            error.file = QDir::cleanPath(dir.absoluteFilePath(match.captured(1)));
            error.line = match.captured(2).toInt();
            error.column = match.captured(3).toInt();
            error.warning = match.captured(4) == QLatin1String("warning");
            error.code = match.captured(5);
            error.message = match.captured(6);
            errors.push_back(error);
        }
        else if (!errors.empty() && line.startsWith(QLatin1String("  ")) && !trimmed.isEmpty())
        {
            errors.back().message += QLatin1Char(' ') + trimmed;
        }
    }
    return errors;
}

void c_typescript_view::set_project(const QString& root)
{
    if (m_process)
    {
        m_process->kill();
    }
    m_root = root;
    m_errors.clear();
    m_status = tr("Press Compile to check the project with tsc");
    rebuild();
}

void c_typescript_view::set_current_file(const QString& path)
{
    m_current_file = path;
    if (!m_project_scope)
    {
        rebuild();
    }
}

void c_typescript_view::set_project_scope(bool project)
{
    m_project_scope = project;
    rebuild();
}

void c_typescript_view::set_errors(const std::vector<ts_error_t>& errors)
{
    m_errors = errors;
    m_status = tr("No errors found");
    rebuild();
}

void c_typescript_view::install_actions(c_tool_window* window)
{
    // TypeScriptCompilerBundle "typescript.compiler.action.compile.all" with the compileTypeScript icon.
    c_flat_button* compile_button =
        window->add_action(e_icon::none, tr("Compile All"), QString(), tr("Compile all project files"));
    compile_button->set_svg(QStringLiteral("compile_typescript"));
    connect(compile_button, &QAbstractButton::clicked, this, &c_typescript_view::compile);
    connect(window->add_action(e_icon::expand_all, tr("Expand All")), &QAbstractButton::clicked, m_tree,
            &QTreeWidget::expandAll);
    connect(window->add_action(e_icon::collapse_all, tr("Collapse All")), &QAbstractButton::clicked, m_tree,
            &QTreeWidget::collapseAll);
}

void c_typescript_view::compile()
{
    if (!applies(m_root))
    {
        return;
    }
    if (m_process)
    {
        m_process->kill();
    }
    auto* process = new QProcess(this);
    m_process = process;
    process->setWorkingDirectory(m_root);
    process->setProcessChannelMode(QProcess::MergedChannels);
    // The project's own compiler first; "npx --no-install" never downloads one.
    const QString local = QDir(m_root).filePath(QStringLiteral("node_modules/.bin/tsc"));
    const QString program = QFileInfo(local).isExecutable() ? local : QStringLiteral("npx");
    QStringList arguments;
    if (program == QLatin1String("npx"))
    {
        arguments << QStringLiteral("--no-install") << QStringLiteral("tsc");
    }
    arguments << QStringLiteral("--noEmit") << QStringLiteral("--pretty") << QStringLiteral("false")
              << QStringLiteral("-p") << QStringLiteral("tsconfig.json");
    m_status = tr("Compiling…");
    m_errors.clear();
    rebuild();
    connect(process, &QProcess::finished, this,
            [this, process](int code, QProcess::ExitStatus)
            {
                process->deleteLater();
                if (process != m_process)
                {
                    return;
                }
                const QString output = QString::fromUtf8(process->readAll());
                m_errors = parse(output, m_root);
                if (m_errors.empty() && code != 0)
                {
                    const QString last = output.trimmed().section(QLatin1Char('\n'), -1).trimmed();
                    m_status = last.isEmpty() ? tr("tsc failed with exit code %1").arg(code) : last;
                }
                else
                {
                    m_status = tr("No errors found");
                }
                rebuild();
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error)
            {
                if (error == QProcess::FailedToStart && process == m_process)
                {
                    m_status = tr("TypeScript compiler not found. Install Node.js and run \"npm install typescript\".");
                    rebuild();
                    process->deleteLater();
                }
            });
    process->start(program, arguments);
}

void c_typescript_view::rebuild()
{
    m_tree->clear();
    std::map<QString, std::vector<const ts_error_t*>> by_file;
    for (const ts_error_t& error : m_errors)
    {
        if (m_project_scope || error.file == m_current_file)
        {
            by_file[error.file].push_back(&error);
        }
    }
    QString status = m_status;
    if (!m_project_scope && m_current_file.isEmpty())
    {
        status = tr("No file is open");
    }
    static_cast<c_status_tree*>(m_tree)->status = status;
    const QDir dir(m_root);
    for (const auto& [file, errors] : by_file)
    {
        const QString name = QFileInfo(file).fileName();
        auto* node = new QTreeWidgetItem(m_tree);
        node->setText(0, QStringLiteral("%1  %2").arg(name, tr("%n error(s)", nullptr, int(errors.size()))));
        node->setToolTip(0, dir.relativeFilePath(file));
        node->setIcon(0, c_icon_painter::file_icon(name));
        for (const ts_error_t* error : errors)
        {
            auto* item = new QTreeWidgetItem(node);
            item->setText(0, QStringLiteral("%1 (%2:%3)").arg(error->message).arg(error->line).arg(error->column));
            item->setToolTip(0, QStringLiteral("%1: %2").arg(error->code, error->message));
            item->setIcon(0, c_icon_painter::make_icon(error->warning ? e_icon::warning : e_icon::error));
            item->setData(0, k_file_role, error->file);
            item->setData(0, k_line_role, error->line);
            item->setData(0, k_column_role, error->column);
        }
        node->setExpanded(true);
    }
    m_tree->viewport()->update();
}

} // namespace ts_ide
