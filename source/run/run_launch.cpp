/**
 * @file run/run_launch.cpp
 * @brief Implementation of the launch resolution shared by Run and Debug.
 */
#include "run/run_launch.h"

#include "cmake/cmake_profiles.h"
#include "cmake/cmake_service.h"
#include "run/run_field_dialogs.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace ts_ide
{

namespace
{

/**
 * @brief Replaces $PROJECT_DIR$ and the other macros in a field.
 * @param text Field text.
 * @param root Project directory.
 * @return Expanded text.
 */
QString expand(const QString& text, const QString& root)
{
    return expand_macros(QString(text).replace(QLatin1String("$PROJECT_DIR$"), root));
}

} // namespace

bool is_cmake_based(e_config_type type)
{
    return type == e_config_type::cmake_application || type == e_config_type::google_test ||
           type == e_config_type::catch_test || type == e_config_type::doctest || type == e_config_type::ctest;
}

QStringList test_filter_arguments(const run_configuration_t& c)
{
    const QString filter = c.options.trimmed();
    if (filter.isEmpty() || c.mode == QLatin1String("All in target"))
    {
        return {};
    }
    const bool suite = c.mode == QLatin1String("Suite");
    switch (c.type)
    {
    case e_config_type::google_test:
        return { QStringLiteral("--gtest_filter=") + (suite ? filter + QStringLiteral(".*") : filter) };
    case e_config_type::catch_test:
        return { suite ? QStringLiteral("[%1]").arg(filter) : filter };
    case e_config_type::doctest:
        return { (suite ? QStringLiteral("-ts=") : QStringLiteral("-tc=")) + filter };
    default:
        return {};
    }
}

bool has_ctest_tests(const QString& build_directory)
{
    QDirIterator it(build_directory, { QStringLiteral("CTestTestfile.cmake") }, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        QFile file(it.next());
        if (file.open(QIODevice::ReadOnly) && file.readAll().contains("add_test("))
        {
            return true;
        }
    }
    return false;
}

bool resolve_cmake_launch(const run_configuration_t& c, const c_cmake_service& cmake, const QString& root,
                          const QString& profile_name, launch_spec_t& spec, QString& error)
{
    const cmake_profile_t* profile =
        profile_name.isEmpty() ? cmake.current_profile() : cmake_profiles::find(cmake.project(), profile_name);
    if (!profile)
    {
        error = QObject::tr("No enabled CMake profile");
        return false;
    }
    spec = launch_spec_t();
    spec.profile = profile->name;
    spec.build_directory = cmake_profiles::build_directory(root, *profile);
    spec.target = c.extra;
    spec.run_as_admin = c.run_as_admin;
    spec.arguments = c_cmake::split_arguments(expand_macros(c.arguments));
    spec.working_directory = expand_macros(c_run_configuration_store::working_directory(c, root));
    spec.environment = c_cmake::environment(*profile, cmake.toolchain_for(*profile));
    const QMap<QString, QString> vars = c_cmake::parse_environment(expand_macros(c.environment));
    for (auto it = vars.begin(); it != vars.end(); ++it)
    {
        spec.environment.insert(it.key(), it.value());
    }
    if (c.redirect_input && !c.input_file.isEmpty())
    {
        spec.input_file = QDir(spec.working_directory).absoluteFilePath(expand(c.input_file, root));
    }
    if (c.type == e_config_type::ctest)
    {
        // CTest Application: ctest from the toolchain's CMake, run on the profile's build directory.
        const QString cmake_program = c_toolchains::cmake_program(cmake.toolchain_for(*profile));
        const QFileInfo cmake_info(cmake_program);
        spec.executable =
            cmake_info.isAbsolute() ? cmake_info.dir().filePath(QStringLiteral("ctest")) : QStringLiteral("ctest");
        QStringList args = { QStringLiteral("--test-dir"), spec.build_directory };
        if (!c.extra.isEmpty() && c.extra != QLatin1String("All CTest"))
        {
            args << QStringLiteral("-R") << QStringLiteral("^%1$").arg(QRegularExpression::escape(c.extra));
        }
        args << c_cmake::split_arguments(expand(c.options, root));
        spec.arguments = args + spec.arguments;
        spec.target.clear();
        return true;
    }
    spec.arguments = test_filter_arguments(c) + spec.arguments;
    spec.executable = expand(c.program, root);
    if (spec.executable.isEmpty() && !c.extra.isEmpty() && c.extra != QLatin1String("All targets"))
    {
        for (const cmake_target_t& t : c_cmake::targets(spec.build_directory))
        {
            if (t.name == c.extra)
            {
                spec.executable = t.artifact;
            }
        }
    }
    if (spec.executable.isEmpty())
    {
        error = c.extra.isEmpty()
                    ? QObject::tr("Target is not specified")
                    : QObject::tr("Executable for target '%1' not found. Reload the CMake project.").arg(c.extra);
        return false;
    }
    spec.executable = QDir(root).absoluteFilePath(spec.executable);
    return true;
}

QList<process_step_t> cmake_before_launch_build(const run_configuration_t& c, const c_cmake_service& cmake)
{
    QList<process_step_t> steps;
    for (const QString& task : c.before_launch)
    {
        if (task == QLatin1String("build"))
        {
            // CTest and "All targets" build everything; the other types build their target.
            const bool all = c.type == e_config_type::ctest || c.extra == QLatin1String("All targets");
            steps << cmake.build_steps(all ? QString() : c.extra);
        }
        else if (task.startsWith(QLatin1String("cmake:")))
        {
            steps << cmake.build_steps(task.mid(6));
        }
    }
    return steps;
}

} // namespace ts_ide
