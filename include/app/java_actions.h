/**
 * @file app/java_actions.h
 * @brief Text-based Java fallbacks used when no Java language server is installed:
 *        class and field detection, the Generate (Alt+Insert) code, and Show Bytecode helpers.
 */
#pragma once

#include <QString>
#include <QStringList>
#include <vector>

#include "views/structure_view.h"

class QTextDocument;

namespace ts_ide
{

/**
 * @brief Kinds offered by the reference Java "Generate" (Alt+Insert) popup.
 */
enum class e_java_generate
{
    constructor,       ///< Constructor.
    getter,            ///< Getter.
    setter,            ///< Setter.
    getter_and_setter, ///< Getter and Setter.
    equals_hash_code,  ///< equals() and hashCode().
    to_string          ///< toString().
};

/**
 * @brief A field of a Java class found by the text scanner.
 */
struct java_field_t
{
    QString type;           ///< Declared type, e.g. "List<String>".
    QString name;           ///< Field name.
    bool is_static = false; ///< Declared static.
    bool is_final = false;  ///< Declared final.
};

/**
 * @brief A Java type declaration (class, interface, enum or record) found by the text scanner.
 */
struct java_class_t
{
    QString name;                                  ///< Simple name.
    QString kind;                                  ///< "class", "interface", "enum" or "record".
    int body_open = -1;                            ///< Offset of the opening brace.
    int body_close = -1;                           ///< Offset of the closing brace.
    std::vector<java_field_t> fields;              ///< Fields declared directly in the body.
    QStringList methods;                           ///< Names of methods declared directly in the body.
    std::vector<std::pair<int, int>> member_spans; ///< Start and end offsets of the direct members.
};

/**
 * @brief Finds the innermost Java type declaration that contains an offset.
 * @param text   Source text.
 * @param offset Character offset (the caret).
 * @param out    Receives the declaration.
 * @return True if the offset lies inside a type body.
 */
bool java_enclosing_class(const QString& text, int offset, java_class_t& out);

/**
 * @brief Returns the package declared by a Java source ("" for the default package).
 * @param text Source text.
 * @return Package name.
 */
QString java_package(const QString& text);

/**
 * @brief Generates code for a class and inserts it into the text before the closing brace of the class.
 * @param text   Source text, modified in place.
 * @param offset Caret offset.
 * @param kind   What to generate.
 * @param error  Receives a message when nothing can be generated.
 * @param caret  Receives the offset of the inserted code.
 * @return True on success.
 */
bool java_generate(QString& text, int offset, e_java_generate kind, QString& error, int& caret);

/**
 * @brief Finds a compiled class file for a Java class under the usual output folders of a project.
 * @param project_dir   Project root.
 * @param qualified     Fully qualified class name.
 * @param newer_than_ms Only accept class files modified after this time (milliseconds since epoch), 0 for any.
 * @return Path of the class file or an empty string.
 */
QString java_find_class_file(const QString& project_dir, const QString& qualified, qint64 newer_than_ms);

/**
 * @brief Syntax-only outline of a Java file for the Structure tool window (types, fields, constructors, methods).
 * @param text Source text.
 * @return Top-level types with their members as children.
 */
std::vector<structure_symbol_t> java_outline(const QString& text);

/**
 * @brief A test found at a gutter line: a test class declaration or a @Test method.
 */
struct java_test_t
{
    QString qualified_class; ///< Fully qualified class name.
    QString method;          ///< Test method (empty for the whole class).
};

/**
 * @brief Returns whether a line declares a JUnit test method or a class that contains test methods.
 * @param document Document.
 * @param block    0-based line.
 * @param out      Receives the test (may be nullptr).
 * @return True for a test line.
 */
bool java_test_at(const QTextDocument* document, int block, java_test_t* out = nullptr);

/**
 * @brief A detected JDK.
 */
struct java_jdk_t
{
    QString name;    ///< Display name, e.g. "openjdk-21".
    QString home;    ///< JDK home directory.
    QString version; ///< Version from the release file, e.g. "21.0.5".
    QString vendor;  ///< Implementor from the release file.
};

/**
 * @brief Detects installed JDKs (JAVA_HOME, /usr/lib/jvm, ~/.jdks, SDKMAN, the javac on the PATH).
 * @return JDKs without duplicates.
 */
std::vector<java_jdk_t> java_detect_jdks();

/**
 * @brief Finds the JUnit Platform console launcher jar in the local Maven/Gradle caches or /usr/share/java.
 * @return Jar path or an empty string.
 */
QString java_find_junit_console();

} // namespace ts_ide
