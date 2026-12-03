/**
 * @file dialogs/new_cpp_dialogs.h
 * @brief the reference "Create New C++ Class" / "New C/C++ Source File" / "New C/C++ Header File" dialogs,
 *        plus the CMakeLists.txt helpers they use for "Add to targets".
 */
#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

namespace ts_ide
{

/**
 * @brief A target declared with add_executable()/add_library() in some CMakeLists.txt.
 */
struct cmake_declared_target_t
{
    QString name;       ///< Target name.
    QString cmake_file; ///< Absolute path of the CMakeLists.txt declaring it.
    bool library = false; ///< True for add_library().
};

/**
 * @brief Lists the targets declared in the project's CMakeLists.txt files (build directories skipped).
 * @param project_root Project directory.
 * @return Targets in file order.
 */
std::vector<cmake_declared_target_t> cmake_declared_targets(const QString& project_root);

/**
 * @brief Appends source files to the argument list of a target's add_executable()/add_library() call,
 *        paths relative to the declaring CMakeLists.txt (what reference does for "Add to targets").
 * @param target Target.
 * @param files  Absolute file paths.
 * @return True if the CMakeLists.txt was changed.
 */
bool cmake_add_sources(const cmake_declared_target_t& target, const QStringList& files);

/**
 * @brief Which of the three C++ creation dialogs to show.
 */
enum class e_new_cpp_kind
{
    cpp_class,   ///< "Create New C++ Class".
    source_file, ///< "New C/C++ Source File".
    header_file  ///< "New C/C++ Header File".
};

/**
 * @brief The C/C++ "New" dialogs of reference (one class, layout per kind).
 *
 * After accept() the files are created by create_files(), which also writes the CMake target changes.
 */
class c_new_cpp_dialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Builds the dialog.
     * @param kind         Dialog flavour.
     * @param directory    Directory the files are created in.
     * @param project_root Project directory (for targets and include guards).
     * @param parent       Parent widget.
     */
    c_new_cpp_dialog(e_new_cpp_kind kind, const QString& directory, const QString& project_root,
                     QWidget* parent = nullptr);

    /**
     * @brief Writes the files and updates the selected targets.
     * @param error Receives a message on failure.
     * @return Created files (the one to open first comes first); empty on failure.
     */
    QStringList create_files(QString& error) const;

private:
    /** @brief Re-validates the input and updates the OK button / error line. */
    void validate();

    /**
     * @brief Returns the file names that would be created.
     * @return Absolute paths (header first for classes).
     */
    QStringList planned_files() const;

    e_new_cpp_kind m_kind;                       ///< Flavour.
    QString m_directory;                         ///< Target directory.
    QString m_root;                              ///< Project root.
    std::vector<cmake_declared_target_t> m_targets; ///< Declared CMake targets.
    QLineEdit* m_name = nullptr;                 ///< Class / file name.
    QLineEdit* m_file_base = nullptr;            ///< Filename base (classes).
    bool m_file_base_edited = false;             ///< User changed the filename base.
    QLineEdit* m_namespace = nullptr;            ///< Namespace (classes).
    QComboBox* m_type = nullptr;                 ///< Extension(s).
    QCheckBox* m_header_only = nullptr;          ///< Create header only (classes).
    QCheckBox* m_with_header = nullptr;          ///< Create an associated header (source files).
    QCheckBox* m_add_to_targets = nullptr;       ///< Add to targets.
    QListWidget* m_target_list = nullptr;        ///< Targets to add the files to.
    QLabel* m_error = nullptr;                   ///< Validation message.
    QWidget* m_ok = nullptr;                     ///< OK button.
};

} // namespace ts_ide
