/**
 * @file dialogs/new_cpp_dialogs.cpp
 * @brief Implementation of the C/C++ "New" dialogs and CMakeLists.txt target editing.
 */
#include "dialogs/new_cpp_dialogs.h"
#include "dialogs/cpp_settings_pages.h"
#include "editor/editor_options.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QTextStream>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Directories never scanned for CMakeLists.txt (build trees, VCS, dependencies).
 */
bool skipped_directory(const QString& name)
{
    return name.startsWith(QLatin1String("cmake-build-")) || name == QLatin1String("build") ||
           name == QLatin1String(".git") || name == QLatin1String("_deps") || name == QLatin1String("node_modules") ||
           name == QLatin1String(".tside") || name == QLatin1String(".idea") || name.startsWith(QLatin1Char('.'));
}

/**
 * @brief Collects CMakeLists.txt files below a directory.
 */
void collect_cmake_files(const QString& directory, QStringList& out, int depth = 0)
{
    const QDir dir(directory);
    if (dir.exists(QStringLiteral("CMakeLists.txt")))
    {
        out << dir.filePath(QStringLiteral("CMakeLists.txt"));
    }
    if (depth > 8)
    {
        return;
    }
    for (const QFileInfo& child : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    {
        if (!child.isSymLink() && !skipped_directory(child.fileName()))
        {
            collect_cmake_files(child.absoluteFilePath(), out, depth + 1);
        }
    }
}

/**
 * @brief Include guard name like the reference: <PROJECT>_<FILE>_<EXT>.
 */
QString include_guard(const QString& project_root, const QString& file)
{
    // Settings > C/C++ > Code Generation > Header guard pattern (reference default ${PROJECT_NAME}_${FILE_NAME}_${EXT}).
    QString guard = cpp_codegen_t::load().guard_pattern;
    if (guard.trimmed().isEmpty())
    {
        guard = QStringLiteral("${PROJECT_NAME}_${FILE_NAME}_${EXT}");
    }
    guard.replace(QStringLiteral("${PROJECT_NAME}"), QFileInfo(project_root).fileName());
    guard.replace(QStringLiteral("${FILE_NAME}"), QFileInfo(file).completeBaseName());
    guard.replace(QStringLiteral("${EXT}"), QFileInfo(file).suffix());
    guard = guard.toUpper();
    guard.replace(QRegularExpression(QStringLiteral("[^A-Z0-9]")), QStringLiteral("_"));
    return guard;
}

bool write_file(const QString& path, const QString& text, QString& error)
{
    if (QFileInfo::exists(path))
    {
        error = QObject::tr("File %1 already exists").arg(QFileInfo(path).fileName());
        return false;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        error = QObject::tr("Cannot create %1").arg(path);
        return false;
    }
    file.write(text.toUtf8());
    return true;
}


} // namespace

std::vector<cmake_declared_target_t> cmake_declared_targets(const QString& project_root)
{
    std::vector<cmake_declared_target_t> targets;
    if (project_root.isEmpty())
    {
        return targets;
    }
    QStringList files;
    collect_cmake_files(project_root, files);
    static const QRegularExpression call(QStringLiteral(R"(\badd_(executable|library)\s*\(\s*([A-Za-z0-9_.+\-${}]+))"),
                                         QRegularExpression::CaseInsensitiveOption);
    for (const QString& path : files)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            continue;
        }
        QString text = QString::fromUtf8(file.readAll());
        text.remove(QRegularExpression(QStringLiteral("#[^\n]*")));
        auto it = call.globalMatch(text);
        while (it.hasNext())
        {
            const auto m = it.next();
            cmake_declared_target_t target;
            target.name = m.captured(2);
            target.cmake_file = path;
            target.library = m.captured(1).compare(QLatin1String("library"), Qt::CaseInsensitive) == 0;
            if (!target.name.startsWith(QLatin1String("${")))
            {
                targets.push_back(target);
            }
        }
    }
    return targets;
}

bool cmake_add_sources(const cmake_declared_target_t& target, const QStringList& files)
{
    QFile file(target.cmake_file);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return false;
    }
    QString text = QString::fromUtf8(file.readAll());
    file.close();
    const QRegularExpression call(
        QStringLiteral(R"(\badd_(?:executable|library)\s*\(\s*%1(?=[\s)]))").arg(QRegularExpression::escape(target.name)),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = call.match(text);
    if (!m.hasMatch())
    {
        return false;
    }
    // Find the closing parenthesis of the call (nested generator expressions allowed).
    qsizetype pos = text.indexOf(QLatin1Char('('), m.capturedStart());
    int depth = 0;
    qsizetype close = -1;
    for (qsizetype i = pos; i < text.size(); ++i)
    {
        if (text[i] == QLatin1Char('('))
        {
            ++depth;
        }
        else if (text[i] == QLatin1Char(')') && --depth == 0)
        {
            close = i;
            break;
        }
    }
    if (close < 0)
    {
        return false;
    }
    const QDir base = QFileInfo(target.cmake_file).absoluteDir();
    QString insert;
    const QString existing = text.mid(pos, close - pos);
    const bool multiline = existing.contains(QLatin1Char('\n'));
    for (const QString& path : files)
    {
        const QString rel = base.relativeFilePath(path);
        if (existing.contains(rel))
        {
            continue;
        }
        insert += multiline ? QStringLiteral("\n        ") + rel : QStringLiteral(" ") + rel;
    }
    if (insert.isEmpty())
    {
        return false;
    }
    // Keep a trailing newline before ')' on multi-line calls.
    qsizetype at = close;
    while (multiline && at > pos && text[at - 1].isSpace())
    {
        --at;
    }
    text.insert(at, insert);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
    {
        return false;
    }
    file.write(text.toUtf8());
    return true;
}

c_new_cpp_dialog::c_new_cpp_dialog(e_new_cpp_kind kind, const QString& directory, const QString& project_root,
                                   QWidget* parent)
    : QDialog(parent), m_kind(kind), m_directory(directory), m_root(project_root),
      m_targets(cmake_declared_targets(project_root))
{
    setWindowTitle(kind == e_new_cpp_kind::cpp_class     ? tr("Create New C++ Class")
                   : kind == e_new_cpp_kind::source_file ? tr("New C/C++ Source File")
                                                         : tr("New C/C++ Header File"));
    setMinimumWidth(460);
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft);
    layout->addLayout(form);

    m_name = new QLineEdit(this);
    form->addRow(tr("&Name:"), m_name);

    m_type = new QComboBox(this);
    if (kind == e_new_cpp_kind::cpp_class)
    {
        m_file_base = new QLineEdit(this);
        form->addRow(tr("&Filename base:"), m_file_base);
        m_namespace = new QLineEdit(this);
        form->addRow(tr("Namespace:"), m_namespace);
        m_type->addItems({ QStringLiteral(".cpp/.h"), QStringLiteral(".cc/.hh"), QStringLiteral(".cpp/.hpp"),
                           QStringLiteral(".cxx/.hxx"), QStringLiteral(".c++/.h++") });
        form->addRow(tr("File &type:"), m_type);
        m_header_only = new QCheckBox(tr("Create header &only"), this);
        form->addRow(QString(), m_header_only);
        connect(m_name, &QLineEdit::textChanged, this,
                [this](const QString& text)
                {
                    if (!m_file_base_edited)
                    {
                        m_file_base->setText(text);
                    }
                });
        connect(m_file_base, &QLineEdit::textEdited, this, [this]() { m_file_base_edited = true; });
        connect(m_header_only, &QCheckBox::toggled, this, &c_new_cpp_dialog::validate);
        connect(m_file_base, &QLineEdit::textChanged, this, &c_new_cpp_dialog::validate);
    }
    else if (kind == e_new_cpp_kind::source_file)
    {
        m_type->addItems({ QStringLiteral(".cpp"), QStringLiteral(".c"), QStringLiteral(".cc"), QStringLiteral(".cxx"),
                           QStringLiteral(".c++"), QStringLiteral(".cu") });
        form->addRow(tr("File &type:"), m_type);
        m_with_header = new QCheckBox(tr("Create an associated &header"), this);
        form->addRow(QString(), m_with_header);
        connect(m_with_header, &QCheckBox::toggled, this, &c_new_cpp_dialog::validate);
    }
    else
    {
        m_type->addItems({ QStringLiteral(".h"), QStringLiteral(".hpp"), QStringLiteral(".hh"),
                           QStringLiteral(".hxx"), QStringLiteral(".h++"), QStringLiteral(".cuh") });
        form->addRow(tr("File &type:"), m_type);
    }

    m_add_to_targets = new QCheckBox(tr("&Add to targets"), this);
    m_target_list = new QListWidget(this);
    m_target_list->setMaximumHeight(120);
    for (const cmake_declared_target_t& target : m_targets)
    {
        auto* item = new QListWidgetItem(target.name, m_target_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        // reference pre-selects the target whose CMakeLists.txt is closest above the directory.
        const QString dir = QFileInfo(target.cmake_file).absolutePath();
        const bool near = directory == dir || directory.startsWith(dir + QLatin1Char('/'));
        item->setCheckState(near && m_targets.size() == 1 ? Qt::Checked : Qt::Unchecked);
    }
    if (m_targets.size() > 1)
    {
        // Pre-check the first target declared in the nearest CMakeLists.txt.
        int best = -1;
        qsizetype best_len = -1;
        for (int i = 0; i < static_cast<int>(m_targets.size()); ++i)
        {
            const QString dir = QFileInfo(m_targets[i].cmake_file).absolutePath();
            if ((directory == dir || directory.startsWith(dir + QLatin1Char('/'))) && dir.size() > best_len)
            {
                best = i;
                best_len = dir.size();
            }
        }
        if (best >= 0)
        {
            m_target_list->item(best)->setCheckState(Qt::Checked);
        }
    }
    m_add_to_targets->setChecked(kind != e_new_cpp_kind::header_file && !m_targets.empty());
    m_add_to_targets->setEnabled(!m_targets.empty());
    m_target_list->setEnabled(m_add_to_targets->isChecked());
    connect(m_add_to_targets, &QCheckBox::toggled, m_target_list, &QWidget::setEnabled);
    layout->addWidget(m_add_to_targets);
    layout->addWidget(m_target_list);
    if (m_targets.empty())
    {
        m_target_list->hide();
    }

    m_error = new QLabel(this);
    m_error->setStyleSheet(QStringLiteral("color: #e06c6c;"));
    layout->addWidget(m_error);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_name, &QLineEdit::textChanged, this, &c_new_cpp_dialog::validate);
    connect(m_type, &QComboBox::currentIndexChanged, this, &c_new_cpp_dialog::validate);
    validate();
    m_name->setFocus();
}

QStringList c_new_cpp_dialog::planned_files() const
{
    const QDir dir(m_directory);
    QStringList files;
    const QString type = m_type->currentText();
    if (m_kind == e_new_cpp_kind::cpp_class)
    {
        const QString base = m_file_base->text().trimmed();
        if (base.isEmpty())
        {
            return files;
        }
        files << dir.filePath(base + type.section(QLatin1Char('/'), 1, 1));
        if (!m_header_only->isChecked())
        {
            files << dir.filePath(base + type.section(QLatin1Char('/'), 0, 0));
        }
        return files;
    }
    QString name = m_name->text().trimmed();
    if (name.isEmpty())
    {
        return files;
    }
    // A typed extension wins over the combo, like in reference.
    const bool has_ext = !QFileInfo(name).suffix().isEmpty();
    files << dir.filePath(has_ext ? name : name + type);
    if (m_kind == e_new_cpp_kind::source_file && m_with_header->isChecked())
    {
        files << dir.filePath(QFileInfo(name).completeBaseName() + (type == QLatin1String(".c") ? QStringLiteral(".h")
                                                                     : type == QLatin1String(".cc")
                                                                         ? QStringLiteral(".hh")
                                                                         : QStringLiteral(".h")));
    }
    return files;
}

void c_new_cpp_dialog::validate()
{
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    QString error;
    const QString name = m_name->text().trimmed();
    if (name.isEmpty())
    {
        error = QString();
    }
    else if (m_kind == e_new_cpp_kind::cpp_class && !identifier.match(name).hasMatch())
    {
        error = tr("'%1' is not a valid C++ identifier").arg(name);
    }
    else
    {
        for (const QString& file : planned_files())
        {
            if (QFileInfo::exists(file))
            {
                error = tr("File %1 already exists").arg(QFileInfo(file).fileName());
                break;
            }
        }
    }
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
    m_ok->setEnabled(!name.isEmpty() && error.isEmpty());
}

QStringList c_new_cpp_dialog::create_files(QString& error) const
{
    const QStringList files = planned_files();
    if (files.isEmpty())
    {
        error = tr("Name is empty");
        return {};
    }
    // Contents come from Settings › Editor › File and Code Templates.
    if (m_kind == e_new_cpp_kind::cpp_class)
    {
        const QString name = m_name->text().trimmed();
        const QString ns = m_namespace->text().trimmed();
        const QString header = files.first();
        QMap<QString, QString> vars;
        vars.insert(QStringLiteral("NAME"), name);
        vars.insert(QStringLiteral("INCLUDE_GUARD"), include_guard(m_root, header));
        vars.insert(QStringLiteral("HEADER_FILENAME"), QFileInfo(header).fileName());
        vars.insert(QStringLiteral("NAMESPACES_OPEN"), ns.isEmpty() ? QString() : QStringLiteral("namespace %1 {\n").arg(ns));
        vars.insert(QStringLiteral("NAMESPACES_CLOSE"), ns.isEmpty() ? QString() : QStringLiteral("} // %1").arg(ns));
        if (!write_file(header, file_templates::render(QStringLiteral("C++ Class Header"), vars), error))
        {
            return {};
        }
        if (files.size() > 1 &&
            !write_file(files[1], file_templates::render(QStringLiteral("C++ Class"), vars), error))
        {
            return {};
        }
    }
    else
    {
        for (const QString& file : files)
        {
            const QString suffix = QFileInfo(file).suffix().toLower();
            const bool is_header = suffix.startsWith(QLatin1Char('h')) || suffix == QLatin1String("cuh");
            QMap<QString, QString> vars;
            vars.insert(QStringLiteral("NAME"), QFileInfo(file).completeBaseName());
            vars.insert(QStringLiteral("INCLUDE_GUARD"), include_guard(m_root, file));
            if (!is_header && files.size() > 1)
            {
                vars.insert(QStringLiteral("HEADER_FILENAME"), QFileInfo(files[1]).fileName());
            }
            const QString body = file_templates::render(is_header ? QStringLiteral("C Header File")
                                                                  : QStringLiteral("C Source File"),
                                                        vars);
            if (!write_file(file, body, error))
            {
                return {};
            }
        }
    }

    if (m_add_to_targets->isChecked())
    {
        for (int i = 0; i < m_target_list->count(); ++i)
        {
            if (m_target_list->item(i)->checkState() == Qt::Checked)
            {
                cmake_add_sources(m_targets[static_cast<size_t>(i)], files);
            }
        }
    }
    return files;
}

} // namespace ts_ide
