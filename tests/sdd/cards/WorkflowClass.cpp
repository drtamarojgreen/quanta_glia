#include "WorkflowClass.h"
#include <iostream>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>
#include "app/about.h"
#include "app/command.h"
#include "app/command_loader.h"
#include "app/glia_workspace_cmds.h"
#include "app/glia_git_cmds.h"
#include "app/status_cmd.h"
#include "core/state.h"
#include "util/fs_utils.h"
#include "util/translator.h"

namespace fs = std::filesystem;

namespace {

std::string quoted(const fs::path& path) {
    std::string value = path.string();
#ifdef _WIN32
    std::string result = "\"";
    for (const char c : value) {
        if (c == '"') result += '\\';
        result += c;
    }
    return result + "\"";
#else
    std::string result = "'";
    for (const char c : value) result += c == '\'' ? "'\\''" : std::string(1, c);
    return result + "'";
#endif
}

std::string runDashboardSession(const std::vector<std::string>& keys) {
    auto globals = glia::app::CommandLoader::loadGlobals(glia::util::findRulesXml());
    glia::util::Translator::load(globals.uiStrings);

    glia::app::CommandRegistry registry;
    registry.registerCommand(std::make_unique<glia::app::AboutCommand>());
    registry.registerCommand(std::make_unique<glia::app::WorkspaceStatusCommand>());
    registry.registerCommand(std::make_unique<glia::app::StatusCommand>());
    for (const auto& cmdName : registry.listCommands()) {
        registry.getCommand(cmdName)->setRegistry(&registry);
    }

    std::string input;
    for (const auto& key : keys) input += key + "\n";
    input += "q\n";

    std::istringstream in(input);
    std::ostringstream out;
    auto* oldIn = std::cin.rdbuf(in.rdbuf());
    auto* oldOut = std::cout.rdbuf(out.rdbuf());
    registry.getCommand("status")->execute({"status"});
    std::cin.rdbuf(oldIn);
    std::cout.rdbuf(oldOut);
    std::cin.clear();
    return out.str();
}

bool hasAll(const std::string& text, const std::vector<std::string>& expected) {
    for (const auto& item : expected) {
        if (text.find(item) == std::string::npos) return false;
    }
    return true;
}

} // namespace

void workflow_verification() {
    fs::path workspacePath = fs::current_path() / "workspace";
    fs::path testRepo = workspacePath / "test_repo";
    fs::create_directories(testRepo);

    // Initialize a dummy git repo
    const std::string repoArg = quoted(testRepo);
    std::system(("git -C " + repoArg + " init -q").c_str());
    // The commits below measure glia, not whether this machine has a git identity.
    std::system(("git -C " + repoArg + " config user.name sdd").c_str());
    std::system(("git -C " + repoArg + " config user.email sdd@example.com").c_str());
    std::ofstream f(testRepo / "README.md"); f << "test"; f.close();
    std::system(("git -C " + repoArg + " add . && git -C " + repoArg + " commit -m Initial").c_str());

    glia::app::WorkspaceStatusCommand statusCmd;
    auto res1 = statusCmd.execute({"workspace-status"});
    std::cout << "workflow_status_code = " << static_cast<int>(res1.code) << std::endl;

    glia::app::QuickCommitCommand quickCmd;
    std::ofstream f2(testRepo / "change.txt"); f2 << "change"; f2.close();

    auto oldPath = fs::current_path();
    fs::current_path(testRepo);
    auto res2 = quickCmd.execute({"quick-commit", "Test commit"});

    std::cout << "workflow_quick_commit_code = " << static_cast<int>(res2.code) << std::endl;

    // Test add and add-all (non-interactive in tests if possible, or just verify execution)
    glia::app::GliaAddCommand addCmd;
    std::ofstream f3("modified.txt"); f3 << "modified"; f3.close();
    auto res3 = addCmd.execute({"add"});
    std::cout << "workflow_add_code = " << static_cast<int>(res3.code) << std::endl;

    glia::app::GliaAddAllCommand addAllCmd;
    std::ofstream f4("untracked.txt"); f4 << "untracked"; f4.close();
    auto res4 = addAllCmd.execute({"add-all"});
    std::cout << "workflow_add_all_code = " << static_cast<int>(res4.code) << std::endl;

    fs::current_path(oldPath);

    // Cleanup
    fs::remove_all(testRepo);
}

void tui_verification() {
    glia::app::StatusCommand statusCmd;
    std::cout << "tui_name = " << statusCmd.name() << std::endl;
    std::cout << "tui_desc_size = " << statusCmd.description().size() << std::endl;

    const std::string savedTheme = glia::core::State::get("tui_theme", "default");
    const std::string savedBookmarks = glia::core::State::get("tui_bookmarks", "");
    const std::string savedDense = glia::core::State::get("tui_dense_mode", "0");
    const std::string savedWidth = glia::core::State::get("tui_pane_width", "80");

    glia::core::State::set("tui_theme", "default");
    glia::core::State::set("tui_bookmarks", "");
    glia::core::State::set("tui_dense_mode", "0");
    glia::core::State::set("tui_pane_width", "80");

    const std::string homeOut = runDashboardSession({});
    const std::string paletteOut = runDashboardSession({":", "about", ""});
    const std::string modalOut = runDashboardSession({"v", "i", "3"});
    const std::string workspaceOut = runDashboardSession({"2"});
    const std::string themeOut = runDashboardSession({"T"});
    const std::string bookmarkOut = runDashboardSession({"2", "B", "3"});
    const std::string undoRedoOut = runDashboardSession({"2", "u", "r"});
    const std::string macroOut = runDashboardSession({"m", "2", "m", "1", "M", "3"});
    const std::string treeOut = runDashboardSession({"5"});
    const std::string extraOut = runDashboardSession({"4", "D", "+", "-", "H", "", "2", "y", "1", "p", "3"});

    int exportOk = 0;
    const fs::path exportDir = glia::util::createPrivateDirectory("glia_sdd_export_");
    if (!exportDir.empty()) {
        const fs::path exportFile = exportDir / "sdd_export.json";
        const std::string exportOut = runDashboardSession({"E", "json", exportFile.string(), "3"});
        std::ifstream exported(exportFile);
        std::ostringstream fileBuf;
        fileBuf << exported.rdbuf();
        if (hasAll(exportOut, {"Exported view to"}) && hasAll(fileBuf.str(), {"audit_trail"})) {
            exportOk = 1;
        }
        std::error_code ec;
        fs::remove_all(exportDir, ec);
    }

    int statusArgOk = 0;
    {
        std::ostringstream out;
        auto* oldOut = std::cout.rdbuf(out.rdbuf());
        statusCmd.execute({"status", "check"});
        std::cout.rdbuf(oldOut);
        if (hasAll(out.str(), {"Rules", "Knowledge Base", "Audit Ledger"})) statusArgOk = 1;
    }

    glia::core::State::set("tui_theme", savedTheme);
    glia::core::State::set("tui_bookmarks", savedBookmarks);
    glia::core::State::set("tui_dense_mode", savedDense);
    glia::core::State::set("tui_pane_width", savedWidth);

    const int paletteMarker = hasAll(paletteOut, {"--- Palette Search: about ---", "[1] about"}) ? 1 : 0;
    const int statusBarMarker = hasAll(homeOut, {"[NORMAL]", "Theme:", "Health:"}) ? 1 : 0;
    const int modalMarker = hasAll(modalOut, {"[VIM]", "Vim mode activated", "[NORMAL]"}) ? 1 : 0;
    const int notificationsMarker = hasAll(modalOut, {"Notifications History"}) ? 1 : 0;
    const int tabMarker = hasAll(homeOut, {"1: Dashboard", "2: Workspace", "3: Notifications"}) ? 1 : 0;
    const int workspaceMarker = hasAll(workspaceOut, {"--- Workspace Nodes Status ---"}) ? 1 : 0;
    const int themeMarker = hasAll(themeOut, {"Theme: high-contrast"}) ? 1 : 0;
    const int helpMarker = hasAll(homeOut, {"--- Contextual Help ---"}) ? 1 : 0;
    const int breadcrumbMarker = hasAll(workspaceOut, {"Glia > WS > Workspace"}) ? 1 : 0;
    const int bookmarkMarker = hasAll(bookmarkOut, {"Bookmarked current view"}) ? 1 : 0;
    const int keymapMarker = hasAll(paletteOut, {"--- Palette Search: about ---"}) ? 1 : 0;

    const size_t p0 = undoRedoOut.find("Split-Pane Dashboard");
    const size_t p1 = (p0 != std::string::npos) ? undoRedoOut.find("--- Workspace Nodes Status ---", p0) : std::string::npos;
    const size_t p2 = (p1 != std::string::npos) ? undoRedoOut.find("Split-Pane Dashboard", p1) : std::string::npos;
    const size_t p3 = (p2 != std::string::npos) ? undoRedoOut.find("--- Workspace Nodes Status ---", p2) : std::string::npos;
    const int undoRedoMarker = (p3 != std::string::npos) ? 1 : 0;

    const int macroMarker = hasAll(macroOut, {"Macro recording started", "Macro stopped (1 steps)", "Replaying macro (1 steps)"}) ? 1 : 0;
    const int treeMarker = hasAll(treeOut, {"--- Data Tree Explorer ---"}) ? 1 : 0;

    int behavioralCount = paletteMarker + statusBarMarker + modalMarker + notificationsMarker + tabMarker +
                          workspaceMarker + themeMarker + helpMarker + breadcrumbMarker + bookmarkMarker +
                          keymapMarker + exportOk + undoRedoMarker + macroMarker + treeMarker;
    behavioralCount += hasAll(homeOut, {"Glia Advanced TUI Dashboard"}) ? 1 : 0;
    behavioralCount += hasAll(extraOut, {"Session Audit Trail"}) ? 1 : 0;
    behavioralCount += hasAll(extraOut, {"Dense Mode"}) ? 1 : 0;
    behavioralCount += hasAll(extraOut, {"Pane resized:"}) ? 1 : 0;
    behavioralCount += hasAll(extraOut, {"Keyboard Cheat Sheet"}) ? 1 : 0;
    behavioralCount += hasAll(extraOut, {"Yanked view state to clipboard", "Pasted view state from clipboard"}) ? 1 : 0;
    behavioralCount += statusArgOk;

    std::cout << "tui_logic_marker_count = " << behavioralCount << std::endl;
    std::cout << "tui_command_palette_logic_marker = " << paletteMarker << std::endl;
    std::cout << "tui_status_bar_logic_marker = " << statusBarMarker << std::endl;
    std::cout << "tui_modal_logic_marker = " << modalMarker << std::endl;
    std::cout << "tui_notifications_logic_marker = " << notificationsMarker << std::endl;
    std::cout << "tui_tab_logic_marker = " << tabMarker << std::endl;
    std::cout << "tui_workspace_view_marker = " << workspaceMarker << std::endl;
    std::cout << "tui_theme_logic_marker = " << themeMarker << std::endl;
    std::cout << "tui_help_pane_logic_marker = " << helpMarker << std::endl;
    std::cout << "tui_breadcrumbs_logic_marker = " << breadcrumbMarker << std::endl;
    std::cout << "tui_bookmark_logic_marker = " << bookmarkMarker << std::endl;
    std::cout << "tui_keymap_logic_marker = " << keymapMarker << std::endl;
    std::cout << "tui_export_logic_marker = " << exportOk << std::endl;
    std::cout << "tui_undo_redo_logic_marker = " << undoRedoMarker << std::endl;
    std::cout << "tui_macro_logic_marker = " << macroMarker << std::endl;
    std::cout << "tui_tree_explorer_logic_marker = " << treeMarker << std::endl;
}
