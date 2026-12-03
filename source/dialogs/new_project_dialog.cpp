/**
 * @file dialogs/new_project_dialog.cpp
 * @brief Implementation of c_new_project_dialog and c_clone_dialog.
 */
#include "ts_ide/dialogs/new_project_dialog.h"
#include "ts_ide/core/theme.h"
#include "ts_ide/vcs/git_service.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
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
    const QString git = QDir::home().filePath(QStringLiteral("git"));
    return QFileInfo(git).isDir() ? git : QDir::homePath();
}

} // namespace

bool c_new_project_dialog::create_project(const QString& directory, const QString& name, e_project_template kind,
                                          bool init_git, QString& error)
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
        ok &= write_file(directory, QStringLiteral("CMakeLists.txt"),
                         QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1 LANGUAGES CXX)\n\n"
                                        "set(CMAKE_CXX_STANDARD 17)\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
                                        "set(CMAKE_EXPORT_COMPILE_COMMANDS ON)\n\nadd_executable(%1 src/main.cpp)\n")
                             .arg(id));
        ok &= write_file(
            directory, QStringLiteral("src/main.cpp"),
            QStringLiteral("#include <iostream>\n\nint main()\n{\n    std::cout << \"Hello, %1!\" << std::endl;\n"
                           "    return 0;\n}\n")
                .arg(name));
        ignore += QStringLiteral("build/\n");
        break;
    case e_project_template::c_cmake:
        ok &= write_file(directory, QStringLiteral("CMakeLists.txt"),
                         QStringLiteral("cmake_minimum_required(VERSION 3.20)\nproject(%1 LANGUAGES C)\n\n"
                                        "set(CMAKE_C_STANDARD 17)\nset(CMAKE_EXPORT_COMPILE_COMMANDS ON)\n\n"
                                        "add_executable(%1 src/main.c)\n")
                             .arg(id));
        ok &= write_file(directory, QStringLiteral("src/main.c"),
                         QStringLiteral("#include <stdio.h>\n\nint main(void)\n{\n    printf(\"Hello, %1!\\n\");\n"
                                        "    return 0;\n}\n")
                             .arg(name));
        ignore += QStringLiteral("build/\n");
        break;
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
    resize(820, 520);
    setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));

    auto* root = new QHBoxLayout(this);
    m_templates = new QListWidget(this);
    m_templates->setFixedWidth(230);
    m_templates->setFrameShape(QFrame::NoFrame);
    m_templates->setStyleSheet(QStringLiteral("QListWidget { background: %1; }").arg(pal.window_bg.name()));
    const std::pair<const char*, e_project_template> templates[] = { { "C++ (CMake)", e_project_template::cpp_cmake },
                                                                     { "C (CMake)", e_project_template::c_cmake },
                                                                     { "Java (Maven)", e_project_template::java_maven },
                                                                     { "Python", e_project_template::python },
                                                                     { "Node.js", e_project_template::node },
                                                                     { "TypeScript (Node.js)",
                                                                       e_project_template::typescript },
                                                                     { "Go", e_project_template::go },
                                                                     { "Rust (Cargo)", e_project_template::rust },
                                                                     { "Empty Project", e_project_template::empty } };
    for (const auto& [label, kind] : templates)
    {
        auto* item = new QListWidgetItem(QString::fromLatin1(label), m_templates);
        item->setData(Qt::UserRole, static_cast<int>(kind));
    }
    m_templates->setCurrentRow(0);
    root->addWidget(m_templates);

    auto* right = new QVBoxLayout();
    auto* form = new QFormLayout();
    form->setVerticalSpacing(12);
    m_name = new QLineEdit(QStringLiteral("untitled"), this);
    m_location = new QLineEdit(default_location(), this);
    auto* browse = new QPushButton(tr("..."), this);
    browse->setFixedWidth(36);
    auto* location_row = new QHBoxLayout();
    location_row->addWidget(m_location);
    location_row->addWidget(browse);
    m_git = new QCheckBox(tr("Create Git repository"), this);
    m_git->setChecked(true);
    m_preview = new QLabel(this);
    m_preview->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
    form->addRow(tr("Name:"), m_name);
    form->addRow(tr("Location:"), location_row);
    form->addRow(QString(), m_preview);
    form->addRow(QString(), m_git);
    right->addLayout(form);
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

    auto update_preview = [this]()
    {
        m_preview->setText(
            tr("Project will be created in: %1").arg(QDir(m_location->text()).filePath(m_name->text().trimmed())));
    };
    update_preview();
    connect(m_name, &QLineEdit::textChanged, this, update_preview);
    connect(m_location, &QLineEdit::textChanged, this, update_preview);
    connect(browse, &QPushButton::clicked, this,
            [this]()
            {
                const QString dir = QFileDialog::getExistingDirectory(this, tr("Location"), m_location->text());
                if (!dir.isEmpty())
                {
                    m_location->setText(dir);
                }
            });
    connect(create_button, &QPushButton::clicked, this, &c_new_project_dialog::create);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

QString c_new_project_dialog::project_path() const
{
    return m_path;
}

void c_new_project_dialog::create()
{
    const QString name = m_name->text().trimmed();
    if (name.isEmpty() || name.contains(QLatin1Char('/')))
    {
        m_preview->setText(tr("Enter a valid project name"));
        return;
    }
    const QString path = QDir(m_location->text()).filePath(name);
    if (QDir(path).exists() && !QDir(path).isEmpty())
    {
        m_preview->setText(tr("Directory %1 already exists and is not empty").arg(path));
        return;
    }
    QString error;
    const auto kind = static_cast<e_project_template>(m_templates->currentItem()->data(Qt::UserRole).toInt());
    if (!create_project(path, name, kind, m_git->isChecked(), error))
    {
        m_preview->setText(error);
        return;
    }
    m_path = path;
    accept();
}

c_clone_dialog::c_clone_dialog(QWidget* parent) : QDialog(parent)
{
    const palette_t& pal = get_palette();
    setWindowTitle(tr("Clone Repository"));
    resize(640, 220);
    setStyleSheet(QStringLiteral("QDialog { background: %1; }").arg(pal.window_bg.name()));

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
    m_status->setStyleSheet(QStringLiteral("color: %1;").arg(pal.text_muted.name()));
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
