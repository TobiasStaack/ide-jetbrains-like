/**
 * @file analysis/cpp_tests.h
 * @brief C/C++ unit test detection for the editor gutter (Google Test, Catch, Doctest, Boost.Test) and the
 *        temporary run configurations the gutter run icons create.
 */
#pragma once

#include "run/run_configuration.h"

#include <QString>

class QTextDocument;

namespace ts_ide
{

/**
 * @brief Unit test framework of a source file.
 */
enum class e_cpp_test_framework
{
    none,    ///< No test framework.
    gtest,   ///< Google Test.
    catch2,  ///< Catch.
    doctest, ///< Doctest.
    boost    ///< Boost.Test.
};

/**
 * @brief A test (or suite) declared on one line.
 */
struct cpp_test_t
{
    e_cpp_test_framework framework = e_cpp_test_framework::none; ///< Framework.
    QString suite;                                               ///< Suite / fixture (may be empty).
    QString name; ///< Test name (empty when the line declares a whole suite).
};

/**
 * @brief Detects the test framework from the includes of a document.
 * @param document Document.
 * @return Framework.
 */
e_cpp_test_framework cpp_test_framework(const QTextDocument* document);

/**
 * @brief Checks whether a line declares a test or test suite.
 * @param document     Document.
 * @param block_number 0-based line.
 * @param test         Receives the test (may be null).
 * @return True for TEST / TEST_F / TEST_CASE / BOOST_AUTO_TEST_CASE / ... lines.
 */
bool cpp_test_at(const QTextDocument* document, int block_number, cpp_test_t* test = nullptr);

/**
 * @brief Finds the CMake target that compiles a source file, from compile_commands.json object paths
 *        ("CMakeFiles/<target>.dir/...").
 * @param path         Source file.
 * @param database_dir Directory of compile_commands.json.
 * @return Target name (empty if unknown).
 */
QString cpp_target_of_file(const QString& path, const QString& database_dir);

/**
 * @brief Builds the temporary run configuration for a gutter test icon, as the reference does.
 * @param test   Test.
 * @param target CMake target.
 * @return Configuration (google_test / catch_test / doctest, or a CMake application for Boost.Test).
 */
run_configuration_t cpp_test_configuration(const cpp_test_t& test, const QString& target);

} // namespace ts_ide
