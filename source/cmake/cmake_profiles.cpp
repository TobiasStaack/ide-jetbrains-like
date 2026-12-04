/**
 * @file cmake/cmake_profiles.cpp
 * @brief Implementation of the CMake profiles API.
 */
#include "cmake/cmake_profiles.h"

#include <QRegularExpression>

namespace ts_ide::cmake_profiles
{

namespace
{

/** @brief Strips a trailing " (n)" as the reference' extractBaseName does. */
QString base_name(const QString& name)
{
    static const QRegularExpression unique(QStringLiteral(R"(^(.*?)\s*\(\d+\)$)"));
    const QRegularExpressionMatch m = unique.match(name);
    return m.hasMatch() ? m.captured(1) : name;
}

/** @brief Returns @p name, or "<base> (n)" with the smallest free n, as the reference' suggestUniqueName does. */
QString unique_name(const QString& name, const QStringList& taken)
{
    if (!taken.contains(name))
    {
        return name;
    }
    const QString base = base_name(name);
    for (int i = 1;; ++i)
    {
        const QString candidate = QStringLiteral("%1 (%2)").arg(base).arg(i);
        if (!taken.contains(candidate))
        {
            return candidate;
        }
    }
}

QStringList names(const cmake_project_t& project)
{
    QStringList result;
    for (const cmake_profile_t& p : project.profiles)
    {
        result << p.name;
    }
    return result;
}

} // namespace

cmake_project_t load(const QString& project_root)
{
    return cmake_project_t::load(project_root);
}

void save(const QString& project_root, const cmake_project_t& project)
{
    project.save(project_root);
}

QStringList enabled_names(const cmake_project_t& project)
{
    QStringList result;
    for (const cmake_profile_t* p : project.enabled())
    {
        result << p->name;
    }
    return result;
}

const cmake_profile_t* find(const cmake_project_t& project, const QString& name)
{
    for (const cmake_profile_t& p : project.profiles)
    {
        if (p.name == name)
        {
            return &p;
        }
    }
    return nullptr;
}

QString build_directory(const QString& project_root, const cmake_profile_t& profile)
{
    return profile.build_path(project_root);
}

QString generated_name(const QString& build_type, const QString& toolchain)
{
    QString name = build_type.trimmed().isEmpty() ? QStringLiteral("Default") : build_type.trimmed();
    if (!toolchain.trimmed().isEmpty() && toolchain != QLatin1String("Default") &&
        toolchain != QLatin1String("Unnamed"))
    {
        name += QLatin1Char('-') + toolchain.trimmed();
    }
    return name;
}

cmake_profile_t create_next(const cmake_project_t& project, const QStringList& registered_build_types)
{
    // The reference picks the first build type not used by any profile, from the types the CMake model registers
    // (else Default, Debug, Release, RelWithDebInfo, MinSizeRel), never "Default" unless all are used.
    QStringList known = registered_build_types;
    if (known.isEmpty())
    {
        known = { QStringLiteral("Default"), QStringLiteral("Debug"), QStringLiteral("Release"),
                  QStringLiteral("RelWithDebInfo"), QStringLiteral("MinSizeRel") };
    }
    for (const cmake_profile_t& p : project.profiles)
    {
        known.removeAll(p.build_type.isEmpty() ? QStringLiteral("Default") : p.build_type);
    }
    known.removeAll(QStringLiteral("Default"));
    cmake_profile_t p;
    const QString type = known.isEmpty() ? QStringLiteral("Default") : known.first();
    p.build_type = type == QLatin1String("Default") ? QString() : type;
    p.name = unique_name(type, names(project));
    return p;
}

cmake_profile_t copy_of(const cmake_project_t& project, const cmake_profile_t& source)
{
    // The reference copies every field (including an explicit build directory) and renames to "<base> (n)".
    cmake_profile_t p = source;
    p.name = unique_name(source.name, names(project));
    return p;
}

} // namespace ts_ide::cmake_profiles
