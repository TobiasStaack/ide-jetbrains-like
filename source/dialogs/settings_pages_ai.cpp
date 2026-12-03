/**
 * @file dialogs/settings_pages_ai.cpp
 * @brief Settings › AI (Air, MCP Server, Skills) and Backup and Sync, laid out exactly as captured from reference 2026.3.
 *
 * These pages only store their values ("ai/…", "backup/…"); the IDE has no agent integration behind them yet.
 */
#include "settings_pages_builder.h"
#include "dialogs/settings_pages_extra.h"
#include "dialogs/settings_dialog.h"
#include "dialogs/settings_ui.h"
#include "core/icon_painter.h"
#include "core/theme.h"

#include <QDir>
#include <QFrame>
#include <QPlainTextEdit>

namespace ts_ide::settings_pages
{

namespace
{

QLabel* muted(const QString& text, QWidget* parent)
{
    auto* l = new QLabel(text, parent);
    l->setStyleSheet(QStringLiteral("color: %1;").arg(get_palette().text_muted.name()));
    return l;
}

QLineEdit* search_field(QWidget* parent, const QString& placeholder)
{
    auto* search = new QLineEdit(parent);
    search->setPlaceholderText(placeholder);
    search->setClearButtonEnabled(true);
    search->addAction(c_icon_painter::make_icon(e_icon::search), QLineEdit::LeadingPosition);
    return search;
}

/** @brief "Check box  🔊" row used by the Air sound options. */
QCheckBox* sound_check(c_page_builder& p, const QString& text, const QString& key, bool fallback, int level)
{
    return p.check(text, key, fallback, level, {}, { muted(QStringLiteral("🔊"), p.page()) });
}

QWidget* air_page(c_page_builder& p)
{
    p.section(QObject::tr("Agents"));
    p.check(QObject::tr("Automatically update agents"), QStringLiteral("ai/air/auto_update"), true, 1,
            QObject::tr("Downloads updates in the background. Agents with unaccepted terms are not updated, and running "
                        "sessions keep their current version."));
    p.section(QObject::tr("Presets"));
    p.radios(QObject::tr("Start a new session with:"),
             { QObject::tr("Last used agent or preset"), QObject::tr("Default agent or preset") },
             QStringLiteral("ai/air/start_with"), 0, 1, false);
    p.section(QObject::tr("Sounds"));
    QCheckBox* play = p.check(QObject::tr("Play Air sounds when:"), QStringLiteral("ai/air/sounds"), true, 1);
    p.comment(QObject::tr("Plays when the session chat is hidden"), 1);
    std::vector<QCheckBox*> items = {
        sound_check(p, QObject::tr("An agent finishes its work"), QStringLiteral("ai/air/sound_finished"), true, 2),
        sound_check(p, QObject::tr("An agent stops with an error"), QStringLiteral("ai/air/sound_error"), true, 2),
        sound_check(p, QObject::tr("An agent needs your input"), QStringLiteral("ai/air/sound_input"), true, 2),
        sound_check(p, QObject::tr("Dictation starts or stops"), QStringLiteral("ai/air/sound_dictation"), true, 2),
    };
    const auto sync = [play, items]()
    {
        for (QCheckBox* box : items)
        {
            box->setEnabled(play->isChecked());
        }
    };
    sync();
    QObject::connect(play, &QCheckBox::toggled, p.page(), sync);
    return p.finish();
}

QWidget* accounts_page(c_page_builder& p)
{
    p.section(QObject::tr("AI Providers"));
    // TODO: reference lists the signed-in reference account here; account content is not reproduced.
    p.button(QStringLiteral("+  ") + QObject::tr("More Providers..."), 1);
    return p.finish();
}

QWidget* sessions_page(c_page_builder& p)
{
    p.section(QObject::tr("Session List"));
    p.check(QObject::tr("Show only sessions from the current project"), QStringLiteral("ai/sessions/current_project"), true, 1,
            QObject::tr("Turn off to include sessions from all projects. The default follows whether sessions open in a "
                        "separate window."));
    p.check(QObject::tr("Show which sessions changed each file"), QStringLiteral("ai/sessions/changed_files"), false, 1,
            QObject::tr("Air reads the session history. It lists the uncommitted changes of a project under the sessions "
                        "that made them. Without this option, only a session in an Air worktree shows its changed files."));
    p.check(QObject::tr("Show session cost"), QStringLiteral("ai/sessions/cost"), false, 1,
            QObject::tr("When on, shows the agent's exact cost. Air marks its token estimate with ~ when the agent reports "
                        "no cost."));
    p.check(QObject::tr("Open on single click"), QStringLiteral("ai/sessions/single_click"), false, 1,
            QObject::tr("Opens a session or a changed file and expands a project or a folder with a single click"));
    p.check(QObject::tr("Always select opened session"), QStringLiteral("ai/sessions/select_opened"), true, 1,
            QObject::tr("Selects the session of the current editor tab in the session list after every tab switch"));
    p.check(QObject::tr("Prevent system sleep while agents are working"), QStringLiteral("ai/sessions/prevent_sleep"), true,
            1, QObject::tr("Also keeps the system awake while a session is waiting for review"));
    p.section(QObject::tr("Windows and Tabs"));
    p.check(QObject::tr("Open sessions in a separate window"), QStringLiteral("ai/sessions/separate_window"), false, 1,
            QObject::tr("Otherwise, sessions open in the source project's frame"));
    p.check(QObject::tr("Use a compact New Session button in the main toolbar"), QStringLiteral("ai/sessions/compact_button"),
            false, 1, QObject::tr("Shows only the agent icon. Turn the option off to show the New Session label."));
    p.check(QObject::tr("Color session tabs by source project"), QStringLiteral("ai/sessions/color_tabs"), true, 1,
            QObject::tr("Uses the source project's color when project colors are enabled. Available in the Agent Sessions "
                        "window."));
    p.section(QObject::tr("Indicators"));
    // TODO: other activity modes were not captured.
    p.combo(QObject::tr("Show agent activity:"), { QObject::tr("Never") }, QStringLiteral("ai/sessions/activity"), 1, {},
            QObject::tr("Counters for sessions that need attention, are running, or finished recently. The session list "
                        "and the tool window stripe always show the same activity."));
    p.check(QObject::tr("Show Claude usage in the status bar"), QStringLiteral("ai/sessions/claude_usage"), false, 1);
    return p.finish();
}

QWidget* chat_page(c_page_builder& p)
{
    p.section(QObject::tr("Chat"));
    // TODO: other values of the combo boxes on this page were not captured.
    p.combo(QObject::tr("Open chats in:"), { QObject::tr("Editor") }, QStringLiteral("ai/chat/open_in"), 1);
    p.check(QObject::tr("Save and restore editor tabs for each session"), QStringLiteral("ai/chat/restore_tabs"), false, 1);
    p.check(QObject::tr("Show Air prompt on empty screen"), QStringLiteral("ai/chat/empty_prompt"), true, 1);
    p.section(QObject::tr("Messages"));
    {
        auto* size = new QComboBox(p.page());
        size->addItem(QObject::tr("Large"));
        p.binder()->combo(size, QStringLiteral("ai/chat/font_size"), QObject::tr("Large"));
        p.line(QObject::tr("Font size:"), { size, muted(QObject::tr("1 point larger than the IDE font size"), p.page()) }, 1);
        p.comment(QObject::tr("Applies to the prompt and to the text of user messages and agent replies"), 3);
    }
    p.radios(QObject::tr("User message alignment:"), { QObject::tr("Left"), QObject::tr("Right") },
             QStringLiteral("ai/chat/alignment"), 1, 1, false)
        .front()
        ->parentWidget()
        ->setContentsMargins(c_page_builder::k_step, 0, 0, 0);
    p.check_number(QObject::tr("Limit message width to"), QStringLiteral("ai/chat/limit_width"), true,
                   QStringLiteral("ai/chat/width"), 100, QObject::tr("characters"), 1);
    p.check(QObject::tr("While the agent is working, put follow-up messages in the queue"), QStringLiteral("ai/chat/queue"),
            true, 1,
            QObject::tr("Use Enter to add follow-up messages to the queue and Ctrl+Enter to send them now. When this option "
                        "is off, the two shortcuts trade places."));
    p.check(QObject::tr("Show playful status words while the agent is working"), QStringLiteral("ai/chat/playful"), true, 1,
            QObject::tr("Shows words like Pondering or Brewing instead of Running"));
    p.check(QObject::tr("Suggest a new session after the session cache expires"), QStringLiteral("ai/chat/suggest_new"), false,
            1,
            QObject::tr("A large session that was idle for longer than its prompt cache recommends a new session, and its "
                        "Send offers one."));
    p.check(QObject::tr("Suggest a compaction when the session context is large"),
            QStringLiteral("ai/chat/suggest_compaction"), false, 1,
            QObject::tr("A session with a very large context recommends a compaction."));
    p.check(QObject::tr("Show agent thinking in the chat"), QStringLiteral("ai/chat/thinking"), false, 1,
            QObject::tr("Keeps each thought as an expandable block. An agent that sends no thinking text shows nothing."));
    p.check(QObject::tr("Collapse reasoning when finished"), QStringLiteral("ai/chat/collapse"), true, 1,
            QObject::tr("When a turn completes, the thinking, the tool calls, and the intermediate messages collapse under "
                        "one header. The final message stays visible."));
    p.check(QObject::tr("Show follow-up prompt suggestions"), QStringLiteral("ai/chat/suggestions"), true, 1,
            QObject::tr("After a turn, the empty message field shows the next prompt that the agent suggests"));
    p.check(QObject::tr("Send the editor context with each message"), QStringLiteral("ai/chat/editor_context"), true, 1,
            QObject::tr("The agent gets the active file and its selection or the lines around the caret. A file with "
                        "secrets, such as .env, is never sent this way."));
    // TODO: the contents of the collapsed "Links" section were not captured.
    p.section(QStringLiteral("›  ") + QObject::tr("Links"));
    return p.finish();
}

QWidget* terminal_sessions_page(c_page_builder& p)
{
    p.check(QObject::tr("Edit terminal agent prompts in the IDE"), QStringLiteral("ai/terminal/edit_prompts"), true, 0,
            QObject::tr("In a terminal session, the agent's external editor command (Ctrl+G or similar) opens the prompt "
                        "or the plan in an IDE tab. When off, the agent uses its default editor from VISUAL or EDITOR."));
    return p.finish();
}

QWidget* agent_ui_page(c_page_builder& p)
{
    p.text(QObject::tr("Agent UI lets an agent show a view in the IDE: a form, a table, a chart, or a diagram.<br>To turn it "
                       "on, click + in the prompt and choose <b>Agent UI</b>."),
           0, true);
    p.section(QObject::tr("Placement"));
    p.radios(QObject::tr("When the session is in an editor tab, show its agent view:"),
             { QObject::tr("Above the session"), QObject::tr("In a split beside the session") },
             QStringLiteral("ai/agent_ui/placement"), 0, 1, true);
    p.section(QObject::tr("Appearance"));
    // TODO: other themes / modes were not captured.
    p.combo(QObject::tr("Theme:"), { QObject::tr("Modern Minimal") }, QStringLiteral("ai/agent_ui/theme"), 1);
    p.combo(QObject::tr("Mode:"), { QObject::tr("Match IDE") }, QStringLiteral("ai/agent_ui/mode"), 1, {},
            QObject::tr("Each view has an Appearance button that sets the accent, colors, radius, and font."));
    p.button(QObject::tr("Reset Appearance"), 1);
    p.comment(QObject::tr("Also removes the choices made with the Appearance button."), 1);
    return p.finish();
}

QWidget* code_notes_page(c_page_builder& p)
{
    p.section(QObject::tr("Code Notes icon in the gutter"));
    p.check(QObject::tr("Show in source files"), QStringLiteral("ai/code_notes/source"), false, 1,
            QObject::tr("The icon appears in the gutter of a hovered line"));
    p.check(QObject::tr("Show in diffs"), QStringLiteral("ai/code_notes/diffs"), true, 1,
            QObject::tr("The icon appears in the gutter of a hovered diff line"));
    p.comment(QObject::tr("When the icon is off, the gutter shows no note marks, and the note cards stay in the text. The "
                          "code review of a session always shows the icon."),
              1);
    return p.finish();
}

QWidget* commit_message_page(c_page_builder& p)
{
    p.text(QObject::tr("Prompt for generation:"));
    const QString fallback = QObject::tr("Avoid overly verbose descriptions or unnecessary details.");
    auto* prompt = new QPlainTextEdit(p.page());
    prompt->setPlainText(c_settings_binder::store().value(QStringLiteral("ai/commit_message/prompt"), fallback).toString());
    p.binder()->on_apply([prompt](QSettings& s) { s.setValue(QStringLiteral("ai/commit_message/prompt"), prompt->toPlainText()); },
                         [prompt]() { return prompt->toPlainText(); },
                         [prompt, fallback]()
                         {
                             prompt->setPlainText(c_settings_binder::store()
                                                      .value(QStringLiteral("ai/commit_message/prompt"), fallback)
                                                      .toString());
                         });
    p.layout()->addWidget(prompt, 1);
    auto* insert = new QPushButton(QObject::tr("Insert"), p.page());
    auto* restore = p.link(QObject::tr("Restore default prompt"));
    QObject::connect(restore, &QLabel::linkActivated, prompt, [prompt, fallback]() { prompt->setPlainText(fallback); });
    p.line(QString(), { insert, restore });
    return p.page();
}

QWidget* mcp_servers_page(c_page_builder& p)
{
    p.text(QObject::tr("Air passes the enabled servers to every new agent session. A change applies to the next session."));
    p.line(QString(), { search_field(p.page(), QObject::tr("Search servers")), p.link(QObject::tr("Edit MCPs ↗")) }, 0,
           false);
    QTreeWidget* tree = p.table({});
    tree->setRootIsDecorated(true);
    const QString json = QDir::toNativeSeparators(QDir::home().filePath(QStringLiteral(".ts-ide/mcp/mcp.json")));
    auto* yours = new QTreeWidgetItem(tree, { QObject::tr("Your servers (0) from %1").arg(json) });
    new QTreeWidgetItem(yours, { QObject::tr("No servers in mcp.json yet") });
    auto* plugins = new QTreeWidgetItem(tree, { QObject::tr("From plugins (1)") });
    new QTreeWidgetItem(plugins, { QObject::tr("Local (@plugin/)  —  IDE tools of the project that owns the session") });
    tree->expandAll();
    return p.page();
}

QWidget* remote_control_page(c_page_builder& p)
{
    p.check(QObject::tr("Allow remote connections"), QStringLiteral("ai/remote/allow"), false);
    return p.finish();
}

QWidget* worktrees_page(c_page_builder& p)
{
    QLineEdit* root = nullptr;
    QWidget* field = settings_ui::browse_field(&root, QObject::tr("Worktree Root Folder"), true, p.page());
    p.binder()->text(root, QStringLiteral("ai/worktrees/root"),
                     QDir::home().filePath(QStringLiteral(".air/worktrees/temporary")));
    p.line(QObject::tr("Worktree root folder:"), { field }, 0, false);
    p.check_number(QObject::tr("Set a limit of"), QStringLiteral("ai/worktrees/limit"), false,
                   QStringLiteral("ai/worktrees/limit_count"), 15, QObject::tr("worktrees per project"));
    p.check_number(QObject::tr("Automatically delete Air worktrees after"), QStringLiteral("ai/worktrees/auto_delete"), false,
                   QStringLiteral("ai/worktrees/auto_delete_days"), 30, QObject::tr("days of inactivity"));
    return p.finish();
}

QWidget* storage_page(c_page_builder& p)
{
    p.comment(QObject::tr("Disk space that Air uses on the machine that runs the agents"));
    auto* used = new QLabel(QObject::tr("<b>Disk space used</b>"), p.page());
    p.line(QString(), { used, muted(QStringLiteral("0 B"), p.page()) });
    p.comment(QObject::tr("Checked at --:--"));
    p.line(QString(), { new QLabel(QObject::tr("Sessions"), p.page()), muted(QStringLiteral("0 B"), p.page()),
                        new QLabel(QObject::tr("Prompt attachments"), p.page()), muted(QStringLiteral("0 B"), p.page()) });
    p.text(QObject::tr("Sessions"));
    p.comment(QObject::tr("Local copies of no sessions that you opened in Chat. Agents keep their own session history, and "
                          "this page does not count it."));
    p.text(QObject::tr("Prompt attachments"));
    p.comment(QObject::tr("No files. Images and files that you attached to prompts. Each environment stores up to 536,87 MB. "
                          "Air deletes an attachment 30 days after its last use."));
    p.button(QObject::tr("Clear Attachments..."))->setEnabled(false);
    auto* open = new QPushButton(QObject::tr("Open Attachments Folder"), p.page());
    auto* refresh = new QPushButton(QObject::tr("Refresh"), p.page());
    p.line(QString(), { open, refresh });
    return p.finish();
}

QWidget* local_apps_page(c_page_builder& p)
{
    p.text(QObject::tr("These programs on this computer may start agent sessions in your open projects. Remove a program and "
                       "apply, and it must ask again."));
    p.table({ QObject::tr("Program"), QObject::tr("Signed By or Command"), QObject::tr("Allowed") },
            QObject::tr("No local app may start sessions"));
    return p.page();
}

QWidget* mcp_server_page(c_page_builder& p)
{
    p.check(QObject::tr("Enable MCP Server"), QStringLiteral("ai/mcp/enabled"), false);
    p.layout()->addSpacing(8);
    p.comment(QObject::tr("The MCP Server allows external AI clients to use functionality from the IDE, integrating the power "
                          "of<br>your IDE into your AI tools. "
                          "All MCP Tools ↗"));
    p.comment(QObject::tr("When enabled, these detected clients can be auto-configured to use IDE features in one click:<br>"
                          "• Claude Code<br>• Codex<br>• Air"));
    p.section(QObject::tr("Terminal Sessions"));
    p.check(QObject::tr("Show setup suggestions for Codex and Claude terminal sessions"),
            QStringLiteral("ai/mcp/terminal_suggestions"), true, 0,
            QObject::tr("Shows the terminal banner when Codex or Claude starts without a matching TS IDE MCP setup."));
    p.check(QObject::tr("Show code highlighting and text styling in terminal elicitation forms"),
            QStringLiteral("ai/mcp/terminal_highlighting"), false, 0,
            QObject::tr("Highlights code blocks and styles text in elicitation forms. Turn off for terminals that do not "
                        "support<br>ANSI colors."));
    return p.finish();
}

QWidget* exposed_tools_page(c_page_builder& p)
{
    // TODO: other router-only modes were not captured.
    p.combo(QObject::tr("Enable router-only mode for:"), { QObject::tr("ACP agents only") },
            QStringLiteral("ai/mcp/router_only"));
    p.comment(QObject::tr("Router-only mode helps save context by keeping unnecessary tool descriptions out of the MCP "
                          "tool<br>list. When enabled, tools marked as Router-only are hidden from direct access via MCP "
                          "and remain<br>available only through the dedicated tool. Describe router-only tools in Skills "
                          "or other agent docs so<br>agents know when to use them."));
    p.layout()->addWidget(search_field(p.page(), QObject::tr("Search tools")));
    // TODO: reference lists its own MCP tools here (87 in the capture); this IDE does not expose MCP tools yet.
    p.table({});
    return p.page();
}

QWidget* skills_page(c_page_builder& p)
{
    p.text(QObject::tr("Skills run automatically when relevant or on demand. Supported in ACP agents, including Codex, Claude "
                       "Agent, and Junie. TS IDE checks the skills in its default repository for safety."));
    p.layout()->addWidget(search_field(p.page(), QObject::tr("Search skills")));
    QTreeWidget* tree = p.table({});
    tree->setRootIsDecorated(true);
    // TODO: reference lists the skills found on this machine under "Installed"; skill discovery is not implemented.
    new QTreeWidgetItem(tree, { QObject::tr("Installed") });
    return p.page();
}

} // namespace

void register_ai_pages(c_settings_dialog* dialog)
{
    const QString ai = QObject::tr("AI");
    const QString air = ai + QStringLiteral("|") + QObject::tr("Air");
    const QString mcp = ai + QStringLiteral("|") + QObject::tr("MCP Server");
    settings_page_options_t group;
    group.description = QObject::tr("Configure AI agents and the tools that they use, such as MCP servers and skills");
    dialog->register_page(ai, nullptr, group);

    const auto add = [dialog](const QString& path, QWidget* (*make)(c_page_builder&), bool project_level)
    {
        c_page_builder p(std::make_shared<c_settings_binder>());
        QWidget* page = make(p);
        dialog->register_page(path, page, builder_options(p, project_level));
    };
    add(air, &air_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Accounts"), &accounts_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Sessions"), &sessions_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Chat"), &chat_page, true);
    add(air + QStringLiteral("|") + QObject::tr("Terminal Sessions"), &terminal_sessions_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Agent UI"), &agent_ui_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Code Notes"), &code_notes_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Commit Message"), &commit_message_page, true);
    add(air + QStringLiteral("|") + QObject::tr("MCP Servers"), &mcp_servers_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Remote Control"), &remote_control_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Worktrees"), &worktrees_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Storage"), &storage_page, false);
    add(air + QStringLiteral("|") + QObject::tr("Local Apps"), &local_apps_page, false);
    add(mcp, &mcp_server_page, false);
    add(mcp + QStringLiteral("|") + QObject::tr("Exposed Tools"), &exposed_tools_page, false);
    add(ai + QStringLiteral("|") + QObject::tr("Skills"), &skills_page, true);
}

void register_backup_page(c_settings_dialog* dialog)
{
    c_page_builder p(std::make_shared<c_settings_binder>());
    p.text(QObject::tr("Sync UI, Code and System settings, Keymaps, Plugins, and Tools."));
    auto* account = new QComboBox(p.page());
    account->setMinimumWidth(260);
    account->setEnabled(false); // TODO: reference shows the signed-in reference account here.
    p.check(QObject::tr("Enable backup and sync:"), QStringLiteral("backup/enabled"), false, 0, {}, { account });
    dialog->register_page(QObject::tr("Backup and Sync"), p.finish(), builder_options(p, false));
}

} // namespace ts_ide::settings_pages
