/**
 * @file analysis/run_page_tools.cpp
 * @brief Implementation of the test tree, the "Sanitizers" tab and their Run tab wrapper.
 */
#include "analysis/run_page_tools.h"
#include "core/icon_painter.h"
#include "core/theme.h"
#include "run/run_service.h"
#include "widgets/flat_button.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ts_ide
{

namespace
{

constexpr int k_role_file = Qt::UserRole;       ///< Item role: file path.
constexpr int k_role_line = Qt::UserRole + 1;   ///< Item role: line.
constexpr int k_role_column = Qt::UserRole + 2; ///< Item role: column.

/**
 * @brief Formats a duration the way the reference test tree does ("5 ms", "1 sec 20 ms").
 * @param ms Milliseconds.
 * @return Text.
 */
QString duration_text(qint64 ms)
{
    if (ms < 0)
    {
        return {};
    }
    if (ms < 1000)
    {
        return QObject::tr("%1 ms").arg(ms);
    }
    return QObject::tr("%1 sec %2 ms").arg(ms / 1000).arg(ms % 1000);
}

/**
 * @brief Icon of a test state.
 * @param state State.
 * @return Icon.
 */
QIcon state_icon(e_test_status state)
{
    // The reference runConfigurations/testPassed, testFailed and testIgnored icons.
    switch (state)
    {
    case e_test_status::passed:
        return c_icon_painter::svg_icon(QStringLiteral("dn_test_passed"));
    case e_test_status::failed:
        return c_icon_painter::svg_icon(QStringLiteral("dn_test_failed"));
    case e_test_status::ignored:
        return c_icon_painter::svg_icon(QStringLiteral("dn_test_ignored"));
    case e_test_status::running:
        break;
    }
    return c_icon_painter::svg_icon(QStringLiteral("dn_test_not_run"));
}

/**
 * @brief Creates a tree in the tool window style.
 * @param parent Parent.
 * @return Tree.
 */
QTreeWidget* make_tree(QWidget* parent)
{
    auto* tree = new QTreeWidget(parent);
    tree->setFrameShape(QFrame::NoFrame);
    tree->setIndentation(16);
    tree->setUniformRowHeights(true);
    tree->setStyleSheet(QStringLiteral("QTreeView { padding: 4px 0px 0px 8px; }"));
    return tree;
}

/**
 * @brief Connects activation of items that carry a location to the navigation callback.
 * @param tree Tree.
 * @param open Callback.
 */
void connect_navigation(QTreeWidget* tree, const open_location_fn& open)
{
    QObject::connect(tree, &QTreeWidget::itemActivated, tree,
                     [open](QTreeWidgetItem* item)
                     {
                         const QString file = item->data(0, k_role_file).toString();
                         if (!file.isEmpty() && QFileInfo::exists(file) && open)
                         {
                             open(file, item->data(0, k_role_line).toInt(), item->data(0, k_role_column).toInt());
                         }
                     });
    QObject::connect(tree, &QTreeWidget::itemDoubleClicked, tree,
                     [tree](QTreeWidgetItem* item) { emit tree->itemActivated(item, 0); });
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// c_test_results_view
// ---------------------------------------------------------------------------------------------------------------

c_test_results_view::c_test_results_view(c_run_session* session, open_location_fn open, QWidget* parent)
    : QWidget(parent), m_session(session), m_open(std::move(open))
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);

    auto* bar = new QHBoxLayout();
    bar->setContentsMargins(6, 2, 6, 2);
    bar->setSpacing(2);
    m_show_passed = new c_flat_button(e_icon::check, QString(), e_button_style::pill, this);
    m_show_passed->set_svg(QStringLiteral("dn_test_passed"));
    m_show_passed->setCheckable(true);
    m_show_passed->setChecked(true);
    m_show_passed->setToolTip(tr("Show Passed"));
    m_show_ignored = new c_flat_button(e_icon::minus, QString(), e_button_style::pill, this);
    m_show_ignored->set_svg(QStringLiteral("dn_test_ignored"));
    m_show_ignored->setCheckable(true);
    m_show_ignored->setChecked(true);
    m_show_ignored->setToolTip(tr("Show Ignored"));
    auto* expand = new c_flat_button(e_icon::expand_all, QString(), e_button_style::ghost, this);
    expand->setToolTip(tr("Expand All"));
    auto* collapse = new c_flat_button(e_icon::collapse_all, QString(), e_button_style::ghost, this);
    collapse->setToolTip(tr("Collapse All"));
    m_rerun_failed = new c_flat_button(e_icon::rerun, QString(), e_button_style::ghost, this);
    m_rerun_failed->setToolTip(tr("Rerun Failed Tests"));
    m_rerun_failed->setEnabled(false);
    for (QWidget* w :
         { static_cast<QWidget*>(m_show_passed), static_cast<QWidget*>(m_show_ignored), static_cast<QWidget*>(expand),
           static_cast<QWidget*>(collapse), static_cast<QWidget*>(m_rerun_failed) })
    {
        bar->addWidget(w);
    }
    bar->addStretch(1);
    column->addLayout(bar);

    m_status = new QLabel(this);
    m_status->setContentsMargins(10, 2, 10, 4);
    column->addWidget(m_status);

    m_tree = make_tree(this);
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    // Like the reference, selecting a test filters the console to that test's output.
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item)
            { emit test_output_selected(item ? item->data(0, Qt::UserRole + 5).toStringList() : QStringList()); });
    column->addWidget(m_tree, 1);
    connect_navigation(m_tree, m_open);

    connect(m_show_passed, &QAbstractButton::toggled, this, [this]() { rebuild(); });
    connect(m_show_ignored, &QAbstractButton::toggled, this, [this]() { rebuild(); });
    connect(expand, &QAbstractButton::clicked, m_tree, &QTreeWidget::expandAll);
    connect(collapse, &QAbstractButton::clicked, m_tree, &QTreeWidget::collapseAll);
    connect(m_rerun_failed, &QAbstractButton::clicked, this, &c_test_results_view::rerun_failed);
    on_theme_changed(this, [this]() { rebuild(); });
}

void c_test_results_view::feed(const QString& text)
{
    const bool had = has_tests();
    if (m_parser.feed(text))
    {
        rebuild();
        if (!had && has_tests())
        {
            emit tests_detected();
        }
    }
}

void c_test_results_view::reset()
{
    m_parser.reset();
    m_finished = false;
    m_elapsed = -1;
    rebuild();
}

void c_test_results_view::finish(qint64 elapsed_ms)
{
    m_finished = true;
    m_elapsed = elapsed_ms;
    const bool had = has_tests();
    m_parser.finish();
    if (!had && has_tests())
    {
        emit tests_detected();
    }
    rebuild();
}

void c_test_results_view::rebuild()
{
    const bool show_passed = m_show_passed->isChecked();
    const bool show_ignored = m_show_ignored->isChecked();
    m_tree->clear();
    auto* root = new QTreeWidgetItem(m_tree, { tr("Test Results") });
    int passed = 0;
    int failed = 0;
    int ignored = 0;
    qint64 total = 0;
    QHash<QString, QTreeWidgetItem*> suites;
    QHash<QString, e_test_status> suite_state;
    QHash<QString, qint64> suite_time;
    for (const test_result_t& test : m_parser.tests())
    {
        e_test_status state = test.state;
        if (m_finished && state == e_test_status::running)
        {
            state = e_test_status::failed; // Crashed or terminated.
        }
        passed += state == e_test_status::passed;
        failed += state == e_test_status::failed;
        ignored += state == e_test_status::ignored;
        total += std::max<qint64>(0, test.duration_ms);
        const bool first_in_suite = !suite_state.contains(test.suite);
        e_test_status& agg = suite_state[test.suite];
        if (first_in_suite || state == e_test_status::failed ||
            (state == e_test_status::running && agg != e_test_status::failed) ||
            (state == e_test_status::passed && agg == e_test_status::ignored))
        {
            agg = state;
        }
        suite_time[test.suite] += std::max<qint64>(0, test.duration_ms);
        if ((state == e_test_status::passed && !show_passed) || (state == e_test_status::ignored && !show_ignored))
        {
            continue;
        }
        QTreeWidgetItem* parent = root;
        if (!test.suite.isEmpty())
        {
            QTreeWidgetItem*& suite = suites[test.suite];
            if (!suite)
            {
                suite = new QTreeWidgetItem(root, { test.suite });
            }
            parent = suite;
        }
        auto* item = new QTreeWidgetItem(parent, { test.name, duration_text(test.duration_ms) });
        item->setIcon(0, state_icon(state));
        item->setForeground(1, get_palette().text_muted);
        if (!test.failure_file.isEmpty())
        {
            item->setData(0, k_role_file, test.failure_file);
            item->setData(0, k_role_line, test.failure_line);
        }
        if (!test.output.isEmpty())
        {
            item->setToolTip(0, test.output.mid(0, 30).join(QLatin1Char('\n')));
            item->setData(0, Qt::UserRole + 5, test.output);
        }
    }
    for (auto it = suites.begin(); it != suites.end(); ++it)
    {
        it.value()->setIcon(0, state_icon(suite_state.value(it.key())));
        it.value()->setText(1, duration_text(suite_time.value(it.key())));
        it.value()->setForeground(1, get_palette().text_muted);
    }
    const e_test_status root_state = failed > 0                   ? e_test_status::failed
                                     : !m_finished                ? e_test_status::running
                                     : passed == 0 && ignored > 0 ? e_test_status::ignored
                                                                  : e_test_status::passed;
    root->setIcon(0, state_icon(root_state));
    root->setText(1, duration_text(m_elapsed >= 0 ? m_elapsed : total));
    root->setForeground(1, get_palette().text_muted);
    m_tree->expandAll();

    // The reference status line: "Tests failed: 1, passed: 2, ignored: 1 of 4 tests – 5 ms".
    const int count = static_cast<int>(m_parser.tests().size());
    QStringList parts;
    if (failed > 0)
    {
        parts << tr("Tests failed: %1").arg(failed);
    }
    if (passed > 0)
    {
        parts << (parts.isEmpty() ? tr("Tests passed: %1") : tr("passed: %1")).arg(passed);
    }
    if (ignored > 0)
    {
        parts << (parts.isEmpty() ? tr("Tests ignored: %1") : tr("ignored: %1")).arg(ignored);
    }
    QString status = parts.isEmpty() ? tr("Running tests…") : parts.join(QStringLiteral(", "));
    if (!parts.isEmpty())
    {
        status += tr(" of %n test(s)", nullptr, count);
        if (m_finished)
        {
            status += QStringLiteral(" – ") + duration_text(m_elapsed >= 0 ? m_elapsed : total);
        }
    }
    m_status->setText(status);
    QPalette pal = m_status->palette();
    pal.setColor(QPalette::WindowText, failed > 0 ? get_palette().error : get_palette().text);
    m_status->setPalette(pal);
    m_rerun_failed->setEnabled(m_finished && failed > 0 && m_session);
}

void c_test_results_view::rerun_failed()
{
    if (!m_session)
    {
        return;
    }
    QStringList names;
    for (const test_result_t& test : m_parser.tests())
    {
        if (test.state == e_test_status::failed || test.state == e_test_status::running)
        {
            names << (test.suite.isEmpty() ? test.name : test.suite + QLatin1Char('.') + test.name);
        }
    }
    if (names.isEmpty())
    {
        return;
    }
    QList<process_step_t> steps = m_session->steps();
    if (!m_captured)
    {
        m_original_command = m_session->command();
        m_original_arguments = steps.isEmpty() ? QStringList() : steps.last().arguments;
        m_captured = true;
    }
    QStringList filter;
    if (m_parser.kind() == c_test_output_parser::e_kind::ctest)
    {
        QStringList escaped;
        for (const QString& n : names)
        {
            escaped << QRegularExpression::escape(n);
        }
        filter << QStringLiteral("-R") << QStringLiteral("^(%1)$").arg(escaped.join(QLatin1Char('|')));
    }
    else if (m_parser.kind() == c_test_output_parser::e_kind::junit_console)
    {
        // The console launcher filters "pkg.Class#method" names inside the original selection.
        QStringList escaped;
        for (const QString& n : names)
        {
            const qsizetype dot = n.lastIndexOf(QLatin1Char('.'));
            escaped << QRegularExpression::escape(dot > 0 ? n.left(dot) + QLatin1Char('#') + n.mid(dot + 1) : n);
        }
        filter << QStringLiteral("--include-methodname")
               << QStringLiteral(".*\\b(%1)$").arg(escaped.join(QLatin1Char('|')));
    }
    else if (m_parser.kind() == c_test_output_parser::e_kind::teamcity ||
             m_parser.kind() == c_test_output_parser::e_kind::junit ||
             m_parser.kind() == c_test_output_parser::e_kind::boost)
    {
        // Catch takes a comma-separated test spec, doctest -tc=, Boost.Test --run_test=suite/case:...
        QStringList plain;
        for (const test_result_t& test : m_parser.tests())
        {
            if (test.state == e_test_status::failed || test.state == e_test_status::running)
            {
                plain << (m_parser.kind() == c_test_output_parser::e_kind::boost && !test.suite.isEmpty()
                              ? test.suite + QLatin1Char('/') + test.name
                              : test.name);
            }
        }
        if (m_parser.kind() == c_test_output_parser::e_kind::teamcity)
        {
            QStringList quoted;
            for (const QString& n : plain)
            {
                quoted << QLatin1Char('"') + n + QLatin1Char('"');
            }
            filter << quoted.join(QLatin1Char(','));
        }
        else if (m_parser.kind() == c_test_output_parser::e_kind::junit)
        {
            filter << QStringLiteral("-tc=") + plain.join(QLatin1Char(','));
        }
        else
        {
            filter << QStringLiteral("--run_test=") + plain.join(QLatin1Char(':'));
        }
    }
    else
    {
        filter << QStringLiteral("--gtest_filter=") + names.join(QLatin1Char(':'));
    }
    if (steps.isEmpty())
    {
        // Shell command session: run the same command line with the filter appended.
        QStringList quoted;
        for (const QString& f : filter)
        {
            quoted << QLatin1Char('\'') + QString(f).replace(QLatin1Char('\''), QStringLiteral("'\\''")) +
                          QLatin1Char('\'');
        }
        process_step_t step;
        step.program = QStringLiteral("/bin/sh");
        step.arguments = { QStringLiteral("-c"),
                           m_original_command + QLatin1Char(' ') + quoted.join(QLatin1Char(' ')) };
        steps << step;
    }
    else
    {
        steps.last().arguments = m_original_arguments + filter;
    }
    m_session->set_steps(steps);
    m_session->start();
}

// ---------------------------------------------------------------------------------------------------------------
// c_sanitizer_view
// ---------------------------------------------------------------------------------------------------------------

c_sanitizer_view::c_sanitizer_view(open_location_fn open, QWidget* parent) : QWidget(parent), m_open(std::move(open))
{
    auto* split = new QSplitter(Qt::Horizontal, this);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->addWidget(split);
    m_tree = make_tree(split);
    m_tree->setHeaderHidden(true);
    connect_navigation(m_tree, m_open);
    m_details = new QLabel(split);
    m_details->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details->setContentsMargins(10, 6, 10, 6);
    m_details->setWordWrap(true);
    split->addWidget(m_tree);
    split->addWidget(m_details);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item)
            {
                while (item && item->parent())
                {
                    item = item->parent();
                }
                m_details->setText(item ? item->data(0, Qt::UserRole + 3).toString() : QString());
            });
}

void c_sanitizer_view::feed(const QString& text)
{
    add(m_parser.feed(text));
}

void c_sanitizer_view::finish()
{
    add(m_parser.finish());
}

void c_sanitizer_view::reset()
{
    m_parser.reset();
    m_tree->clear();
    m_details->clear();
    m_count = 0;
}

void c_sanitizer_view::add(const QList<sanitizer_report_t>& reports)
{
    for (const sanitizer_report_t& report : reports)
    {
        auto* top = new QTreeWidgetItem(m_tree, { report.title.isEmpty() ? report.tool : report.title });
        top->setIcon(0, c_icon_painter::make_icon(e_icon::error, &palette_t::error));
        top->setToolTip(0, report.tool);
        QStringList details = { report.tool + QStringLiteral(": ") + report.title };
        if (!report.summary.isEmpty())
        {
            details << QString() << report.summary;
        }
        if (!report.notes.isEmpty())
        {
            details << QString() << report.notes.mid(0, 4);
        }
        top->setData(0, Qt::UserRole + 3, details.join(QLatin1Char('\n')));
        const sanitizer_frame_t* first_user_frame = nullptr;
        for (const sanitizer_section_t& section : report.sections)
        {
            auto* node = new QTreeWidgetItem(top, { section.title });
            node->setIcon(0, c_icon_painter::make_icon(e_icon::structure, &palette_t::icon));
            for (const sanitizer_frame_t& frame : section.frames)
            {
                QString text = frame.function.isEmpty() ? tr("<unknown>") : frame.function;
                if (!frame.file.isEmpty())
                {
                    text += QStringLiteral("  ") + QFileInfo(frame.file).fileName() + QLatin1Char(':') +
                            QString::number(frame.line);
                }
                else if (!frame.module.isEmpty())
                {
                    text += QStringLiteral("  ") + QFileInfo(frame.module).fileName();
                }
                auto* item = new QTreeWidgetItem(node, { text });
                if (!frame.file.isEmpty() && QFileInfo::exists(frame.file))
                {
                    item->setData(0, k_role_file, frame.file);
                    item->setData(0, k_role_line, frame.line);
                    item->setData(0, k_role_column, frame.column);
                    item->setToolTip(0, frame.file);
                    if (!first_user_frame)
                    {
                        first_user_frame = &frame;
                    }
                }
                else
                {
                    item->setForeground(0, get_palette().text_muted);
                }
            }
        }
        if (first_user_frame)
        {
            // Activating the report itself jumps to the topmost frame with sources, like the reference.
            top->setData(0, k_role_file, first_user_frame->file);
            top->setData(0, k_role_line, first_user_frame->line);
            top->setData(0, k_role_column, first_user_frame->column);
        }
        top->setExpanded(true);
        for (int i = 0; i < top->childCount(); ++i)
        {
            top->child(i)->setExpanded(i == 0);
        }
        if (m_count++ == 0)
        {
            m_tree->setCurrentItem(top);
            emit reports_detected();
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Wrapper
// ---------------------------------------------------------------------------------------------------------------

void install_run_page_tools(QVBoxLayout* layout, QWidget* console, c_run_session* session, open_location_fn open)
{
    QWidget* page = console->parentWidget();
    auto* wrapper = new QWidget(page);
    auto* column = new QVBoxLayout(wrapper);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);

    // "Console" / "Sanitizers" pills, shown once a report arrives.
    auto* tabs = new QWidget(wrapper);
    auto* tab_row = new QHBoxLayout(tabs);
    tab_row->setContentsMargins(6, 2, 6, 2);
    tab_row->setSpacing(2);
    auto* console_tab = new c_flat_button(e_icon::none, QObject::tr("Console"), e_button_style::pill, tabs);
    auto* sanitizer_tab = new c_flat_button(e_icon::none, QObject::tr("Sanitizers"), e_button_style::pill, tabs);
    console_tab->setCheckable(true);
    sanitizer_tab->setCheckable(true);
    console_tab->setAutoExclusive(true);
    sanitizer_tab->setAutoExclusive(true);
    console_tab->setChecked(true);
    tab_row->addWidget(console_tab);
    tab_row->addWidget(sanitizer_tab);
    tab_row->addStretch(1);
    tabs->hide();
    column->addWidget(tabs);

    auto* stack = new QStackedWidget(wrapper);
    auto* split = new QSplitter(Qt::Horizontal, stack);
    auto* tests = new c_test_results_view(session, open, split);
    layout->replaceWidget(console, wrapper);
    split->addWidget(tests);
    // The console and the selected test's own output share one slot of the splitter.
    auto* output_stack = new QStackedWidget(split);
    output_stack->addWidget(console);
    auto* test_output = new QPlainTextEdit(output_stack);
    test_output->setReadOnly(true);
    test_output->setFrameShape(QFrame::NoFrame);
    test_output->setFont(console->font());
    output_stack->addWidget(test_output);
    split->addWidget(output_stack);
    QObject::connect(tests, &c_test_results_view::test_output_selected, output_stack,
                     [console, test_output, output_stack](const QStringList& output)
                     {
                         test_output->setPlainText(output.join(QLatin1Char('\n')));
                         output_stack->setCurrentWidget(output.isEmpty() ? console
                                                                         : static_cast<QWidget*>(test_output));
                     });
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 3);
    tests->hide();
    auto* sanitizers = new c_sanitizer_view(open, stack);
    stack->addWidget(split);
    stack->addWidget(sanitizers);
    column->addWidget(stack, 1);

    QObject::connect(console_tab, &QAbstractButton::toggled, stack,
                     [stack](bool on)
                     {
                         if (on)
                         {
                             stack->setCurrentIndex(0);
                         }
                     });
    QObject::connect(sanitizer_tab, &QAbstractButton::toggled, stack,
                     [stack](bool on)
                     {
                         if (on)
                         {
                             stack->setCurrentIndex(1);
                         }
                     });
    QObject::connect(tests, &c_test_results_view::tests_detected, split,
                     [split, tests]()
                     {
                         tests->show();
                         split->setCollapsible(1, false);
                         split->setSizes({ 1000, 2000 }); // Proportions: a third for the tree.
                     });
    QObject::connect(sanitizers, &c_sanitizer_view::reports_detected, tabs,
                     [tabs, sanitizer_tab]()
                     {
                         tabs->show();
                         sanitizer_tab->setChecked(true);
                     });
    QObject::connect(session, &c_run_session::started, wrapper,
                     [tests, sanitizers, tabs, console_tab]()
                     {
                         tests->reset();
                         sanitizers->reset();
                         console_tab->setChecked(true);
                         tabs->hide();
                     });
    QObject::connect(session, &c_run_session::output, wrapper,
                     [tests, sanitizers](const QString& text, bool)
                     {
                         tests->feed(text);
                         sanitizers->feed(text);
                     });
    QObject::connect(session, &c_run_session::finished, wrapper,
                     [tests, sanitizers](int, qint64 ms)
                     {
                         tests->finish(ms);
                         sanitizers->finish();
                     });
}

} // namespace ts_ide
