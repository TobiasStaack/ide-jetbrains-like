/**
 * @file dialogs/new_project_dialog.cpp
 * @brief Implementation of c_new_project_dialog and c_clone_dialog.
 */
#include "dialogs/new_project_dialog.h"
#include "core/theme.h"
#include "dialogs/settings_pages_appearance.h"
#include "vcs/git_service.h"
#include "widgets/flat_button.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

/**
 * @brief Writes a text file (creating parent directories).
 * @param root     Project directory.
 * @param relative Relative path.
 * @param content  File content.
 * @return True on success.
 */
bool write_file(const QString& root, const QString& relative, const QString& content)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        return false;
    }
    file.write(content.toUtf8());
    return file.commit();
}

/**
 * @brief Turns a project name into a valid identifier ("my-app" → "my_app").
 * @param name Project name.
 * @return Identifier.
 */
QString identifier(const QString& name)
{
    QString id;
    for (QChar c : name)
    {
        id += c.isLetterOrNumber() ? c.toLower() : QLatin1Char('_');
    }
    if (id.isEmpty() || id.at(0).isDigit())
    {
        id.prepend(QLatin1Char('p'));
    }
    return id;
}

/**
 * @brief Default directory for new projects.
 * @return ~/git if it exists, otherwise the home directory.
 */
QString default_location()
{
    // Settings › System Settings › Default project directory.
    const QString configured = ide_option(QStringLiteral("system/default_project_dir")).toString();
    if (!configured.isEmpty() && QFileInfo(configured).isDir())
    {
        return configured;
    }
    const QString git = QDir::home().filePath(QStringLiteral("git"));
    return QFileInfo(git).isDir() ? git : QDir::home().filePath(QStringLiteral("TSIdeProjects"));
}

/**
 * @brief First free "untitled", "untitled1", ... directory inside a location.
 * @param location Parent directory.
 * @return Absolute path.
 */
QString unique_project_path(const QString& location)
{
    QString path = QDir(location).filePath(QStringLiteral("untitled"));
    for (int i = 1; QFileInfo::exists(path); ++i)
    {
        path = QDir(location).filePath(QStringLiteral("untitled%1").arg(i));
    }
    return QDir::toNativeSeparators(path);
}

/**
 * @brief Number from a standard label ("C++20" -> "20", "C17" -> "17").
 */
QString standard_number(const QString& standard, const QString& fallback)
{
    QString digits;
    for (QChar c : standard)
    {
        if (c.isDigit())
        {
            digits += c;
        }
    }
    return digits.isEmpty() ? fallback : digits;
}

/// main.cpp reference writes when "Add onboarding tips" is checked (shortcuts of this IDE).
const char* const k_cpp_main_tips = R"(#include <iostream>

// TIP To <b>Run</b> code, press Shift+F10 or click the ▶ icon in the gutter.
int main() {
    // TIP Press Shift+F6 when your caret is at the <b>lang</b> variable name to see how the IDE can help you rename it.
    auto lang = "C++";
    std::cout << "Hello and welcome to " << lang << "!
";

    for (int i = 1; i <= 5; i++) {
        // TIP Press Shift+F9 to start debugging your code.
        std::cout << "i = " << i << std::endl;
    }

    return 0;
}
)";

/// main.c with onboarding tips.
const char* const k_c_main_tips = R"(#include <stdio.h>

// TIP To <b>Run</b> code, press Shift+F10 or click the ▶ icon in the gutter.
int main(void) {
    // TIP Press Shift+F6 when your caret is at the <b>lang</b> variable name to see how the IDE can help you rename it.
    const char* lang = "C";
    printf("Hello and welcome to %s!
", lang);

    for (int i = 1; i <= 5; i++) {
        // TIP Press Shift+F9 to start debugging your code.
        printf("i = %d
", i);
    }

    return 0;
}
)";

} // namespace

bool c_new_project_dialog::create_project(const QString& directory, const QString& name, e_project_template kind,
                                          bool init_git, QString& error, const project_options_t& options)
{
    if (!QDir().mkpath(directory))
    {
        error = QObject::tr("Cannot create %1").arg(directory);
        return false;
    }
    const QString id = identifier(name);
    QString ignore = QStringLiteral(".idea/\n.vscode/\n");
    bool ok = true;

    switch (kind)
    {
    case e_project_template::cpp_cmake:
        // Same files the reference "C++ Executable" template writes.
        ok &= write_file(directory, QStringLiteral("CMakeLists.txt"),
                         QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1)\n\n"
                                        "set(CMAKE_CXX_STANDARD %2)\n\nadd_executable(%1 main.cpp)\n")
                             .arg(id, standard_number(options.standard, QStringLiteral("20"))));
        ok &= write_file(
            directory, QStringLiteral("main.cpp"),
            options.onboarding_tips
                ? QString::fromUtf8(k_cpp_main_tips)
                : QStringLiteral("#include <iostream>\n\nint main() {\n    std::cout << \"Hello, World!\" << "
                                 "std::endl;\n    return 0;\n}\n"));
        ignore += QStringLiteral("build/\ncmake-build-*/\n");
        break;
    case e_project_template::cpp_library:
    {
        const QString guard = id.toUpper() + QStringLiteral("_LIBRARY_H");
        ok &= write_file(directory, QStringLiteral("CMakeLists.txt"),
                         QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1)\n\n"
                                        "set(CMAKE_CXX_STANDARD %2)\n\nadd_library(%1 %3 library.cpp)\n")
                             .arg(id, standard_number(options.standard, QStringLiteral("20")),
                                  options.shared_library ? QStringLiteral("SHARED") : QStringLiteral("STATIC")));
        ok &= write_file(directory, QStringLiteral("library.h"),
                         QStringLiteral("#ifndef %1\n#define %1\n\nvoid hello();\n\n#endif //%1\n").arg(guard));
        ok &= write_file(directory, QStringLiteral("library.cpp"),
                         QStringLiteral("#include \"library.h\"\n\n#include <iostream>\n\nvoid hello() {\n"
                                        "    std::cout << \"Hello, World!\" << std::endl;\n}\n"));
        ignore += QStringLiteral("build/\ncmake-build-*/\n");
        break;
    }
    case e_project_template::c_cmake:
        ok &= write_file(directory, QStringLiteral("CMakeLists.txt"),
                         QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1 C)\n\n"
                                        "set(CMAKE_C_STANDARD %2)\n\nadd_executable(%1 main.c)\n")
                             .arg(id, standard_number(options.standard, QStringLiteral("11"))));
        ok &= write_file(
            directory, QStringLiteral("main.c"),
            options.onboarding_tips
                ? QString::fromUtf8(k_c_main_tips)
                : QStringLiteral("#include <stdio.h>\n\nint main(void) {\n    printf(\"Hello, World!\\n\");\n"
                                 "    return 0;\n}\n"));
        ignore += QStringLiteral("build/\ncmake-build-*/\n");
        break;
    case e_project_template::c_library:
    {
        const QString guard = id.toUpper() + QStringLiteral("_LIBRARY_H");
        ok &= write_file(directory, QStringLiteral("CMakeLists.txt"),
                         QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1 C)\n\n"
                                        "set(CMAKE_C_STANDARD %2)\n\nadd_library(%1 %3 library.c)\n")
                             .arg(id, standard_number(options.standard, QStringLiteral("11")),
                                  options.shared_library ? QStringLiteral("SHARED") : QStringLiteral("STATIC")));
        ok &= write_file(directory, QStringLiteral("library.h"),
                         QStringLiteral("#ifndef %1\n#define %1\n\nvoid hello(void);\n\n#endif //%1\n").arg(guard));
        ok &= write_file(directory, QStringLiteral("library.c"),
                         QStringLiteral("#include \"library.h\"\n\n#include <stdio.h>\n\nvoid hello(void) {\n"
                                        "    printf(\"Hello, World!\\n\");\n}\n"));
        ignore += QStringLiteral("build/\ncmake-build-*/\n");
        break;
    }
    case e_project_template::java_maven:
        ok &= write_file(directory, QStringLiteral("pom.xml"),
                         QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8"?>
<project xmlns="http://maven.apache.org/POM/4.0.0"
         xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
         xsi:schemaLocation="http://maven.apache.org/POM/4.0.0 http://maven.apache.org/xsd/maven-4.0.0.xsd">
    <modelVersion>4.0.0</modelVersion>
    <groupId>org.example</groupId>
    <artifactId>%1</artifactId>
    <version>1.0-SNAPSHOT</version>
    <properties>
        <maven.compiler.release>17</maven.compiler.release>
        <project.build.sourceEncoding>UTF-8</project.build.sourceEncoding>
        <exec.mainClass>org.example.Main</exec.mainClass>
    </properties>
</project>
)")
                             .arg(id));
        ok &= write_file(
            directory, QStringLiteral("src/main/java/org/example/Main.java"),
            QStringLiteral("package org.example;\n\npublic class Main {\n    public static void main(String[] args) {\n"
                           "        System.out.println(\"Hello, %1!\");\n    }\n}\n")
                .arg(name));
        ignore += QStringLiteral("target/\n");
        break;
    case e_project_template::python:
        ok &= write_file(
            directory, QStringLiteral("main.py"),
            QStringLiteral("def main() -> None:\n    print(\"Hello, %1!\")\n\n\nif __name__ == \"__main__\":\n"
                           "    main()\n")
                .arg(name));
        ok &= write_file(directory, QStringLiteral("requirements.txt"), QString());
        ignore += QStringLiteral("__pycache__/\n.venv/\nvenv/\n*.pyc\n");
        break;
    case e_project_template::node:
        ok &= write_file(directory, QStringLiteral("package.json"),
                         QStringLiteral("{\n  \"name\": \"%1\",\n  \"version\": \"1.0.0\",\n  \"main\": \"index.js\",\n"
                                        "  \"scripts\": {\n    \"start\": \"node index.js\"\n  }\n}\n")
                             .arg(name.toLower()));
        ok &= write_file(directory, QStringLiteral("index.js"),
                         QStringLiteral("console.log(\"Hello, %1!\");\n").arg(name));
        ignore += QStringLiteral("node_modules/\n");
        break;
    case e_project_template::typescript:
        ok &= write_file(directory, QStringLiteral("package.json"),
                         QStringLiteral("{\n  \"name\": \"%1\",\n  \"version\": \"1.0.0\",\n  \"scripts\": {\n"
                                        "    \"build\": \"tsc\",\n    \"start\": \"tsc && node dist/index.js\"\n  },\n"
                                        "  \"devDependencies\": {\n    \"typescript\": \"^5.6.0\"\n  }\n}\n")
                             .arg(name.toLower()));
        ok &= write_file(
            directory, QStringLiteral("tsconfig.json"),
            QStringLiteral("{\n  \"compilerOptions\": {\n    \"target\": \"ES2022\",\n    \"module\": \"commonjs\",\n"
                           "    \"outDir\": \"dist\",\n    \"strict\": true\n  },\n  \"include\": [\"src\"]\n}\n"));
        ok &=
            write_file(directory, QStringLiteral("src/index.ts"),
                       QStringLiteral("const greeting: string = \"Hello, %1!\";\nconsole.log(greeting);\n").arg(name));
        ignore += QStringLiteral("node_modules/\ndist/\n");
        break;
    case e_project_template::go:
        ok &= write_file(directory, QStringLiteral("go.mod"), QStringLiteral("module %1\n\ngo 1.22\n").arg(id));
        ok &= write_file(
            directory, QStringLiteral("main.go"),
            QStringLiteral("package main\n\nimport \"fmt\"\n\nfunc main() {\n\tfmt.Println(\"Hello, %1!\")\n}\n")
                .arg(name));
        break;
    case e_project_template::rust:
        ok &= write_file(
            directory, QStringLiteral("Cargo.toml"),
            QStringLiteral("[package]\nname = \"%1\"\nversion = \"0.1.0\"\nedition = \"2021\"\n\n[dependencies]\n")
                .arg(id));
        ok &= write_file(directory, QStringLiteral("src/main.rs"),
                         QStringLiteral("fn main() {\n    println!(\"Hello, %1!\");\n}\n").arg(name));
        ignore += QStringLiteral("target/\n");
        break;
    case e_project_template::empty:
        break;
    }

    if (init_git)
    {
        ok &= write_file(directory, QStringLiteral(".gitignore"), ignore);
        QProcess::execute(QStringLiteral("git"),
                          { QStringLiteral("-C"), directory, QStringLiteral("init"), QStringLiteral("-q") });
    }
    if (!ok)
    {
        error = QObject::tr("Some files could not be written");
    }
    return ok;
}

c_new_project_dialog::c_new_project_dialog(QWidget* parent) : QDialog(parent)
{
    const palette_t& pal = get_palette();
    setWindowTitle(tr("New Project"));
    resize(860, 560);
    on_theme_changed(this,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));
                     });

    auto* root = new QHBoxLayout(this);
    // Left: template list with group headers, as in the reference.
    m_templates = new QListWidget(this);
    m_templates->setFixedWidth(240);
    m_templates->setFrameShape(QFrame::NoFrame);
    on_theme_changed(m_templates,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_templates->setStyleSheet(
                             QStringLiteral("QListWidget { background: %1; }").arg(pal.window_bg.name()));
                     });
    auto add_header = [this, &pal](const QString& text)
    {
        auto* item = new QListWidgetItem(text, m_templates);
        item->setFlags(Qt::NoItemFlags);
        QFont font = item->font();
        font.setPixelSize(11);
        item->setFont(font);
        set_themed_foreground(item, &palette_t::text_muted);
    };
    auto add_template = [this](const QString& text, e_project_template kind)
    {
        auto* item = new QListWidgetItem(text, m_templates);
        item->setData(Qt::UserRole, static_cast<int>(kind));
    };
    add_header(tr("C++"));
    add_template(tr("C++ Executable"), e_project_template::cpp_cmake);
    add_template(tr("C++ Library"), e_project_template::cpp_library);
    add_header(tr("C"));
    add_template(tr("C Executable"), e_project_template::c_cmake);
    add_template(tr("C Library"), e_project_template::c_library);
    add_header(tr("Other"));
    add_template(tr("Java (Maven)"), e_project_template::java_maven);
    add_template(tr("Python"), e_project_template::python);
    add_template(tr("Node.js"), e_project_template::node);
    add_template(tr("TypeScript (Node.js)"), e_project_template::typescript);
    add_template(tr("Go"), e_project_template::go);
    add_template(tr("Rust (Cargo)"), e_project_template::rust);
    add_template(tr("Empty Project"), e_project_template::empty);
    m_templates->setCurrentRow(1);
    root->addWidget(m_templates);

    // Right: Location / Language standard / Library type / onboarding tips.
    auto* right = new QVBoxLayout();
    auto* grid = new QGridLayout();
    grid->setVerticalSpacing(12);
    grid->setColumnStretch(1, 1);
    m_name = new QLineEdit(this);
    m_name->hide();
    m_location = new QLineEdit(unique_project_path(default_location()), this);
    // The reference browse extension: a folder icon button instead of an emoji push button.
    auto* browse = new c_flat_button(e_icon::folder, {}, e_button_style::ghost, this);
    browse->setFixedSize(28, 28);
    auto* location_row = new QHBoxLayout();
    location_row->addWidget(m_location);
    location_row->addWidget(browse);
    grid->addWidget(new QLabel(tr("Location:"), this), 0, 0);
    grid->addLayout(location_row, 0, 1);

    m_standard_row = new QWidget(this);
    auto* standard_layout = new QHBoxLayout(m_standard_row);
    standard_layout->setContentsMargins(0, 0, 0, 0);
    m_standard = new QComboBox(m_standard_row);
    m_standard->setMinimumWidth(140);
    standard_layout->addWidget(m_standard);
    standard_layout->addStretch(1);
    grid->addWidget(new QLabel(tr("Language standard:"), this), 1, 0);
    grid->addWidget(m_standard_row, 1, 1);

    m_library_row = new QWidget(this);
    auto* library_layout = new QHBoxLayout(m_library_row);
    library_layout->setContentsMargins(0, 0, 0, 0);
    m_library_type = new QComboBox(m_library_row);
    m_library_type->addItems({ QStringLiteral("static"), QStringLiteral("shared") });
    m_library_type->setMinimumWidth(140);
    library_layout->addWidget(m_library_type);
    library_layout->addStretch(1);
    grid->addWidget(new QLabel(tr("Library type:"), this), 2, 0);
    grid->addWidget(m_library_row, 2, 1);

    m_tips = new QCheckBox(tr("Add onboarding tips"), this);
    m_tips->setChecked(true);
    grid->addWidget(m_tips, 3, 1);
    m_git = new QCheckBox(tr("Create Git repository"), this);
    m_git->setChecked(false);
    grid->addWidget(m_git, 4, 1);
    m_preview = new QLabel(this);
    on_theme_changed(m_preview,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_preview->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    grid->addWidget(m_preview, 5, 1);
    right->addLayout(grid);
    right->addStretch(1);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* create_button = new QPushButton(tr("Create"), this);
    create_button->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    buttons->addWidget(create_button);
    buttons->addWidget(cancel);
    right->addLayout(buttons);
    root->addLayout(right, 1);

    connect(m_templates, &QListWidget::currentRowChanged, this, &c_new_project_dialog::update_options);
    connect(m_location, &QLineEdit::textChanged, this, [this]() { m_preview->clear(); });
    connect(browse, &QAbstractButton::clicked, this,
            [this]()
            {
                const QString dir = QFileDialog::getExistingDirectory(this, tr("Location"),
                                                                      QFileInfo(m_location->text()).absolutePath());
                if (!dir.isEmpty())
                {
                    m_location->setText(QDir::toNativeSeparators(dir));
                }
            });
    connect(create_button, &QPushButton::clicked, this, &c_new_project_dialog::create);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_options();
}

void c_new_project_dialog::update_options()
{
    const QListWidgetItem* item = m_templates->currentItem();
    if (!item)
    {
        return;
    }
    const auto kind = static_cast<e_project_template>(item->data(Qt::UserRole).toInt());
    const bool cpp = kind == e_project_template::cpp_cmake || kind == e_project_template::cpp_library;
    const bool c = kind == e_project_template::c_cmake || kind == e_project_template::c_library;
    const bool library = kind == e_project_template::cpp_library || kind == e_project_template::c_library;
    const bool executable = kind == e_project_template::cpp_cmake || kind == e_project_template::c_cmake;
    m_standard->clear();
    if (cpp)
    {
        m_standard->addItems({ QStringLiteral("C++26"), QStringLiteral("C++23"), QStringLiteral("C++20"),
                               QStringLiteral("C++17"), QStringLiteral("C++14"), QStringLiteral("C++11"),
                               QStringLiteral("C++98") });
        m_standard->setCurrentText(QStringLiteral("C++20"));
    }
    else if (c)
    {
        m_standard->addItems({ QStringLiteral("C23"), QStringLiteral("C17"), QStringLiteral("C11"),
                               QStringLiteral("C99"), QStringLiteral("C90") });
        m_standard->setCurrentText(QStringLiteral("C11"));
    }
    m_standard_row->setVisible(cpp || c);
    m_library_row->setVisible(library);
    m_tips->setVisible(executable);
    // The labels sit in the grid next to the rows; hide them together.
    for (QLabel* label : findChildren<QLabel*>())
    {
        if (label->text() == tr("Language standard:"))
        {
            label->setVisible(cpp || c);
        }
        else if (label->text() == tr("Library type:"))
        {
            label->setVisible(library);
        }
    }
}

QString c_new_project_dialog::project_path() const
{
    return m_path;
}

void c_new_project_dialog::create()
{
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(m_location->text().trimmed()));
    const QString name = QFileInfo(path).fileName();
    if (name.isEmpty())
    {
        m_preview->setText(tr("Enter a valid location"));
        return;
    }
    if (QDir(path).exists() && !QDir(path).isEmpty())
    {
        m_preview->setText(tr("Directory %1 already exists and is not empty").arg(QDir::toNativeSeparators(path)));
        return;
    }
    const QListWidgetItem* item = m_templates->currentItem();
    if (!item || !(item->flags() & Qt::ItemIsSelectable))
    {
        m_preview->setText(tr("Select a project template"));
        return;
    }
    QString error;
    project_options_t options;
    options.standard = m_standard->currentText();
    options.shared_library = m_library_type->currentIndex() == 1;
    options.onboarding_tips = m_tips->isChecked();
    const auto kind = static_cast<e_project_template>(item->data(Qt::UserRole).toInt());
    if (!create_project(path, name, kind, m_git->isChecked(), error, options))
    {
        m_preview->setText(error);
        return;
    }
    m_path = path;
    accept();
}

c_clone_dialog::c_clone_dialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Get from Version Control"));
    resize(640, 220);
    on_theme_changed(this,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));
                     });

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    m_url = new QLineEdit(this);
    m_url->setPlaceholderText(QStringLiteral("https://github.com/user/repo.git"));
    m_directory = new QLineEdit(default_location(), this);
    form->addRow(tr("URL:"), m_url);
    form->addRow(tr("Directory:"), m_directory);
    root->addLayout(form);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    on_theme_changed(m_status,
                     [=]()
                     {
                         const palette_t& pal = get_palette();
                         m_status->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
                     });
    root->addWidget(m_status);
    root->addStretch(1);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* clone = new QPushButton(tr("Clone"), this);
    clone->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    buttons->addWidget(clone);
    buttons->addWidget(cancel);
    root->addLayout(buttons);

    // Typing a URL suggests "<location>/<repo name>".
    connect(m_url, &QLineEdit::textEdited, this,
            [this](const QString& url)
            {
                QString repo = url.section(QLatin1Char('/'), -1).section(QLatin1Char(':'), -1);
                if (repo.endsWith(QLatin1String(".git")))
                {
                    repo.chop(4);
                }
                const QString base = QFileInfo(m_directory->text()).isDir()
                                         ? m_directory->text()
                                         : QFileInfo(m_directory->text()).absolutePath();
                if (!repo.isEmpty())
                {
                    m_directory->setText(QDir(base).filePath(repo));
                }
            });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(clone, &QPushButton::clicked, this,
            [this, clone]()
            {
                const QString url = m_url->text().trimmed();
                const QString directory = m_directory->text().trimmed();
                if (url.isEmpty() || directory.isEmpty())
                {
                    return;
                }
                clone->setEnabled(false);
                m_status->setText(tr("Cloning %1 …").arg(url));
                c_git_service::clone(url, directory, this,
                                     [this, clone, directory](int code, const QString& output)
                                     {
                                         clone->setEnabled(true);
                                         if (code != 0)
                                         {
                                             m_status->setText(output.trimmed().isEmpty() ? tr("Clone failed")
                                                                                          : output.trimmed());
                                             m_status->setStyleSheet(QStringLiteral("color: #e55b4b;"));
                                             return;
                                         }
                                         m_path = directory;
                                         accept();
                                     });
            });
}

QString c_clone_dialog::cloned_path() const
{
    return m_path;
}

} // namespace ts_ide
