// Unit tests for library code that neither the glia nor the sorrel command line reaches.
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <unistd.h>
#include "annotate/annotator.h"
#include "app/tui/tui_core.h"
#include "app/tui/tui_input.h"
#include "app/tui/tui_widgets.h"
#include "cli/cli.h"
#include "curate/curator.h"
#include "platform/platform.h"
#include "prune/pruner.h"
#include "safety/safety.h"
#include "trigger/trigger.h"

namespace fs = std::filesystem;
using namespace glia;

namespace {

// Captures std::cout for the lifetime of the object.
class CaptureCout {
public:
    CaptureCout() : m_old(std::cout.rdbuf(m_out.rdbuf())) {}
    ~CaptureCout() { std::cout.rdbuf(m_old); }
    std::string text() const { return m_out.str(); }
private:
    std::ostringstream m_out;
    std::streambuf* m_old;
};

class TestWidget : public app::Widget {
public:
    void render() override { std::cout << "widget body"; }
    std::string title() const override { return "Widget Title"; }
};

void test_curator_groups_repositories_by_tag() {
    annotate::Annotation a{"alpha", {"ethics", "usage"}, {}};
    annotate::Annotation b{"beta", {"ethics"}, {}};
    auto bundles = curate::Curator::suggestBundles({a, b});
    assert(bundles.size() == 2);
    assert(bundles[0].name == "ethics");
    assert((bundles[0].repoNames == std::vector<std::string>{"alpha", "beta"}));
    assert(bundles[1].name == "usage");
    assert(curate::Curator::suggestBundles({}).empty());
    std::cout << "test_curator_groups_repositories_by_tag passed." << std::endl;
}

void test_safety_rules() {
    assert(!safety::PolicyGate::allowAction("DELETE", "critical_repo"));
    assert(safety::PolicyGate::allowAction("DELETE", "other_repo"));
    assert(safety::PolicyGate::allowAction("ARCHIVE", "critical_repo"));
    assert(safety::Sandbox::validatePath("relative/path"));
    assert(safety::Sandbox::validatePath("/srv/knowledge_base/x"));
    assert(!safety::Sandbox::validatePath("/etc/passwd"));
    std::cout << "test_safety_rules passed." << std::endl;
}

void test_trigger_suggests_after_repeated_failures() {
    assert(trigger::TriggerEngine::analyze().empty());   // no history file yet
    trigger::TriggerEngine::record({"ok", 0, 1});
    for (int i = 0; i < 3; ++i) trigger::TriggerEngine::record({"bad", 1, 1});
    assert(trigger::TriggerEngine::analyze().empty());   // 3 failures is not "more than 3"
    trigger::TriggerEngine::record({"bad", 1, 1});
    assert(trigger::TriggerEngine::analyze().size() == 1);
    std::cout << "test_trigger_suggests_after_repeated_failures passed." << std::endl;
}

void test_pruner_decisions_and_actions() {
    using prune::Pruner;
    const std::map<std::string, float> thresholds = {{"delete", 0.9f}, {"archive", 0.7f}, {"review", 0.5f}};
    assert(Pruner::makeDecision(0.95f, thresholds) == "DELETE");
    assert(Pruner::makeDecision(0.75f, thresholds) == "ARCHIVE");
    assert(Pruner::makeDecision(0.55f, thresholds) == "REVIEW");
    assert(Pruner::makeDecision(0.10f, thresholds) == "KEEP");
    assert(Pruner::makeDecision(0.10f, {}) == "KEEP");

    fs::create_directories("kb/entry");
    {
        CaptureCout out;
        assert(Pruner::execute("kb/entry", "DELETE", "archive", true));
        assert(out.text().find("[DRY RUN] Deleting") != std::string::npos);
    }
    assert(fs::exists("kb/entry"));
    assert(Pruner::execute("kb/entry", "KEEP", "archive", false));
    assert(Pruner::execute("kb/entry", "REVIEW", "archive", false));
    assert(fs::exists("kb/entry"));
    assert(!Pruner::execute("kb/entry", "UNKNOWN", "archive", false));
    assert(fs::exists("kb/entry"));
    assert(Pruner::execute("kb/entry", "DELETE", "archive", false));
    assert(!fs::exists("kb/entry"));
    std::cout << "test_pruner_decisions_and_actions passed." << std::endl;
}

void test_platform_helpers() {
#ifdef _WIN32
    _putenv_s("GLIA_TEST_VAR", "value");
    _putenv_s("GLIA_TEST_ABSENT", "");
#else
    setenv("GLIA_TEST_VAR", "value", 1);
    unsetenv("GLIA_TEST_ABSENT");
#endif
    assert(platform::Environment::getVar("GLIA_TEST_VAR") == "value");
    assert(platform::Environment::getVar("GLIA_TEST_ABSENT").empty());
    assert(platform::Environment::isTerminal() == static_cast<bool>(isatty(STDOUT_FILENO)));
    assert(platform::Environment::getMemoryUsage() > 0);
    assert(platform::Environment::getCpuUsage() >= 0.0);
    assert(platform::FileSystem::canonical("/nonexistent/path") == "/nonexistent/path");
    assert(platform::FileSystem::canonical(".") == fs::current_path().string());
    std::cout << "test_platform_helpers passed." << std::endl;
}

void test_window_manager_renders_widgets() {
    app::WindowManager manager;
    manager.addWidget(std::make_shared<TestWidget>());
    {
        CaptureCout out;
        manager.renderAll();
        assert(out.text() == "--- Widget Title ---\nwidget body\n");
    }
    manager.clear();
    {
        CaptureCout out;
        manager.renderAll();
        assert(out.text().empty());
    }
    std::cout << "test_window_manager_renders_widgets passed." << std::endl;
}

void test_macro_recorder_only_records_while_active() {
    app::MacroRecorder macro;
    macro.record("ignored");
    macro.start();
    macro.record("kept");
    macro.stop();
    macro.record("ignored too");
    assert((macro.getMacro() == std::vector<std::string>{"kept"}));
    std::cout << "test_macro_recorder_only_records_while_active passed." << std::endl;
}

void test_key_mapper_can_be_remapped() {
    app::KeyMapper keys;
    assert(keys.getAction("q") == "quit");
    assert(keys.getAction("absent").empty());
    keys.remap("absent", "quit");
    assert(keys.getAction("absent") == "quit");
    std::cout << "test_key_mapper_can_be_remapped passed." << std::endl;
}

void test_argument_parser_options_and_aliases() {
    cli::ArgumentParser parser;
    parser.addOption("--output", "-o", "Output file");
    const char* argv[] = {"glia", "-o", "file.txt", "--flag", "--", "--not-a-flag"};
    parser.parse(6, const_cast<char**>(argv));
    assert(parser.getOption("--output") == "file.txt");
    assert(parser.getOption("--absent").empty());
    assert(parser.hasFlag("--flag"));
    assert(!parser.hasFlag("--output"));
    assert((parser.getPositional() == std::vector<std::string>{"--not-a-flag"}));
    {
        CaptureCout out;
        parser.printHelp();
        assert(out.text().find("--output") != std::string::npos);
        assert(out.text().find("Output file") != std::string::npos);
    }
    std::cout << "test_argument_parser_options_and_aliases passed." << std::endl;
}

void test_table_sorts_truncates_and_limits() {
    CaptureCout out;
    cli::Terminal::printTable({"Name"}, {{"zeta"}, {"alpha"}, {"beta"}}, true, 2);
    std::string text = out.text();
    assert(text.find("alpha") < text.find("beta"));
    assert(text.find("zeta") == std::string::npos);   // beyond maxRows
    assert(text.find("Row Count: 3") != std::string::npos);
}

} // namespace

int main() {
    fs::path dir = fs::temp_directory_path() / ("glia_core_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    fs::current_path(dir);
    test_curator_groups_repositories_by_tag();
    test_safety_rules();
    test_trigger_suggests_after_repeated_failures();
    test_pruner_decisions_and_actions();
    test_platform_helpers();
    test_window_manager_renders_widgets();
    test_macro_recorder_only_records_while_active();
    test_key_mapper_can_be_remapped();
    test_argument_parser_options_and_aliases();
    test_table_sorts_truncates_and_limits();
    fs::current_path(fs::temp_directory_path());
    fs::remove_all(dir);
    std::cout << "All core module tests passed." << std::endl;
    return 0;
}
