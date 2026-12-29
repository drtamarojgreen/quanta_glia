#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "app/glia_plan_cmd.h"
#include "app/status_cmd.h"
#include "app/tui/tui_diff.h"
#include "app/tui/tui_planning.h"
#include "app/tui/tui_taskbox.h"
#include <sstream>
#include "config/config.h"
#include "core/state.h"
#include "trigger/trigger.h"
#include "util/fs_utils.h"

using namespace glia::app;

void test_undo_redo() {
    UndoRedoManager mgr;
    mgr.push("state1");
    mgr.push("state2");
    assert(mgr.undo() == "state1");
    assert(mgr.redo() == "state2");
    mgr.push("state3");
    assert(mgr.undo() == "state2");
    std::cout << "test_undo_redo passed" << std::endl;
}

void test_key_mapper() {
    KeyMapper mapper;
    assert(mapper.getAction("q") == "quit");
    assert(mapper.getAction("1") == "view_dashboard");
    mapper.remap("x", "custom");
    assert(mapper.getAction("x") == "custom");
    std::cout << "test_key_mapper passed" << std::endl;
}

void test_macro_recorder() {
    MacroRecorder rec;
    rec.start();
    rec.record("cmd1");
    rec.record("cmd2");
    rec.stop();
    rec.record("cmd3");
    auto macro = rec.getMacro();
    assert(macro.size() == 2);
    assert(macro[0] == "cmd1");
    assert(macro[1] == "cmd2");
    std::cout << "test_macro_recorder passed" << std::endl;
}

void test_repository_directory() {
    assert(repositoryDirectory("https://example.com/org/repo.git") == "repo");
    assert(repositoryDirectory("https://example.com/org/repo/") == "repo");
    assert(repositoryDirectory("git@example.com:repo.git") == "repo");
    assert(repositoryDirectory("/srv/repo/.git") == "repo");
    // Clean removes this directory, so it must never name anything but a child of home.
    for (const char* url : {"", "/", "..", "https://example.com/..", "https://example.com/.", "x/-rf", "x/a b"}) {
        assert(repositoryDirectory(url).empty());
    }
    std::cout << "test_repository_directory passed" << std::endl;
}

void test_monochrome_card_utf8_no_hang() {
    ThemeManager themes;
    assert(themes.setTheme("monochrome"));
    Style style{&themes.current(), true};
    const std::vector<std::string> body = {
        style.paint(&Theme::success, "* System Core"),
        style.paint(&Theme::warning, "Notice"),
    };
    const auto rows = card(style, "System", body, 40);
    assert(rows.size() == 4);
    assert(rows[1].find("System Core") != std::string::npos);
    assert(rows[2].find("Notice") != std::string::npos);
    assert(rows[1].size() < 256);
    std::cout << "test_monochrome_card_utf8_no_hang passed" << std::endl;
}

void test_config_and_state_resilience() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_cfg_state_");
    assert(!dir.empty());

    const fs::path cfgPath = dir / "config.yaml";
    {
        std::ofstream out(cfgPath);
        out << "max_repos: invalid_num\n"
            << "max_depth: 7 # inline comment\n"
            << "max_lines_per_file: nope\n"
            << "log_level: WARN # comment\n";
    }
    glia::config::Config cfg;
    assert(cfg.load(cfgPath.string()));
    assert(cfg.maxRepos == 10);
    assert(cfg.maxDepth == 7);
    assert(cfg.maxLinesPerFile == 500);
    assert(cfg.logLevel == "WARN");
    assert(!cfg.load(dir.string()));

    const fs::path statePath = dir / "state.json";
    glia::core::State::set("quoted_val", "a\"b\\c");
    glia::core::State::set("empty_val", "");
    glia::core::State::save(statePath.string());
    glia::core::State::set("quoted_val", "");
    glia::core::State::set("empty_val", "dirty");
    glia::core::State::load(statePath.string());
    assert(glia::core::State::get("quoted_val") == "a\"b\\c");
    assert(glia::core::State::get("empty_val").empty());

    const auto now = std::chrono::system_clock::now();
    assert(formatTimestamp(now, false, false) == "just now");
    assert(formatTimestamp(now - std::chrono::minutes(5), false, false) == "5 min ago");
    assert(formatTimestamp(now, true, true).find(" UTC") != std::string::npos);
    assert(timezoneLabel(true) == "UTC");
    assert(!timezoneLabel(false).empty());

    const fs::path brokenState = dir / "broken.json";
    {
        std::ofstream out(brokenState);
        out << "{\"unterminated\": \"value";
    }
    glia::core::State::load(brokenState.string());

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_config_and_state_resilience passed" << std::endl;
}

void test_diff_viewer_host_and_mixed_sources() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_diff_host_");
    assert(!dir.empty());

    const fs::path leftFile = dir / "left.txt";
    const fs::path rightFile = dir / "right.txt";
    const fs::path binFile = dir / "bin.dat";
    {
        std::ofstream a(leftFile);
        a << "alpha\nbeta\ngamma\n";
        std::ofstream b(rightFile);
        b << "alpha\nBETA\ngamma\ndelta\n";
        std::ofstream c(binFile, std::ios::binary);
        c.write("a\0b", 3);
    }

    ContainerWorkspace container(dir);
    DiffViewer diff;
    diff.toggleSource(diff.original);
    diff.toggleSource(diff.modified);
    assert(diff.original.source == DiffViewer::Source::Host);
    assert(diff.modified.source == DiffViewer::Source::Host);

    diff.original.path = leftFile.string();
    diff.modified.path = rightFile.string();
    assert(diff.load(container));
    std::ostringstream rendered;
    diff.render(rendered, 100, Style{}, false, "");
    const std::string text = rendered.str();
    assert(text.find("1 line changed, 1 added, 0 removed") != std::string::npos);
    assert(text.find("Left: Host") != std::string::npos);
    assert(text.find("Right: Host") != std::string::npos);

    // Prefix host: works even when side source is Container
    DiffViewer prefixed;
    prefixed.original.path = "host:" + leftFile.string();
    assert(prefixed.load(container));
    std::ostringstream oneSide;
    prefixed.render(oneSide, 80, Style{}, false, "");
    assert(oneSide.str().find("3 lines") != std::string::npos);

    // Host errors: directory, missing, binary
    std::string content;
    assert(DiffViewer::readHostFile(dir.string(), content) == "This is a directory");
    assert(DiffViewer::readHostFile((dir / "missing.txt").string(), content) == "No such file");
    assert(DiffViewer::readHostFile(binFile.string(), content) == "This is a binary file");

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_diff_viewer_host_and_mixed_sources passed" << std::endl;
}

void test_phase3_history_analytics_and_changelog() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_p3_unit_");
    assert(!dir.empty());
    const fs::path prev = fs::current_path();
    fs::current_path(dir);
    // The history is kept in GLIA_HOME, so this test has one of its own.
    const char* before = std::getenv("GLIA_HOME");
    const std::string previousHome = before ? before : "";
    setenv("GLIA_HOME", (dir / ".glia").c_str(), 1);

    glia::trigger::TriggerEngine::record({"about", 0, 10});
    glia::trigger::TriggerEngine::record({"about", 0, 30});
    glia::trigger::TriggerEngine::record({"harvest", 1, 50});
    const auto entries = glia::trigger::TriggerEngine::load();
    assert(entries.size() == 3);
    assert(entries[0].command == "about");
    assert(!entries[0].timestamp.empty());
    assert(glia::trigger::TriggerEngine::averageDurationMs("about") == 20);
    assert(glia::trigger::TriggerEngine::averageDurationMs("missing") == -1);

    const std::vector<double> hist = {0.5, 0.85, 1.0};
    const auto roundTrip = parseHealthHistory(serializeHealthHistory(hist));
    assert(roundTrip.size() == 3);
    assert(roundTrip[0] > 0.49 && roundTrip[2] > 0.99);

    const auto listBack = parseListState(serializeListState({"1", "5", "9"}));
    assert(listBack.size() == 3 && listBack[1] == "5");
    assert(builtInChangelog().find("v1.1.0") != std::string::npos);
    // The copy built into glia is CHANGELOG.md, so the Changelog page is the same in any directory.
    {
        std::ifstream file(prev / "CHANGELOG.md");  // the root of the repository, where the tests run
        assert(file.is_open());
        std::stringstream text;
        text << file.rdbuf();
        assert(builtInChangelog() == text.str());
        assert(text.str().find("## Unreleased") != std::string::npos);
    }

    const fs::path cfgPath = dir / "config.yaml";
    {
        std::ofstream out(cfgPath);
        out << "alert_health_min: 0.75\nalert_failure_limit: 5\n";
    }
    glia::config::Config cfg;
    assert(cfg.load(cfgPath.string()));
    assert(cfg.alertHealthMin > 0.74 && cfg.alertHealthMin < 0.76);
    assert(cfg.alertFailureLimit == 5);

    fs::current_path(prev);
    if (before) setenv("GLIA_HOME", previousHome.c_str(), 1);
    else unsetenv("GLIA_HOME");
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_phase3_history_analytics_and_changelog passed" << std::endl;
}

void test_phase5_config_keymap_loading() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_phase5_test_");
    assert(!dir.empty());
    const fs::path cfgPath = dir / "config.yaml";
    {
        std::ofstream out(cfgPath);
        out << "keymap: Z=view_workspace, W=switch_theme\n";
        out << "key_bindings: X=quit\n";
    }
    glia::config::Config cfg;
    assert(cfg.load(cfgPath.string()));
    assert(cfg.keyBindings["Z"] == "view_workspace");
    assert(cfg.keyBindings["W"] == "switch_theme");
    assert(cfg.keyBindings["X"] == "quit");

    glia::app::KeyMapper mapper;
    for (const auto& entry : cfg.keyBindings) mapper.remap(entry.first, entry.second);
    assert(mapper.getAction("Z") == "view_workspace");
    assert(mapper.getAction("W") == "switch_theme");
    assert(mapper.getAction("X") == "quit");

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_phase5_config_keymap_loading passed" << std::endl;
}

void test_planning_three_way_merge_and_cursor_shift() {
    const std::vector<std::string> base = {"# Plan", "- task A", "- task B", "- task C", "- task D"};
    const std::vector<std::string> local = {"# Plan (Human)", "- task A", "- task B", "- task C", "- task D"};
    const std::vector<std::string> remote = {"# Plan", "- inserted 1", "- inserted 2", "- task A", "- task B", "- task C", "- task D (Agent)"};

    const MergeOutcome merged = threeWayMerge(base, local, remote, 3);
    assert(merged.conflicts.empty());
    assert(merged.hadRemoteChanges);
    assert(merged.lines.front() == "# Plan (Human)");
    assert(merged.lines.back() == "- task D (Agent)");
    assert(merged.lines.size() == 7);
    assert(merged.cursorRowShift == 2);
    assert(merged.origins[0] == LineOrigin::Human);
    assert(merged.origins[1] == LineOrigin::Agent);

    // Identical concurrent edit deduplicates cleanly without conflict.
    const std::vector<std::string> sameEdit = {"# Plan", "- task A+", "- task B", "- task C", "- task D"};
    const MergeOutcome dedup = threeWayMerge(base, sameEdit, sameEdit, 1);
    assert(dedup.conflicts.empty());
    assert(dedup.lines == sameEdit);

    // Overlapping conflicting edit on the exact same line color-codes human and agent lines with zero conflict markers.
    const std::vector<std::string> localConflict = {"# Plan", "- human wording", "- task B", "- task C", "- task D"};
    const std::vector<std::string> remoteConflict = {"# Plan", "- agent wording", "- task B", "- task C", "- task D"};
    const MergeOutcome conflicted = threeWayMerge(base, localConflict, remoteConflict, 1);
    assert(conflicted.conflicts.size() == 1);
    assert(conflicted.conflicts[0].humanLines.size() == 1 && conflicted.conflicts[0].humanLines[0] == "- human wording");
    assert(conflicted.conflicts[0].agentLines.size() == 1 && conflicted.conflicts[0].agentLines[0] == "- agent wording");
    assert(conflicted.origins[1] == LineOrigin::ConflictHuman);
    assert(conflicted.origins[2] == LineOrigin::ConflictAgent);
    assert(PlanningEditor::joinLines(conflicted.lines).find("<<<<<<<") == std::string::npos);
    std::cout << "test_planning_three_way_merge_and_cursor_shift passed" << std::endl;
}

void test_planning_lockfree_concurrent_sync_and_cli() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_plan_unit_");
    assert(!dir.empty());

    // Default path must resolve under $GLIA_HOME/workflow/workflow.md (outside the repo).
    const std::string defPath = PlanningEditor::defaultFilePath();
    assert(defPath.find("workflow.md") != std::string::npos);

    const fs::path planFile = dir / "shared_workflow.md";
    PlanningEditor human;
    assert(human.open(planFile.string()));
    human.setLiveSync(false);
    assert(human.setLine(1, "# Shared Plan (Human Edit)"));

    // Agent concurrently appends a line and publishes cursor presence via PlanCommand (lock-free).
    PlanCommand planCmd;
    planCmd.setOptions({{"--text", "- [ ] Agent concurrent item"}, {"--actor", "codex"}, {"--note", "adding item"}});
    auto appendRes = planCmd.execute({"plan", "append", planFile.string()});
    assert(appendRes.code == glia::core::ExitCode::Success);

    planCmd.setOptions({{"--line", "4"}, {"--actor", "codex"}, {"--note", "reviewing"}});
    auto curRes = planCmd.execute({"plan", "cursor", planFile.string()});
    assert(curRes.code == glia::core::ExitCode::Success);

    // Verify zero lockfiles exist in collab directory.
    const fs::path collabDir = PlanningEditor::collabDirFor(planFile);
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(collabDir, ec)) {
        assert(entry.path().extension() != ".lock");
    }

    // Human syncs while holding unsaved line-1 edit -> 3-way merge preserves both human and agent lines!
    const SyncResult sync = human.syncFromDisk();
    assert(sync.changed);
    assert(sync.merged);
    assert(sync.conflicts == 0);
    assert(human.lines().front() == "# Shared Plan (Human Edit)");
    assert(human.lines().back() == "- [ ] Agent concurrent item");
    assert(human.flushToDisk("human", "save merged"));

    // Verify rendered output includes live agent presence and both edits.
    std::ostringstream rendered;
    human.render(rendered, 100, Style{}, false, true, false);
    const std::string viewText = rendered.str();
    assert(viewText.find("Shared Planning Editor") != std::string::npos);
    assert(viewText.find("codex L4") != std::string::npos);
    assert(viewText.find("reviewing") != std::string::npos);
    assert(viewText.find("# Shared Plan (Human Edit)") != std::string::npos);
    assert(viewText.find("- [ ] Agent concurrent item") != std::string::npos);

    // Trigger a genuine concurrent conflict on line 1, then resolve keeping both + undo/redo check.
    assert(human.setLine(1, "# Human Headline"));
    planCmd.setOptions({{"--line", "1"}, {"--text", "# Agent Headline"}, {"--actor", "codex"}});
    assert(planCmd.execute({"plan", "edit", planFile.string()}).code == glia::core::ExitCode::Success);
    const SyncResult conflictSync = human.syncFromDisk();
    assert(conflictSync.changed && conflictSync.conflicts == 1);
    assert(human.resolveConflict(0, ConflictChoice::Both));
    assert(human.conflicts().empty());
    assert(human.lines()[0] == "# Human Headline" && human.lines()[1] == "# Agent Headline");
    assert(human.undo());
    assert(human.redo());
    assert(human.flushToDisk("human", "resolved both"));

    // Verify PlanCommand read, insert, remove, status, and patch subcommands.
    planCmd.setOptions({{"--line", "2"}, {"--text", "## Inserted by agent"}, {"--actor", "codex"}});
    assert(planCmd.execute({"plan", "insert", planFile.string()}).code == glia::core::ExitCode::Success);
    planCmd.setOptions({{"--line", "2"}, {"--actor", "codex"}});
    assert(planCmd.execute({"plan", "remove", planFile.string()}).code == glia::core::ExitCode::Success);
    planCmd.setOptions({});
    assert(planCmd.execute({"plan", "read", planFile.string()}).code == glia::core::ExitCode::Success);
    assert(planCmd.execute({"plan", "status", planFile.string()}).code == glia::core::ExitCode::Success);

    fs::remove_all(collabDir, ec);
    fs::remove_all(dir, ec);
    std::cout << "test_planning_lockfree_concurrent_sync_and_cli passed" << std::endl;
}

void test_planning_word_wrap_and_cursor_boundaries() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_plan_wrap_");
    assert(!dir.empty());
    const fs::path planFile = dir / "wrap_plan.md";

    PlanningEditor editor;
    assert(editor.open(planFile.string(), false));
    const std::string longLine =
        "- [ ] Close running glia window, re-run install.ps1 on Windows, and verify live color-coded Planning edits wrap cleanly across narrow terminals";
    assert(editor.setLine(1, longLine));
    assert(editor.setLine(2, "second line"));

    // Cursor wraps across line boundaries cleanly with Left / Right arrows.
    editor.setCursor(1, 0);
    editor.moveCursor(0, -1);
    assert(editor.cursorRow() == 0 && editor.cursorCol() == static_cast<int>(longLine.size()));
    editor.moveCursor(0, 1);
    assert(editor.cursorRow() == 1 && editor.cursorCol() == 0);

    // Soft-wrapped render at width 60 preserves trailing text and places kCursorMark in the final wrapped segment.
    editor.setCursor(0, static_cast<int>(longLine.size()));
    std::ostringstream out;
    editor.render(out, 60, Style{}, true, true, false);
    const std::string rendered = out.str();
    assert(rendered.find("        | ") != std::string::npos);
    assert(rendered.find("narrow terminals") != std::string::npos);
    assert(rendered.find(kCursorMark) != std::string::npos);

    std::error_code ec;
    fs::remove_all(PlanningEditor::collabDirFor(planFile), ec);
    fs::remove_all(dir, ec);
    std::cout << "test_planning_word_wrap_and_cursor_boundaries passed" << std::endl;
}

// Minutes since the epoch of a UTC time, from the Taskbox's own parser.
static long long utcMinutes(const std::string& when) {
    long long minutes = -1;
    assert(Taskbox::parseStart(when, TimeUnit::Minutes, true, 0, minutes));
    return minutes;
}

void test_an_agents_save_keeps_the_humans_lines() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_plan_origins_");
    assert(!dir.empty());
    const fs::path planFile = dir / "plan.md";
    PlanningEditor human;
    assert(human.open(planFile.string(), false));
    assert(human.setLine(1, "# Plan") && human.setLine(2, "- written by the human"));
    assert(human.flushToDisk("human", "human edit"));
    PlanningEditor agent;
    assert(agent.open(planFile.string(), false));
    assert(agent.origins()[1] == LineOrigin::Human);
    agent.appendLine("- written by the agent");
    assert(agent.flushToDisk("claude-agent", "append"));
    const auto saved = PlanningEditor::readOrigins(planFile, agent.lines().size());
    assert(saved[1] == LineOrigin::Human);                           // still the human's
    assert(saved.back() == LineOrigin::Agent);                       // the agent's line
    assert(human.syncFromDisk().changed && human.origins()[1] == LineOrigin::Human);
    std::error_code ec;
    fs::remove_all(PlanningEditor::collabDirFor(planFile), ec);
    fs::remove_all(dir, ec);
    std::cout << "test_an_agents_save_keeps_the_humans_lines passed" << std::endl;
}

void test_taskbox_time_frames_and_handles() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_taskbox_");
    assert(!dir.empty());
    const fs::path file = dir / "taskbox.tasks";
    const long long now = utcMinutes("2026-12-27 09:20");
    assert(now - utcMinutes("2026-12-27") == 9 * 60 + 20);
    assert(utcMinutes("2026-12-28 00:00") - utcMinutes("2026-12-27 00:00") == 24 * 60);

    Taskbox box;
    assert(box.load(file.string()) && box.tasks().empty());
    box.setUtc(true);
    box.setUnit(TimeUnit::Hours);
    // Tasks follow one another, from the start of the current unit, one unit long.
    assert(box.add("Write the spec", "plan.md L3", now) == 1);
    assert(box.add("Review\tit", "", now) == 2);
    assert(box.add("   ", "", now) == 0);
    const TimedTask first = *box.find(1);
    assert(first.start == utcMinutes("2026-12-27 09:00") && first.end == first.start + 60);
    assert(box.find(2)->start == first.end && box.find(2)->text == "Review it");
    assert(box.selected() == 2);

    // The handles move by whole units, and a task keeps at least one.
    assert(box.adjust(1, Handle::End, 2) && box.find(1)->end - box.find(1)->start == 180);
    // Made shorter, a task keeps one step: 15 minutes when the unit is hours.
    assert(box.adjust(1, Handle::End, -10) && box.find(1)->end - box.find(1)->start == 15);
    assert(!box.adjust(1, Handle::Start, 1));
    assert(box.adjust(1, Handle::Start, -1) && box.find(1)->start == first.start - 60);
    assert(box.adjust(1, Handle::Both, 3) && box.find(1)->start == first.start + 120 && box.find(1)->end == first.end + 135);
    // A task of a unit or less is made shorter by steps, so that an hour can become 45 minutes.
    assert(box.setFrame(1, first.start, first.end));
    assert(box.adjust(1, Handle::End, -1) && box.find(1)->end - box.find(1)->start == 45);
    assert(box.adjust(1, Handle::Start, 1) && box.find(1)->end - box.find(1)->start == 30);
    assert(box.adjust(1, Handle::End, -1) && box.find(1)->end - box.find(1)->start == 15);
    assert(!box.adjust(1, Handle::End, -1));
    assert(box.adjust(1, Handle::End, 1) && box.find(1)->end - box.find(1)->start == 75);  // longer is by units
    assert(box.moveHandle(1, Handle::End, 30) && box.find(1)->end - box.find(1)->start == 105);
    assert(box.setFrame(1, first.start + 120, first.end + 135));
    assert(Taskbox::stepMinutes(TimeUnit::Minutes) == 1 && Taskbox::stepMinutes(TimeUnit::Hours) == 15 &&
           Taskbox::stepMinutes(TimeUnit::Days) == 60);
    assert(!box.adjust(7, Handle::End, 1));
    box.setUnit(TimeUnit::Minutes);
    assert(box.adjust(2, Handle::End, -59) && box.find(2)->end - box.find(2)->start == 1);
    assert(box.toggle(2) && box.find(2)->done);
    assert(box.rename(2, "Review the spec") && !box.rename(2, " "));

    // Saved and read back, with the unit.
    assert(box.save());
    Taskbox again;
    assert(again.load(file.string()) && again.tasks().size() == 2 && again.unit() == TimeUnit::Minutes);
    assert(again.find(1)->source == "plan.md L3" && again.find(2)->done && again.find(2)->text == "Review the spec");
    assert(!again.reloadIfChanged());
    {
        std::ofstream out(file, std::ios::app);
        out << "task\tnot-a-number\t0\t1\t2\t\tbroken\n";
    }
    Taskbox damaged;
    assert(damaged.load(file.string()) && damaged.tasks().size() == 2);
    assert(damaged.statusMessage().find("Skipped 1") != std::string::npos);
    assert(damaged.remove(1) && damaged.selected() == 2 && !damaged.remove(1));

    // Lengths and times as they are typed.
    long long minutes = 0;
    assert(Taskbox::parseDuration("90m", TimeUnit::Hours, minutes) && minutes == 90);
    assert(Taskbox::parseDuration("1h30m", TimeUnit::Days, minutes) && minutes == 90);
    assert(Taskbox::parseDuration("1.5", TimeUnit::Hours, minutes) && minutes == 90);
    assert(Taskbox::parseDuration("2", TimeUnit::Days, minutes) && minutes == 2 * 24 * 60);
    assert(!Taskbox::parseDuration("0", TimeUnit::Hours, minutes) && !Taskbox::parseDuration("soon", TimeUnit::Hours, minutes));
    long long start = 0;
    assert(Taskbox::parseStart("+2", TimeUnit::Hours, true, now, start) && start == utcMinutes("2026-12-27 11:00"));
    assert(Taskbox::parseStart("14:30", TimeUnit::Hours, true, now, start) && start == utcMinutes("2026-12-27 14:30"));
    assert(Taskbox::parseStart("12-31", TimeUnit::Days, true, now, start) && start == utcMinutes("2026-12-31"));
    assert(!Taskbox::parseStart("2026-02-30", TimeUnit::Days, true, now, start) && !Taskbox::parseStart("25:00", TimeUnit::Hours, true, now, start));
    assert(Taskbox::formatDuration(150) == "2h 30m" && Taskbox::formatDuration(1500) == "1d 1h" && Taskbox::formatDuration(45) == "45m");
    assert(Taskbox::taskText("- [ ] Draft the API") == "Draft the API" && Taskbox::taskText("## Goal") == "Goal");
    assert(Taskbox::taskText("12. Ship it") == "Ship it" && Taskbox::taskText("* [x] Done already") == "Done already");

    // The timeline has a handle at each end of each bar, and a drag is counted in units.
    Taskbox::Scale scale;
    scale.unitMinutes = 60;
    scale.columnsPerUnit = 8;
    assert(scale.unitsFor(16) == 2 && scale.unitsFor(-8) == -1 && scale.unitsFor(3) == 0 && scale.unitsFor(4) == 1);
    scale.columnsPerUnit = 1;
    scale.unitsPerColumn = 3;
    assert(scale.unitsFor(2) == 6 && scale.unitsFor(-1) == -3);
    // A drag snaps to steps: at 8 columns an hour, two columns are 15 minutes.
    Taskbox::Scale fine;
    fine.unitMinutes = 60;
    fine.columnsPerUnit = 8;
    assert(fine.minutesFor(2, 15) == 15 && fine.minutesFor(3, 15) == 30 && fine.minutesFor(-4, 15) == -30 && fine.minutesFor(0, 15) == 0);

    // An open task past its end is overdue, and drawn red or shaded up to now.
    TimedTask late{9, false, "Late", now - 90, now - 30, ""};
    assert(Taskbox::overdue(late, now) && !Taskbox::overdue(late, now - 31));
    late.done = true;
    assert(!Taskbox::overdue(late, now));
    Taskbox behind;
    assert(behind.load((dir / "behind.tasks").string()));
    behind.setUtc(true);
    behind.setUnit(TimeUnit::Minutes);
    assert(behind.add("Run the tests", "", now - 20) == 1 && behind.setFrame(1, now - 20, now - 10));
    std::string lateChart;
    for (const auto& row : behind.timelineRows(Style{}, 80, true, now)) lateChart += row + "\n";
    assert(lateChart.find("!!!") != std::string::npos);  // shaded without colors
    std::string lateList;
    for (const auto& row : behind.listRows(Style{}, 80, true, now)) lateList += row;
    assert(lateList.find("over 10m") != std::string::npos);
    ThemeManager colors;
    const Style colored{&colors.current(), true};
    std::string redChart;
    for (const auto& row : behind.timelineRows(colored, 80, true, now)) redChart += row;
    assert(redChart.find("\033[" + colors.current().overdue + "m") != std::string::npos);
    assert(colors.setTheme("monochrome"));
    std::string monoChart;
    for (const auto& row : behind.timelineRows(Style{&colors.current(), true}, 80, true, now)) monoChart += row;
    assert(monoChart.find("\u2592") != std::string::npos);

    // Zooming changes the time a column stands for, within limits, and 0 fits the tasks again.
    const auto fitted = behind.scale(60, true);
    behind.zoomBy(2);
    const auto closer = behind.scale(60, true);
    assert(closer.columnsPerUnit * fitted.unitsPerColumn > fitted.columnsPerUnit * closer.unitsPerColumn);
    behind.zoomBy(-40);
    assert(behind.zoom() == -8 && behind.scale(60, true).unitsPerColumn > fitted.unitsPerColumn);
    behind.zoomFit();
    assert(behind.zoom() == 0 && behind.scale(60, true).columnsPerUnit == fitted.columnsPerUnit);
    std::string chart;
    for (const auto& row : damaged.timelineRows(Style{}, 80, true, now)) chart += row + "\n";
    assert(chart.find(link(taskbox::kStart + "2", "", "").substr(0, 5)) != std::string::npos);
    int id = 0;
    Handle handle = Handle::Both;
    assert(Taskbox::parseHandle(taskbox::kEnd + "2", id, handle) && id == 2 && handle == Handle::End);
    assert(Taskbox::parseHandle(taskbox::kBar + "12", id, handle) && id == 12 && handle == Handle::Both);
    assert(!Taskbox::parseHandle("sel:2", id, handle) && !Taskbox::parseHandle(taskbox::kStart + "x", id, handle));
    // Dragging shows the change before it is made.
    const long long length = damaged.find(2)->end - damaged.find(2)->start;
    const PanelSpace space{100, 40, 30, true};
    BarPreview preview{2, Handle::End, 0};
    preview.columns = static_cast<int>(damaged.panelScale(space.text, true).columnsPerUnit) * 30;
    const Panel dragged = damaged.panel(space, Style{}, true, now, preview);
    std::string shown;
    for (const auto& row : dragged.lines) shown += row;
    assert(shown.find("31m") != std::string::npos && damaged.find(2)->end - damaged.find(2)->start == length);

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_taskbox_time_frames_and_handles passed" << std::endl;
}

void test_drag_and_context_inputs() {
    DragInput drag;
    drag.from = "line:3:0";
    drag.fromOffset = 4;
    drag.to = "line:12:40";
    drag.toOffset = 7;
    drag.columns = -9;
    drag.rows = 9;
    const auto read = parseDrag(dragInput(drag));
    assert(read && read->from == drag.from && read->to == drag.to && read->fromOffset == 4 && read->toOffset == 7);
    assert(read->columns == -9 && read->rows == 9);
    drag.to.clear();
    assert(parseDrag(dragInput(drag))->to.empty());
    assert(!parseDrag("drag:") && !parseDrag("drag:1:2:3:4:99:short") && !parseDrag("line:3"));
    const auto context = parseContext(contextInput({"sel:2", 5}));
    assert(context && context->input == "sel:2" && context->offset == 5);
    assert(parseContext(contextInput({"", -1}))->input.empty());
    assert(!parseContext("context:x:sel:2") && !parseContext("sel:2"));

    // A macro can replay a selection dragged in the plan, and the keys that select.
    Macro macro;
    macro.record({{MacroStep::Kind::Input, Macro::kAnywhere, "nav:0", -1}});
    assert(macro.add({MacroStep::Kind::Input, "Plan", "i", -1}));
    DragInput selecting{"line:1:0", 0, "line:2:0", 3, 3, 1};
    assert(macro.add({MacroStep::Kind::Click, Macro::kDocument, dragInput(selecting), -1}));
    assert(macro.add({MacroStep::Kind::Key, Macro::kDocument, "select-right", 2}));
    macro.stop();
    Macro loaded;
    assert(loaded.read(macro.write(), "0").empty() && loaded.steps().size() == macro.steps().size());
    Macro elsewhere;
    std::string foreign = macro.write();
    foreign.replace(foreign.find("line:2:0"), 8, "sel:2:00");
    assert(!elsewhere.read(foreign, "0").empty());
    std::cout << "test_drag_and_context_inputs passed" << std::endl;
}

void test_planning_selection() {
    namespace fs = std::filesystem;
    const fs::path dir = glia::util::createPrivateDirectory("glia_plan_select_");
    assert(!dir.empty());
    const fs::path planFile = dir / "select_plan.md";
    PlanningEditor editor;
    assert(editor.open(planFile.string(), false));
    assert(editor.setLine(1, "alpha beta"));
    assert(editor.insertLine(2, "gamma"));
    assert(editor.insertLine(3, "delta epsilon"));
    assert(!editor.hasSelection());

    editor.setSelection(0, 6, 2, 5);
    assert(editor.hasSelection());
    assert((editor.selectedLines() == std::vector<std::string>{"beta", "gamma", "delta"}));
    // Backwards is the same selection.
    editor.setSelection(2, 5, 0, 6);
    assert((editor.selectedLines() == std::vector<std::string>{"beta", "gamma", "delta"}));
    const auto range = editor.selectionRange();
    assert(range.firstRow == 0 && range.firstCol == 6 && range.lastRow == 2 && range.lastCol == 5);

    // Removing it joins what is around it, and undo puts it back.
    const size_t count = editor.lines().size();  // these, and the lines that an empty plan file starts with
    assert(editor.deleteSelection() && !editor.hasSelection());
    assert(editor.lines().size() == count - 2 && editor.lines()[0] == "alpha  epsilon");
    assert(editor.undo() && editor.lines().size() == count && editor.lines()[1] == "gamma" && !editor.hasSelection());

    // Shift and the arrows select from the cursor.
    editor.setCursor(1, 0);
    editor.extendSelectionEnd();
    assert((editor.selectedLines() == std::vector<std::string>{"gamma"}));
    editor.extendSelection(1, 0);
    assert(editor.selectedLines().size() == 2);
    editor.clearSelection();
    assert(!editor.hasSelection() && editor.selectedLines().empty());

    // The panel says what is selected, and the plan can be sent to the Taskbox from it.
    editor.setSelection(0, 0, 0, 5);
    ThemeManager themes;
    const Style style{&themes.current(), true};
    const Panel panel = editor.panel(PanelSpace{80, 36, 30, true}, style, false, true, false);
    std::string side;
    for (const auto& section : panel.side) for (const auto& row : section.lines) side += row;
    std::string pinned;
    for (const auto& row : panel.pinned) pinned += row;
    assert(side.find("Selection") != std::string::npos && side.find("5 characters") != std::string::npos);
    assert(pinned.find("To Taskbox") != std::string::npos);
    assert(panel.lines.front().find("\033[" + themes.current().navActive + "malpha") != std::string::npos);

    std::error_code ec;
    fs::remove_all(PlanningEditor::collabDirFor(planFile), ec);
    fs::remove_all(dir, ec);
    std::cout << "test_planning_selection passed" << std::endl;
}

int main() {
    test_repository_directory();
    test_undo_redo();
    test_key_mapper();
    test_macro_recorder();
    test_monochrome_card_utf8_no_hang();
    test_config_and_state_resilience();
    test_diff_viewer_host_and_mixed_sources();
    test_phase3_history_analytics_and_changelog();
    test_phase5_config_keymap_loading();
    test_planning_three_way_merge_and_cursor_shift();
    test_planning_lockfree_concurrent_sync_and_cli();
    test_planning_word_wrap_and_cursor_boundaries();
    test_an_agents_save_keeps_the_humans_lines();
    test_taskbox_time_frames_and_handles();
    test_drag_and_context_inputs();
    test_planning_selection();
    return 0;
}
