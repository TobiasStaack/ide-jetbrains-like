/**
 * @file app/ide_view_run_tools.cpp
 * @brief c_ide_view Run, Build and Refactor actions of the reference: Debug…, Attach to Process, Open Core Dump,
 *        Show Execution Point, Rename File, Compile and Stop Background Processes.
 */
#include "app/ide_view.h"
#include "cmake/cmake_model.h"
#include "cmake/cmake_service.h"
#include "core/icon_painter.h"
#include "debug/debug_service.h"
#include "editor/code_editor.h"
#include "editor/editor_area.h"
#include "editor/reformat_runner.h"
#include "run/run_configuration.h"
#include "run/run_service.h"
#include "views/project_view.h"
#include "widgets/list_popup.h"

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

namespace ts_ide
{

namespace
{

/** @brief A local process offered by Attach to Process. */
struct local_process_t
{
    qint64 pid = 0;     ///< Process id.
    QString name;       ///< Executable name.
    QString executable; ///< Absolute executable path.
    QString command;    ///< Command line.
};

/**
 * @brief Lists the processes of the current user like the reference's LocalAttachHost.
 * @return Processes sorted by descending pid.
 */
std::vector<local_process_t> local_processes()
{
    std::vector<local_process_t> result;
    const qint64 self = QApplication::applicationPid();
    const uint uid = QFileInfo(QStringLiteral("/proc/self")).ownerId();
    for (const QString& entry : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
    {
        bool ok = false;
        const qint64 pid = entry.toLongLong(&ok);
        const QString dir = QStringLiteral("/proc/") + entry;
        if (!ok || pid == self || QFileInfo(dir).ownerId() != uid)
        {
            continue;
        }
        QFile cmdline(dir + QStringLiteral("/cmdline"));
        if (!cmdline.open(QIODevice::ReadOnly))
        {
            continue;
        }
        QByteArray raw = cmdline.readAll();
        if (raw.isEmpty())
        {
            continue;
        }
        raw.replace('\0', ' ');
        local_process_t process;
        process.pid = pid;
        process.command = QString::fromLocal8Bit(raw).trimmed();
        process.executable = QFileInfo(dir + QStringLiteral("/exe")).symLinkTarget();
        process.name = process.executable.isEmpty() ? process.command.section(QLatin1Char(' '), 0, 0)
                                                    : QFileInfo(process.executable).fileName();
        result.push_back(process);
    }
    std::sort(result.begin(), result.end(),
              [](const local_process_t& a, const local_process_t& b) { return a.pid > b.pid; });
    return result;
}

/**
 * @brief Adds a path field with a browse button to a form.
 * @param form   Form layout.
 * @param label  Row label.
 * @param parent Dialog.
 * @return The line edit.
 */
QLineEdit* add_path_row(QFormLayout* form, const QString& label, QDialog* parent)
{
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* edit = new QLineEdit(row);
    auto* browse = new QPushButton(QObject::tr("…"), row);
    layout->addWidget(edit, 1);
    layout->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, parent,
                     [edit, parent, label]()
                     {
                         const QString path = QFileDialog::getOpenFileName(parent, label, edit->text());
                         if (!path.isEmpty())
                         {
                             edit->setText(path);
                         }
                     });
    form->addRow(label, row);
    return edit;
}

} // namespace

QString c_ide_view::compile_command(const QString& file, QString& directory) const
{
    if (!m_cmake || !m_cmake->is_cmake_project() || !m_cmake->current_profile())
    {
        return QString();
    }
    QFile database(m_cmake->current_profile()->build_path(m_cmake->source_directory()) +
                   QStringLiteral("/compile_commands.json"));
    if (!database.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    const QString target = QFileInfo(file).canonicalFilePath();
    for (const QJsonValue& value : QJsonDocument::fromJson(database.readAll()).array())
    {
        const QJsonObject entry = value.toObject();
        directory = entry.value(QStringLiteral("directory")).toString();
        const QString source = QDir(directory).absoluteFilePath(entry.value(QStringLiteral("file")).toString());
        if (QFileInfo(source).canonicalFilePath() != target)
        {
            continue;
        }
        if (entry.contains(QStringLiteral("command")))
        {
            return entry.value(QStringLiteral("command")).toString();
        }
        QStringList arguments;
        for (const QJsonValue& argument : entry.value(QStringLiteral("arguments")).toArray())
        {
            QString text = argument.toString();
            text.replace(QLatin1Char('\''), QLatin1String("'\\''"));
            arguments << QLatin1Char('\'') + text + QLatin1Char('\'');
        }
        return arguments.join(QLatin1Char(' '));
    }
    directory.clear();
    return QString();
}

void c_ide_view::start_native_session(const QString& name, const QString& program, qint64 pid, const QString& core_file)
{
    debug_adapter_t adapter;
    QString error;
    if (!c_debug_service::find_adapter(QStringLiteral("native"), adapter, error))
    {
        notify(error, true);
        return;
    }
    if (!core_file.isEmpty() && adapter.id != QLatin1String("gdb"))
    {
        notify(tr("Core dump debugging is not supported"), true);
        return;
    }
    debug_launch_t launch;
    launch.name = name;
    launch.language = QStringLiteral("native");
    launch.program = program;
    launch.directory = program.isEmpty() ? m_root : QFileInfo(program).absolutePath();
    launch.pid = pid;
    launch.core_file = core_file;
    c_debug_service::instance()->start_session(launch, adapter);
}

bool c_ide_view::handle_run_tool_action(const QString& id)
{
    if (id == QLatin1String("run.debug_choose"))
    {
        std::vector<list_popup_item_t> items;
        for (const run_configuration_t& c : m_configs.configurations())
        {
            list_popup_item_t item;
            item.text = c.name;
            item.icon = c_icon_painter::svg_icon(run_configuration_t::type_icon(c.type));
            const QString name = c.name;
            item.on_triggered = [this, name]()
            {
                m_configs.set_selected(name);
                publish_selection();
                handle_action(QStringLiteral("run.debug"));
            };
            items.push_back(item);
        }
        if (!(m_cmake && m_cmake->is_cmake_project()) && m_editors->current_editor() &&
            !c_run_configuration_store::for_file(m_editors->current_editor()->file_path(), m_root).name.isEmpty())
        {
            list_popup_item_t item;
            item.text = tr("Current File");
            item.on_triggered = [this]()
            {
                m_configs.set_selected(QString());
                publish_selection();
                handle_action(QStringLiteral("run.debug"));
            };
            items.push_back(item);
        }
        items.push_back(list_popup_item_t::make_separator());
        list_popup_item_t edit;
        edit.text = tr("Edit Configurations…");
        edit.on_triggered = [this]() { edit_configurations(); };
        items.push_back(edit);
        auto* popup = new c_list_popup(tr("Debug"), std::move(items), true, this);
        popup->set_min_width(270);
        popup->show_at(mapToGlobal(QPoint(width() / 2 - 135, height() / 4)));
        return true;
    }
    if (id == QLatin1String("run.attach"))
    {
        std::vector<list_popup_item_t> items;
        list_popup_item_t header = list_popup_item_t::make_separator();
        header.separator_text = tr("Native");
        items.push_back(header);
        for (const local_process_t& process : local_processes())
        {
            list_popup_item_t item;
            item.text = QStringLiteral("%1 %2").arg(process.pid).arg(process.name);
            item.hint = process.command;
            const local_process_t chosen = process;
            item.on_triggered = [this, chosen]()
            {
                start_native_session(QStringLiteral("%1 %2").arg(chosen.pid).arg(chosen.name), chosen.executable,
                                     chosen.pid, QString());
            };
            items.push_back(item);
        }
        auto* popup = new c_list_popup(tr("Attach to Process"), std::move(items), false, this);
        popup->set_min_width(400);
        popup->show_at(mapToGlobal(QPoint(width() / 2 - 200, height() / 4)));
        return true;
    }
    if (id == QLatin1String("run.core_dump"))
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Open Core Dump"));
        auto* layout = new QVBoxLayout(&dialog);
        auto* form = new QFormLayout();
        QLineEdit* core = add_path_row(form, tr("Core file:"), &dialog);
        QLineEdit* exe = add_path_row(form, tr("Exe file:"), &dialog);
        layout->addLayout(form);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        const auto validate = [core, exe, buttons]()
        {
            buttons->button(QDialogButtonBox::Ok)
                ->setEnabled(QFileInfo(core->text()).isFile() && QFileInfo(exe->text()).isFile());
        };
        connect(core, &QLineEdit::textChanged, &dialog, validate);
        connect(exe, &QLineEdit::textChanged, &dialog, validate);
        validate();
        dialog.resize(560, dialog.sizeHint().height());
        if (dialog.exec() == QDialog::Accepted)
        {
            start_native_session(QFileInfo(core->text()).fileName(), exe->text(), 0, core->text());
        }
        return true;
    }
    if (id == QLatin1String("debug.show_execution_point"))
    {
        QString file;
        int line = 0;
        if (c_debug_service::instance()->execution_point(file, line) && QFileInfo::exists(file))
        {
            open_file(file, line, 1);
        }
        return true;
    }
    if (id == QLatin1String("refactor.rename_file"))
    {
        c_code_editor* editor = m_editors->current_editor();
        if (!editor || editor->file_path().isEmpty())
        {
            return true;
        }
        const QString from = editor->file_path();
        const QFileInfo info(from);
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Rename"));
        auto* layout = new QVBoxLayout(&dialog);
        layout->addWidget(new QLabel(tr("Rename file '%1' to:").arg(info.fileName()), &dialog));
        auto* name = new QLineEdit(info.fileName(), &dialog);
        name->setSelection(0, info.completeBaseName().size());
        layout->addWidget(name);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Refactor"));
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(name, &QLineEdit::textChanged, &dialog,
                [name, buttons, info]()
                {
                    const QString text = name->text().trimmed();
                    buttons->button(QDialogButtonBox::Ok)
                        ->setEnabled(!text.isEmpty() && !text.contains(QLatin1Char('/')) &&
                                     (text == info.fileName() || !info.dir().exists(text)));
                });
        dialog.resize(420, dialog.sizeHint().height());
        if (dialog.exec() != QDialog::Accepted || name->text().trimmed() == info.fileName())
        {
            return true;
        }
        const QString to = info.dir().absoluteFilePath(name->text().trimmed());
        if (!QDir().rename(from, to))
        {
            QMessageBox::warning(this, tr("Rename"), tr("Cannot rename '%1'").arg(info.fileName()));
            return true;
        }
        emit m_tree->paths_moved({ { from, to } });
        return true;
    }
    if (id == QLatin1String("build.compile_file"))
    {
        c_code_editor* editor = m_editors->current_editor();
        if (!editor)
        {
            return true;
        }
        QString directory;
        const QString command = compile_command(editor->file_path(), directory);
        const QString file = QFileInfo(editor->file_path()).fileName();
        if (command.isEmpty())
        {
            notify(tr("Cannot compile file '%1'. Cannot find build rules for this file").arg(file), true);
            return true;
        }
        save_all();
        m_runner->execute(tr("Build"), command, directory);
        return true;
    }
    if (id == QLatin1String("run.stop_background"))
    {
        std::vector<std::pair<QString, std::function<void()>>> tasks;
        if (m_reformat)
        {
            QPointer<c_reformat_runner> runner = m_reformat;
            tasks.emplace_back(tr("Reformatting Code"),
                               [runner]()
                               {
                                   if (runner)
                                   {
                                       runner->cancel();
                                   }
                               });
        }
        if (m_cmake && m_cmake->is_configuring())
        {
            tasks.emplace_back(tr("Reloading CMake project"), [this]() { m_cmake->stop(); });
        }
        for (c_run_session* session : m_runner->sessions())
        {
            if (session->is_running())
            {
                QPointer<c_run_session> guard = session;
                tasks.emplace_back(session->title(),
                                   [guard]()
                                   {
                                       if (guard)
                                       {
                                           guard->stop();
                                       }
                                   });
            }
        }
        if (tasks.size() == 1)
        {
            tasks.front().second();
            return true;
        }
        std::vector<list_popup_item_t> items;
        for (const auto& task : tasks)
        {
            list_popup_item_t item;
            item.text = task.first;
            item.on_triggered = task.second;
            items.push_back(item);
        }
        if (!items.empty())
        {
            auto* popup = new c_list_popup(tr("Stop Background Process"), std::move(items), false, this);
            popup->show_at(mapToGlobal(QPoint(width() / 2 - 135, height() / 4)));
        }
        return true;
    }
    return false;
}

} // namespace ts_ide
