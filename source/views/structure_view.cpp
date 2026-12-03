/**
 * @file views/structure_view.cpp
 * @brief Implementation of c_structure_view.
 */
#include "ts_ide/views/structure_view.h"
#include "ts_ide/core/theme.h"
#include "ts_ide/editor/code_editor.h"
#include "ts_ide/editor/syntax_highlighter.h"

#include <QPainter>
#include <QRegularExpression>
#include <QTimer>

namespace ts_ide
{

namespace
{

/**
 * @brief One outline pattern: capture group 1 is the symbol name.
 */
struct symbol_rule_t
{
    QRegularExpression pattern; ///< Line pattern.
    QString kind;               ///< Kind label ("class", "fn", …).
    QColor color;               ///< Badge colour.
};

/**
 * @brief Returns the outline rules for a language.
 * @param language Language of the file.
 * @return Rules (empty for languages without outline).
 */
std::vector<symbol_rule_t> rules_for(e_language language)
{
    const QColor type_color(0x3d, 0x8f, 0xd9);
    const QColor fn_color(0xd9, 0x8a, 0x3d);
    const QColor var_color(0x9b, 0x7b, 0xd9);
    auto rule = [](const char* re, const char* kind, const QColor& color)
    { return symbol_rule_t { QRegularExpression(QString::fromLatin1(re)), QString::fromLatin1(kind), color }; };
    switch (language)
    {
    case e_language::cpp:
        return {
            rule(R"(^\s*(?:template\s*<[^>]*>\s*)?(?:class|struct)\s+(?:\w+\s+)?(\w+)\s*(?::[^;{]*)?\{?\s*$)", "C",
                 type_color),
            rule(R"(^\s*enum(?:\s+class)?\s+(\w+))", "E", type_color), rule(R"(^\s*namespace\s+(\w+))", "N", var_color),
            rule(
                R"(^(?!\s*(?:if|for|while|switch|return|else|catch)\b)[\w:<>,*&~\s]*?\b(~?\w+(?:::~?\w+)*)\s*\([^;]*\)\s*(?:const)?\s*(?:noexcept)?\s*(?:override)?\s*(?:->\s*[\w:<>]+)?\s*(?:\{.*)?$)",
                "f", fn_color)
        };
    case e_language::java:
    case e_language::csharp:
        return {
            rule(R"(\b(?:class|interface|enum|record|object)\s+(\w+))", "C", type_color),
            rule(
                R"(^\s*(?:(?:public|private|protected|static|final|abstract|synchronized|override|suspend|async|virtual)\s+)*(?:fun\s+)?[\w<>\[\],.? ]*?\b(\w+)\s*\([^;]*\)\s*(?:throws [\w, .]+)?\s*\{?\s*$)",
                "m", fn_color)
        };
    case e_language::javascript:
        return { rule(R"(\bclass\s+(\w+))", "C", type_color), rule(R"(\bfunction\s*\*?\s*(\w+))", "f", fn_color),
                 rule(R"(^\s*(?:export\s+)?(?:const|let|var)\s+(\w+)\s*=\s*(?:async\s*)?(?:\([^)]*\)|\w+)\s*=>)", "f",
                      fn_color),
                 rule(R"(^\s*(?:async\s+|static\s+|get\s+|set\s+)*(\w+)\s*\([^)]*\)\s*\{\s*$)", "m", fn_color),
                 rule(R"(^\s*(?:export\s+)?(?:interface|type)\s+(\w+))", "T", type_color) };
    case e_language::python:
        return { rule(R"(^\s*class\s+(\w+))", "C", type_color),
                 rule(R"(^\s*(?:async\s+)?def\s+(\w+))", "f", fn_color) };
    case e_language::go:
        return { rule(R"(^type\s+(\w+))", "T", type_color), rule(R"(^func\s+(?:\([^)]*\)\s*)?(\w+))", "f", fn_color) };
    case e_language::rust:
        return { rule(R"(^\s*(?:pub\s+)?(?:struct|enum|trait|union)\s+(\w+))", "T", type_color),
                 rule(R"(^\s*impl(?:<[^>]*>)?\s+(?:[\w:<>]+\s+for\s+)?([\w:]+))", "I", var_color),
                 rule(R"(^\s*(?:pub(?:\([^)]*\))?\s+)?(?:async\s+)?fn\s+(\w+))", "f", fn_color) };
    case e_language::shell:
        return { rule(R"(^\s*(?:function\s+)?(\w+)\s*\(\)\s*\{?)", "f", fn_color) };
    case e_language::markdown:
        return { rule(R"(^(#{1,6}\s+.*)$)", "#", type_color) };
    case e_language::cmake:
        return { rule(R"(^\s*(?:add_executable|add_library|project)\s*\(\s*([\w.-]+))", "T", type_color) };
    case e_language::makefile:
        return { rule(R"(^([\w.-]+)\s*:(?!=))", "T", type_color) };
    default:
        return {};
    }
}

} // namespace

c_structure_view::c_structure_view(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setRootIsDecorated(false);
    setFrameShape(QFrame::NoFrame);
    setIndentation(14);
    connect(this, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item)
            {
                if (m_editor)
                {
                    m_editor->go_to(item->data(0, Qt::UserRole).toInt(), 1);
                }
            });
    connect(this, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem* item)
            {
                if (m_editor)
                {
                    m_editor->go_to(item->data(0, Qt::UserRole).toInt(), 1);
                }
            });
}

void c_structure_view::set_editor(c_code_editor* editor)
{
    if (m_editor)
    {
        disconnect(m_editor->document(), nullptr, this, nullptr);
    }
    m_editor = editor;
    if (m_editor)
    {
        auto* timer = new QTimer(this);
        timer->setSingleShot(true);
        timer->setInterval(400);
        connect(m_editor->document(), &QTextDocument::contentsChanged, timer, qOverload<>(&QTimer::start));
        connect(timer, &QTimer::timeout, this, &c_structure_view::rebuild);
        connect(m_editor, &QObject::destroyed, timer, &QObject::deleteLater);
    }
    rebuild();
}

void c_structure_view::rebuild()
{
    clear();
    if (!m_editor)
    {
        viewport()->update();
        return;
    }
    const std::vector<symbol_rule_t> rules = rules_for(c_syntax_highlighter::detect_language(m_editor->file_path()));
    const QStringList lines = m_editor->toPlainText().split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString& line = lines.at(i);
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("//")) || trimmed.startsWith(QLatin1Char('*')) ||
            trimmed.startsWith(QLatin1String("/*")))
        {
            continue;
        }
        for (const symbol_rule_t& rule : rules)
        {
            const QRegularExpressionMatch match = rule.pattern.match(line);
            if (!match.hasMatch())
            {
                continue;
            }
            const QString name = match.captured(1);
            static const QStringList skip = { QStringLiteral("if"),     QStringLiteral("for"),
                                              QStringLiteral("while"),  QStringLiteral("switch"),
                                              QStringLiteral("return"), QStringLiteral("catch"),
                                              QStringLiteral("sizeof") };
            if (name.isEmpty() || skip.contains(name))
            {
                continue;
            }
            auto* item = new QTreeWidgetItem(this);
            item->setText(0, QStringLiteral("%1   %2").arg(rule.kind, name));
            item->setForeground(0, get_palette().text);
            item->setData(0, Qt::UserRole, i + 1);
            item->setToolTip(0, tr("Line %1").arg(i + 1));
            break;
        }
    }
    viewport()->update();
}

void c_structure_view::paintEvent(QPaintEvent* event)
{
    QTreeWidget::paintEvent(event);
    if (topLevelItemCount() > 0)
    {
        return;
    }
    QPainter painter(viewport());
    painter.setPen(get_palette().text_muted);
    painter.drawText(viewport()->rect(), Qt::AlignCenter, tr("No structure"));
}

} // namespace ts_ide
