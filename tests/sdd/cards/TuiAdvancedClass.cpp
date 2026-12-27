#include "TuiAdvancedClass.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "app/about.h"
#include "app/command_loader.h"
#include "app/glia_plan_cmd.h"
#include "app/status_cmd.h"
#include "app/tui/tui_diff.h"
#include "app/tui/tui_planning.h"
#include "core/state.h"
#include "util/benchmark_utils.h"
#include "util/fs_utils.h"
#include <fstream>

namespace {
// Runs the dashboard with one line of input for each key, and returns what it printed.
std::string dashboard(const std::vector<std::string>& keys) {
    glia::app::CommandRegistry registry;
    registry.registerCommand(std::make_unique<glia::app::AboutCommand>());
    glia::app::StatusCommand status;
    status.setRegistry(&registry);

    std::string lines;
    for (const auto& key : keys) lines += key + "\n";
    std::istringstream input(lines + "q\ny\n");
    std::ostringstream output;
    auto* originalInput = std::cin.rdbuf(input.rdbuf());
    auto* originalOutput = std::cout.rdbuf(output.rdbuf());
    status.execute({"status"});
    std::cout.rdbuf(originalOutput);
    std::cin.rdbuf(originalInput);
    std::cin.clear();
    return output.str();
}

int contains(const std::string& text, const std::vector<std::string>& parts) {
    for (const auto& part : parts) {
        if (text.find(part) == std::string::npos) return 0;
    }
    return 1;
}

// Whether the benchmarks page shows the value, as rounded there, after the label.
int shows(const std::string& page, const std::string& label, double value) {
    const size_t at = page.find(label);
    if (at == std::string::npos) return 0;
    const double shown = std::strtod(page.c_str() + at + label.size(), nullptr);
    return shown > 0 && std::abs(shown - value) <= 0.06 ? 1 : 0;
}

std::set<std::string> matches(const std::string& text, const std::string& pattern) {
    const std::regex regex(pattern);
    std::set<std::string> found;
    for (std::sregex_iterator it(text.begin(), text.end(), regex), end; it != end; ++it) found.insert((*it)[1]);
    return found;
}
}

// Measures the dashboard by using it, so that a feature that is only named in the source,
// or no longer reachable, isn't reported as implemented.
void advanced_tui_verification() {
    using glia::util::BenchmarkTimer;
#ifdef _WIN32
    _putenv_s("TERM", "dumb");
#else
    setenv("TERM", "dumb", 1);  // plain pages, whatever this runs in
#endif

    for (const char* timer : {"boot", "xml_parse"}) {
        BenchmarkTimer::start(timer);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        BenchmarkTimer::stop(timer);
    }
    const std::string benchmarks = dashboard({"*"});
    const double b_boot = BenchmarkTimer::get("boot");
    const double b_xml = BenchmarkTimer::get("xml_parse");
    const double b_tui = BenchmarkTimer::get("tui_init");  // timed by the dashboard itself
    const int recorded = (b_boot > 0) + (b_xml > 0) + (b_tui > 0);
    std::cout << "tui_benchmark_timers = " << recorded << std::endl;
    std::cout << "tui_benchmarks_active = " << (recorded == 3 ? 1 : 0) << std::endl;
    std::cout << "tui_benchmark_boot_val = " << (b_boot >= 2 ? 1 : 0) << std::endl;
    std::cout << "tui_benchmarks_implemented = "
              << shows(benchmarks, "Boot sequence:", b_boot) * shows(benchmarks, "XML Registry:", b_xml) *
                     contains(benchmarks, {"TUI Init:"}) << std::endl;

    std::cout << "tui_analytics_implemented = "
              << contains(dashboard({"A"}), {"Health & Performance Analytics", "Session Actions", "Session Depth"}) << std::endl;
    std::cout << "tui_alerts_implemented = "
              << contains(dashboard({"!", "ack:CHK:Knowledge Base", "!"}), {"Threshold Alerts", "CHK:Knowledge Base", "ACK"})
              << std::endl;
    // The User, Tenant and Privacy pages had nothing behind them, and were removed.
    int removedPages = 0;
    for (const char* key : {"U", "t", "Y"}) {
        removedPages += contains(dashboard({key, "3"}), {"Unknown command: " + std::string(key)}) == 1 ? 0 : 1;
    }
    std::cout << "tui_removed_pages_reachable = " << removedPages << std::endl;
    const std::string aboutConfirm = dashboard({"about", "n", "y", ""});
    std::cout << "tui_whatif_implemented = "
              << (contains(aboutConfirm, {"Are you sure you want to execute about?", "Direct Execution: about"}) &&
                  aboutConfirm.find("CPU: +") == std::string::npos ? 1 : 0)
              << std::endl;

    const std::string tutorial = dashboard({"2", ":", "", "", "T", "u", "v", "i", "h", ""});
    std::cout << "tui_tutorial_steps = " << matches(tutorial, "Tutorial \\(Step ([0-9]+)/7\\)").size() << std::endl;

    // The bar has every tab, and marks the one that is open.
    const std::string first = dashboard({});
    const std::string moved = dashboard({"3"});
    const std::string tab = "\\x1b\\[[0-9;]+m ([^ ]: [A-Z][A-Za-z ]*) \\x1b\\[0m";
    const std::string open = first.substr(0, first.find(" 1: Dashboard "));
    const std::string openColor = open.substr(open.rfind('\033'));
    const std::string after = moved.substr(moved.rfind(" 1: Dashboard ") - openColor.size());
    std::cout << "tui_tabs_drawn = " << matches(first, tab).size() << std::endl;
    std::cout << "tui_active_tab_follows_view = "
              << (contains(after, {openColor + " 3: Notifications "}) == 1 && contains(after, {openColor + " 1: Dashboard "}) == 0 ? 1 : 0)
              << std::endl;

    const std::filesystem::path modules = std::filesystem::path(glia::util::findRepoRoot()) / "src" / "app" / "tui";
    int present = 0;
    for (const char* name : {"tui_core.cpp", "tui_widgets.cpp", "tui_input.cpp", "tui_screen.cpp", "tui_container.cpp",
                             "tui_diff.cpp", "tui_planning.cpp"}) {
        present += std::filesystem::exists(modules / name) ? 1 : 0;
    }
    std::cout << "tui_modules = " << present << std::endl;
    std::cout << "tui_modular_refactor = " << (present == 7 ? 1 : 0) << std::endl;

    // Verify monochrome theme in UTF-8 card mode terminates cleanly without looping
    glia::app::ThemeManager themes;
    const bool monoSet = themes.setTheme("monochrome");
    glia::app::Style utf8Style{&themes.current(), true};
    const auto monoRows = glia::app::card(
        utf8Style, "System", {utf8Style.paint(&glia::app::Theme::success, "* System Core")}, 40);
    const bool monoSafe = monoSet && monoRows.size() == 3 &&
                          monoRows[1].find("System Core") != std::string::npos && monoRows[1].size() < 256;
    std::cout << "tui_monochrome_utf8_safe = " << (monoSafe ? 1 : 0) << std::endl;

    // Verify corrupted state values never crash dashboard startup
    const std::string savedWidth = glia::core::State::get("tui_pane_width", "80");
    glia::core::State::set("tui_pane_width", "corrupt_width");
    const std::string invalidOut = dashboard({"3"});
    glia::core::State::set("tui_pane_width", savedWidth);
    std::cout << "tui_invalid_state_safe = " << contains(invalidOut, {"Ignoring invalid tui_pane_width"}) << std::endl;

    // Verify Diff viewer supports comparing host files without a container
    const std::filesystem::path diffDir = glia::util::createPrivateDirectory("glia_sdd_diff_");
    int diffHostOk = 0;
    if (!diffDir.empty()) {
        const auto leftHost = diffDir / "a.txt";
        const auto rightHost = diffDir / "b.txt";
        std::ofstream a(leftHost);
        a << "one\ntwo\n";
        a.close();
        std::ofstream b(rightHost);
        b << "one\nTWO\n";
        b.close();
        glia::app::ContainerWorkspace cw(diffDir);
        glia::app::DiffViewer diff;
        diff.toggleSource(diff.original);
        diff.toggleSource(diff.modified);
        diff.original.path = leftHost.string();
        diff.modified.path = rightHost.string();
        if (diff.load(cw)) {
            std::ostringstream out;
            diff.render(out, 90, glia::app::Style{}, false, "");
            diffHostOk = contains(out.str(), {"Left: Host", "Right: Host", "1 line changed"});
        }
        std::error_code ec;
        std::filesystem::remove_all(diffDir, ec);
    }
    std::cout << "tui_diff_host_supported = " << diffHostOk << std::endl;

    // Phase 1: verify fabricated texts are gone and real system checks are shown
    const std::string phase1 = dashboard({"6", "S", "v", "i"});
    int phase1Clean = contains(phase1, {"Rules", "Knowledge Base", "Audit Ledger", "[VIM]"});
    for (const char* fake : {"TUI Interface", "CloudSync", "EthosAudit", "VulnerabilityScan",
                             "[I] Install Plugin", "Screen Reader Semantic", "Session Progress",
                             "then [j/k]"}) {
        if (phase1.find(fake) != std::string::npos) phase1Clean = 0;
    }
    std::cout << "tui_phase1_real_checks_only = " << phase1Clean << std::endl;

    // Phase 2: interactive settings persist to State, timestamps follow format/tz, and no PIN 1234 is exposed
    const std::string savedFmt = glia::core::State::get("tui_time_format", "absolute");
    const std::string savedTz = glia::core::State::get("tui_timezone", "local");
    const std::string savedDense = glia::core::State::get("tui_dense_mode", "0");
    glia::core::State::set("tui_time_format", "absolute");
    glia::core::State::set("tui_timezone", "local");
    glia::core::State::set("tui_dense_mode", "0");
    const std::string phase2 = dashboard({"S", "set:time", "set:tz", "set:dense", "4"});
    const bool phase2Ok =
        contains(phase2, {"Time Format: RELATIVE", "Time Zone:   UTC", "Dense Mode:  ON", "just now",
                          "(not set; prompted on lock)"}) == 1 &&
        phase2.find("1234") == std::string::npos &&
        glia::core::State::get("tui_time_format") == "relative" &&
        glia::core::State::get("tui_timezone") == "utc" &&
        glia::core::State::get("tui_dense_mode") == "1";
    glia::core::State::set("tui_time_format", savedFmt);
    glia::core::State::set("tui_timezone", savedTz);
    glia::core::State::set("tui_dense_mode", savedDense);
    std::cout << "tui_phase2_settings_persist = " << (phase2Ok ? 1 : 0) << std::endl;

    // Phase 3: built-in changelog, persistent bookmarks, and real macro recording/replay
    const std::string savedBmk = glia::core::State::get("tui_bookmarks", "");
    glia::core::State::set("tui_bookmarks", "");
    const std::string phase3 = dashboard({"7", "B", "1", "m", "7", "m", "1", "M", "bmk:6", "unbmk:6", "3"});
    const bool phase3Ok =
        contains(phase3, {"QuantaGlia Changelog", "Bookmarked current view", "Macro stopped (1 steps)",
                          "Replaying macro (1 steps)", "Opened bookmark", "Removed bookmark"}) == 1;
    glia::core::State::set("tui_bookmarks", savedBmk);
    std::cout << "tui_phase3_real_features = " << (phase3Ok ? 1 : 0) << std::endl;

    // Phase 4: Plugins page reduced to Installed Commands (Option B)
    const std::string phase4 = dashboard({"6"});
    const bool phase4Ok = contains(phase4, {"Installed Commands", "about", "ACTIVE"}) == 1 &&
                          phase4.find("Plugin Manager") == std::string::npos;
    std::cout << "tui_phase4_commands_page = " << (phase4Ok ? 1 : 0) << std::endl;

    // Phase 5: custom keymap loaded from config.yaml and UI strings loaded via CommandLoader
    int phase5Ok = 0;
    const std::filesystem::path keyDir = glia::util::createPrivateDirectory("glia_sdd_keymap_");
    if (!keyDir.empty()) {
        const std::filesystem::path prevCwd = std::filesystem::current_path();
        std::ofstream cfgOut(keyDir / "config.yaml");
        cfgOut << "keymap: Z=view_workspace\n";
        cfgOut.close();
        std::filesystem::current_path(keyDir);
        const std::string mappedOut = dashboard({"Z"});
        std::filesystem::current_path(prevCwd);
        auto globals = glia::app::CommandLoader::loadGlobals(glia::util::findRulesXml());
        const bool stringsOk = globals.uiStrings.count("app_name") > 0 && globals.uiStrings.count("tui_header") > 0;
        if (contains(mappedOut, {"--- Workspace Nodes Status ---"}) == 1 && stringsOk) phase5Ok = 1;
        std::error_code ec;
        std::filesystem::remove_all(keyDir, ec);
    }
    std::cout << "tui_phase5_cleanup_verified = " << phase5Ok << std::endl;

    // Planning panel: lock-free concurrent human + agent editing with live 3-way merge and presence
    int planConcurrentOk = 0;
    const std::filesystem::path planDir = glia::util::createPrivateDirectory("glia_sdd_plan_");
    if (!planDir.empty()) {
        const std::filesystem::path planFile = planDir / "workflow.md";
        const std::string savedPlanFile = glia::core::State::get("tui_plan_file", "");
        const std::string savedPlanLive = glia::core::State::get("tui_plan_live", "1");
        glia::core::State::set("tui_plan_file", planFile.string());
        glia::core::State::set("tui_plan_live", "1");

        // Agent publishes initial presence and line while human opens panel 0 and adds a line.
        glia::app::PlanCommand planCmd;
        planCmd.setOptions({{"--text", "- [ ] Agent milestone"}, {"--actor", "agent-alpha"}, {"--note", "drafting"}});
        const auto a1 = planCmd.execute({"plan", "append", planFile.string()});
        const std::string panelOut = dashboard({"0", "set:1:# Concurrent Plan", "add:- [ ] Human milestone", "q"});

        std::vector<std::string> finalLines;
        const bool readOk = glia::app::PlanningEditor::readLinesFromFile(planFile, finalLines);
        const std::string joined = glia::app::PlanningEditor::joinLines(finalLines);

        bool noLockFiles = true;
        std::error_code ec;
        const auto collabDir = glia::app::PlanningEditor::collabDirFor(planFile);
        for (const auto& entry : std::filesystem::directory_iterator(collabDir, ec)) {
            if (entry.path().extension() == ".lock") noLockFiles = false;
        }

        if (a1.code == glia::core::ExitCode::Success && readOk && noLockFiles &&
            contains(panelOut, {"Shared Planning Editor", "agent-alpha", "drafting"}) == 1 &&
            joined.find("# Concurrent Plan") != std::string::npos &&
            joined.find("- [ ] Agent milestone") != std::string::npos &&
            joined.find("- [ ] Human milestone") != std::string::npos) {
            planConcurrentOk = 1;
        }

        glia::core::State::set("tui_plan_file", savedPlanFile);
        glia::core::State::set("tui_plan_live", savedPlanLive);
        std::filesystem::remove_all(collabDir, ec);
        std::filesystem::remove_all(planDir, ec);
    }
    std::cout << "tui_planning_concurrent_edit = " << planConcurrentOk << std::endl;
}
