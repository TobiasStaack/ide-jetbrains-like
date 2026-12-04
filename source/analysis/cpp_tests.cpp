/**
 * @file analysis/cpp_tests.cpp
 * @brief Implementation of the C/C++ unit test detection and gutter run configurations.
 */
#include "analysis/cpp_tests.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

namespace ts_ide
{

e_cpp_test_framework cpp_test_framework(const QTextDocument* document)
{
    static const QRegularExpression include(QStringLiteral(R"(^\s*#\s*include\s*[<"]([^>"]+)[>"])"));
    int lines = 0;
    for (QTextBlock block = document->firstBlock(); block.isValid() && lines < 400; block = block.next(), ++lines)
    {
        const QRegularExpressionMatch m = include.match(block.text());
        if (!m.hasMatch())
        {
            continue;
        }
        const QString header = m.captured(1).toLower();
        if (header.startsWith(QLatin1String("gtest/")) || header.startsWith(QLatin1String("gmock/")))
        {
            return e_cpp_test_framework::gtest;
        }
        if (header.contains(QLatin1String("catch")))
        {
            return e_cpp_test_framework::catch2;
        }
        if (header.contains(QLatin1String("doctest")))
        {
            return e_cpp_test_framework::doctest;
        }
        if (header.startsWith(QLatin1String("boost/test/")))
        {
            return e_cpp_test_framework::boost;
        }
    }
    return e_cpp_test_framework::none;
}

namespace
{

/**
 * @brief Returns the Boost.Test suite path open at a line (BOOST_AUTO_TEST_SUITE / _END nesting).
 * @param document     Document.
 * @param block_number Line.
 * @return "outer/inner" (empty at file level).
 */
QString boost_suite_at(const QTextDocument* document, int block_number)
{
    static const QRegularExpression open(QStringLiteral(R"(^\s*BOOST_(?:AUTO|FIXTURE)_TEST_SUITE\s*\(\s*(\w+))"));
    static const QRegularExpression close(QStringLiteral(R"(^\s*BOOST_AUTO_TEST_SUITE_END\s*\()"));
    QStringList stack;
    for (QTextBlock block = document->firstBlock(); block.isValid() && block.blockNumber() < block_number;
         block = block.next())
    {
        const QString text = block.text();
        if (const QRegularExpressionMatch m = open.match(text); m.hasMatch())
        {
            stack << m.captured(1);
        }
        else if (close.match(text).hasMatch() && !stack.isEmpty())
        {
            stack.removeLast();
        }
    }
    return stack.join(QLatin1Char('/'));
}

} // namespace

bool cpp_test_at(const QTextDocument* document, int block_number, cpp_test_t* test)
{
    const QTextBlock block = document->findBlockByNumber(block_number);
    if (!block.isValid())
    {
        return false;
    }
    const QString text = block.text();
    // Cheap rejection: every test macro starts with one of these words.
    if (!text.contains(QLatin1String("TEST")) && !text.contains(QLatin1String("SCENARIO")))
    {
        return false;
    }
    static const QRegularExpression gtest(
        QStringLiteral(R"(^\s*(?:TEST|TEST_F|TEST_P|TYPED_TEST|TYPED_TEST_P)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\))"));
    static const QRegularExpression catch_case(QStringLiteral(
        R"re(^\s*(?:TEST_CASE|SCENARIO|TEMPLATE_TEST_CASE|TEST_CASE_METHOD|TEST_CASE_FIXTURE|TEST_CASE_TEMPLATE)\s*\(\s*(?:\w+\s*,\s*)?"((?:[^"\\]|\\.)*)")re"));
    static const QRegularExpression doctest_suite(QStringLiteral(R"re(^\s*TEST_SUITE\s*\(\s*"((?:[^"\\]|\\.)*)")re"));
    static const QRegularExpression boost_case(
        QStringLiteral(R"(^\s*BOOST_(?:AUTO|FIXTURE|DATA)_TEST_CASE(?:_TEMPLATE)?\s*\(\s*(\w+))"));
    static const QRegularExpression boost_suite(
        QStringLiteral(R"(^\s*BOOST_(?:AUTO|FIXTURE)_TEST_SUITE\s*\(\s*(\w+))"));

    cpp_test_t found;
    if (const QRegularExpressionMatch m = gtest.match(text); m.hasMatch())
    {
        found = { e_cpp_test_framework::gtest, m.captured(1), m.captured(2) };
    }
    else if (const QRegularExpressionMatch b = boost_case.match(text); b.hasMatch())
    {
        found = { e_cpp_test_framework::boost, boost_suite_at(document, block_number), b.captured(1) };
    }
    else if (const QRegularExpressionMatch s = boost_suite.match(text); s.hasMatch())
    {
        const QString outer = boost_suite_at(document, block_number);
        found = { e_cpp_test_framework::boost, outer.isEmpty() ? s.captured(1) : outer + '/' + s.captured(1), {} };
    }
    else if (const QRegularExpressionMatch c = catch_case.match(text); c.hasMatch())
    {
        const e_cpp_test_framework fw = cpp_test_framework(document);
        found = { fw == e_cpp_test_framework::doctest ? fw : e_cpp_test_framework::catch2, {}, c.captured(1) };
    }
    else if (const QRegularExpressionMatch d = doctest_suite.match(text); d.hasMatch())
    {
        found = { e_cpp_test_framework::doctest, d.captured(1), {} };
    }
    else
    {
        return false;
    }
    if (test)
    {
        *test = found;
    }
    return true;
}

QString cpp_target_of_file(const QString& path, const QString& database_dir)
{
    QFile file(QDir(database_dir).filePath(QStringLiteral("compile_commands.json")));
    if (database_dir.isEmpty() || !file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    const QString wanted = QFileInfo(path).canonicalFilePath();
    static const QRegularExpression object(QStringLiteral(R"(CMakeFiles/([^/\s]+)\.dir/)"));
    for (const QJsonValue& value : QJsonDocument::fromJson(file.readAll()).array())
    {
        const QJsonObject entry = value.toObject();
        const QString directory = entry.value(QStringLiteral("directory")).toString();
        if (QFileInfo(QDir(directory).absoluteFilePath(entry.value(QStringLiteral("file")).toString()))
                .canonicalFilePath() != wanted)
        {
            continue;
        }
        QString output = entry.value(QStringLiteral("output")).toString();
        if (output.isEmpty())
        {
            output = entry.value(QStringLiteral("command")).toString();
            for (const QJsonValue& a : entry.value(QStringLiteral("arguments")).toArray())
            {
                output += QLatin1Char(' ') + a.toString();
            }
        }
        const QRegularExpressionMatch m = object.match(output);
        if (m.hasMatch())
        {
            return m.captured(1);
        }
    }
    return {};
}

run_configuration_t cpp_test_configuration(const cpp_test_t& test, const QString& target)
{
    run_configuration_t c;
    const QString title = test.name.isEmpty() ? test.suite
                          : test.suite.isEmpty() || test.framework != e_cpp_test_framework::gtest
                              ? test.name
                              : test.suite + QLatin1Char('.') + test.name;
    switch (test.framework)
    {
    case e_cpp_test_framework::gtest:
        c = run_configuration_t::create(e_config_type::google_test, title);
        c.mode = QStringLiteral("Test");
        c.options = test.suite + QLatin1Char('.') + test.name;
        break;
    case e_cpp_test_framework::catch2:
        c = run_configuration_t::create(e_config_type::catch_test, title);
        c.mode = QStringLiteral("Test");
        c.options = test.name;
        // The TeamCity reporter feeds the test tree, as the reference's own Catch reporter does.
        c.arguments = QStringLiteral("-r teamcity");
        break;
    case e_cpp_test_framework::doctest:
        c = run_configuration_t::create(e_config_type::doctest, title);
        c.mode = test.name.isEmpty() ? QStringLiteral("Suite") : QStringLiteral("Test");
        c.options = test.name.isEmpty() ? test.suite : test.name;
        c.arguments = QStringLiteral("--reporters=junit");
        break;
    case e_cpp_test_framework::boost:
        c = run_configuration_t::create(e_config_type::cmake_application, title);
        c.arguments = QStringLiteral("--run_test=%1 --log_level=test_suite")
                          .arg(test.name.isEmpty()    ? test.suite
                               : test.suite.isEmpty() ? test.name
                                                      : test.suite + QLatin1Char('/') + test.name);
        break;
    case e_cpp_test_framework::none:
        return {};
    }
    c.extra = target;
    c.temporary = true;
    return c;
}

} // namespace ts_ide
