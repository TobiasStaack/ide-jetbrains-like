/**
 * @file app/cpp_actions.h
 * @brief IDE-style C/C++ editor actions that work on plain text and the CMake build tree:
 *        Switch Header/Source, Generate popup, Document, Show Assembly, target membership.
 */
#pragma once

#include <QString>
#include <QStringList>

class QPoint;
class QWidget;

namespace ts_ide
{

class c_code_editor;

/**
 * @brief Kinds offered by the reference "Generate" (Alt+Insert) popup.
 */
enum class e_cpp_generate
{
    definitions,     ///< Definitions (clangd "Define outline").
    constructor,     ///< Constructor.
    destructor,      ///< Destructor.
    copy_move,       ///< Copy and move operations.
    getters_setters, ///< Getters and setters.
    missing_members, ///< Missing members (clangd).
    overriding,      ///< Overriding members (clangd).
    equality,        ///< operator== / operator!=.
    relational,      ///< operator< > <= >=.
    stream,          ///< operator<<.
    hash,            ///< std::hash specialisation.
    swap             ///< swap() member + free function.
};

/**
 * @brief Returns the header/source counterpart of a file (foo.cpp ↔ foo.h/.hpp, also across include/ ↔ source/ trees).
 * @param path         File path.
 * @param project_root Project directory (used for the include/source mirror lookup).
 * @return Existing counterpart or empty.
 */
QString cpp_counterpart_file(const QString& path, const QString& project_root);

/**
 * @brief Returns whether a path is a C/C++ translation unit (.c, .cc, .cpp, .cxx, .c++, .m, .mm).
 * @param path File path.
 * @return True for sources (headers excluded).
 */
bool cpp_is_source(const QString& path);

/**
 * @brief Returns whether a path is a C/C++ header.
 * @param path File path.
 * @return True for .h/.hh/.hpp/.hxx/.inl.
 */
bool cpp_is_header(const QString& path);

/**
 * @brief Checks whether a source file appears in a build directory's compile_commands.json.
 * @param path      Source file.
 * @param build_dir Build directory (empty = unknown).
 * @return 1 = listed, 0 = not listed, -1 = no compile database available (cannot tell).
 */
int cpp_in_compile_database(const QString& path, const QString& build_dir);

/**
 * @brief Builds the compiler invocation that emits assembly for a file, from compile_commands.json.
 * @param path      Source file.
 * @param build_dir Build directory.
 * @param output    Path of the .s / .asm file to produce.
 * @param program   Receives the compiler executable.
 * @param arguments Receives the arguments.
 * @param directory Receives the working directory.
 * @return True if an entry was found.
 */
bool cpp_assembly_command(const QString& path, const QString& build_dir, const QString& output, QString& program,
                          QStringList& arguments, QString& directory);

/**
 * @brief Inserts a Doxygen comment stub for the declaration on (or after) the caret line ("Document").
 * @param editor Editor.
 */
void cpp_document(c_code_editor* editor);

/**
 * @brief Generates code for the class around the caret (text-based; clangd-backed kinds return false).
 * @param editor Editor.
 * @param kind   What to generate.
 * @param error  Receives a message on failure.
 * @return True if code was inserted.
 */
bool cpp_generate(c_code_editor* editor, e_cpp_generate kind, QString& error);

/**
 * @brief Name of the class/struct enclosing the caret (empty outside a class).
 * @param editor Editor.
 * @return Class name.
 */
QString cpp_enclosing_class(c_code_editor* editor);

} // namespace ts_ide
