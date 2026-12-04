/**
 * @file views/bytecode_view.cpp
 * @brief The reference "Bytecode" tool window content.
 */
#include "views/bytecode_view.h"
#include "core/theme.h"
#include "editor/editor_options.h"

#include <QFileInfo>
#include <QFontInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTabBar>
#include <QTextBlock>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>
#include <map>

namespace ts_ide
{

bytecode_listing_t parse_javap_listing(const QString& javap, bool debug_info)
{
    static const QRegularExpression instruction(QStringLiteral(R"(^\s+(\d+): \w)"));
    static const QRegularExpression line_entry(QStringLiteral(R"(^\s+line (\d+): (\d+)\s*$)"));
    bytecode_listing_t listing;
    QStringList out;
    std::map<int, int> pc_line;             // Program counter -> listing line of the current method.
    std::vector<std::pair<int, int>> table; // (pc, source line) of the current method.
    bool in_debug_table = false;
    auto finish_method = [&]()
    {
        // Each LineNumberTable entry covers the instructions up to the next entry's start.
        std::sort(table.begin(), table.end());
        for (size_t k = 0; k < table.size(); ++k)
        {
            const int from = table[k].first;
            const int to = k + 1 < table.size() ? table[k + 1].first : INT_MAX;
            for (auto it = pc_line.lower_bound(from); it != pc_line.end() && it->first < to; ++it)
            {
                listing.lines[table[k].second].push_back(it->second);
            }
        }
        pc_line.clear();
        table.clear();
    };
    for (const QString& raw : javap.split(QLatin1Char('\n')))
    {
        const QString trimmed = raw.trimmed();
        if (trimmed == QLatin1String("LineNumberTable:") || trimmed == QLatin1String("LocalVariableTable:"))
        {
            in_debug_table = true;
            if (debug_info)
            {
                out << raw;
            }
            continue;
        }
        if (in_debug_table)
        {
            const QRegularExpressionMatch e = line_entry.match(raw);
            if (e.hasMatch())
            {
                table.push_back({ e.captured(2).toInt(), e.captured(1).toInt() });
            }
            if (e.hasMatch() || raw.startsWith(QLatin1String("        ")) || trimmed.startsWith(QLatin1String("Start")))
            {
                if (debug_info)
                {
                    out << raw;
                }
                continue;
            }
            in_debug_table = false;
        }
        if (trimmed == QLatin1String("Code:") || trimmed.isEmpty() || trimmed == QLatin1String("}"))
        {
            finish_method();
        }
        const QRegularExpressionMatch m = instruction.match(raw);
        if (m.hasMatch())
        {
            pc_line[m.captured(1).toInt()] = static_cast<int>(out.size());
        }
        out << raw;
    }
    finish_method();
    listing.text = out.join(QLatin1Char('\n'));
    return listing;
}

c_bytecode_view::c_bytecode_view(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tabs = new QTabBar(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(false);
    m_pages = new QStackedWidget(this);
    m_empty = new QLabel(tr("Try placing the cursor in a class or method."), m_pages);
    m_empty->setAlignment(Qt::AlignCenter);
    m_pages->addWidget(m_empty);
    layout->addWidget(m_pages, 1);
    connect(m_tabs, &QTabBar::currentChanged, this,
            [this](int index)
            {
                m_pages->setCurrentWidget(index >= 0 && index < static_cast<int>(m_tab_data.size())
                                              ? static_cast<QWidget*>(m_tab_data[index].editor)
                                              : m_empty);
            });
    connect(m_tabs, &QTabBar::tabCloseRequested, this,
            [this](int index)
            {
                QPlainTextEdit* editor = m_tab_data[index].editor;
                m_tab_data.erase(m_tab_data.begin() + index);
                m_tabs->removeTab(index);
                m_pages->removeWidget(editor);
                editor->deleteLater();
            });
    on_theme_changed(this, [this]() { apply_style(); });
}

void c_bytecode_view::apply_style()
{
    const palette_t& p = get_palette();
    m_tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab { background: transparent; color: %1; padding: 4px 8px; margin: 0px 2px 4px 2px;
                       border: 1px solid transparent; border-radius: 6px; }
        QTabBar::tab:selected { background: %2; }
        QTabBar::tab:hover:!selected { background: %3; }
    )")
                              .arg(p.text.name(), p.selection.name(), css_colour(p.button_hover)));
    m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(p.text_muted.name()));
    for (tab_t& tab : m_tab_data)
    {
        tab.editor->setFont(editor_options_t::current().font());
        tab.editor->setStyleSheet(
            QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: none; "
                           "selection-background-color: %3; font-family: '%4'; font-size: %5px; }")
                .arg(p.editor_bg.name(), p.editor_text.name(), p.selection.name(),
                     editor_options_t::current().font().family(),
                     QString::number(QFontInfo(editor_options_t::current().font()).pixelSize())));
    }
}

int c_bytecode_view::count() const
{
    return static_cast<int>(m_tab_data.size());
}

bool c_bytecode_view::load(tab_t& tab)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(tab.javap, { QStringLiteral("-c"), QStringLiteral("-p"), QStringLiteral("-l"), tab.class_file });
    process.waitForFinished(30000);
    const QString output = QString::fromLocal8Bit(process.readAll());
    if (process.exitCode() != 0 || process.exitStatus() != QProcess::NormalExit)
    {
        tab.listing = { tr("Could not read class file\n\n%1").arg(output.trimmed()), {} };
        tab.editor->setPlainText(tab.listing.text);
        return false;
    }
    tab.listing = parse_javap_listing(output, m_debug);
    tab.editor->setPlainText(tab.listing.text);
    return true;
}

bool c_bytecode_view::show_class(const QString& source, const QString& class_file, const QString& javap)
{
    int index = -1;
    for (size_t k = 0; k < m_tab_data.size(); ++k)
    {
        if (m_tab_data[k].class_file == class_file || m_tab_data[k].source == source)
        {
            index = static_cast<int>(k);
        }
    }
    if (index < 0)
    {
        tab_t tab;
        tab.editor = new QPlainTextEdit(m_pages);
        tab.editor->setReadOnly(true);
        tab.editor->setLineWrapMode(QPlainTextEdit::NoWrap);
        tab.editor->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        m_pages->addWidget(tab.editor);
        m_tab_data.push_back(tab);
        index = static_cast<int>(m_tab_data.size()) - 1;
        m_tabs->addTab(QFileInfo(class_file).fileName());
        m_tabs->setTabToolTip(index, class_file);
        apply_style();
    }
    tab_t& tab = m_tab_data[index];
    tab.source = source;
    tab.class_file = class_file;
    tab.javap = javap;
    m_tabs->setTabText(index, QFileInfo(class_file).fileName());
    const bool ok = load(tab);
    m_tabs->setCurrentIndex(index);
    m_pages->setCurrentWidget(tab.editor);
    return ok;
}

void c_bytecode_view::sync(const QString& source, int line)
{
    if (!m_sync)
    {
        return;
    }
    for (size_t k = 0; k < m_tab_data.size(); ++k)
    {
        tab_t& tab = m_tab_data[k];
        if (tab.source != source)
        {
            continue;
        }
        const std::vector<int> lines = tab.listing.lines.value(line);
        QTextCursor cursor(tab.editor->document());
        if (!lines.empty())
        {
            // The reference selects the instructions of the caret's source line.
            const int first = *std::min_element(lines.begin(), lines.end());
            const int last = *std::max_element(lines.begin(), lines.end());
            cursor.setPosition(tab.editor->document()->findBlockByNumber(first).position());
            const QTextBlock end = tab.editor->document()->findBlockByNumber(last);
            cursor.setPosition(end.position() + end.length() - 1, QTextCursor::KeepAnchor);
        }
        tab.editor->setTextCursor(cursor);
        tab.editor->ensureCursorVisible();
        // Instructions start at the left edge; keep them visible instead of the end of the selection.
        tab.editor->horizontalScrollBar()->setValue(0);
        if (m_tabs->currentIndex() != static_cast<int>(k))
        {
            m_tabs->setCurrentIndex(static_cast<int>(k));
        }
    }
}

void c_bytecode_view::set_show_debug_info(bool on)
{
    m_debug = on;
    for (tab_t& tab : m_tab_data)
    {
        load(tab);
    }
}

void c_bytecode_view::set_sync_with_editor(bool on)
{
    m_sync = on;
}

} // namespace ts_ide
