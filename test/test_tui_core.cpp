#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "app/status_cmd.h"
#include "app/tui/tui_diff.h"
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
    return 0;
}
