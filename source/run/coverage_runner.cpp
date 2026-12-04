/**
 * @file run/coverage_runner.cpp
 * @brief Implementation of c_coverage_runner and the coverage report parsers.
 */
#include "run/coverage_runner.h"
#include "cmake/cmake_model.h"
#include "cmake/cmake_service.h"
#include "run/run_service.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>

namespace ts_ide
{

namespace
{

/**
 * @brief Accumulated counters of one line while merging several gcov documents.
 */
struct line_acc_t
{
    qint64 count = 0; ///< Execution count (summed).
    int branches = 0; ///< Branch count (maximum of the documents).
    int taken = 0;    ///< Taken branches (maximum of the documents).
};

/**
 * @brief Returns whether a source file belongs to the report.
 * @param path   Absolute path.
 * @param root   Project root.
 * @param ignore Build directory.
 * @return True to keep it.
 */
bool keep_file(const QString& path, const QString& root, const QString& ignore)
{
    if (root.isEmpty() || !path.startsWith(root + QLatin1Char('/')))
    {
        return false;
    }
    return ignore.isEmpty() || !path.startsWith(ignore + QLatin1Char('/'));
}

/**
 * @brief Runs a process synchronously (worker thread) and returns its standard output.
 * @param program   Program.
 * @param arguments Arguments.
 * @param directory Working directory.
 * @param ok        Receives whether it exited with 0.
 * @return Standard output.
 */
QByteArray run_tool(const QString& program, const QStringList& arguments, const QString& directory, bool* ok = nullptr)
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(program, arguments);
    const bool finished = process.waitForFinished(10 * 60 * 1000);
    if (ok)
    {
        *ok = finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
    return process.readAllStandardOutput();
}

/**
 * @brief Returns the first program of a list that is installed.
 * @param names Candidate names.
 * @return Absolute path or empty.
 */
QString find_program(const QStringList& names)
{
    for (const QString& name : names)
    {
        const QString path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty())
        {
            return path;
        }
    }
    return QString();
}

/**
 * @brief Sorts files by path.
 * @param files Files.
 */
void sort_files(std::vector<coverage_file_t>& files)
{
    std::sort(files.begin(), files.end(),
              [](const coverage_file_t& a, const coverage_file_t& b) { return a.path < b.path; });
}

} // namespace

int coverage_file_t::lines_covered() const
{
    return static_cast<int>(std::count_if(lines.begin(), lines.end(),
                                          [](e_line_coverage state) { return state != e_line_coverage::none; }));
}

std::vector<coverage_file_t> parse_gcov_json(const QByteArray& json, const QString& root, const QString& ignore)
{
    QHash<QString, QMap<int, line_acc_t>> merged;
    for (const QByteArray& document : json.split('\n'))
    {
        if (document.trimmed().isEmpty())
        {
            continue;
        }
        const QJsonObject top = QJsonDocument::fromJson(document).object();
        const QString cwd = top.value("current_working_directory").toString();
        for (const QJsonValue& f : top.value("files").toArray())
        {
            const QJsonObject file = f.toObject();
            QString path = file.value("file").toString();
            if (QFileInfo(path).isRelative())
            {
                path = QDir(cwd).absoluteFilePath(path);
            }
            path = QDir::cleanPath(path);
            if (!keep_file(path, root, ignore))
            {
                continue;
            }
            QMap<int, line_acc_t>& lines = merged[path];
            // A line appears once per function instance (templates, inline functions); sum per document first.
            QMap<int, line_acc_t> local;
            for (const QJsonValue& l : file.value("lines").toArray())
            {
                const QJsonObject line = l.toObject();
                line_acc_t& acc = local[line.value("line_number").toInt()];
                acc.count += line.value("count").toInteger();
                const QJsonArray branches = line.value("branches").toArray();
                int taken = 0;
                // Exception edges are left out (like gcovr by default), and only blocks with two or more remaining
                // outgoing edges are real branches; a single edge is the fall-through after a call.
                QHash<int, QList<qint64>> edges;
                for (const QJsonValue& b : branches)
                {
                    const QJsonObject edge = b.toObject();
                    if (!edge.value("throw").toBool())
                    {
                        edges[edge.value("source_block_id").toInt()] << edge.value("count").toInteger();
                    }
                }
                int counted = 0;
                for (const QList<qint64>& block : std::as_const(edges))
                {
                    if (block.size() < 2)
                    {
                        continue;
                    }
                    counted += static_cast<int>(block.size());
                    taken +=
                        static_cast<int>(std::count_if(block.begin(), block.end(), [](qint64 c) { return c > 0; }));
                }
                acc.branches += counted;
                acc.taken += taken;
            }
            for (auto it = local.cbegin(); it != local.cend(); ++it)
            {
                line_acc_t& acc = lines[it.key()];
                acc.count += it->count;
                acc.branches = std::max(acc.branches, it->branches);
                acc.taken = std::max(acc.taken, it->taken);
            }
        }
    }
    std::vector<coverage_file_t> result;
    for (auto it = merged.cbegin(); it != merged.cend(); ++it)
    {
        coverage_file_t file;
        file.path = it.key();
        for (auto line = it->cbegin(); line != it->cend(); ++line)
        {
            e_line_coverage state = e_line_coverage::none;
            if (line->count > 0)
            {
                state = line->taken < line->branches ? e_line_coverage::partial : e_line_coverage::full;
            }
            file.lines.insert(line.key(), state);
            file.branches_total += line->branches;
            file.branches_covered += line->taken;
        }
        result.push_back(std::move(file));
    }
    sort_files(result);
    return result;
}

std::vector<coverage_file_t> parse_llvm_cov_json(const QByteArray& json, const QString& root, const QString& ignore)
{
    std::vector<coverage_file_t> result;
    const QJsonArray data = QJsonDocument::fromJson(json).object().value("data").toArray();
    if (data.isEmpty())
    {
        return result;
    }
    for (const QJsonValue& f : data.first().toObject().value("files").toArray())
    {
        const QJsonObject file = f.toObject();
        coverage_file_t out;
        out.path = QDir::cleanPath(file.value("filename").toString());
        if (!keep_file(out.path, root, ignore))
        {
            continue;
        }
        // Segments are [line, col, count, has_count, is_region_entry, is_gap]. A line is executable if a counted
        // region starts on it or a counted region spans it; it is partial if one of its region starts was not
        // executed while another part of it was (the LineCoverageStats algorithm of llvm-cov).
        const QJsonArray segments = file.value("segments").toArray();
        QJsonArray wrapped;
        int index = 0;
        const int last_line = segments.isEmpty() ? 0 : segments.last().toArray().at(0).toInt();
        for (int line = 1; line <= last_line; ++line)
        {
            QList<QJsonArray> starts;
            while (index < segments.size() && segments.at(index).toArray().at(0).toInt() == line)
            {
                starts << segments.at(index).toArray();
                ++index;
            }
            bool counted = false;
            qint64 max_count = 0;
            bool zero_entry = false;
            if (!wrapped.isEmpty() && wrapped.at(3).toBool())
            {
                counted = true;
                max_count = wrapped.at(2).toInteger();
            }
            for (const QJsonArray& s : std::as_const(starts))
            {
                if (s.at(3).toBool() && s.at(4).toBool() && !s.at(5).toBool())
                {
                    counted = true;
                    max_count = std::max(max_count, s.at(2).toInteger());
                    zero_entry = zero_entry || s.at(2).toInteger() == 0;
                }
            }
            if (!starts.isEmpty())
            {
                wrapped = starts.last();
            }
            if (!counted)
            {
                continue;
            }
            out.lines.insert(line, max_count == 0 ? e_line_coverage::none
                                   : zero_entry   ? e_line_coverage::partial
                                                  : e_line_coverage::full);
        }
        const QJsonObject branches = file.value("summary").toObject().value("branches").toObject();
        out.branches_total = branches.value("count").toInt();
        out.branches_covered = branches.value("covered").toInt();
        // Lines with a partially taken branch are partial.
        for (const QJsonValue& b : file.value("branches").toArray())
        {
            const QJsonArray branch = b.toArray();
            const int line = branch.at(0).toInt();
            const bool partial = (branch.at(4).toInteger() == 0) != (branch.at(5).toInteger() == 0);
            if (partial && out.lines.value(line, e_line_coverage::none) == e_line_coverage::full)
            {
                out.lines[line] = e_line_coverage::partial;
            }
        }
        result.push_back(std::move(out));
    }
    sort_files(result);
    return result;
}

std::vector<coverage_file_t> parse_coverage_py_json(const QByteArray& json, const QString& root)
{
    std::vector<coverage_file_t> result;
    const QJsonObject files = QJsonDocument::fromJson(json).object().value("files").toObject();
    for (auto it = files.begin(); it != files.end(); ++it)
    {
        coverage_file_t out;
        out.path = QDir::cleanPath(QDir(root).absoluteFilePath(it.key()));
        const QJsonObject file = it.value().toObject();
        for (const QJsonValue& v : file.value("executed_lines").toArray())
        {
            out.lines.insert(v.toInt(), e_line_coverage::full);
        }
        for (const QJsonValue& v : file.value("missing_lines").toArray())
        {
            out.lines.insert(v.toInt(), e_line_coverage::none);
        }
        // "missing_branches" holds [from, to] pairs: the source line of each one is only partially covered.
        for (const QJsonValue& v : file.value("missing_branches").toArray())
        {
            const int line = v.toArray().at(0).toInt();
            if (out.lines.value(line, e_line_coverage::none) == e_line_coverage::full)
            {
                out.lines[line] = e_line_coverage::partial;
            }
        }
        const QJsonObject summary = file.value("summary").toObject();
        out.branches_total = summary.value("num_branches").toInt();
        out.branches_covered = summary.value("covered_branches").toInt();
        result.push_back(std::move(out));
    }
    sort_files(result);
    return result;
}

std::vector<coverage_file_t> parse_lcov(const QByteArray& text, const QString& root)
{
    std::vector<coverage_file_t> result;
    coverage_file_t current;
    QMap<int, qint64> hits;
    QMap<int, QPair<int, int>> branches; // Line -> (total, taken).
    for (const QByteArray& raw : text.split('\n'))
    {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(QLatin1String("SF:")))
        {
            current = coverage_file_t();
            current.path = QDir::cleanPath(QDir(root).absoluteFilePath(line.mid(3)));
            hits.clear();
            branches.clear();
        }
        else if (line.startsWith(QLatin1String("DA:")))
        {
            const QStringList parts = line.mid(3).split(QLatin1Char(','));
            if (parts.size() >= 2)
            {
                hits[parts[0].toInt()] += parts[1].toLongLong();
            }
        }
        else if (line.startsWith(QLatin1String("BRDA:")))
        {
            // BRDA:<line>,<block>,<branch>,<taken or ->.
            const QStringList parts = line.mid(5).split(QLatin1Char(','));
            if (parts.size() >= 4)
            {
                QPair<int, int>& b = branches[parts[0].toInt()];
                ++b.first;
                b.second += parts[3] != QLatin1String("-") && parts[3].toLongLong() > 0 ? 1 : 0;
            }
        }
        else if (line == QLatin1String("end_of_record") && !current.path.isEmpty())
        {
            for (auto it = hits.cbegin(); it != hits.cend(); ++it)
            {
                const QPair<int, int> b = branches.value(it.key());
                current.lines.insert(it.key(), it.value() == 0      ? e_line_coverage::none
                                               : b.second < b.first ? e_line_coverage::partial
                                                                    : e_line_coverage::full);
            }
            for (const QPair<int, int>& b : std::as_const(branches))
            {
                current.branches_total += b.first;
                current.branches_covered += b.second;
            }
            result.push_back(current);
            current = coverage_file_t();
        }
    }
    sort_files(result);
    return result;
}

coverage_report_t import_coverage_report(const QString& path, const QString& root, QString* error)
{
    coverage_report_t report;
    report.name = QFileInfo(path).fileName();
    QByteArray data;
    if (path.endsWith(QLatin1String(".gz")))
    {
        bool ok = false;
        data = run_tool(QStringLiteral("gzip"), { QStringLiteral("-dc"), path }, QFileInfo(path).absolutePath(), &ok);
    }
    else
    {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
        {
            data = file.readAll();
        }
    }
    if (data.isEmpty())
    {
        if (error)
        {
            *error = QObject::tr("Cannot read '%1'").arg(path);
        }
        return report;
    }
    const QByteArray head = data.left(4096);
    if (head.contains("\"gcc_version\""))
    {
        report.tool = QStringLiteral("gcov");
        report.files = parse_gcov_json(data, root, QString());
    }
    else if (head.contains("\"llvm.coverage.json.export\""))
    {
        report.tool = QStringLiteral("llvm-cov");
        report.files = parse_llvm_cov_json(data, root, QString());
    }
    else if (head.contains("\"executed_lines\"") || head.contains("\"coverage_version\"") ||
             data.contains("\"executed_lines\""))
    {
        report.tool = QStringLiteral("coverage.py");
        report.files = parse_coverage_py_json(data, root);
    }
    else if (head.contains("SF:") || head.startsWith("TN:"))
    {
        report.tool = QStringLiteral("lcov");
        report.files = parse_lcov(data, root);
    }
    if (report.files.empty() && error)
    {
        *error = QObject::tr("No coverage data for files of this project in '%1'").arg(path);
    }
    return report;
}

QString write_coverage_html(const coverage_report_t& report, const QString& root, const QString& directory,
                            QString* error)
{
    if (!QDir().mkpath(directory))
    {
        if (error)
        {
            *error = QObject::tr("Cannot create '%1'").arg(directory);
        }
        return QString();
    }
    auto percent = [](int covered, int total)
    {
        return total <= 0 ? QStringLiteral("-")
                          : QStringLiteral("%1% (%2/%3)").arg(100 * covered / total).arg(covered).arg(total);
    };
    const QString style =
        QStringLiteral("<style>body{font-family:sans-serif;margin:24px;color:#222}table{border-collapse:collapse}"
                       "td,th{padding:3px 12px;text-align:left;border-bottom:1px solid #ddd}pre{margin:0}"
                       ".full{background:#ccffcc}.partial{background:#ffffcc}.none{background:#ffcccc}"
                       ".ln{color:#999;text-align:right;user-select:none}</style>");
    int lines = 0;
    int covered = 0;
    int branches = 0;
    int taken = 0;
    QString rows;
    int index = 0;
    for (const coverage_file_t& file : report.files)
    {
        lines += file.lines_total();
        covered += file.lines_covered();
        branches += file.branches_total;
        taken += file.branches_covered;
        const QString page = QStringLiteral("file%1.html").arg(index++);
        const QString relative = QDir(root).relativeFilePath(file.path);
        rows += QStringLiteral("<tr><td><a href=\"%1\">%2</a></td><td>%3</td><td>%4</td></tr>\n")
                    .arg(page, relative.toHtmlEscaped(), percent(file.lines_covered(), file.lines_total()),
                         percent(file.branches_covered, file.branches_total));
        QString body;
        QFile source(file.path);
        if (source.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            int number = 0;
            for (const QByteArray& raw : source.readAll().split('\n'))
            {
                ++number;
                const auto it = file.lines.constFind(number);
                const QString css = it == file.lines.constEnd()       ? QString()
                                    : *it == e_line_coverage::full    ? QStringLiteral("full")
                                    : *it == e_line_coverage::partial ? QStringLiteral("partial")
                                                                      : QStringLiteral("none");
                body += QStringLiteral("<tr class=\"%1\"><td class=\"ln\">%2</td><td><pre>%3</pre></td></tr>\n")
                            .arg(css)
                            .arg(number)
                            .arg(QString::fromUtf8(raw).toHtmlEscaped());
            }
        }
        QFile out(QDir(directory).filePath(page));
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            out.write(
                QStringLiteral("<!doctype html><html><head><meta charset=\"utf-8\"><title>%1</title>%2</head><body>"
                               "<h2>%1</h2><p>Lines %3, branches %4 &middot; <a href=\"index.html\">all</a></p>"
                               "<table>%5</table></body></html>")
                    .arg(relative.toHtmlEscaped(), style, percent(file.lines_covered(), file.lines_total()),
                         percent(file.branches_covered, file.branches_total), body)
                    .toUtf8());
        }
    }
    const QString index_path = QDir(directory).filePath(QStringLiteral("index.html"));
    QFile out(index_path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (error)
        {
            *error = QObject::tr("Cannot write '%1'").arg(index_path);
        }
        return QString();
    }
    out.write(QStringLiteral("<!doctype html><html><head><meta charset=\"utf-8\"><title>%1 Coverage</title>%2</head>"
                             "<body><h2>%1 Coverage (%3)</h2><table><tr><th>Element</th><th>Line, %</th>"
                             "<th>Branch, %</th></tr><tr><td><b>all</b></td><td>%4</td><td>%5</td></tr>%6</table>"
                             "</body></html>")
                  .arg(report.name.toHtmlEscaped(), style, report.tool, percent(covered, lines),
                       percent(taken, branches), rows)
                  .toUtf8());
    return index_path;
}

c_coverage_runner::c_coverage_runner(c_run_service* runner, c_cmake_service* cmake, QObject* parent)
    : QObject(parent), m_runner(runner), m_cmake(cmake)
{
}

void c_coverage_runner::set_root(const QString& root)
{
    m_root = root;
}

bool c_coverage_runner::has_coverage_py()
{
    static const int available = []()
    {
        QProcess process;
        process.start(QStringLiteral("python3"), { QStringLiteral("-c"), QStringLiteral("import coverage") });
        return process.waitForFinished(5000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0
                   ? 1
                   : 0;
    }();
    return available == 1;
}

bool c_coverage_runner::run_cmake_target(const QString& requested)
{
    const cmake_profile_t* current = m_cmake ? m_cmake->current_profile() : nullptr;
    if (!current || !m_cmake->is_cmake_project())
    {
        emit notification(tr("No coverage runner available for this project"), true);
        return false;
    }
    QString target = requested.isEmpty() ? m_cmake->current_target() : requested;
    // Only an executable can run; a library target (the run widget may select one) falls back to the first one.
    if (!target.isEmpty() && m_cmake->target(target).type != QLatin1String("EXECUTABLE"))
    {
        target.clear();
    }
    if (target.isEmpty())
    {
        for (const cmake_target_t& t : m_cmake->targets())
        {
            if (t.type == QLatin1String("EXECUTABLE"))
            {
                target = t.name;
                break;
            }
        }
    }
    if (target.isEmpty())
    {
        emit notification(tr("No executable target to run with coverage"), true);
        return false;
    }
    const toolchain_t tc = m_cmake->toolchain_for(*current);
    const QString compiler = tc.cxx_compiler.isEmpty() ? qEnvironmentVariable("CXX") : tc.cxx_compiler;
    const bool llvm = QFileInfo(compiler).fileName().contains(QLatin1String("clang")) &&
                      !find_program({ QStringLiteral("llvm-profdata") }).isEmpty();

    // A separate "Coverage" profile directory keeps the instrumented objects apart from the normal build.
    cmake_profile_t profile = *current;
    profile.name = QStringLiteral("Coverage");
    profile.build_directory = QStringLiteral("cmake-build-coverage");
    const QString flags =
        llvm ? QStringLiteral("-fprofile-instr-generate -fcoverage-mapping") : QStringLiteral("--coverage");
    profile.options +=
        QStringLiteral(" -DCMAKE_C_FLAGS=\"%1\" -DCMAKE_CXX_FLAGS=\"%1\" -DCMAKE_EXE_LINKER_FLAGS=\"%1\" "
                       "-DCMAKE_SHARED_LINKER_FLAGS=\"%1\"")
            .arg(flags);
    const QString build_dir = profile.build_path(m_root);
    const QString cmake = c_toolchains::cmake_program(tc);
    const QProcessEnvironment env = c_cmake::environment(profile, tc);
    QList<process_step_t> steps;
    c_cmake::write_file_api_query(build_dir);
    process_step_t configure;
    configure.program = cmake;
    configure.arguments = c_cmake::configure_arguments(profile, tc, m_cmake->source_directory());
    configure.environment = env;
    configure.directory = m_root;
    configure.label = QFileInfo(cmake).fileName() + QLatin1Char(' ') + configure.arguments.join(QLatin1Char(' '));
    steps << configure;
    process_step_t build;
    build.program = cmake;
    build.arguments = c_cmake::build_arguments(profile, m_root, target);
    build.environment = env;
    build.directory = m_root;
    build.label = QFileInfo(cmake).fileName() + QLatin1Char(' ') + build.arguments.join(QLatin1Char(' '));
    steps << build;
    process_step_t run;
    run.directory = m_root;
    QProcessEnvironment run_env = QProcessEnvironment::systemEnvironment();
    if (llvm)
    {
        run_env.insert(QStringLiteral("LLVM_PROFILE_FILE"), build_dir + QStringLiteral("/coverage-%p.profraw"));
    }
    run.environment = run_env;
    auto executable = std::make_shared<QString>();
    run.prepare = [build_dir, target, llvm, executable](process_step_t& step, QString& error)
    {
        for (const cmake_target_t& t : c_cmake::targets(build_dir))
        {
            if (t.name == target)
            {
                *executable = t.artifact;
            }
        }
        if (executable->isEmpty() || !QFileInfo(*executable).isExecutable())
        {
            error = QObject::tr("Cannot find the executable of target '%1'").arg(target);
            return false;
        }
        // Old counters would add up with the new run.
        QDirIterator it(build_dir, { llvm ? QStringLiteral("*.profraw") : QStringLiteral("*.gcda") }, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            QFile::remove(it.next());
        }
        step.program = *executable;
        step.label = *executable;
        return true;
    };
    steps << run;
    c_run_session* session = m_runner->execute_steps(tr("%1 with Coverage").arg(target), steps, m_root);
    if (!session)
    {
        return false;
    }
    const QString root = m_root;
    collect_after(
        session,
        [root, build_dir, target, llvm, executable]()
        {
            coverage_report_t report;
            report.name = target;
            if (llvm)
            {
                report.tool = QStringLiteral("llvm-cov");
                QStringList raw;
                QDirIterator it(build_dir, { QStringLiteral("*.profraw") }, QDir::Files);
                while (it.hasNext())
                {
                    raw << it.next();
                }
                const QString merged = build_dir + QStringLiteral("/coverage.profdata");
                run_tool(find_program({ QStringLiteral("llvm-profdata") }),
                         QStringList { QStringLiteral("merge"), QStringLiteral("-sparse") } + raw +
                             QStringList { QStringLiteral("-o"), merged },
                         build_dir);
                const QByteArray json = run_tool(find_program({ QStringLiteral("llvm-cov") }),
                                                 { QStringLiteral("export"), QStringLiteral("-format=text"),
                                                   QStringLiteral("-instr-profile=") + merged, *executable },
                                                 build_dir);
                report.files = parse_llvm_cov_json(json, root, build_dir);
                return report;
            }
            report.tool = QStringLiteral("gcov");
            // gcov per object directory: "-o dir" finds the .gcno next to each .gcda.
            QHash<QString, QStringList> by_dir;
            QDirIterator it(build_dir, { QStringLiteral("*.gcda") }, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
            {
                const QString file = it.next();
                by_dir[QFileInfo(file).absolutePath()] << file;
            }
            QByteArray json;
            const QString gcov = find_program({ QStringLiteral("gcov") });
            for (auto d = by_dir.cbegin(); d != by_dir.cend(); ++d)
            {
                json +=
                    run_tool(gcov,
                             QStringList { QStringLiteral("--json-format"), QStringLiteral("--stdout"),
                                           QStringLiteral("--branch-probabilities"), QStringLiteral("-o"), d.key() } +
                                 d.value(),
                             d.key());
                json += '\n';
            }
            report.files = parse_gcov_json(json, root, build_dir);
            return report;
        });
    return true;
}

bool c_coverage_runner::run_python(const QString& script)
{
    if (!has_coverage_py())
    {
        emit notification(tr("coverage.py is not installed (pip install coverage)"), true);
        return false;
    }
    process_step_t run;
    run.program = QStringLiteral("python3");
    run.arguments = { QStringLiteral("-m"), QStringLiteral("coverage"), QStringLiteral("run"),
                      QStringLiteral("--branch"), script };
    run.directory = m_root.isEmpty() ? QFileInfo(script).absolutePath() : m_root;
    run.label = QStringLiteral("python3 ") + run.arguments.join(QLatin1Char(' '));
    const QString name = QFileInfo(script).fileName();
    c_run_session* session = m_runner->execute_steps(tr("%1 with Coverage").arg(name), { run }, run.directory);
    if (!session)
    {
        return false;
    }
    const QString directory = run.directory;
    const QString root = m_root.isEmpty() ? directory : m_root;
    collect_after(session,
                  [directory, root, name]()
                  {
                      coverage_report_t report;
                      report.name = name;
                      report.tool = QStringLiteral("coverage.py");
                      QTemporaryDir temp;
                      const QString out = temp.filePath(QStringLiteral("coverage.json"));
                      run_tool(QStringLiteral("python3"),
                               { QStringLiteral("-m"), QStringLiteral("coverage"), QStringLiteral("json"),
                                 QStringLiteral("-o"), out },
                               directory);
                      QFile file(out);
                      if (file.open(QIODevice::ReadOnly))
                      {
                          report.files = parse_coverage_py_json(file.readAll(), directory);
                      }
                      Q_UNUSED(root);
                      return report;
                  });
    return true;
}

void c_coverage_runner::collect_after(c_run_session* session, std::function<coverage_report_t()> collect)
{
    connect(session, &c_run_session::finished, this,
            [this, session, collect](int code, qint64)
            {
                // Only the first finish of a session collects. A failing program still writes its counters, so a
                // non-zero exit code is collected as well.
                disconnect(session, &c_run_session::finished, this, nullptr);
                Q_UNUSED(code);
                QPointer<c_coverage_runner> self(this);
                QThread* thread = QThread::create(
                    [self, collect]()
                    {
                        const coverage_report_t report = collect();
                        QMetaObject::invokeMethod(
                            qApp,
                            [self, report]()
                            {
                                if (!self)
                                {
                                    return;
                                }
                                if (report.files.empty())
                                {
                                    emit self->notification(QObject::tr("No coverage results."), false);
                                }
                                emit self->report_ready(report);
                            },
                            Qt::QueuedConnection);
                    });
                connect(thread, &QThread::finished, thread, &QObject::deleteLater);
                thread->start();
            });
}

} // namespace ts_ide
