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
#include "app/status_cmd.h"
#include "core/state.h"
#include "util/benchmark_utils.h"
#include "util/fs_utils.h"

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
              << contains(dashboard(std::vector<std::string>(52, "g")), {"Jump to Top"}) *
                     contains(dashboard({"!"}), {"Threshold Alerts", "AL-00"}) << std::endl;
    // The User, Tenant and Privacy pages had nothing behind them, and were removed.
    int removedPages = 0;
    for (const char* key : {"U", "t", "Y"}) {
        removedPages += contains(dashboard({key, "3"}), {"Unknown command: " + std::string(key)}) == 1 ? 0 : 1;
    }
    std::cout << "tui_removed_pages_reachable = " << removedPages << std::endl;
    std::cout << "tui_whatif_implemented = "
              << contains(dashboard({"about", "n", "y", ""}), {"Resource Impact Preview", "CPU: +0.1s", "Direct Execution: about"})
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
                             "tui_diff.cpp"}) {
        present += std::filesystem::exists(modules / name) ? 1 : 0;
    }
    std::cout << "tui_modules = " << present << std::endl;
    std::cout << "tui_modular_refactor = " << (present == 6 ? 1 : 0) << std::endl;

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
}
