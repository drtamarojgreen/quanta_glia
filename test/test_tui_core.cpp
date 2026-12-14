#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "app/status_cmd.h"
#include "config/config.h"
#include "core/state.h"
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
    glia::core::State::save(statePath.string());
    glia::core::State::set("quoted_val", "");
    glia::core::State::load(statePath.string());
    assert(glia::core::State::get("quoted_val") == "a\"b\\c");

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

int main() {
    test_repository_directory();
    test_undo_redo();
    test_key_mapper();
    test_macro_recorder();
    test_monochrome_card_utf8_no_hang();
    test_config_and_state_resilience();
    return 0;
}
