#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "app/glia_plan_cmd.h"
#include "app/status_cmd.h"
#include "app/tui/tui_diff.h"
#include "app/tui/tui_planning.h"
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
    return 0;
}
