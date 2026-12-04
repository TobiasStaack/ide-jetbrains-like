/**
 * @file analysis/run_output_parsers.cpp
 * @brief Implementation of the sanitizer and test output parsers.
 */
#include "analysis/run_output_parsers.h"

#include <QFileInfo>
#include <QXmlStreamReader>

namespace ts_ide
{

namespace
{

/**
 * @brief Splits streamed text into complete lines and keeps the rest.
 * @param partial Pending incomplete line (updated).
 * @param text    New text.
 * @return Complete lines.
 */
QStringList split_lines(QString& partial, const QString& text)
{
    partial += text;
    partial.remove(QLatin1Char('\r'));
    QStringList lines = partial.split(QLatin1Char('\n'));
    partial = lines.takeLast();
    return lines;
}

/**
 * @brief Removes the "N: " prefix that "ctest -V" puts before test output.
 * @param line Line.
 * @return Line without the prefix.
 */
QString strip_ctest_prefix(const QString& line)
{
    static const QRegularExpression prefix(QStringLiteral(R"(^\d+: )"));
    const QRegularExpressionMatch m = prefix.match(line);
    return m.hasMatch() ? line.mid(m.capturedLength()) : line;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// Sanitizers
// ---------------------------------------------------------------------------------------------------------------

bool parse_sanitizer_frame(const QString& line, sanitizer_frame_t& frame)
{
    static const QRegularExpression head(QStringLiteral(R"(^\s*#(\d+)\s+(?:0x[0-9a-fA-F]+\s+)?(?:in\s+)?(.*)$)"));
    const QRegularExpressionMatch m = head.match(line);
    if (!m.hasMatch())
    {
        return false;
    }
    frame = {};
    frame.index = m.captured(1).toInt();
    QString rest = m.captured(2).trimmed();
    static const QRegularExpression build_id(QStringLiteral(R"(\s*\(BuildId: [0-9a-fA-F]+\)$)"));
    rest.remove(build_id);
    // Trailing "(binary+0x1234)" names the module.
    static const QRegularExpression module(QStringLiteral(R"(\s*\(([^()]*?)(?:\+0x[0-9a-fA-F]+)?\)$)"));
    const QRegularExpressionMatch mm = module.match(rest);
    if (mm.hasMatch() && (mm.captured(1).contains(QLatin1Char('/')) || mm.captured(1).contains(QLatin1Char('.'))))
    {
        frame.module = mm.captured(1);
        rest = rest.left(mm.capturedStart()).trimmed();
    }
    static const QRegularExpression location(QStringLiteral(R"((?:^|\s)(\S+?):(\d+)(?::(\d+))?$)"));
    const QRegularExpressionMatch lm = location.match(rest);
    if (lm.hasMatch())
    {
        frame.file = lm.captured(1);
        frame.line = lm.captured(2).toInt();
        frame.column = lm.captured(3).toInt();
        rest = rest.left(lm.capturedStart()).trimmed();
    }
    frame.function = rest;
    return true;
}

QList<sanitizer_report_t> c_sanitizer_parser::feed(const QString& text)
{
    QList<sanitizer_report_t> done;
    for (const QString& l : split_lines(m_partial, text))
    {
        line(l, done);
    }
    return done;
}

QList<sanitizer_report_t> c_sanitizer_parser::finish()
{
    QList<sanitizer_report_t> done;
    if (!m_partial.isEmpty())
    {
        line(m_partial, done);
        m_partial.clear();
    }
    if (m_active)
    {
        done << m_report;
        m_active = false;
        m_report = {};
    }
    return done;
}

void c_sanitizer_parser::reset()
{
    m_partial.clear();
    m_active = false;
    m_report = {};
}

void c_sanitizer_parser::line(const QString& raw, QList<sanitizer_report_t>& done)
{
    const QString text = strip_ctest_prefix(raw);
    // "==123==ERROR: AddressSanitizer: heap-use-after-free on address ..." and "WARNING: ThreadSanitizer: data race".
    static const QRegularExpression start(QStringLiteral(
        R"(^(?:==\d+==)?(?:ERROR|WARNING): (\w+Sanitizer): (.*?)(?: on (?:address|unknown address)| \(pid=|$))"));
    // UndefinedBehaviorSanitizer: "/src/a.cpp:7:15: runtime error: signed integer overflow ...".
    static const QRegularExpression ubsan(QStringLiteral(R"(^(.+?):(\d+):(\d+): runtime error: (.*)$)"));
    static const QRegularExpression summary(QStringLiteral(R"(^SUMMARY: (\w+Sanitizer): (.*)$)"));

    const QRegularExpressionMatch sm = start.match(text);
    const QRegularExpressionMatch um = ubsan.match(text);
    if (sm.hasMatch() || um.hasMatch())
    {
        if (m_active)
        {
            done << m_report;
        }
        m_report = {};
        m_active = true;
        if (sm.hasMatch())
        {
            m_report.tool = sm.captured(1);
            m_report.title = sm.captured(2).trimmed();
        }
        else
        {
            m_report.tool = QStringLiteral("UndefinedBehaviorSanitizer");
            m_report.title = um.captured(4).trimmed();
            sanitizer_section_t section;
            section.title = QStringLiteral("runtime error");
            sanitizer_frame_t frame;
            frame.file = um.captured(1);
            frame.line = um.captured(2).toInt();
            frame.column = um.captured(3).toInt();
            section.frames << frame;
            m_report.sections << section;
            m_report.summary = text;
        }
        return;
    }
    if (!m_active)
    {
        return;
    }
    const QRegularExpressionMatch sum = summary.match(text);
    if (sum.hasMatch())
    {
        m_report.summary = sum.captured(2).trimmed();
        // Several leak reports end with one summary; everything else ends here as well.
        done << m_report;
        m_report = {};
        m_active = false;
        return;
    }
    sanitizer_frame_t frame;
    if (parse_sanitizer_frame(text, frame))
    {
        if (m_report.sections.isEmpty() || (frame.index == 0 && !m_report.sections.last().frames.isEmpty()))
        {
            m_report.sections << sanitizer_section_t { m_report.title, {} };
        }
        m_report.sections.last().frames << frame;
        return;
    }
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1String("=================")))
    {
        // TSan reports end with a line of '=' and no SUMMARY when report_summary is off; UBSan has a single line.
        if (m_report.tool == QLatin1String("UndefinedBehaviorSanitizer") && trimmed.isEmpty())
        {
            done << m_report;
            m_report = {};
            m_active = false;
        }
        return;
    }
    if (trimmed.endsWith(QLatin1Char(':')) || trimmed.startsWith(QLatin1String("READ of")) ||
        trimmed.startsWith(QLatin1String("WRITE of")))
    {
        m_report.sections << sanitizer_section_t { trimmed, {} };
        return;
    }
    if (m_report.tool == QLatin1String("UndefinedBehaviorSanitizer"))
    {
        // A non-frame line after a single-line UBSan error ends it.
        done << m_report;
        m_report = {};
        m_active = false;
        return;
    }
    if (m_report.notes.size() < 200)
    {
        m_report.notes << trimmed;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------------------------------------------

bool c_test_output_parser::feed(const QString& text)
{
    bool changed = false;
    for (const QString& l : split_lines(m_partial, text))
    {
        changed |= line(l);
    }
    return changed;
}

void c_test_output_parser::reset()
{
    m_partial.clear();
    m_tests.clear();
    m_current = -1;
    m_kind = e_kind::none;
    m_junit_path.clear();
    m_xml.clear();
    m_suites.clear();
}

bool c_test_output_parser::finish()
{
    if (!m_partial.isEmpty())
    {
        line(m_partial);
        m_partial.clear();
    }
    if (m_xml.isEmpty())
    {
        return false;
    }
    // doctest / generic JUnit XML: <testsuite name=...><testcase name= time=><failure|skipped/>.
    QXmlStreamReader xml(m_xml);
    int current = -1;
    QString suite;
    bool changed = false;
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isStartElement())
        {
            const QXmlStreamAttributes attr = xml.attributes();
            if (xml.name() == QLatin1String("testsuite"))
            {
                suite = attr.value(QStringLiteral("name")).toString();
            }
            else if (xml.name() == QLatin1String("testcase"))
            {
                test_result_t& t = test(suite, attr.value(QStringLiteral("name")).toString());
                const auto status = attr.value(QStringLiteral("status"));
                t.state = status == QLatin1String("notrun") || status == QLatin1String("skipped")
                              ? e_test_status::ignored
                              : e_test_status::passed;
                t.duration_ms = static_cast<qint64>(attr.value(QStringLiteral("time")).toDouble() * 1000.0);
                current = static_cast<int>(&t - m_tests.data());
                changed = true;
            }
            else if (current >= 0 && (xml.name() == QLatin1String("failure") || xml.name() == QLatin1String("error")))
            {
                test_result_t& t = m_tests[current];
                t.state = e_test_status::failed;
                const QString text = attr.value(QStringLiteral("message")).toString() + QLatin1Char('\n') +
                                     xml.readElementText(QXmlStreamReader::IncludeChildElements);
                t.output << text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                static const QRegularExpression loc(QStringLiteral(R"((\S+?)\((\d+)\):)"));
                const QRegularExpressionMatch m = loc.match(text);
                if (m.hasMatch() && t.failure_file.isEmpty())
                {
                    t.failure_file = m.captured(1);
                    t.failure_line = m.captured(2).toInt();
                }
            }
            else if (current >= 0 && xml.name() == QLatin1String("skipped"))
            {
                m_tests[current].state = e_test_status::ignored;
            }
        }
        else if (xml.isEndElement() && xml.name() == QLatin1String("testcase"))
        {
            current = -1;
        }
    }
    m_xml.clear();
    return changed;
}

bool c_test_output_parser::teamcity(const QString& text)
{
    static const QRegularExpression msg(QStringLiteral(R"(##teamcity\[(\w+)(.*)\]\s*$)"));
    static const QRegularExpression attr(QStringLiteral(R"((\w+)='((?:[^'|]|\|.)*)')"));
    const QRegularExpressionMatch m = msg.match(text);
    if (!m.hasMatch())
    {
        return false;
    }
    QHash<QString, QString> a;
    for (auto it = attr.globalMatch(m.captured(2)); it.hasNext();)
    {
        const QRegularExpressionMatch am = it.next();
        QString v = am.captured(2);
        v.replace(QLatin1String("|n"), QLatin1String("\n")).replace(QLatin1String("|r"), QString());
        v.replace(QLatin1String("|'"), QLatin1String("'")).replace(QLatin1String("|]"), QLatin1String("]"));
        v.replace(QLatin1String("|["), QLatin1String("[")).replace(QLatin1String("||"), QLatin1String("|"));
        a.insert(am.captured(1), v);
    }
    m_kind = e_kind::teamcity;
    const QString event = m.captured(1);
    if (event == QLatin1String("testSuiteStarted"))
    {
        m_suites << a.value(QStringLiteral("name"));
        return false;
    }
    if (event == QLatin1String("testSuiteFinished"))
    {
        if (!m_suites.isEmpty())
        {
            m_suites.removeLast();
        }
        return false;
    }
    if (!event.startsWith(QLatin1String("test")))
    {
        return false;
    }
    test_result_t& t = test(m_suites.isEmpty() ? QString() : m_suites.last(), a.value(QStringLiteral("name")));
    if (event == QLatin1String("testStarted"))
    {
        t.state = e_test_status::running;
    }
    else if (event == QLatin1String("testFailed"))
    {
        t.state = e_test_status::failed;
        const QString details =
            a.value(QStringLiteral("message")) + QLatin1Char('\n') + a.value(QStringLiteral("details"));
        t.output << details.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        // Catch2 puts "file:line" (or "file(line)") into the message.
        static const QRegularExpression loc(QStringLiteral(R"((/[^\s:()]+)(?::|\()(\d+)\)?)"));
        const QRegularExpressionMatch lm = loc.match(details);
        if (lm.hasMatch() && t.failure_file.isEmpty())
        {
            t.failure_file = lm.captured(1);
            t.failure_line = lm.captured(2).toInt();
        }
    }
    else if (event == QLatin1String("testIgnored"))
    {
        t.state = e_test_status::ignored;
    }
    else if (event == QLatin1String("testFinished"))
    {
        if (t.state == e_test_status::running)
        {
            t.state = e_test_status::passed;
        }
        if (a.contains(QStringLiteral("duration")))
        {
            t.duration_ms = a.value(QStringLiteral("duration")).toLongLong();
        }
    }
    return true;
}

bool c_test_output_parser::boost(const QString& text)
{
    static const QRegularExpression suite_re(QStringLiteral(R"re((?:^|: )(Entering|Leaving) test suite "([^"]+)")re"));
    static const QRegularExpression enter(QStringLiteral(R"re(^(.+?)\((\d+)\): Entering test case "([^"]+)")re"));
    static const QRegularExpression leave(
        QStringLiteral(R"re(: Leaving test case "([^"]+)"(?:; testing time: (\d+)(us|ms|s))?)re"));
    static const QRegularExpression error(
        QStringLiteral(R"re(^(.+?)\((\d+)\): (?:fatal )?error: in "([^"]+)": (.*)$)re"));
    static const QRegularExpression skipped(QStringLiteral(R"re(Test case "([^"]+)" is skipped)re"));
    QRegularExpressionMatch m = suite_re.match(text);
    if (m.hasMatch())
    {
        m_kind = e_kind::boost;
        if (m.captured(1) == QLatin1String("Entering"))
        {
            m_suites << m.captured(2);
        }
        else if (!m_suites.isEmpty())
        {
            m_suites.removeLast();
        }
        return false;
    }
    const QString suite = m_suites.join(QLatin1Char('/'));
    if ((m = enter.match(text)).hasMatch())
    {
        m_kind = e_kind::boost;
        test(suite, m.captured(3)).state = e_test_status::running;
        return true;
    }
    if (m_kind != e_kind::boost)
    {
        return false;
    }
    auto by_path = [this](const QString& path) -> test_result_t&
    {
        const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
        return test(slash > 0 ? path.left(slash) : QString(), path.mid(slash + 1));
    };
    if ((m = leave.match(text)).hasMatch())
    {
        test_result_t& t = test(suite, m.captured(1));
        if (t.state == e_test_status::running)
        {
            t.state = e_test_status::passed;
        }
        const qint64 v = m.captured(2).toLongLong();
        t.duration_ms = m.captured(3) == QLatin1String("us")  ? v / 1000
                        : m.captured(3) == QLatin1String("s") ? v * 1000
                                                              : v;
        return true;
    }
    if ((m = error.match(text)).hasMatch())
    {
        test_result_t& t = by_path(m.captured(3));
        t.state = e_test_status::failed;
        t.output << m.captured(4);
        if (t.failure_file.isEmpty())
        {
            t.failure_file = m.captured(1);
            t.failure_line = m.captured(2).toInt();
        }
        return true;
    }
    if ((m = skipped.match(text)).hasMatch())
    {
        by_path(m.captured(1)).state = e_test_status::ignored;
        return true;
    }
    return false;
}

test_result_t& c_test_output_parser::test(const QString& suite, const QString& name)
{
    for (test_result_t& t : m_tests)
    {
        if (t.suite == suite && t.name == name)
        {
            return t;
        }
    }
    test_result_t t;
    t.suite = suite;
    t.name = name;
    m_tests << t;
    return m_tests.last();
}

bool c_test_output_parser::line(const QString& raw)
{
    const QString text = strip_ctest_prefix(raw);
    if (text.contains(QLatin1String("##teamcity[")))
    {
        return teamcity(text);
    }
    if (m_kind == e_kind::junit || (m_kind == e_kind::none && (text.startsWith(QLatin1String("<?xml")) ||
                                                               text.startsWith(QLatin1String("<testsuites")))))
    {
        m_kind = e_kind::junit;
        m_xml += text + QLatin1Char('\n');
        return false;
    }
    if ((m_kind == e_kind::none || m_kind == e_kind::boost) && boost(text))
    {
        return true;
    }
    // The JUnit Platform console launcher tree: "│  ├─ greets() ✔", "└─ fails() ✘ expected: <1> but was: <2>".
    static const QRegularExpression junit_tree(QString::fromUtf8(R"(^((?:[│ ]  )*)[├└]─ (.+?) (✔|✘|↷|■)(?: (.*))?$)"));
    const QRegularExpressionMatch j =
        m_kind == e_kind::none || m_kind == e_kind::junit_console ? junit_tree.match(text) : QRegularExpressionMatch();
    if (j.hasMatch())
    {
        m_kind = e_kind::junit_console;
        const int depth = static_cast<int>(j.captured(1).size() / 3);
        const QString name = j.captured(2);
        while (m_junit_path.size() > depth)
        {
            m_junit_path.removeLast();
        }
        // Depth 0 is the engine ("JUnit Jupiter"); test methods end with "()" or carry parameters "(int)".
        if (depth == 0 || !name.endsWith(QLatin1Char(')')))
        {
            m_junit_path << name;
            return false;
        }
        test_result_t& t = test(m_junit_path.mid(1).join(QLatin1Char('$')), name.left(name.indexOf(QLatin1Char('('))));
        const QString mark = j.captured(3);
        t.state = mark == QString::fromUtf8("✔")   ? e_test_status::passed
                  : mark == QString::fromUtf8("↷") ? e_test_status::ignored
                                                   : e_test_status::failed;
        if (!j.captured(4).isEmpty())
        {
            t.output << j.captured(4);
        }
        return true;
    }
    static const QRegularExpression gtest(
        QStringLiteral(R"(^\[\s*(RUN|OK|FAILED|SKIPPED|DISABLED)\s*\] ([^.\s]+)\.(\S+)(?: \((\d+) ms\))?)"));
    static const QRegularExpression ctest(QStringLiteral(
        R"(^\s*\d+/\d+ Test\s+#\d+: (\S+) \.*\s*(\*\*\*)?(Passed|Failed|Not Run|Skipped|Exception|Timeout|SEGFAULT|Subprocess aborted|Child aborted|\w[\w ]*?)\b.*?([\d.]+) sec)"));
    static const QRegularExpression failure(QStringLiteral(R"(^(.+?):(\d+): Failure$)"));

    const QRegularExpressionMatch g = gtest.match(text);
    if (g.hasMatch())
    {
        if (m_kind == e_kind::none)
        {
            m_kind = e_kind::gtest;
        }
        const QString what = g.captured(1);
        test_result_t& t = test(g.captured(2), g.captured(3));
        if (what == QLatin1String("RUN"))
        {
            t.state = e_test_status::running;
            t.output.clear();
            m_current = static_cast<int>(&t - m_tests.data());
        }
        else
        {
            // The summary at the end repeats "[  FAILED  ] Suite.Name" without a duration; keep the first result.
            if (t.state == e_test_status::running || !g.captured(4).isEmpty())
            {
                t.state = what == QLatin1String("OK")       ? e_test_status::passed
                          : what == QLatin1String("FAILED") ? e_test_status::failed
                                                            : e_test_status::ignored;
            }
            if (!g.captured(4).isEmpty())
            {
                t.duration_ms = g.captured(4).toLongLong();
            }
            m_current = -1;
        }
        return true;
    }
    const QRegularExpressionMatch c = ctest.match(text);
    if (c.hasMatch() && m_kind != e_kind::gtest)
    {
        m_kind = e_kind::ctest;
        // Tests discovered from Google Test ("Suite.Name") are grouped by suite as in the reference tree.
        const QString full = c.captured(1);
        const qsizetype dot = full.indexOf(QLatin1Char('.'));
        test_result_t& t = dot > 0 ? test(full.left(dot), full.mid(dot + 1)) : test(QString(), full);
        const QString status = c.captured(3);
        t.state = status == QLatin1String("Passed")                                          ? e_test_status::passed
                  : status == QLatin1String("Not Run") || status == QLatin1String("Skipped") ? e_test_status::ignored
                                                                                             : e_test_status::failed;
        t.duration_ms = static_cast<qint64>(c.captured(4).toDouble() * 1000.0);
        return true;
    }
    // dotnet test console logger ("--logger console;verbosity=normal"): "  Passed Ns.Class.Method [3 ms]",
    // "  Failed Ns.Class.Method(a: 1) [12 ms]", "  Skipped …". Failure details follow the Failed line.
    static const QRegularExpression dotnet(
        QStringLiteral(R"(^\s*(Passed|Failed|Skipped)\s+(\S.*?)\s+\[\s*<?\s*([\d.]+)\s*(ms|s|m)\s*\]\s*$)"));
    const QRegularExpressionMatch n =
        m_kind == e_kind::none || m_kind == e_kind::dotnet ? dotnet.match(text) : QRegularExpressionMatch();
    if (n.hasMatch())
    {
        m_kind = e_kind::dotnet;
        const QString full = n.captured(2);
        const qsizetype paren = full.indexOf(QLatin1Char('('));
        const qsizetype dot = (paren < 0 ? full : full.left(paren)).lastIndexOf(QLatin1Char('.'));
        test_result_t& t = dot > 0 ? test(full.left(dot), full.mid(dot + 1)) : test(QString(), full);
        const QString what = n.captured(1);
        t.state = what == QLatin1String("Passed")   ? e_test_status::passed
                  : what == QLatin1String("Failed") ? e_test_status::failed
                                                    : e_test_status::ignored;
        const double value = n.captured(3).toDouble();
        const QString unit = n.captured(4);
        t.duration_ms = static_cast<qint64>(unit == QLatin1String("ms") ? value
                                            : unit == QLatin1String("s") ? value * 1000.0
                                                                         : value * 60000.0);
        m_current = t.state == e_test_status::failed ? static_cast<int>(&t - m_tests.data()) : -1;
        return true;
    }
    if (m_kind == e_kind::dotnet && m_current >= 0 && m_current < m_tests.size())
    {
        // "Error Message:" / "Stack Trace:" block; the first "in <file>:line <n>" is the failure location.
        static const QRegularExpression location(QStringLiteral(R"(\bin (/.+?):line (\d+))"));
        test_result_t& t = m_tests[m_current];
        t.output << text;
        const QRegularExpressionMatch l = location.match(text);
        if (l.hasMatch() && t.failure_file.isEmpty())
        {
            t.failure_file = l.captured(1);
            t.failure_line = l.captured(2).toInt();
        }
        return false;
    }
    // Jest / Vitest verbose reporters: "✓ file > Suite > name 3ms" (Vitest) and "✓ name (3 ms)" (Jest).
    static const QRegularExpression ansi(QStringLiteral("\x1b\\[[0-9;]*m"));
    static const QRegularExpression web(
        QString::fromUtf8(R"(^\s*(✓|√|×|✕|↓|○)\s+(?:skipped\s+|todo\s+)?(.+?)(?:\s+\(?(\d+(?:\.\d+)?)\s?ms\)?)?\s*$)"));
    const QRegularExpressionMatch w = m_kind == e_kind::gtest || m_kind == e_kind::ctest
                                          ? QRegularExpressionMatch()
                                          : web.match(QString(text).remove(ansi));
    static const QRegularExpression file_summary(QStringLiteral(R"(\(\d+ tests?\b)"));
    if (w.hasMatch() && !file_summary.match(w.captured(2)).hasMatch())
    {
        m_kind = e_kind::web;
        QStringList parts = w.captured(2).split(QStringLiteral(" > "));
        if (parts.size() > 1 && parts.first().contains(QLatin1Char('.')))
        {
            parts.removeFirst(); // The Vitest file prefix.
        }
        const QString name = parts.takeLast();
        test_result_t& t = test(parts.join(QStringLiteral(" > ")), name);
        const QString mark = w.captured(1);
        t.state = mark == QStringLiteral("✓") || mark == QStringLiteral("√")   ? e_test_status::passed
                  : mark == QStringLiteral("↓") || mark == QStringLiteral("○") ? e_test_status::ignored
                                                                               : e_test_status::failed;
        if (!w.captured(3).isEmpty())
        {
            t.duration_ms = static_cast<qint64>(w.captured(3).toDouble());
        }
        return true;
    }
    if (m_kind == e_kind::gtest && m_current >= 0 && m_current < m_tests.size())
    {
        test_result_t& t = m_tests[m_current];
        t.output << text;
        const QRegularExpressionMatch f = failure.match(text);
        if (f.hasMatch() && t.failure_file.isEmpty())
        {
            t.failure_file = f.captured(1);
            t.failure_line = f.captured(2).toInt();
        }
    }
    return false;
}

} // namespace ts_ide
