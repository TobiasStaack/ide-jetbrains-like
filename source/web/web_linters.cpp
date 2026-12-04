/**
 * @file web/web_linters.cpp
 * @brief Implementation of the ESLint, Prettier and Stylelint integration.
 */
#include "web/web_linters.h"

#include "editor/code_editor.h"
#include "editor/editor_area.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBlock>

#include <memory>

namespace ts_ide
{

namespace
{

/** @brief Settings store. */
QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

/** @brief Static data of a tool: package, binary, settings scope, default "Run for files" glob. */
struct linter_info_t
{
    QString name;    ///< Display name.
    QString package; ///< npm package.
    QString scope;   ///< Settings group.
    QString files;   ///< Default "Run for files".
};

/**
 * @brief Returns the data of a tool.
 * @param linter Tool.
 * @return Data.
 */
linter_info_t info(e_web_linter linter)
{
    switch (linter)
    {
    case e_web_linter::eslint:
        return { QStringLiteral("ESLint"), QStringLiteral("eslint"), QStringLiteral("ide/eslint"),
                 QStringLiteral("**/*.{js,ts,jsx,tsx,cjs,cts,mjs,mts,html,vue}") };
    case e_web_linter::prettier:
        return { QStringLiteral("Prettier"), QStringLiteral("prettier"), QStringLiteral("ide/prettier"),
                 QStringLiteral("**/*.{js,ts,jsx,tsx,cjs,cts,mjs,mts,json,vue,astro}") };
    case e_web_linter::stylelint:
        break;
    }
    return { QStringLiteral("Stylelint"), QStringLiteral("stylelint"), QStringLiteral("ide/stylelint"),
             QStringLiteral("**/*.{css,less,scss,sass,html,vue}") };
}

/**
 * @brief Starts a process and calls back with its standard output when it finishes.
 * @param program   Executable.
 * @param arguments Arguments.
 * @param directory Working directory.
 * @param input     Standard input (empty = none).
 * @param done      Callback (exit code, standard output, standard error).
 * @param parent    Owner.
 */
void run(const QString& program, const QStringList& arguments, const QString& directory, const QByteArray& input,
         std::function<void(int, const QByteArray&, const QByteArray&)> done, QObject* parent)
{
    auto* process = new QProcess(parent);
    process->setWorkingDirectory(directory);
    QObject::connect(process, &QProcess::finished, process,
                     [process, done](int code, QProcess::ExitStatus)
                     {
                         done(code, process->readAllStandardOutput(), process->readAllStandardError());
                         process->deleteLater();
                     });
    QObject::connect(process, &QProcess::errorOccurred, process,
                     [process, done](QProcess::ProcessError error)
                     {
                         if (error == QProcess::FailedToStart)
                         {
                             done(-1, {}, process->errorString().toUtf8());
                             process->deleteLater();
                         }
                     });
    process->start(program, arguments);
    if (!input.isNull())
    {
        process->write(input);
    }
    process->closeWriteChannel();
}

} // namespace

c_web_linters::c_web_linters(c_editor_area* editors, notify_fn notify, QObject* parent)
    : QObject(parent), m_editors(editors), m_notify(std::move(notify))
{
    connect(editors, &c_editor_area::file_saved, this, &c_web_linters::file_saved);
    connect(editors, &c_editor_area::current_editor_changed, this,
            [this](c_code_editor* editor)
            {
                if (editor)
                {
                    inspect(editor->file_path());
                }
            });
}

QString c_web_linters::glob_to_regex(const QString& glob)
{
    QString pattern;
    int braces = 0;
    for (int i = 0; i < glob.size(); ++i)
    {
        const QChar ch = glob.at(i);
        if (ch == QLatin1Char('*'))
        {
            if (i + 1 < glob.size() && glob.at(i + 1) == QLatin1Char('*'))
            {
                // "**/" matches any number of folders, including none.
                ++i;
                if (i + 1 < glob.size() && glob.at(i + 1) == QLatin1Char('/'))
                {
                    ++i;
                    pattern += QStringLiteral("(?:.*/)?");
                }
                else
                {
                    pattern += QStringLiteral(".*");
                }
            }
            else
            {
                pattern += QStringLiteral("[^/]*");
            }
        }
        else if (ch == QLatin1Char('?'))
        {
            pattern += QStringLiteral("[^/]");
        }
        else if (ch == QLatin1Char('{'))
        {
            ++braces;
            pattern += QStringLiteral("(?:");
        }
        else if (ch == QLatin1Char('}') && braces > 0)
        {
            --braces;
            pattern += QLatin1Char(')');
        }
        else if (ch == QLatin1Char(',') && braces > 0)
        {
            pattern += QLatin1Char('|');
        }
        else
        {
            pattern += QRegularExpression::escape(QString(ch));
        }
    }
    return QStringLiteral("^") + pattern + QStringLiteral("$");
}

bool c_web_linters::applies(e_web_linter linter, const QString& path)
{
    const linter_info_t i = info(linter);
    QSettings s = store();
    const bool enabled = linter == e_web_linter::stylelint
                             ? s.value(i.scope + QStringLiteral("/enable"), false).toBool()
                             : s.value(i.scope + QStringLiteral("/mode"), 0).toInt() != 0;
    if (!enabled || path.isEmpty())
    {
        return false;
    }
    QString files = s.value(i.scope + QStringLiteral("/files")).toString().trimmed();
    if (files.isEmpty())
    {
        files = i.files;
    }
    const QRegularExpression glob(glob_to_regex(files));
    return glob.match(QDir::fromNativeSeparators(path)).hasMatch() || glob.match(QFileInfo(path).fileName()).hasMatch();
}

QString c_web_linters::executable(e_web_linter linter, const QString& path)
{
    const QString binary = info(linter).package;
    QDir dir = QFileInfo(path).absoluteDir();
    do
    {
        const QString candidate = dir.filePath(QStringLiteral("node_modules/.bin/") + binary);
        if (QFileInfo(candidate).isExecutable())
        {
            return candidate;
        }
    } while (dir.cdUp());
    return QStandardPaths::findExecutable(binary);
}

void c_web_linters::report_missing(e_web_linter linter)
{
    if (m_reported.contains(static_cast<int>(linter)))
    {
        return;
    }
    m_reported.insert(static_cast<int>(linter));
    const linter_info_t i = info(linter);
    // JavaScriptBundle "javascript.linter.error.package.not.installed".
    m_notify(QStringLiteral("%1: ").arg(i.name) + tr("Install the '%1' package").arg(i.package), true);
}

void c_web_linters::reformat_with_prettier(c_code_editor* editor)
{
    if (!editor)
    {
        return;
    }
    const QString path = editor->file_path();
    const QString prettier = executable(e_web_linter::prettier, path);
    if (prettier.isEmpty())
    {
        m_reported.remove(static_cast<int>(e_web_linter::prettier));
        report_missing(e_web_linter::prettier);
        return;
    }
    QPointer<c_code_editor> guard(editor);
    const QString original = editor->toPlainText();
    run(
        prettier, { QStringLiteral("--stdin-filepath"), path }, QFileInfo(path).absolutePath(), original.toUtf8(),
        [this, guard, original](int code, const QByteArray& out, const QByteArray& err)
        {
            if (!guard)
            {
                return;
            }
            if (code != 0)
            {
                m_notify(QStringLiteral("Prettier: ") + QString::fromUtf8(err).trimmed(), true);
                return;
            }
            const QString formatted = QString::fromUtf8(out);
            if (formatted == original || guard->toPlainText() != original)
            {
                return;
            }
            const QTextBlock last = guard->document()->lastBlock();
            guard->apply_text_edits({ { 0, 0, last.blockNumber(), static_cast<int>(last.text().size()), formatted } });
        },
        this);
}

void c_web_linters::apply_diagnostics(const QString& path, const QString& source, const QByteArray& output)
{
    std::vector<diagnostic_t> found;
    const QJsonArray files = QJsonDocument::fromJson(output).array();
    for (const QJsonValue& file : files)
    {
        const QJsonObject object = file.toObject();
        // ESLint: messages[] with severity 1 / 2; Stylelint: warnings[] with severity "warning" / "error".
        const bool eslint = object.contains(QStringLiteral("messages"));
        const QJsonArray entries =
            object.value(eslint ? QStringLiteral("messages") : QStringLiteral("warnings")).toArray();
        for (const QJsonValue& entry : entries)
        {
            const QJsonObject e = entry.toObject();
            diagnostic_t d;
            d.line = qMax(0, e.value(QStringLiteral("line")).toInt(1) - 1);
            d.column = qMax(0, e.value(QStringLiteral("column")).toInt(1) - 1);
            d.end_line =
                e.contains(QStringLiteral("endLine")) ? e.value(QStringLiteral("endLine")).toInt() - 1 : d.line;
            d.end_column = e.contains(QStringLiteral("endColumn")) ? e.value(QStringLiteral("endColumn")).toInt() - 1
                                                                   : d.column + 1;
            const bool error = eslint ? e.value(QStringLiteral("severity")).toInt() >= 2
                                      : e.value(QStringLiteral("severity")).toString() == QLatin1String("error");
            d.severity = error ? 1 : 2;
            const QString rule = e.value(QStringLiteral("ruleId")).toString(e.value(QStringLiteral("rule")).toString());
            QString text = e.value(eslint ? QStringLiteral("message") : QStringLiteral("text")).toString();
            // The reference prefixes the message with the tool name: "ESLint: Unexpected var (no-var)".
            d.message = (eslint ? QStringLiteral("ESLint: ") : QStringLiteral("Stylelint: ")) + text;
            if (eslint && !rule.isEmpty())
            {
                d.message += QStringLiteral(" (") + rule + QLatin1Char(')');
            }
            d.source = source;
            found.push_back(d);
        }
    }
    for (c_code_editor* editor : m_editors->editors())
    {
        if (editor->file_path() != path)
        {
            continue;
        }
        std::vector<diagnostic_t> merged;
        for (const diagnostic_t& d : editor->diagnostics())
        {
            if (d.source != source)
            {
                merged.push_back(d);
            }
        }
        merged.insert(merged.end(), found.begin(), found.end());
        editor->set_diagnostics(merged);
    }
}

void c_web_linters::inspect(const QString& path)
{
    const QString directory = QFileInfo(path).absolutePath();
    if (applies(e_web_linter::eslint, path))
    {
        const QString eslint = executable(e_web_linter::eslint, path);
        if (eslint.isEmpty())
        {
            report_missing(e_web_linter::eslint);
        }
        else
        {
            run(
                eslint, { QStringLiteral("--format"), QStringLiteral("json"), QStringLiteral("--no-color"), path },
                directory, QByteArray(), [this, path](int, const QByteArray& out, const QByteArray&)
                { apply_diagnostics(path, QStringLiteral("eslint"), out); }, this);
        }
    }
    if (applies(e_web_linter::stylelint, path))
    {
        const QString stylelint = executable(e_web_linter::stylelint, path);
        if (stylelint.isEmpty())
        {
            report_missing(e_web_linter::stylelint);
        }
        else
        {
            run(
                stylelint, { QStringLiteral("--formatter"), QStringLiteral("json"), path }, directory, QByteArray(),
                [this, path](int, const QByteArray& out, const QByteArray& err)
                {
                    // Stylelint 16 writes the report to standard error when problems were found.
                    apply_diagnostics(path, QStringLiteral("stylelint"), out.trimmed().isEmpty() ? err : out);
                },
                this);
        }
    }
}

void c_web_linters::file_saved(const QString& path)
{
    if (m_fixing.contains(path))
    {
        return;
    }
    // Collect the enabled on-save steps in the reference order: ESLint fix, Prettier, Stylelint fix.
    QSettings s = store();
    QList<QPair<QString, QStringList>> steps;
    const auto add = [&](e_web_linter linter, const QString& key, const QStringList& arguments)
    {
        if (!s.value(info(linter).scope + QLatin1Char('/') + key, false).toBool() || !applies(linter, path))
        {
            return;
        }
        const QString program = executable(linter, path);
        if (program.isEmpty())
        {
            report_missing(linter);
            return;
        }
        steps.append({ program, arguments });
    };
    add(e_web_linter::eslint, QStringLiteral("fix_on_save"), { QStringLiteral("--fix"), path });
    add(e_web_linter::prettier, QStringLiteral("on_save"), { QStringLiteral("--write"), path });
    add(e_web_linter::stylelint, QStringLiteral("fix_on_save"), { QStringLiteral("--fix"), path });
    if (steps.isEmpty())
    {
        inspect(path);
        return;
    }
    m_fixing.insert(path);
    auto next = std::make_shared<std::function<void(int)>>();
    // The callbacks own the chain; the chain itself only refers to it weakly so that it is freed at the end.
    std::weak_ptr<std::function<void(int)>> weak = next;
    *next = [this, steps, path, weak](int index)
    {
        if (index >= steps.size())
        {
            m_fixing.remove(path);
            m_editors->reload_from_disk();
            inspect(path);
            return;
        }
        run(
            steps.at(index).first, steps.at(index).second, QFileInfo(path).absolutePath(), QByteArray(),
            [chain = weak.lock(), index](int, const QByteArray&, const QByteArray&) { (*chain)(index + 1); }, this);
    };
    (*next)(0);
}

} // namespace ts_ide
