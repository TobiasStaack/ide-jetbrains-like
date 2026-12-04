/**
 * @file dotnet/dotnet_solution.cpp
 * @brief Implementation of the .NET solution model.
 */
#include "dotnet/dotnet_solution.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextDocument>
#include <QXmlStreamReader>

#include <algorithm>

namespace ts_ide
{

namespace
{

/// Project type GUID of solution folders in .sln files.
const QString c_folder_guid = QStringLiteral("2150E333-8FDC-42A3-9474-1A3956D46DE8");

/** @brief Project file extensions the model understands. */
const QStringList& project_patterns()
{
    static const QStringList list = { QStringLiteral("*.csproj"), QStringLiteral("*.fsproj"),
                                      QStringLiteral("*.vbproj") };
    return list;
}

/**
 * @brief Converts a path from a solution or project file (Windows separators) to an absolute path.
 * @param base     Directory the path is relative to.
 * @param relative Path as written in the file.
 * @return Absolute, cleaned path.
 */
QString resolve(const QString& base, QString relative)
{
    relative.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return QDir::cleanPath(QDir(base).absoluteFilePath(relative));
}

/** @brief Packages that mark a project as a test project. */
bool is_test_package(const QString& id)
{
    static const QStringList ids = { QStringLiteral("Microsoft.NET.Test.Sdk"),
                                     QStringLiteral("xunit"),
                                     QStringLiteral("xunit.v3"),
                                     QStringLiteral("NUnit"),
                                     QStringLiteral("MSTest.TestFramework"),
                                     QStringLiteral("MSTest"),
                                     QStringLiteral("TUnit") };
    return ids.contains(id, Qt::CaseInsensitive);
}

/**
 * @brief Reads a classic .sln file.
 * @param solution Solution to fill (path set).
 */
void load_sln(dotnet_solution_t& solution)
{
    QFile file(solution.path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        solution.path.clear();
        return;
    }
    const QString base = QFileInfo(solution.path).absolutePath();
    static const QRegularExpression project_line(
        QStringLiteral(R"re(^Project\("\{([^}]+)\}"\)\s*=\s*"([^"]*)",\s*"([^"]*)",\s*"\{([^}]+)\}")re"));
    static const QRegularExpression nested_line(QStringLiteral(R"(^\s*\{([^}]+)\}\s*=\s*\{([^}]+)\})"));
    struct entry_t
    {
        QString name;
        QString path;
        bool folder = false;
    };
    QHash<QString, entry_t> entries; // GUID → entry.
    QStringList order;
    QHash<QString, QString> parents; // Child GUID → parent GUID.
    bool nested = false;
    while (!file.atEnd())
    {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (const QRegularExpressionMatch m = project_line.match(line); m.hasMatch())
        {
            const QString guid = m.captured(4).toUpper();
            entries.insert(
                guid, { m.captured(2), m.captured(3), m.captured(1).compare(c_folder_guid, Qt::CaseInsensitive) == 0 });
            order << guid;
        }
        else if (line.startsWith(QLatin1String("GlobalSection(NestedProjects)")))
        {
            nested = true;
        }
        else if (nested && line.startsWith(QLatin1String("EndGlobalSection")))
        {
            nested = false;
        }
        else if (nested)
        {
            if (const QRegularExpressionMatch m = nested_line.match(line); m.hasMatch())
            {
                parents.insert(m.captured(1).toUpper(), m.captured(2).toUpper());
            }
        }
    }
    // Solution folder path of an entry: the chain of its parent folders.
    const auto folder_of = [&](const QString& guid)
    {
        QStringList chain;
        QString current = parents.value(guid);
        for (int guard = 0; !current.isEmpty() && guard < 64; ++guard)
        {
            chain.prepend(entries.value(current).name);
            current = parents.value(current);
        }
        return chain.join(QLatin1Char('/'));
    };
    for (const QString& guid : order)
    {
        const entry_t& entry = entries[guid];
        if (entry.folder)
        {
            const QString parent = folder_of(guid);
            solution.folders << (parent.isEmpty() ? entry.name : parent + QLatin1Char('/') + entry.name);
            continue;
        }
        const QString path = resolve(base, entry.path);
        if (!QFileInfo(path).isFile())
        {
            continue; // Web site projects and unloaded entries.
        }
        dotnet_project_t project = dotnet_load_project(path);
        project.name = entry.name;
        project.solution_folder = folder_of(guid);
        solution.projects.push_back(std::move(project));
    }
}

/**
 * @brief Reads an XML .slnx file.
 * @param solution Solution to fill (path set).
 */
void load_slnx(dotnet_solution_t& solution)
{
    QFile file(solution.path);
    if (!file.open(QIODevice::ReadOnly))
    {
        solution.path.clear();
        return;
    }
    const QString base = QFileInfo(solution.path).absolutePath();
    QXmlStreamReader xml(&file);
    QStringList folders; // Stack of open <Folder> names.
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("Folder"))
        {
            // Folder names are written as "/src/Libs/".
            QString name = xml.attributes().value(QStringLiteral("Name")).toString();
            name = name.split(QLatin1Char('/'), Qt::SkipEmptyParts).join(QLatin1Char('/'));
            folders << name;
            solution.folders << name;
        }
        else if (xml.isEndElement() && xml.name() == QLatin1String("Folder") && !folders.isEmpty())
        {
            folders.removeLast();
        }
        else if (xml.isStartElement() && xml.name() == QLatin1String("Project"))
        {
            const QString path = resolve(base, xml.attributes().value(QStringLiteral("Path")).toString());
            if (QFileInfo(path).isFile())
            {
                dotnet_project_t project = dotnet_load_project(path);
                project.solution_folder = folders.isEmpty() ? QString() : folders.last();
                solution.projects.push_back(std::move(project));
            }
        }
    }
}

} // namespace

bool dotnet_project_t::executable() const
{
    return output_type.compare(QLatin1String("Exe"), Qt::CaseInsensitive) == 0 ||
           output_type.compare(QLatin1String("WinExe"), Qt::CaseInsensitive) == 0 ||
           sdk.startsWith(QLatin1String("Microsoft.NET.Sdk.Web"), Qt::CaseInsensitive);
}

QStringList dotnet_project_t::framework_references() const
{
    if (sdk.isEmpty())
    {
        return {};
    }
    QStringList result = { QStringLiteral("Microsoft.NETCore.App") };
    if (sdk.startsWith(QLatin1String("Microsoft.NET.Sdk.Web"), Qt::CaseInsensitive) ||
        sdk.startsWith(QLatin1String("Microsoft.NET.Sdk.Razor"), Qt::CaseInsensitive))
    {
        result << QStringLiteral("Microsoft.AspNetCore.App");
    }
    if (sdk.startsWith(QLatin1String("Microsoft.NET.Sdk.WindowsDesktop"), Qt::CaseInsensitive))
    {
        result << QStringLiteral("Microsoft.WindowsDesktop.App");
    }
    return result;
}

QStringList dotnet_project_t::analyzers() const
{
    QStringList result;
    if (!sdk.isEmpty())
    {
        // Analyzers the SDK adds to every C# project (net5.0 and later).
        result << QStringLiteral("Microsoft.CodeAnalysis.CSharp.NetAnalyzers")
               << QStringLiteral("Microsoft.CodeAnalysis.NetAnalyzers");
    }
    for (const dotnet_package_t& package : packages)
    {
        if (package.id.contains(QLatin1String("Analyzer"), Qt::CaseInsensitive))
        {
            result << package.id;
        }
    }
    return result;
}

const dotnet_project_t* dotnet_solution_t::project_of(const QString& file) const
{
    const dotnet_project_t* best = nullptr;
    for (const dotnet_project_t& project : projects)
    {
        if (file.startsWith(project.directory + QLatin1Char('/')) &&
            (!best || project.directory.size() > best->directory.size()))
        {
            best = &project;
        }
    }
    return best;
}

QString dotnet_find_solution(const QString& root)
{
    if (root.isEmpty())
    {
        return {};
    }
    const QDir dir(root);
    QStringList solutions =
        dir.entryList({ QStringLiteral("*.sln"), QStringLiteral("*.slnx") }, QDir::Files, QDir::Name);
    if (!solutions.isEmpty())
    {
        // A solution named like the directory wins, as the reference picks it when several exist.
        const QString preferred = dir.dirName();
        for (const QString& name : solutions)
        {
            if (QFileInfo(name).completeBaseName() == preferred)
            {
                return dir.absoluteFilePath(name);
            }
        }
        return dir.absoluteFilePath(solutions.first());
    }
    const QStringList projects = dir.entryList(project_patterns(), QDir::Files, QDir::Name);
    return projects.isEmpty() ? QString() : dir.absoluteFilePath(projects.first());
}

dotnet_solution_t dotnet_load_solution(const QString& path)
{
    dotnet_solution_t solution;
    solution.path = QFileInfo(path).absoluteFilePath();
    solution.name = QFileInfo(path).completeBaseName();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("sln"))
    {
        load_sln(solution);
    }
    else if (suffix == QLatin1String("slnx"))
    {
        load_slnx(solution);
    }
    else if (QFileInfo(path).isFile())
    {
        solution.projects.push_back(dotnet_load_project(solution.path));
    }
    else
    {
        solution.path.clear();
    }
    return solution;
}

dotnet_project_t dotnet_load_project(const QString& path)
{
    dotnet_project_t project;
    const QFileInfo info(path);
    project.path = info.absoluteFilePath();
    project.directory = info.absolutePath();
    project.name = info.completeBaseName();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return project;
    }
    QXmlStreamReader xml(&file);
    QString element;
    dotnet_package_t* package = nullptr; // PackageReference whose Version is a child element.
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isStartElement())
        {
            element = xml.name().toString();
            const QXmlStreamAttributes attributes = xml.attributes();
            if (element == QLatin1String("Project") && attributes.hasAttribute(QStringLiteral("Sdk")))
            {
                project.sdk = attributes.value(QStringLiteral("Sdk")).toString();
            }
            else if (element == QLatin1String("PackageReference"))
            {
                const QString id = attributes.value(QStringLiteral("Include")).toString();
                if (!id.isEmpty())
                {
                    project.packages.push_back({ id, attributes.value(QStringLiteral("Version")).toString() });
                    package = &project.packages.back();
                    project.test = project.test || is_test_package(id);
                }
            }
            else if (element == QLatin1String("ProjectReference"))
            {
                project.project_references
                    << resolve(project.directory, attributes.value(QStringLiteral("Include")).toString());
            }
        }
        else if (xml.isEndElement())
        {
            if (xml.name() == QLatin1String("PackageReference"))
            {
                package = nullptr;
            }
            element.clear();
        }
        else if (xml.isCharacters() && !xml.isWhitespace())
        {
            const QString text = xml.text().toString().trimmed();
            if (element == QLatin1String("TargetFramework"))
            {
                project.frameworks = { text };
            }
            else if (element == QLatin1String("TargetFrameworks"))
            {
                project.frameworks = text.split(QLatin1Char(';'), Qt::SkipEmptyParts);
            }
            else if (element == QLatin1String("OutputType"))
            {
                project.output_type = text;
            }
            else if (element == QLatin1String("IsTestProject"))
            {
                project.test = text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
            }
            else if (element == QLatin1String("Version") && package)
            {
                package->version = text;
            }
        }
    }
    if (project.sdk.startsWith(QLatin1String("MSTest.Sdk"), Qt::CaseInsensitive))
    {
        project.test = true;
    }
    return project;
}

QStringList dotnet_project_entries(const QString& directory)
{
    QStringList result;
    const QFileInfoList entries = QDir(directory).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot,
                                                                QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    const bool project_dir = !QDir(directory).entryList(project_patterns(), QDir::Files).isEmpty();
    for (const QFileInfo& info : entries)
    {
        const QString name = info.fileName();
        // The reference hides build output and the project file itself from the project node.
        if (info.isDir() && (name == QLatin1String("bin") || name == QLatin1String("obj")))
        {
            continue;
        }
        if (project_dir && info.isFile() &&
            (name.endsWith(QLatin1String(".csproj")) || name.endsWith(QLatin1String(".fsproj")) ||
             name.endsWith(QLatin1String(".vbproj"))))
        {
            continue;
        }
        result << info.absoluteFilePath();
    }
    return result;
}

QString dotnet_executable()
{
    QString path = QStandardPaths::findExecutable(QStringLiteral("dotnet"));
    if (path.isEmpty())
    {
        // The SDK install script puts the driver into ~/.dotnet without touching PATH.
        const QString home = QDir::homePath() + QStringLiteral("/.dotnet/dotnet");
        if (QFileInfo(home).isExecutable())
        {
            path = home;
        }
    }
    return path;
}

std::vector<run_configuration_t> dotnet_run_configurations(const QString& root)
{
    std::vector<run_configuration_t> result;
    const QString solution_path = dotnet_find_solution(root);
    if (solution_path.isEmpty())
    {
        return result;
    }
    const dotnet_solution_t solution = dotnet_load_solution(solution_path);
    for (const dotnet_project_t& project : solution.projects)
    {
        if (!project.executable())
        {
            continue;
        }
        // The reference creates one launch settings configuration per profile of an executable project.
        const QStringList profiles = dotnet_launch_profiles(project.path);
        if (!profiles.isEmpty())
        {
            for (const QString& profile : profiles)
            {
                run_configuration_t c = run_configuration_t::create(
                    e_config_type::dotnet_launch_profile, profiles.size() == 1 && profile == project.name
                                                              ? project.name
                                                              : project.name + QStringLiteral(": ") + profile);
                c.program = QDir(root).relativeFilePath(project.path);
                c.extra = profile;
                result.push_back(std::move(c));
            }
            continue;
        }
        run_configuration_t c = run_configuration_t::create(e_config_type::dotnet, project.name);
        c.program = QDir(root).relativeFilePath(project.path);
        result.push_back(std::move(c));
    }
    if (result.empty() && !solution.projects.empty() && solution.path.endsWith(QLatin1String("proj")))
    {
        // A lone project without OutputType is still runnable with "dotnet run".
        run_configuration_t c = run_configuration_t::create(e_config_type::dotnet, solution.projects.front().name);
        c.program = QDir(root).relativeFilePath(solution.projects.front().path);
        result.push_back(std::move(c));
    }
    return result;
}

QStringList dotnet_launch_profiles(const QString& project_file)
{
    QFile file(QFileInfo(project_file).absolutePath() + QStringLiteral("/Properties/launchSettings.json"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    // launchSettings.json allows comments, which QJsonDocument rejects; strip whole-line comments first.
    QByteArray text;
    for (const QByteArray& line : file.readAll().split('\n'))
    {
        if (!line.trimmed().startsWith("//"))
        {
            text += line + '\n';
        }
    }
    QStringList result;
    const QJsonObject profiles = QJsonDocument::fromJson(text).object().value(QStringLiteral("profiles")).toObject();
    for (auto it = profiles.begin(); it != profiles.end(); ++it)
    {
        if (it.value().toObject().value(QStringLiteral("commandName")).toString() == QLatin1String("Project"))
        {
            result << it.key();
        }
    }
    return result;
}

bool dotnet_test_at(const QTextDocument* document, int block, dotnet_test_t* out)
{
    static const QRegularExpression attribute(QStringLiteral(
        R"(\[\s*(?:Xunit\.|NUnit\.Framework\.)?(Fact|Theory|Test|TestCase|TestCaseSource|TestMethod|DataTestMethod)\b)"));
    static const QRegularExpression method(QStringLiteral(R"(^\s*(?:public|internal)\b[^=;(]*\b(\w+)\s*\()"));
    static const QRegularExpression class_re(QStringLiteral(R"(^\s*(?:\w+\s+)*(?:class|record)\s+(\w+))"));
    static const QRegularExpression ns_re(QStringLiteral(R"(^\s*namespace\s+([\w.]+))"));
    if (!document || block < 0 || block >= document->blockCount())
    {
        return false;
    }
    const QString text = document->findBlockByNumber(block).text();
    const auto qualify = [document](int line, const QString& name)
    {
        // Namespace and enclosing class from the lines above (good enough for one class per file).
        QString ns;
        QString cls;
        for (int i = line - 1; i >= 0; --i)
        {
            const QString t = document->findBlockByNumber(i).text();
            if (cls.isEmpty())
            {
                if (const QRegularExpressionMatch m = class_re.match(t); m.hasMatch())
                {
                    cls = m.captured(1);
                }
            }
            if (const QRegularExpressionMatch m = ns_re.match(t); m.hasMatch())
            {
                ns = m.captured(1);
                break;
            }
        }
        QStringList parts;
        for (const QString& p : { ns, cls, name })
        {
            if (!p.isEmpty())
            {
                parts << p;
            }
        }
        return parts.join(QLatin1Char('.'));
    };
    // A method marker sits on the declaration line below the test attributes.
    if (const QRegularExpressionMatch m = method.match(text); m.hasMatch() && !class_re.match(text).hasMatch())
    {
        for (int i = block - 1; i >= 0 && i >= block - 8; --i)
        {
            const QString above = document->findBlockByNumber(i).text().trimmed();
            if (!above.startsWith(QLatin1Char('[')))
            {
                break;
            }
            if (attribute.match(above).hasMatch())
            {
                if (out)
                {
                    *out = { qualify(block, m.captured(1)), true };
                }
                return true;
            }
        }
        return false;
    }
    // A class marker when the class body declares tests.
    if (const QRegularExpressionMatch m = class_re.match(text); m.hasMatch())
    {
        for (int i = block + 1; i < document->blockCount(); ++i)
        {
            const QString below = document->findBlockByNumber(i).text();
            if (class_re.match(below).hasMatch())
            {
                break;
            }
            if (attribute.match(below).hasMatch())
            {
                if (out)
                {
                    *out = { qualify(block, QString()) +
                                 (qualify(block, QString()).isEmpty() ? QString() : QStringLiteral(".")) +
                                 m.captured(1),
                             false };
                    if (out->qualified_name.endsWith(QLatin1Char('.')))
                    {
                        out->qualified_name.chop(1);
                    }
                }
                return true;
            }
        }
    }
    return false;
}

} // namespace ts_ide
