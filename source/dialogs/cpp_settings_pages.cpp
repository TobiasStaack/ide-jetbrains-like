/**
 * @file dialogs/cpp_settings_pages.cpp
 * @brief Implementation of c_cpp_settings_pages.
 */
#include "dialogs/cpp_settings_pages.h"

#include "cmake/cmake_model.h"
#include "core/theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace ts_ide
{

namespace
{

/** CLion's default "Clang Errors and Warnings" flags. */
const char* const k_default_flags = "-Wno-unused-variable,-Wno-infinite-recursion,-Wno-array-bounds,"
                                    "-Wno-return-stack-address";

QSettings store()
{
    return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide"));
}

QLabel* muted(QWidget* parent, const QString& text)
{
    auto* l = new QLabel(text, parent);
    l->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
    l->setWordWrap(true);
    return l;
}

QLabel* link(QWidget* parent, const QString& text)
{
    auto* l = new QLabel(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none;\">%2</a>")
                             .arg(get_palette().link.name(), text.toHtmlEscaped()),
                         parent);
    l->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    return l;
}

QLabel* section(QWidget* parent, const QString& text)
{
    auto* l = new QLabel(text, parent);
    QFont f = l->font();
    f.setBold(true);
    l->setFont(f);
    return l;
}

/** @brief Page with a vertical layout and top alignment. */
QWidget* make_page(QVBoxLayout*& layout)
{
    auto* page = new QWidget();
    layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    return page;
}

QToolButton* tool(QWidget* parent, const QString& text, const QString& tip)
{
    auto* b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFixedSize(24, 22);
    return b;
}

/** @brief First line of "<program> --version", or empty. */
QString version_of(const QString& program)
{
    const QString exe = QStandardPaths::findExecutable(program);
    if (exe.isEmpty())
    {
        return {};
    }
    QProcess p;
    p.start(exe, { QStringLiteral("--version") });
    if (!p.waitForFinished(3000))
    {
        p.kill();
        return {};
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    return out.section(QLatin1Char('\n'), 0, 0);
}

/** @brief Whether the project tree contains a file with one of the names (shallow, skips build dirs). */
bool project_has(const QString& root, const QStringList& names)
{
    if (root.isEmpty())
    {
        return false;
    }
    QDirIterator it(root, names, QDir::Files, QDirIterator::Subdirectories);
    int checked = 0;
    while (it.hasNext() && checked < 2000)
    {
        const QString path = it.next();
        ++checked;
        const QString rel = QDir(root).relativeFilePath(path);
        if (rel.startsWith(QLatin1String("cmake-build-")) || rel.startsWith(QLatin1String("build/")) ||
            rel.startsWith(QLatin1String(".git/")))
        {
            continue;
        }
        return true;
    }
    return false;
}

/** @brief Empty-state page ("No Makefile project detected"). */
QWidget* empty_state_page(const QString& text, const QString& detail)
{
    QVBoxLayout* v = nullptr;
    QWidget* page = make_page(v);
    v->addStretch(1);
    auto* label = new QLabel(text, page);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
    v->addWidget(label);
    if (!detail.isEmpty())
    {
        auto* d = muted(page, detail);
        d->setAlignment(Qt::AlignCenter);
        v->addWidget(d);
    }
    v->addStretch(2);
    return page;
}

} // namespace

c_cpp_settings_pages::c_cpp_settings_pages(const QString& project_root, QObject* parent) : QObject(parent)
{
    QSettings s = store();

    // --- Languages & Frameworks › C/C++ (overview with links) ---
    {
        QVBoxLayout* v = nullptr;
        m_cpp = make_page(v);
        v->addWidget(muted(m_cpp, tr("Configure C/C++ language support: code analysis, code generation and the "
                                     "language engine.")));
        for (const QString& title : { tr("General"), tr("Clang-Tidy"), tr("Clangd"), tr("Code Generation"),
                                      tr("Order of #includes") })
        {
            QLabel* l = link(m_cpp, title);
            const bool available = title == tr("Clang-Tidy") || title == tr("Clangd");
            l->setEnabled(available);
            connect(l, &QLabel::linkActivated, this, [this, title]() { emit open_page(title); });
            v->addWidget(l);
        }
        v->addStretch(1);
    }

    // --- C/C++ › Clangd ---
    {
        QVBoxLayout* v = nullptr;
        m_clangd = make_page(v);
        v->addWidget(section(m_clangd, tr("Clang Errors and Warnings")));
        auto* row = new QWidget(m_clangd);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        m_show_diagnostics = new QCheckBox(tr("Show errors and warnings from clangd"), row);
        m_show_diagnostics->setChecked(s.value(QStringLiteral("cpp/clangd_diagnostics"), true).toBool());
        h->addWidget(m_show_diagnostics);
        QLabel* flags_link = link(row, tr("diagnostic flags"));
        flags_link->setToolTip(QStringLiteral("https://clang.llvm.org/docs/DiagnosticsReference.html"));
        h->addWidget(flags_link);
        h->addStretch(1);
        v->addWidget(row);
        m_diagnostic_flags =
            new QLineEdit(s.value(QStringLiteral("cpp/clangd_flags"), QString::fromLatin1(k_default_flags)).toString(),
                          m_clangd);
        m_diagnostic_flags->setEnabled(m_show_diagnostics->isChecked());
        connect(m_show_diagnostics, &QCheckBox::toggled, m_diagnostic_flags, &QWidget::setEnabled);
        v->addWidget(m_diagnostic_flags);
        v->addSpacing(8);
        v->addWidget(section(m_clangd, tr("Clang-Tidy and CLion Inspections")));
        m_tidy_via_clangd =
            new QCheckBox(tr("Use clang-tidy via clangd (also enables some built-in inspections)"), m_clangd);
        m_tidy_via_clangd->setChecked(s.value(QStringLiteral("cpp/clangd_tidy"), true).toBool());
        m_tidy_via_clangd->setToolTip(tr("Passes --clang-tidy to clangd. Checks are read from .clang-tidy files."));
        v->addWidget(m_tidy_via_clangd);
        v->addStretch(1);
        const QString version = version_of(QStringLiteral("clangd"));
        v->addWidget(muted(m_clangd, version.isEmpty() ? tr("clangd was not found in PATH")
                                                       : tr("clangd version: %1").arg(version)));
    }

    // --- C/C++ › Clang-Tidy ---
    {
        QVBoxLayout* v = nullptr;
        m_clang_tidy = make_page(v);
        auto* row = new QWidget(m_clang_tidy);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        m_external_tidy = new QCheckBox(tr("Use external Clang-Tidy instead of the built-in one:"), row);
        m_external_tidy->setChecked(s.value(QStringLiteral("cpp/external_tidy"), false).toBool());
        m_external_tidy_path = new QLineEdit(s.value(QStringLiteral("cpp/external_tidy_path")).toString(), row);
        m_external_tidy_path->setEnabled(m_external_tidy->isChecked());
        auto* browse = tool(row, QStringLiteral("📁"), tr("Browse"));
        browse->setEnabled(m_external_tidy->isChecked());
        connect(m_external_tidy, &QCheckBox::toggled, m_external_tidy_path, &QWidget::setEnabled);
        connect(m_external_tidy, &QCheckBox::toggled, browse, &QWidget::setEnabled);
        connect(browse, &QToolButton::clicked, this,
                [this]()
                {
                    const QString f = QFileDialog::getOpenFileName(m_clang_tidy, tr("Select clang-tidy"),
                                                                   m_external_tidy_path->text());
                    if (!f.isEmpty())
                    {
                        m_external_tidy_path->setText(QDir::toNativeSeparators(f));
                    }
                });
        h->addWidget(m_external_tidy);
        h->addWidget(m_external_tidy_path, 1);
        h->addWidget(browse);
        v->addWidget(row);
        v->addWidget(muted(m_clang_tidy, tr("Note: Clang-Tidy of version 7.0.0 or higher is supported")));
        v->addStretch(1);
        const QString version = version_of(QStringLiteral("clang-tidy"));
        v->addWidget(muted(m_clang_tidy, version.isEmpty() ? tr("clang-tidy was not found in PATH")
                                                           : tr("Clang-Tidy version: %1").arg(version)));
    }

    // --- Build › Compilation Database / Makefile (empty states like CLion) ---
    const bool has_compdb = project_has(project_root, { QStringLiteral("compile_commands.json") }) &&
                            !QFileInfo::exists(QDir(project_root).filePath(QStringLiteral("CMakeLists.txt")));
    m_compdb = has_compdb ? empty_state_page(tr("Compilation Database project detected"),
                                             tr("compile_commands.json is used for code insight."))
                          : empty_state_page(tr("No Compilation Database project detected"), {});
    const bool has_makefile =
        !project_root.isEmpty() &&
        (QFileInfo::exists(QDir(project_root).filePath(QStringLiteral("Makefile"))) ||
         QFileInfo::exists(QDir(project_root).filePath(QStringLiteral("makefile")))) &&
        !QFileInfo::exists(QDir(project_root).filePath(QStringLiteral("CMakeLists.txt")));
    m_makefile = has_makefile ? empty_state_page(tr("Makefile project detected"),
                                                 tr("Targets are built with make from the project directory."))
                              : empty_state_page(tr("No Makefile project detected"), {});

    // --- Build › Custom Build Targets ---
    {
        m_targets = custom_targets();
        auto* page = new QWidget();
        m_custom = page;
        auto* h = new QHBoxLayout(page);
        h->setContentsMargins(0, 0, 0, 0);
        auto* left = new QWidget(page);
        auto* lv = new QVBoxLayout(left);
        lv->setContentsMargins(0, 0, 0, 0);
        lv->setSpacing(2);
        auto* bar = new QHBoxLayout();
        bar->setSpacing(0);
        QToolButton* add = tool(left, QStringLiteral("+"), tr("Add (Alt+Insert)"));
        QToolButton* remove = tool(left, QStringLiteral("−"), tr("Remove"));
        QToolButton* copy = tool(left, QStringLiteral("⧉"), tr("Copy"));
        QToolButton* up = tool(left, QStringLiteral("↑"), tr("Move Up"));
        QToolButton* down = tool(left, QStringLiteral("↓"), tr("Move Down"));
        for (QToolButton* b : { add, remove, copy, up, down })
        {
            bar->addWidget(b);
        }
        bar->addStretch(1);
        lv->addLayout(bar);
        m_custom_list = new QListWidget(left);
        m_custom_list->setFixedWidth(200);
        lv->addWidget(m_custom_list, 1);
        h->addWidget(left);

        auto* right = new QStackedWidget(page);
        m_custom_empty = new QWidget(right);
        auto* ev = new QVBoxLayout(m_custom_empty);
        ev->addStretch(1);
        auto* none = new QLabel(tr("No targets added."), m_custom_empty);
        none->setAlignment(Qt::AlignCenter);
        none->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
        ev->addWidget(none);
        QLabel* add_link = link(m_custom_empty, tr("Add target (Alt+Insert)"));
        add_link->setAlignment(Qt::AlignCenter);
        ev->addWidget(add_link);
        ev->addStretch(2);
        right->addWidget(m_custom_empty);

        m_custom_form = new QWidget(right);
        auto* form = new QFormLayout(m_custom_form);
        form->setVerticalSpacing(10);
        m_custom_name = new QLineEdit(m_custom_form);
        form->addRow(tr("Name:"), m_custom_name);
        m_custom_toolchain = new QComboBox(m_custom_form);
        const std::vector<toolchain_t> chains = c_toolchains::load();
        m_custom_toolchain->addItem(chains.empty() ? tr("Use default")
                                                   : tr("Use default  %1").arg(chains.front().name),
                                    QString());
        for (const toolchain_t& t : chains)
        {
            m_custom_toolchain->addItem(t.name, t.name);
        }
        form->addRow(tr("Toolchain:"), m_custom_toolchain);
        m_custom_build = new QLineEdit(m_custom_form);
        m_custom_build->setPlaceholderText(tr("e.g. make all"));
        form->addRow(tr("Build:"), m_custom_build);
        m_custom_clean = new QLineEdit(m_custom_form);
        m_custom_clean->setPlaceholderText(tr("e.g. make clean"));
        form->addRow(tr("Clean:"), m_custom_clean);
        form->addRow(muted(m_custom_form, tr("Use a Custom Build Application run configuration to run the "
                                             "result of a custom target.")));
        right->addWidget(m_custom_form);
        h->addWidget(right, 1);

        auto refresh = [this, right]()
        {
            m_loading = true;
            const int row = m_custom_list->currentRow();
            m_custom_list->clear();
            for (const custom_build_target_t& t : m_targets)
            {
                m_custom_list->addItem(t.name);
            }
            m_loading = false;
            right->setCurrentWidget(m_targets.empty() ? m_custom_empty : m_custom_form);
            m_custom_list->setCurrentRow(qBound(-1, row, static_cast<int>(m_targets.size()) - 1));
            if (m_custom_list->currentRow() < 0 && !m_targets.empty())
            {
                m_custom_list->setCurrentRow(0);
            }
        };
        auto add_target = [this, refresh]()
        {
            store_custom_target();
            QString name = tr("Unnamed");
            for (int i = 1; std::any_of(m_targets.begin(), m_targets.end(),
                                        [&name](const custom_build_target_t& t) { return t.name == name; });
                 ++i)
            {
                name = tr("Unnamed (%1)").arg(i);
            }
            m_targets.push_back({ name, {}, {}, {} });
            m_custom_row = -1;
            refresh();
            m_custom_list->setCurrentRow(static_cast<int>(m_targets.size()) - 1);
            m_custom_name->setFocus();
            m_custom_name->selectAll();
        };
        connect(add, &QToolButton::clicked, this, add_target);
        connect(add_link, &QLabel::linkActivated, this, add_target);
        connect(remove, &QToolButton::clicked, this,
                [this, refresh]()
                {
                    const int row = m_custom_list->currentRow();
                    if (row >= 0 && row < static_cast<int>(m_targets.size()))
                    {
                        m_targets.erase(m_targets.begin() + row);
                        m_custom_row = -1;
                        refresh();
                    }
                });
        connect(copy, &QToolButton::clicked, this,
                [this, refresh]()
                {
                    store_custom_target();
                    const int row = m_custom_list->currentRow();
                    if (row >= 0 && row < static_cast<int>(m_targets.size()))
                    {
                        custom_build_target_t c = m_targets[static_cast<size_t>(row)];
                        c.name += tr(" (copy)");
                        m_targets.push_back(c);
                        m_custom_row = -1;
                        refresh();
                        m_custom_list->setCurrentRow(static_cast<int>(m_targets.size()) - 1);
                    }
                });
        auto move = [this, refresh](int delta)
        {
            store_custom_target();
            const int row = m_custom_list->currentRow();
            const int to = row + delta;
            if (row < 0 || to < 0 || to >= static_cast<int>(m_targets.size()))
            {
                return;
            }
            std::swap(m_targets[static_cast<size_t>(row)], m_targets[static_cast<size_t>(to)]);
            m_custom_row = -1;
            refresh();
            m_custom_list->setCurrentRow(to);
        };
        connect(up, &QToolButton::clicked, this, [move]() { move(-1); });
        connect(down, &QToolButton::clicked, this, [move]() { move(1); });
        connect(m_custom_list, &QListWidget::currentRowChanged, this,
                [this](int row)
                {
                    if (m_loading)
                    {
                        return;
                    }
                    store_custom_target();
                    show_custom_target(row);
                });
        for (QLineEdit* e : { m_custom_name, m_custom_build, m_custom_clean })
        {
            connect(e, &QLineEdit::textEdited, this,
                    [this]()
                    {
                        store_custom_target();
                        if (m_custom_row >= 0 && m_custom_list->item(m_custom_row))
                        {
                            m_custom_list->item(m_custom_row)->setText(m_custom_name->text());
                        }
                    });
        }
        connect(m_custom_toolchain, &QComboBox::currentIndexChanged, this, [this]() { store_custom_target(); });
        refresh();
    }

    // --- Build › Debugger and sub pages ---
    {
        QVBoxLayout* v = nullptr;
        m_debugger = make_page(v);
        auto* form = new QFormLayout();
        form->setVerticalSpacing(10);
        m_debug_stop_main = new QCheckBox(tr("Stop at main() when debugging"), m_debugger);
        m_debug_stop_main->setChecked(s.value(QStringLiteral("debugger/stop_main"), false).toBool());
        form->addRow(m_debug_stop_main);
        m_debug_timeout = new QSpinBox(m_debugger);
        m_debug_timeout->setRange(1, 600);
        m_debug_timeout->setSuffix(tr(" s"));
        m_debug_timeout->setValue(s.value(QStringLiteral("debugger/timeout"), 60).toInt());
        form->addRow(tr("Debugger connection timeout:"), m_debug_timeout);
        v->addLayout(form);
        v->addWidget(muted(m_debugger, tr("The debugger (GDB / LLDB) is selected per toolchain in "
                                          "Build, Execution, Deployment › Toolchains.")));
        v->addStretch(1);

        m_data_views = make_page(v);
        v->addWidget(section(m_data_views, tr("C/C++")));
        m_inline_values = new QCheckBox(tr("Show values inline"), m_data_views);
        m_inline_values->setChecked(s.value(QStringLiteral("debugger/inline_values"), true).toBool());
        m_stl_renderers = new QCheckBox(tr("Enable GDB pretty printers / LLDB data formatters"), m_data_views);
        m_stl_renderers->setChecked(s.value(QStringLiteral("debugger/renderers"), true).toBool());
        m_hex_values = new QCheckBox(tr("Show integers as hex values"), m_data_views);
        m_hex_values->setChecked(s.value(QStringLiteral("debugger/hex"), false).toBool());
        v->addWidget(m_inline_values);
        v->addWidget(m_stl_renderers);
        v->addWidget(m_hex_values);
        v->addStretch(1);

        m_stepping = make_page(v);
        v->addWidget(section(m_stepping, tr("C/C++")));
        m_step_skip_lib = new QCheckBox(tr("Do not step into library sources"), m_stepping);
        m_step_skip_lib->setChecked(s.value(QStringLiteral("debugger/skip_lib"), true).toBool());
        m_step_skip_ctors = new QCheckBox(tr("Do not step into simple getters and constructors"), m_stepping);
        m_step_skip_ctors->setChecked(s.value(QStringLiteral("debugger/skip_ctors"), false).toBool());
        v->addWidget(m_step_skip_lib);
        v->addWidget(m_step_skip_ctors);
        v->addStretch(1);

        m_symbols = make_page(v);
        auto* sform = new QFormLayout();
        sform->setVerticalSpacing(10);
        m_symbol_servers = new QLineEdit(s.value(QStringLiteral("debugger/symbol_servers")).toString(), m_symbols);
        m_symbol_servers->setPlaceholderText(QStringLiteral("https://msdl.microsoft.com/download/symbols"));
        sform->addRow(tr("Symbol servers:"), m_symbol_servers);
        m_symbol_cache = new QLineEdit(s.value(QStringLiteral("debugger/symbol_cache")).toString(), m_symbols);
        m_symbol_cache->setPlaceholderText(QDir::toNativeSeparators(QDir::homePath() + QStringLiteral("/.symbols")));
        sform->addRow(tr("Cache directory:"), m_symbol_cache);
        v->addLayout(sform);
        v->addWidget(muted(m_symbols, tr("Separate several servers with ';'. Used by the LLDB debugger on Windows.")));
        v->addStretch(1);
    }
}

void c_cpp_settings_pages::show_custom_target(int row)
{
    m_loading = true;
    m_custom_row = row;
    const bool valid = row >= 0 && row < static_cast<int>(m_targets.size());
    const custom_build_target_t t = valid ? m_targets[static_cast<size_t>(row)] : custom_build_target_t {};
    m_custom_name->setText(t.name);
    const int tc = m_custom_toolchain->findData(t.toolchain);
    m_custom_toolchain->setCurrentIndex(tc < 0 ? 0 : tc);
    m_custom_build->setText(t.build);
    m_custom_clean->setText(t.clean);
    m_custom_form->setEnabled(valid);
    m_loading = false;
}

void c_cpp_settings_pages::store_custom_target()
{
    if (m_loading || m_custom_row < 0 || m_custom_row >= static_cast<int>(m_targets.size()))
    {
        return;
    }
    custom_build_target_t& t = m_targets[static_cast<size_t>(m_custom_row)];
    t.name = m_custom_name->text().trimmed();
    t.toolchain = m_custom_toolchain->currentData().toString();
    t.build = m_custom_build->text().trimmed();
    t.clean = m_custom_clean->text().trimmed();
}

std::vector<custom_build_target_t> c_cpp_settings_pages::custom_targets()
{
    std::vector<custom_build_target_t> out;
    const QJsonArray array =
        QJsonDocument::fromJson(store().value(QStringLiteral("cpp/custom_targets")).toByteArray()).array();
    for (const QJsonValue& v : array)
    {
        const QJsonObject o = v.toObject();
        out.push_back({ o.value(QStringLiteral("name")).toString(), o.value(QStringLiteral("toolchain")).toString(),
                        o.value(QStringLiteral("build")).toString(), o.value(QStringLiteral("clean")).toString() });
    }
    return out;
}

bool c_cpp_settings_pages::clangd_uses_clang_tidy()
{
    return store().value(QStringLiteral("cpp/clangd_tidy"), true).toBool();
}

void c_cpp_settings_pages::save() const
{
    const_cast<c_cpp_settings_pages*>(this)->store_custom_target();
    QSettings s = store();
    s.setValue(QStringLiteral("cpp/clangd_diagnostics"), m_show_diagnostics->isChecked());
    s.setValue(QStringLiteral("cpp/clangd_flags"), m_diagnostic_flags->text().trimmed());
    s.setValue(QStringLiteral("cpp/clangd_tidy"), m_tidy_via_clangd->isChecked());
    s.setValue(QStringLiteral("cpp/external_tidy"), m_external_tidy->isChecked());
    s.setValue(QStringLiteral("cpp/external_tidy_path"), m_external_tidy_path->text().trimmed());
    QJsonArray array;
    for (const custom_build_target_t& t : m_targets)
    {
        array.append(QJsonObject { { QStringLiteral("name"), t.name },
                                   { QStringLiteral("toolchain"), t.toolchain },
                                   { QStringLiteral("build"), t.build },
                                   { QStringLiteral("clean"), t.clean } });
    }
    s.setValue(QStringLiteral("cpp/custom_targets"), QJsonDocument(array).toJson(QJsonDocument::Compact));
    s.setValue(QStringLiteral("debugger/stop_main"), m_debug_stop_main->isChecked());
    s.setValue(QStringLiteral("debugger/timeout"), m_debug_timeout->value());
    s.setValue(QStringLiteral("debugger/inline_values"), m_inline_values->isChecked());
    s.setValue(QStringLiteral("debugger/renderers"), m_stl_renderers->isChecked());
    s.setValue(QStringLiteral("debugger/hex"), m_hex_values->isChecked());
    s.setValue(QStringLiteral("debugger/skip_lib"), m_step_skip_lib->isChecked());
    s.setValue(QStringLiteral("debugger/skip_ctors"), m_step_skip_ctors->isChecked());
    s.setValue(QStringLiteral("debugger/symbol_servers"), m_symbol_servers->text().trimmed());
    s.setValue(QStringLiteral("debugger/symbol_cache"), m_symbol_cache->text().trimmed());
}

} // namespace ts_ide
