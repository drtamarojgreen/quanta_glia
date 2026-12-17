#include "status_cmd.h"
#include "glia_score_cmds.h"
#include "../cli/cli.h"
#include "../util/translator.h"
#include "../util/string_utils.h"
#include "../util/xml_parser.h"
#include "../util/benchmark_utils.h"
#include "../util/fs_utils.h"
#include "../core/state.h"
#include "../config/config.h"
#include "../audit/audit.h"
#include "../trigger/trigger.h"
#include "../platform/platform.h"
#include <iostream>
#include <functional>
#include <vector>
#include <algorithm>
#include <atomic>
#include <future>
#include <iomanip>
#include <limits>
#include <chrono>
#include <filesystem>
#include <optional>
#include <sstream>
#include <fstream>
#include <regex>
#include <ctime>

namespace glia::app {

using glia::util::printable;
using glia::util::startsWith;
using glia::util::trim;

namespace {
std::string viewLabel(TuiView view, bool abbreviated) {
    switch (view) {
        case TuiView::Dashboard: return abbreviated ? "Dash" : "Dashboard";
        case TuiView::Workspace: return abbreviated ? "WS" : "Workspace";
        case TuiView::Notifications: return abbreviated ? "Notif" : "Notifications";
        case TuiView::AuditTrail: return abbreviated ? "Audit" : "Audit Trail";
        case TuiView::Explorer: return "Explorer";
        case TuiView::Plugins: return "Commands";
        case TuiView::Changelog: return "Changelog";
        case TuiView::History: return "History";
        case TuiView::Diff: return "Diff";
        case TuiView::Settings: return "Settings";
        case TuiView::Analytics: return "Analytics";
        case TuiView::Alerts: return "Alerts";
        case TuiView::Benchmarks: return "Benchmarks";
        case TuiView::Container: return "Container";
        case TuiView::Planning: return "Plan";
    }
    return "";
}

// Selecting a feature in the navigation bar enters its key with this prefix, so that it
// means the same on pages that have keys of their own.
const std::string kNavPrefix = "nav:";

// Themes listed in the settings enter their name with this prefix.
const std::string kThemePrefix = "theme:";

// Palette entries enter the command's name with this prefix.
const std::string kRunPrefix = "run:";

// Settings controls enter their setting name with this prefix.
const std::string kSetPrefix = "set:";
const std::string kAckPrefix = "ack:";
const std::string kFilterPrefix = "filter:";
const std::string kBmkPrefix = "bmk:";
const std::string kUnbmkPrefix = "unbmk:";

struct Feature {
    std::string key;
    std::string label;
    std::string help;
    std::optional<TuiView> view;
};

const std::vector<Feature>& features() {
    static const std::vector<Feature> list = {
        {"1", "Dashboard", "System status, and every command to run.", TuiView::Dashboard},
        {"0", "Plan", "Shared live editor for concurrent human and agent planning.", TuiView::Planning},
        {"2", "Workspace", "Branch and changes of each repository in workspace/.", TuiView::Workspace},
        {"3", "Notifications", "What happened in this session.", TuiView::Notifications},
        {"4", "Audit Trail", "Everything entered in this session, with times.", TuiView::AuditTrail},
        {"5", "Explorer", "The contents of rules.xml as a tree.", TuiView::Explorer},
        {"6", "Commands", "Installed commands.", TuiView::Plugins},
        {"7", "Changelog", "Recent releases and changes.", TuiView::Changelog},
        {"8", "History", "Commands entered in this session.", TuiView::History},
        {"9", "Diff", "View a file on the host or in a container, or compare two side by side.", TuiView::Diff},
        {"A", "Analytics", "Health over time and session counts.", TuiView::Analytics},
        {"!", "Alerts", "Warnings about health and session load.", TuiView::Alerts},
        {"S", "Settings", "The settings of this session, and the color themes.", TuiView::Settings},
        {"*", "Benchmarks", "Startup times.", TuiView::Benchmarks},
        {"C", "Container", "Edit a repository inside a Docker container.", TuiView::Container},
        {"T", "Theme", "Change to the next color theme. Settings lists them all.", std::nullopt},
        {"P", "Palette", "Search for a command and run it.", std::nullopt},
        {"H", "Help", "List the keys.", std::nullopt},
        {"Q", "Quit", "Leave glia. Asks first.", std::nullopt},
    };
    return list;
}

const std::vector<std::vector<std::string>>& keyRows() {
    static const std::vector<std::vector<std::string>> rows = {
        {"Mouse", "Select", "Click the top bar, a field, a button or a command. The wheel scrolls"},
        {"Left/Right", "Top Bar", "Highlight a feature, then Enter to open it"},
        {"Tab/Shift-Tab", "Page", "Highlight a field, button or command, then Enter to use it"},
        {"Up/Down/PgUp/PgDn", "Scroll", "Move through a page that doesn't fit"},
        {"Esc", "Cancel", "Leave a prompt or field as it was, or clear what is typed"},
        {"1-9", "Switch View", "Navigate between TUI dashboards"},
        {"0", "Plan", "Shared real-time human + agent planning editor (i, w, r, a, f, c:human/agent/both)"},
        {"S A ! *", "More Views", "Settings, Analytics, Alerts, Benchmarks"},
        {"C", "Container", "Edit a repository inside a Docker container"},
        {"< > [ ] R f", "Diff", "In Diff: enter files, switch Host/Container, reload, show only changes"},
        {"P or :", "Palette", "Search and execute commands"},
        {"T", "Theme", "Next color theme. Settings lists them, and theme:NAME picks one"},
        {"B", "Bookmark", "Save current view for later"},
        {"E", "Export", "Save current view to file"},
        {"u / r", "Undo/Redo", "Navigate navigation history"},
        {"y / p", "Yank/Paste", "Remember a view and return to it"},
        {"V", "Vim Mode", "j/k scroll, g/G top/bottom, 1-5 switch views, q or i to leave"},
        {"L", "Lock", "Lock the session until the PIN is entered"},
        {"Q", "Quit", "Exit the TUI application, after confirming"}
    };
    return rows;
}

// Files in the push dialog enter their number with this prefix.
const std::string kFilePrefix = "file:";

struct SystemCheck {
    std::string module;
    bool ok;
    std::string status;
};

std::vector<SystemCheck> runSystemChecks() {
    namespace fs = std::filesystem;
    std::vector<SystemCheck> checks;
    std::error_code ec;

    const std::string rulesPath = glia::util::findRulesXml();
    const auto rulesRoot = glia::util::XmlParser::parse(rulesPath);
    const bool rulesOk = rulesRoot && rulesRoot->name == "glia_rules";
    checks.push_back({"Rules", rulesOk, rulesOk ? "OK" : (fs::exists(rulesPath, ec) ? "Invalid" : "Missing")});

    glia::config::Config cfg;
    cfg.load("config.yaml");
    ec.clear();
    const bool kbOk = fs::is_directory(cfg.knowledgeBase, ec);
    checks.push_back({"Knowledge Base", kbOk, kbOk ? "OK" : "Not set up"});

    ec.clear();
    const fs::path ledger("audit.ledger");
    const bool ledgerExists = fs::is_regular_file(ledger, ec);
    bool ledgerOk = false;
    if (ledgerExists) {
        std::ifstream ledgerStream(ledger);
        ledgerOk = ledgerStream.is_open();
    }
    checks.push_back({"Audit Ledger", ledgerOk, ledgerOk ? "OK" : (ledgerExists ? "Unreadable" : "Not set up")});
    return checks;
}

std::string localTimezoneLabel() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const std::tm* local = std::localtime(&now);
    if (local) {
        std::ostringstream tz;
        tz << std::put_time(local, "%Z");
        if (!tz.str().empty()) return tz.str();
    }
    return "Local";
}

// What render prints to std::cout.
std::string capture(const std::function<void()>& render) {
    struct Redirect {
        std::ostringstream text;
        std::streambuf* original = std::cout.rdbuf(text.rdbuf());
        ~Redirect() { std::cout.rdbuf(original); }
    } redirect;
    render();
    return redirect.text.str();
}
}

void StatusCommand::printHelp(std::ostream& out) {
    auto row = [&](const std::string& name, const std::string& text) {
        out << "  " << name << std::string(name.size() < 27 ? 27 - name.size() : 1, ' ') << text << "\n";
    };
    out << "Dashboard keys (then Enter) and mouse:\n";
    for (const auto& key : keyRows()) row(key[0], key[2]);
    out << "\nDashboard features, in the top bar:\n";
    for (const auto& feature : features()) row(feature.key + ": " + feature.label, feature.help);
    out << "\nContainer workspace (C in the dashboard):\n";
    for (const auto& field : ContainerWorkspace::fieldInfo()) row(field.key + ": " + field.label, field.help);
    for (const auto& button : ContainerWorkspace::buttonInfo()) row(button.key + ": " + button.label, button.help);
    row("R1 to R4: Revert", "Put back a field's value from " + ContainerWorkspace::kConfigName + ".");
    row("Q: Back", "Return to the dashboard.");
}

void StatusCommand::renderHeader() {
    using glia::util::Translator;
    using glia::cli::Terminal;
    std::cout << "\033[2J\033[H"; // Clear screen and home
    Terminal::color(m_themes->current().header);
    std::cout << "==========================================================\n";
    std::cout << "  " << Translator::t("app_name") << "\n";
    std::cout << "  " << Translator::t("tui_header") << "\n";
    std::cout << "==========================================================\n";
    Terminal::reset();
}

void StatusCommand::renderDashboard() {
    using glia::util::Translator;
    using glia::cli::Terminal;
    std::vector<std::string> headers = {Translator::t("col_module"), Translator::t("col_status")};
    std::vector<std::vector<std::string>> rows;
    for (const auto& check : runSystemChecks()) {
        rows.push_back({check.module, check.status});
    }
    Terminal::printTable(headers, rows);

    std::cout << "\n" << Translator::t("tui_help") << "\n";
    if (m_registry) {
        auto cmds = m_registry->listCommands();
        std::sort(cmds.begin(), cmds.end());
        for (const auto& name : cmds) {
            auto* c = m_registry->getCommand(name);
            std::cout << "  " << link(name, c->description(), "* " + name)
                      << std::string(name.size() < 20 ? 20 - name.size() : 1, ' ') << c->description() << "\n";
        }
    }
}

void StatusCommand::renderTreeExplorer() {
    using glia::util::XmlParser;
    using glia::util::XmlNode;
    std::cout << "--- Data Tree Explorer ---\n";
    const std::string rulesPath = glia::util::findRulesXml();
    auto root = XmlParser::parse(rulesPath);
    if (!root) {
        std::cout << " (Error loading " << rulesPath << ")\n";
        return;
    }

    std::function<void(std::shared_ptr<XmlNode>, int)> printNode = [&](std::shared_ptr<XmlNode> n, int depth) {
        std::cout << std::string(depth * 2, ' ') << " |-- [" << n->name << "]";
        if (!n->attributes.empty()) {
            std::cout << " (";
            for (auto const& [k, v] : n->attributes) std::cout << k << "=" << v << " ";
            std::cout << ")";
        }
        std::cout << "\n";
        for (auto& child : n->children) printNode(child, depth + 1);
    };
    printNode(root, 0);
}

void StatusCommand::renderBenchmarks() {
    using glia::util::BenchmarkTimer;
    std::cout << "--- System Benchmarks & Startup Profile ---\n";
    std::cout << " Boot sequence: " << BenchmarkTimer::get("boot") << "ms\n";
    std::cout << " XML Registry:  " << BenchmarkTimer::get("xml_parse") << "ms\n";
    std::cout << " TUI Init:      " << BenchmarkTimer::get("tui_init") << "ms\n";
    std::cout << " Memory:        " << glia::platform::Environment::getMemoryUsage() << "KB\n";
    std::cout << " CPU time:      " << glia::platform::Environment::getCpuUsage() << "s\n";
}

int StatusCommand::pageWidth() const {
    if (m_screen->interactive) return m_screen->columns();
    return m_context.paneWidth;
}

void StatusCommand::renderDashboardCards(double health) {
    const Style style = m_screen->style();
    const int width = pageWidth();
    const int rightWidth = std::max(28, width * 2 / 5);
    const int leftWidth = std::max(30, width - rightWidth - 1);

    std::vector<std::string> commands;
    if (m_registry) {
        auto names = m_registry->listCommands();
        std::sort(names.begin(), names.end());
        for (const auto& name : names) {
            const std::string description = m_registry->getCommand(name)->description();
            commands.push_back(link(name, description, padText(style.paint(&Theme::success, fitText(name, 18)), 19)) +
                               style.paint(&Theme::dim, fitText(description, std::max(0, leftWidth - 4 - 19))));
        }
    }
    const std::string okDot = style.paint(&Theme::success, style.lines ? "\u25cf " : "* ");
    const std::string warnDot = style.paint(&Theme::warning, style.lines ? "\u25cf " : "! ");
    std::vector<std::string> system;
    for (const auto& check : runSystemChecks()) {
        const std::string label = padText(check.module, 15);
        const std::string badge = style.paint(check.ok ? &Theme::success : &Theme::warning, check.status);
        system.push_back((check.ok ? okDot : warnDot) + label + " " + badge);
    }
    system.push_back("");
    if (health >= 0) {  // a gauge, with the number beside it
        const int length = std::max(4, rightWidth - 4 - 13);
        const int filled = static_cast<int>(health * length + 0.5);
        std::string full, rest;
        for (int i = 0; i < length; ++i) (i < filled ? full : rest) += style.lines ? "\u2501" : i < filled ? "#" : "-";
        system.push_back("Health " + style.paint(health < 0.5 ? &Theme::error : health < 0.9 ? &Theme::warning : &Theme::success, full) +
                         style.paint(&Theme::border, rest) + " " + std::to_string(static_cast<int>(health * 100 + 0.5)) + "%");
    }
    std::vector<std::string> recent;
    const auto& history = m_notifications->history();
    for (auto toast = history.rbegin(); toast != history.rend() && recent.size() < 16; ++toast) {  // newest first
        const auto color = toast->severity == "CRITICAL" || toast->severity == "ERROR" ? &Theme::error
                           : toast->severity == "WARNING" ? &Theme::warning : &Theme::success;
        const std::string when = formatTimestamp(toast->created, m_context.absoluteTime, m_context.useUtc);
        recent.push_back(style.paint(color, toast->severity) + " " + style.paint(&Theme::dim, when));
        for (const auto& row : wrapWords(toast->message, rightWidth - 6)) recent.push_back("  " + row);
    }
    if (recent.empty()) recent.push_back(style.paint(&Theme::dim, "Nothing yet."));

    std::vector<std::string> right = card(style, "System", system, rightWidth);
    for (const auto& row : card(style, "Notifications", recent, rightWidth)) right.push_back(row);
    for (const auto& row : beside(card(style, "Commands", commands, leftWidth), leftWidth, right)) std::cout << row << "\n";
}

bool StatusCommand::confirmQuit() {
    // Scripts that end with q aren't asked. A person at a console without the mouse is.
    if (!m_screen->interactive && !glia::platform::Environment::isTerminal()) return true;
    std::string question = "Leave glia and go back to the shell?";
    for (const auto& field : ContainerWorkspace::fieldInfo()) {
        if (m_container->isSaved(field) || (m_container->fields.*field.value).empty()) continue;
        question += "\nThe container fields have changes that aren't saved.";
        break;
    }
    return m_screen->confirm(question, "Quit", "Quit", "Stay");
}

void StatusCommand::pushChanges(const std::function<Frame()>& page) {
    if (!m_container->preparePush()) {
        m_notifications->add("Container push did not finish", "ERROR");
    } else if (!(m_screen->interactive ? agreeToPush(page) : agreeToPushPlain())) {
        m_screen->show(page());
        m_notifications->add("Push cancelled", "INFO");
    } else {
        m_screen->show(page());
        const bool pushed = m_container->finishPush();
        m_notifications->add(pushed ? "Container push finished" : "Container push did not finish", pushed ? "SUCCESS" : "ERROR");
    }
    m_container->endPush();
}

bool StatusCommand::agreeToPushPlain() {
    auto& push = m_container->push;
    while (std::cin) {
        std::cout << "\nCommit on main and push to " << push.remote << "\n";
        for (const auto& note : push.notes) std::cout << "Note: " << note << "\n";
        std::cout << "Message: " << push.message << "\n";
        for (size_t i = 0; i < push.changes.size(); ++i) {
            const auto& change = push.changes[i];
            std::cout << " " << i + 1 << " [" << (change.selected ? "x" : " ") << "] " << change.status << " "
                      << printable(change.path) << "\n";
        }
        const std::string answer = glia::cli::Prompter::ask(
            "A number toggles a file, a toggles all, m TEXT sets the message, y pushes, Enter cancels");
        if (answer == "a") push.toggleAll();
        else if (startsWith(answer, "m ")) push.message = trim(answer.substr(2));
        else if (answer == "y" || answer == "Y") return true;
        else if (!push.toggle(answer)) return false;
    }
    return false;
}

bool StatusCommand::agreeToPush(const std::function<Frame()>& page) {
    auto& push = m_container->push;
    const Style style = m_screen->style();
    const std::string messageHelp = "The commit message.";
    // text is the message while it is being typed.
    auto dialog = [&](const std::string* text = nullptr, size_t cursor = 0) {
        const int width = m_screen->popupColumns();
        std::ostringstream body;
        body << "Commit on " << style.bold("main") << " and push to\n";
        for (const auto& row : wrapText(push.remote, width)) body << style.bold(row) << "\n";
        for (const auto& note : push.notes) {
            for (const auto& row : wrapWords(note, width)) body << style.paint(&Theme::warning, row) << "\n";
        }
        std::string message = printable(push.message);
        if (text) message = printable(text->substr(0, cursor)) + kCursorMark + printable(text->substr(cursor));
        body << "\n" << link("m", messageHelp, style.paint(&Theme::header, "m") + " " + style.bold("Message")) << "\n";
        const int fieldWidth = std::min(width, 64);
        for (const auto& row : wrapText(message, fieldWidth - 2)) {
            body << link("m", messageHelp, style.paint(&Theme::field, padText(" " + row, fieldWidth))) << "\n";
        }
        body << "\n" << style.bold(std::to_string(push.selected()) + " of " + std::to_string(push.changes.size()) + " files") << "\n";
        for (size_t i = 0; i < push.changes.size(); ++i) {
            const auto& change = push.changes[i];
            const auto color = change.status == 'A' ? &Theme::success : change.status == 'D' ? &Theme::error : &Theme::warning;
            const std::string kind = change.status == 'A' ? "added" : change.status == 'D' ? "deleted" : "changed";
            const std::string path = printable(change.path);
            body << link(kFilePrefix + std::to_string(i + 1), path + " is " + kind + ". x, Space or Enter turns it on or off.",
                         (change.selected ? "[x] " : "[ ] ") + style.paint(color, std::string(1, change.status)) + " " +
                             fitText(path, width - 6)) << "\n";
        }
        Popup popup;
        popup.title = "Push Changes";
        popup.body = body.str();
        popup.buttons = {{"n", "Cancel", "Go back. Nothing is committed or pushed.", false},
                         {"a", "All or none", "Turn every file on, or off if they all are on.", false},
                         {"y", "Push", "Commit the files marked x on main and push them to origin.", true}};
        popup.focus = kFilePrefix + "1";
        Frame frame = page();
        frame.popup = popup;
        frame.fields = {"m"};
        frame.help = "Up/Down picks a file and x turns it on or off. y pushes, Esc goes back.";
        return frame;
    };

    std::string next;
    while (true) {
        const auto raw = m_screen->hold();
        std::string key = next.empty() ? m_screen->ask(dialog(), "", dialog) : next;
        next.clear();
        if (key == "x" || key == "X" || key == " ") {
            key = m_screen->focus;
            if (!startsWith(key, kFilePrefix)) continue;
        }
        if (!std::cin || key.empty() || key == "n" || key == "N") return false;
        if ((key == "y" || key == "Y") && push.selected() > 0) return true;
        if (key == "a" || key == "A") {
            push.toggleAll();
        } else if (startsWith(key, kFilePrefix)) {
            push.toggle(key.substr(kFilePrefix.size()));
        } else if (key == "m") {
            const bool replace = m_screen->selection == Screen::Selection::Text;
            m_screen->focus = "m";
            const auto edit = m_screen->edit(replace ? "" : push.message, messageHelp + " Enter accepts, Esc cancels.", dialog);
            if (edit.accepted && !trim(edit.text).empty()) push.message = trim(edit.text);
            if (edit.advance) m_screen->focus = "y";
            next = edit.next;
        }
    }
}

void StatusCommand::useTheme(const std::string& name) {
    using glia::core::State;
    if (!m_themes->setTheme(name)) {
        m_notifications->add("No such theme: " + name, "WARNING");
        return;
    }
    m_screen->setTheme(m_themes->current());
    State::set("tui_theme", name);
    m_notifications->add("Theme switched to " + name, "INFO");
}

void StatusCommand::nextTheme() {
    m_themes->next();
    useTheme(m_themes->currentName());
}

void StatusCommand::renderDiff(const DiffViewer::Editing* editing) {
    Style style;
    style.theme = &m_themes->current();
    style.lines = Screen::hasLines();
    m_diff.render(std::cout, pageWidth(), style, m_screen->interactive, m_container->fields.containerId, editing);
}

void StatusCommand::renderSettings() {
    std::cout << "--- System Settings & Configuration ---\n";
    std::cout << " " << link(kSetPrefix + "time", "Toggle absolute or relative timestamps in Audit Trail and Notifications.",
                             padText("set:time", 12))
              << " Time Format: " << (m_context.absoluteTime ? "ABSOLUTE" : "RELATIVE") << "\n";
    std::cout << " " << link(kSetPrefix + "tz", "Toggle local time or UTC for timestamps and exports.",
                             padText("set:tz", 12))
              << " Time Zone:   " << timezoneLabel(m_context.useUtc) << "\n";
    std::cout << " " << link(kSetPrefix + "dense", "Toggle dense or comfortable layout spacing.",
                             padText("set:dense", 12))
              << " Dense Mode:  " << (m_context.denseMode ? "ON" : "OFF") << "\n";
    std::cout << " " << link(kSetPrefix + "pin", "Set or clear the in-memory lock PIN (hides screen only; never saved).",
                             padText("set:pin", 12))
              << " Session PIN: " << (m_context.pin.empty() ? "(not set; prompted on lock)" : "(set in memory)") << "\n";
    std::cout << "\n--- Color Themes ---\n";
    for (const auto& theme : m_themes->themes) {
        const bool current = theme.name == m_themes->currentName();
        auto sample = [](const std::string& color, const std::string& text) {
            const std::string start = "\033[" + color + "m";
            return start + text + "\033[0m ";
        };
        std::cout << " " << link(kThemePrefix + theme.name, theme.description + ". Enter or click to use it.",
                                 std::string(current ? "(*) " : "( ) ") + padText(theme.name, 16))
                  << " " << sample(theme.base, " Text ") << sample(theme.navActive, " Open ") << sample(theme.navIdle, " Tab ")
                  << sample(theme.highlight, " Pick ") << sample(theme.button, " Button ") << sample(theme.field, " Field ")
                  << sample(theme.base + ";" + theme.success, " success ") << sample(theme.base + ";" + theme.warning, " warning ")
                  << sample(theme.base + ";" + theme.error, " error ") << " " << theme.description << "\n";
    }
}

void StatusCommand::renderAnalytics() {
    std::cout << "--- System Health & Performance Analytics ---\n";
    std::cout << " Health Sparkline: ";
    if (m_context.healthHistory.empty()) {
        std::cout << "(no health measurements yet)";
    } else {
        for (double h : m_context.healthHistory) {
            if (h > 0.9) std::cout << "█";
            else if (h > 0.7) std::cout << "▆";
            else std::cout << "▃";
        }
    }
    std::cout << "\n\n KPI Metrics:\n";
    std::vector<std::string> headers = {"Metric", "Value", "Trend"};
    double avgHealth = 0.0;
    for (double h : m_context.healthHistory) avgHealth += h;
    if (!m_context.healthHistory.empty()) avgHealth /= static_cast<double>(m_context.healthHistory.size());

    std::string healthTrend = "n/a";
    if (m_context.healthHistory.size() >= 2) {
        const double prev = m_context.healthHistory[m_context.healthHistory.size() - 2];
        const double curr = m_context.healthHistory.back();
        if (curr > prev + 0.001) healthTrend = "UP";
        else if (curr < prev - 0.001) healthTrend = "DOWN";
        else healthTrend = "STEADY";
    }
    const std::string avgStr = m_context.healthHistory.empty()
                                   ? "n/a"
                                   : std::to_string(static_cast<int>(avgHealth * 100.0 + 0.5)) + "%";
    std::vector<std::vector<std::string>> rows = {
        {"Avg Health", avgStr, healthTrend},
        {"Measurements", std::to_string(m_context.healthHistory.size()), "persisted"},
        {"Session Actions", std::to_string(m_context.auditTrail.size()), "session"},
        {"Session Depth", std::to_string(m_context.viewHistory.size()), "session"}
    };
    glia::cli::Terminal::printTable(headers, rows);

    const auto history = glia::trigger::TriggerEngine::load();
    if (!history.empty()) {
        struct Stats { int runs = 0; int ok = 0; long long totalMs = 0; };
        std::map<std::string, Stats> byCmd;
        for (const auto& entry : history) {
            auto& s = byCmd[entry.command];
            ++s.runs;
            if (entry.exitCode == 0) ++s.ok;
            s.totalMs += entry.durationMs;
        }
        std::vector<std::string> cmdHeaders = {"Command", "Runs", "Success", "Avg Duration"};
        std::vector<std::vector<std::string>> cmdRows;
        for (const auto& [name, s] : byCmd) {
            const int pct = (s.ok * 100) / s.runs;
            cmdRows.push_back({name, std::to_string(s.runs), std::to_string(pct) + "%",
                               std::to_string(s.totalMs / s.runs) + "ms"});
        }
        std::cout << "\n Command History Summary:\n";
        glia::cli::Terminal::printTable(cmdHeaders, cmdRows);
    }
}

void StatusCommand::renderPluginManager() {
    std::cout << "--- Installed Commands ---\n";
    std::vector<std::string> headers = {"Command", "Status", "Source", "Description"};
    std::vector<std::vector<std::string>> rows;
    if (m_registry) {
        auto names = m_registry->listCommands();
        std::sort(names.begin(), names.end());
        for (const auto& name : names) {
            auto* cmd = m_registry->getCommand(name);
            rows.push_back({name, "ACTIVE", "Local", cmd ? cmd->description() : "Installed system command"});
        }
    }

    glia::cli::Terminal::printTable(headers, rows, true);
}

void StatusCommand::renderBreadcrumbs(TuiView view, TuiMode mode) {
    using glia::cli::Terminal;
    Terminal::color(m_themes->current().dim);
    std::cout << " Glia";

    size_t startIdx = (m_context.viewHistory.size() > 5) ? m_context.viewHistory.size() - 5 : 0;
    for (size_t i = startIdx; i < m_context.viewHistory.size(); ++i) {
        std::cout << " > " << viewLabel(m_context.viewHistory[i], true);
    }

    std::cout << " > " << viewLabel(view, false);

    if (mode == TuiMode::Palette) std::cout << " > Palette";
    std::cout << "\n\n";
    Terminal::reset();
}

void StatusCommand::renderHelpPane(TuiView view) {
    using glia::cli::Terminal;
    Terminal::color(m_themes->current().help);
    std::cout << "\n--- Contextual Help ---\n";
    if (view == TuiView::Dashboard) {
        std::cout << " [1-9] Switch View  [H] Help  [P] Palette  [T] Theme  [Q] Quit\n";
        std::cout << " Type any command name to execute it directly.\n";
    } else if (view == TuiView::Workspace) {
        std::cout << " [1-9] Switch View  [P] Palette  [Q] Quit\n";
        std::cout << " Displays real-time status of all repositories in /workspace.\n";
    } else if (view == TuiView::Notifications) {
        std::cout << " [1-9] Switch View  [Q] Quit\n";
        std::cout << " Shows a history of recent system actions and alerts.\n";
    } else {
        std::cout << " [1-9] Switch View  [u/r] Undo/Redo  [H] Help  [Q] Quit\n";
    }
    Terminal::reset();
}

void StatusCommand::renderStatusBar(TuiMode mode, double health, long long latency_ms, double render_ms) {
    using glia::util::Translator;
    using glia::cli::Terminal;
    using glia::platform::Environment;
    std::string modeStr = (mode == TuiMode::Normal) ? Translator::t("tui_mode_normal") :
                          (mode == TuiMode::Palette) ? Translator::t("tui_mode_palette") : "VIM";

    long mem = Environment::getMemoryUsage(); // Result from platform.cpp
    double cpu = Environment::getCpuUsage();

    Terminal::color(m_themes->current().bar);
    std::cout << "\n[" << modeStr << "] | " << Translator::t("tui_health_label")
              << (health < 0 ? std::string("n/a") : std::to_string(static_cast<int>(health * 100 + 0.5)) + "%") << " | Lat: " << latency_ms << "ms | Rnd: " << std::fixed << std::setprecision(2) << render_ms << "ms | CPU: " << std::fixed << std::setprecision(1) << cpu << "s | Mem: " << mem << "KB | Actions: " << m_context.auditTrail.size() << " | Bmk: " << m_context.bookmarks.size() << " | Theme: " << m_themes->currentName();
    Terminal::reset();
    std::cout << "\n";
}

void StatusCommand::renderNotifications() {
    if (!m_notifications) return;
    using glia::cli::Terminal;
    std::cout << "\n--- Notifications History ---\n";
    if (m_notifications->history().empty()) {
        std::cout << " (No notifications)\n";
    } else {
        for (const auto& toast : m_notifications->history()) {
            if (toast.severity == "CRITICAL" || toast.severity == "ERROR") Terminal::color(m_themes->current().error);
            else if (toast.severity == "WARNING") Terminal::color(m_themes->current().warning);
            else Terminal::color(m_themes->current().success);
            std::cout << " [" << std::setw(8) << toast.severity << "] ";
            Terminal::reset();
            std::cout << "(" << formatTimestamp(toast.created, m_context.absoluteTime, m_context.useUtc) << ") "
                      << toast.message << "\n";
        }
    }
}

std::string StatusCommand::summary(TuiMode mode, double health) const {
    const Style style = m_screen->style();
    const std::string separator = style.lines ? "  \u00b7  " : "  |  ";
    std::ostringstream text;
    text << style.paint(&Theme::navActive, mode == TuiMode::Normal ? " NORMAL " : mode == TuiMode::Palette ? " PALETTE " : " VIM ")
         << "  Health " << (health < 0 ? std::string("n/a") : std::to_string(static_cast<int>(health * 100 + 0.5)) + "%") << separator
         << "Theme " << m_themes->currentName() << separator << m_context.auditTrail.size() << " actions" << separator
         << m_context.bookmarks.size() << " bookmarks";
    return text.str();
}

// The tabs of the navigation bar, with the open one marked. Screen draws them.
std::vector<NavItem> StatusCommand::renderTabBar(TuiView activeView) const {
    std::vector<NavItem> tabs;
    for (const auto& feature : features()) {
        tabs.push_back({kNavPrefix + feature.key, feature.key, feature.label, feature.help, feature.view == activeView});
    }
    return tabs;
}

Frame StatusCommand::makeFrame(TuiView view, TuiMode mode, double health, long long latency_ms,
                               const std::function<void()>& renderBody) {
    using glia::util::Translator;
    const auto start = std::chrono::steady_clock::now();
    Frame frame;
    frame.id = static_cast<int>(view);
    frame.title = Translator::t("app_name");
    frame.summary = summary(mode, health);
    frame.banner = capture([&] { renderHeader(); });
    frame.nav = renderTabBar(view);
    frame.breadcrumbs = capture([&] { renderBreadcrumbs(view, mode); });
    frame.body = capture(renderBody);
    const double render_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    frame.status = capture([&] { renderStatusBar(mode, health, latency_ms, render_ms); });
    frame.help = "Click, or pick with Left/Right (top bar) or Tab (page), then Enter.";
    frame.spacious = !m_context.denseMode;
    return frame;
}

void StatusCommand::renderWorkspaceView() {
    using glia::util::Translator;
    using glia::cli::Terminal;
    std::cout << "--- Workspace Nodes Status ---\n";
    if (m_registry) {
        auto* wsCmd = m_registry->getCommand("workspace-status");
        if (wsCmd) {
            std::vector<std::string> targetArgs = {"workspace-status"};
            wsCmd->execute(targetArgs);
        } else {
            std::cout << "Workspace status command not registered.\n";
        }
    }
}

void StatusCommand::renderPalette(const std::string& query) {
    std::cout << "\n--- Palette Search: " << query << " ---\n";
    if (m_registry) {
        auto allCmds = m_registry->listCommands();
        std::sort(allCmds.begin(), allCmds.end());
        int idx = 1;
        for (const auto& name : allCmds) {
            if (glia::util::fuzzyMatch(query, name)) {
                auto* c = m_registry->getCommand(name);
                std::cout << " " << link(kRunPrefix + name, c->description(), "[" + std::to_string(idx++) + "] " + name)
                          << std::string(name.size() < 20 ? 20 - name.size() : 1, ' ') << c->description() << "\n";
            }
        }
    }
    if (!m_context.bookmarks.empty()) {
        std::cout << "\n--- Bookmarks ---\n";
        for (const auto& idStr : m_context.bookmarks) {
            int idVal = -1;
            try { idVal = std::stoi(idStr); } catch (const std::exception&) { continue; }
            const std::string label = viewLabel(static_cast<TuiView>(idVal), false);
            if (label.empty()) continue;
            std::cout << " " << link(kBmkPrefix + idStr, "Open bookmarked view " + label, "Open " + label)
                      << "  " << link(kUnbmkPrefix + idStr, "Remove bookmark " + label, "[Remove]") << "\n";
        }
    }
}

// Has its own keys, like Vim mode, and returns to the view it was opened from.
std::string StatusCommand::runContainerWorkspace(double health, long long latency_ms) {
    auto frame = [&](const ContainerWorkspace::Editing* editing = nullptr) {
        Frame page = makeFrame(TuiView::Container, TuiMode::Normal, health, latency_ms, [&] {
            Style style;
            if (glia::platform::Environment::isTerminal()) style = {&m_themes->current(), Screen::hasLines()};
            m_container->render(std::cout, pageWidth(), m_screen->visibleRows, style, editing);
            if (!m_screen->interactive) {
                std::cout << " [1-4] Edit a field  [R1-R4] Revert it  [S/A/C/M/K/P/U/W] Press a button  [Q] Back\n";
            }
        });
        page.help = "Click a field or button, or pick one with Tab. Type on a field to replace it, Enter to edit it. q goes back.";
        for (const auto& field : ContainerWorkspace::fieldInfo()) page.fields.push_back(field.key);
        return page;
    };
    m_container->onProgress([&] { m_screen->show(frame()); });
    m_container->onConfirm([&](const std::string& question) {
        m_screen->show(frame());
        return m_screen->confirm(question);
    });

    auto press = [&](const std::string& button, bool succeeded) {
        m_notifications->add("Container " + button + (succeeded ? " finished" : " did not finish"),
                             succeeded ? "SUCCESS" : "ERROR");
    };

    // Returns the link that was clicked to end the edit, if any.
    auto editField = [&](const ContainerWorkspace::FieldInfo& field) {
        std::string& value = m_container->fields.*field.value;
        if (!m_screen->interactive) {
            std::string link;
            const auto entered = m_screen->askField(field.label, field.help + " Blank keeps the current value.", link);
            if (entered && !trim(*entered).empty()) value = trim(*entered);
            return link;
        }
        // A click clears a value that the configuration can put back, and typing replaces any.
        // Enter keeps the text, so stepping through the fields changes nothing.
        const auto selection = m_screen->selection;
        const bool clear = selection == Screen::Selection::Text ||
                           (selection == Screen::Selection::Clicked && m_container->isSaved(field));
        const std::string help = field.help + (clear && !value.empty() ? " Esc puts back " + value : " Enter accepts, Esc cancels.");
        m_screen->focus = field.key;
        const auto edit = m_screen->edit(clear ? "" : value, help, [&](const std::string* text, size_t cursor) {
            const ContainerWorkspace::Editing editing{field.key, *text, cursor};
            return frame(&editing);
        });
        if (edit.accepted) value = trim(edit.text);
        if (edit.advance) m_screen->focus = field.next;
        return edit.next;
    };

    std::string leaveFor;
    std::string next;
    while (true) {
        auto raw = m_screen->hold();
        const std::string key = next.empty() ? m_screen->ask(frame(), "Container", frame) : next;
        next.clear();
        if (!std::cin || key == "q" || key == "Q") break;
        if (key == kNavPrefix + "T") {
            nextTheme();
        } else if (key == kNavPrefix + "Q" && !confirmQuit()) {
            continue;
        } else if (startsWith(key, kNavPrefix) && key != kNavPrefix + "C") {
            m_quitting = key == kNavPrefix + "Q";
            leaveFor = key;
            break;
        }
        for (const auto& field : ContainerWorkspace::fieldInfo()) {
            if (key == field.key) next = editField(field);
            else if (key == "R" + field.key || key == "r" + field.key) {
                m_container->revert(field);
                m_screen->focus = field.key;
            }
        }
        raw.reset();  // so that Ctrl-C can stop what a button runs
        if (key == "s" || key == "S") press("setup", m_container->setup());
        else if (key == "a" || key == "A") press("archive", m_container->archive());
        else if (key == "m" || key == "M") press("patch", m_container->makePatch());
        else if (key == "k" || key == "K") press("patch copy", m_container->copyPatch());
        else if (key == "c" || key == "C") press("clean", m_container->clean());
        else if (key == "p" || key == "P") press("copy", m_container->copy());
        else if (key == "u" || key == "U") pushChanges(frame);
        else if (key == "w" || key == "W") press("config save", m_container->saveConfig());
    }
    // The callbacks refer to this call's locals.
    m_container->onProgress(nullptr);
    m_container->onConfirm(nullptr);
    return leaveFor;
}

std::string StatusCommand::runPlanningPanel(double health, long long latency_ms) {
    using glia::core::State;
    if (!m_planning) m_planning = std::make_unique<PlanningEditor>();
    m_planning->setLiveSync(State::get("tui_plan_live", "1") != "0");
    if (m_planning->filePath().empty()) {
        const std::string savedFile = State::get("tui_plan_file", PlanningEditor::defaultFilePath());
        m_planning->open(savedFile);
    } else {
        m_planning->syncFromDisk();
    }

    bool editing = false;
    long long lastEditMs = 0;

    const auto buildFrame = [&] {
        Frame f = makeFrame(TuiView::Planning, TuiMode::Normal, health, latency_ms, [&] {
            m_planning->render(std::cout, pageWidth(), m_screen->style(), editing,
                               m_context.absoluteTime, m_context.useUtc);
        });
        const Style st = m_screen->style();
        const std::string modeTag = editing ? st.paint(&Theme::highlight, " EDITING ")
                                            : st.paint(&Theme::navActive, " PLAN VIEW ");
        const std::string dirtyTag = m_planning->isDirty() ? st.paint(&Theme::warning, "MODIFIED")
                                                           : st.paint(&Theme::success, "SYNCED");
        std::ostringstream sb;
        sb << modeTag << "  L" << (m_planning->cursorRow() + 1) << ":" << (m_planning->cursorCol() + 1)
           << "  |  Rev " << m_planning->revision() << "  |  " << dirtyTag;
        if (!m_planning->statusMessage().empty()) {
            sb << "  |  " << m_planning->statusMessage();
        }
        f.summary = sb.str();
        f.status = "\n" + f.summary + "\n";
        f.help = editing
                     ? "Editing live: type text, Enter splits, arrows move, Ctrl+S saves, Ctrl+Z/Y undo/redo, Esc stops editing."
                     : "Planning: i edits live, Ctrl+S/w saves, r syncs agent edits, a toggles live sync, f opens file, q returns.";
        return f;
    };

    const auto onIdle = [&] {
        bool updated = false;
        if (m_planning->liveSync() && m_planning->isDirty() && m_planning->conflicts().empty() &&
            PlanningEditor::nowEpochMs() - lastEditMs >= 500) {
            if (m_planning->flushToDisk("human", "live edit")) updated = true;
        }
        const SyncResult sync = m_planning->syncFromDisk();
        if (sync.changed) {
            m_notifications->add(sync.summary, sync.conflicts > 0 ? "WARNING" : "INFO");
            updated = true;
        }
        if (sync.presenceChanged) updated = true;
        return updated;
    };

    auto maybeFlush = [&](const std::string& summary) {
        if (m_planning->liveSync()) {
            m_planning->flushToDisk("human", summary);
        }
    };

    auto parsePositive = [](const std::string& raw, int& out) {
        bool ok = false;
        try {
            size_t parsed = 0;
            const int val = std::stoi(raw, &parsed);
            if (parsed == raw.size() && val >= 1) {
                out = val;
                ok = true;
            }
        } catch (const std::exception&) {
            ok = false;
        }
        return ok;
    };

    auto parseLineTarget = [&](const std::string& spec, int clickOff, int& outRow, int& outCol) {
        const size_t sep = spec.find(':');
        int ln = 0;
        if (!parsePositive(sep == std::string::npos ? spec : spec.substr(0, sep), ln)) return false;
        outRow = ln - 1;
        int segStart = 0;
        if (sep != std::string::npos) {
            try {
                segStart = std::max(0, std::stoi(spec.substr(sep + 1)));
            } catch (const std::exception&) {
                segStart = 0;
            }
        }
        if (clickOff >= 0) {
            outCol = segStart + clickOff;
        } else if (outRow >= 0 && outRow < static_cast<int>(m_planning->lines().size())) {
            outCol = static_cast<int>(m_planning->lines()[outRow].size());
        } else {
            outCol = 0;
        }
        return true;
    };

    std::string leaveFor;
    std::string next;

    auto enterEditMode = [&] {
        editing = true;
        lastEditMs = PlanningEditor::nowEpochMs();
        m_planning->publishHumanPresence("editing");
        const std::string navClick = m_screen->editDocument(
            "Editing live: type text, Enter splits, arrows move, Ctrl+S saves, Ctrl+Z/Y undo/redo, Esc leaves edit mode.",
            buildFrame,
            [&](const Screen::DocKey& dk) {
                switch (dk.kind) {
                    case Screen::DocKeyKind::Text:
                        m_planning->insertChar(dk.text);
                        lastEditMs = PlanningEditor::nowEpochMs();
                        break;
                    case Screen::DocKeyKind::Enter:
                        m_planning->splitLine();
                        lastEditMs = PlanningEditor::nowEpochMs();
                        maybeFlush("live edit");
                        break;
                    case Screen::DocKeyKind::Backspace:
                        m_planning->backspace();
                        lastEditMs = PlanningEditor::nowEpochMs();
                        break;
                    case Screen::DocKeyKind::Delete:
                        m_planning->deleteChar();
                        lastEditMs = PlanningEditor::nowEpochMs();
                        break;
                    case Screen::DocKeyKind::Left: m_planning->moveCursor(0, -1); break;
                    case Screen::DocKeyKind::Right: m_planning->moveCursor(0, 1); break;
                    case Screen::DocKeyKind::Up:
                        m_planning->moveCursor(-1, 0);
                        m_planning->publishHumanPresence("editing");
                        break;
                    case Screen::DocKeyKind::Down:
                        m_planning->moveCursor(1, 0);
                        m_planning->publishHumanPresence("editing");
                        break;
                    case Screen::DocKeyKind::Home: m_planning->moveHome(); break;
                    case Screen::DocKeyKind::EndOfLine: m_planning->moveEnd(); break;
                    case Screen::DocKeyKind::PageUp:
                        m_planning->moveCursor(-std::max(1, m_screen->visibleRows / 2), 0);
                        m_planning->publishHumanPresence("editing");
                        break;
                    case Screen::DocKeyKind::PageDown:
                        m_planning->moveCursor(std::max(1, m_screen->visibleRows / 2), 0);
                        m_planning->publishHumanPresence("editing");
                        break;
                    case Screen::DocKeyKind::Save:
                        if (m_planning->flushToDisk("human", "save")) {
                            m_planning->publishHumanPresence("editing");
                            const auto savedNow = std::chrono::system_clock::now();
                            m_notifications->add(m_planning->statusMessage(), "SUCCESS");
                            m_context.auditTrail.push_back({m_planning->statusMessage(),
                                                            formatTimestamp(savedNow, m_context.absoluteTime, m_context.useUtc),
                                                            savedNow});
                        } else {
                            m_notifications->add(m_planning->statusMessage(), "ERROR");
                        }
                        break;
                    case Screen::DocKeyKind::Undo:
                        m_planning->undo();
                        lastEditMs = PlanningEditor::nowEpochMs();
                        break;
                    case Screen::DocKeyKind::Redo:
                        m_planning->redo();
                        lastEditMs = PlanningEditor::nowEpochMs();
                        break;
                    case Screen::DocKeyKind::Click:
                        if (startsWith(dk.clickedInput, "line:")) {
                            int targetRow = 0;
                            int targetCol = 0;
                            if (parseLineTarget(dk.clickedInput.substr(5), dk.clickedOffset, targetRow, targetCol)) {
                                m_planning->setCursor(targetRow, targetCol);
                                m_planning->publishHumanPresence("editing");
                            }
                        } else if (!dk.clickedInput.empty()) {
                            next = dk.clickedInput;
                            return false;
                        }
                        break;
                }
                return true;
            },
            onIdle, 80);
        editing = false;
        if (m_planning->liveSync() && m_planning->isDirty()) {
            m_planning->flushToDisk("human", "live edit");
        }
        m_planning->publishHumanPresence("viewing");
        if (!navClick.empty()) next = navClick;
    };

    while (true) {
        auto raw = m_screen->hold();
        m_planning->syncFromDisk();
        const std::string key = next.empty() ? m_screen->ask(buildFrame(), "Plan", buildFrame, onIdle, 80) : next;
        next.clear();
        if (!std::cin || key == "q" || key == "Q") {
            if (m_planning->liveSync() && m_planning->isDirty()) m_planning->flushToDisk("human", "exit save");
            break;
        }
        if (key == kNavPrefix + "T") {
            nextTheme();
            continue;
        }
        if (key == kNavPrefix + "Q" && !confirmQuit()) continue;
        if (startsWith(key, kNavPrefix) && key != kNavPrefix + "0") {
            if (m_planning->liveSync() && m_planning->isDirty()) m_planning->flushToDisk("human", "nav save");
            m_quitting = (key == kNavPrefix + "Q");
            leaveFor = key;
            break;
        }
        if (key == "i" || key == "I") {
            if (m_screen->interactive) {
                enterEditMode();
            } else {
                m_notifications->add("Plain mode commands: set:N:TEXT, ins:N:TEXT, add:TEXT, del:N, w, r, a, file:PATH", "INFO");
            }
        } else if (startsWith(key, "line:")) {
            int targetRow = 0;
            int targetCol = 0;
            const int clickOff = (m_screen->selection == Screen::Selection::Clicked) ? m_screen->clickedOffset : -1;
            if (parseLineTarget(key.substr(5), clickOff, targetRow, targetCol)) {
                m_planning->setCursor(targetRow, targetCol);
                m_planning->publishHumanPresence("viewing");
                if (m_screen->interactive) enterEditMode();
            }
        } else if (startsWith(key, "set:")) {
            const std::string rest = key.substr(4);
            const size_t sep = rest.find(':');
            int ln = 0;
            if (sep != std::string::npos && parsePositive(rest.substr(0, sep), ln)) {
                if (m_planning->setLine(ln, rest.substr(sep + 1))) maybeFlush("set line " + std::to_string(ln));
            }
        } else if (startsWith(key, "ins:")) {
            const std::string rest = key.substr(4);
            const size_t sep = rest.find(':');
            int ln = 0;
            if (sep != std::string::npos && parsePositive(rest.substr(0, sep), ln)) {
                if (m_planning->insertLine(ln, rest.substr(sep + 1))) maybeFlush("insert line " + std::to_string(ln));
            }
        } else if (startsWith(key, "add:")) {
            m_planning->appendLine(key.substr(4));
            maybeFlush("append line");
        } else if (startsWith(key, "del:")) {
            int ln = 0;
            if (parsePositive(key.substr(4), ln)) {
                if (m_planning->removeLine(ln)) maybeFlush("remove line " + std::to_string(ln));
            }
        } else if (key == "w" || key == "W" || key == "ctrl:s") {
            if (m_planning->flushToDisk("human", "save")) {
                const auto savedNow = std::chrono::system_clock::now();
                m_notifications->add(m_planning->statusMessage(), "SUCCESS");
                m_context.auditTrail.push_back({m_planning->statusMessage(),
                                                formatTimestamp(savedNow, m_context.absoluteTime, m_context.useUtc),
                                                savedNow});
            } else {
                m_notifications->add(m_planning->statusMessage(), "ERROR");
            }
        } else if (key == "r" || key == "R") {
            const SyncResult sync = m_planning->syncFromDisk();
            if (sync.changed) m_notifications->add(sync.summary, sync.conflicts > 0 ? "WARNING" : "INFO");
        } else if (key == "a" || key == "A") {
            m_planning->setLiveSync(!m_planning->liveSync());
            State::set("tui_plan_live", m_planning->liveSync() ? "1" : "0");
            m_notifications->add(m_planning->statusMessage(), "INFO");
        } else if (key == "f" || key == "F") {
            const auto chosen = m_screen->askField(
                "Plan file path", "Path to shared plan file (blank uses ~/.glia/workflow/workflow.md).", next);
            if (chosen) {
                const std::string target = trim(*chosen).empty() ? PlanningEditor::defaultFilePath() : trim(*chosen);
                if (m_planning->open(target)) {
                    State::set("tui_plan_file", m_planning->filePath().string());
                    m_notifications->add("Opened " + m_planning->filePath().string(), "INFO");
                } else {
                    m_notifications->add(m_planning->statusMessage(), "ERROR");
                }
            }
        } else if (startsWith(key, "file:")) {
            const std::string target = trim(key.substr(5));
            if (m_planning->open(target.empty() ? PlanningEditor::defaultFilePath() : target)) {
                State::set("tui_plan_file", m_planning->filePath().string());
                m_notifications->add("Opened " + m_planning->filePath().string(), "INFO");
            } else {
                m_notifications->add(m_planning->statusMessage(), "ERROR");
            }
        } else if (key == "u" || key == "U") {
            if (m_planning->undo()) maybeFlush("undo");
        } else if (key == "y" || key == "Y") {
            if (m_planning->redo()) maybeFlush("redo");
        } else if (key == "c:human") {
            if (m_planning->resolveConflict(0, ConflictChoice::Human)) maybeFlush("resolve conflict (human)");
        } else if (key == "c:agent") {
            if (m_planning->resolveConflict(0, ConflictChoice::Agent)) maybeFlush("resolve conflict (agent)");
        } else if (key == "c:both") {
            if (m_planning->resolveConflict(0, ConflictChoice::Both)) maybeFlush("resolve conflict (both)");
        }
    }
    return leaveFor;
}

glia::core::CommandResult StatusCommand::execute(const std::vector<std::string>& args) {
    using glia::util::Translator;
    using glia::util::BenchmarkTimer;
    using glia::cli::Terminal;

    if (args.size() > 1) {
        std::vector<std::string> targetArgs = args;
        static_cast<void>(targetArgs);
        std::vector<std::string> headers = {Translator::t("col_module"), Translator::t("col_status")};
        std::vector<std::vector<std::string>> rows;
        bool allOk = true;
        for (const auto& check : runSystemChecks()) {
            rows.push_back({check.module, check.status});
            if (!check.ok) allOk = false;
        }
        Terminal::printTable(headers, rows);
        return {allOk ? glia::core::ExitCode::Success : glia::core::ExitCode::InternalFailure, ""};
    }

    BenchmarkTimer::start("tui_init");
    using glia::core::State;
    if (!m_notifications) m_notifications = std::make_unique<NotificationCenter>();
    if (!m_themes) {
        m_themes = std::make_unique<ThemeManager>();
        m_themes->setTheme(State::get("tui_theme", "default"));
    }
    if (!m_screen) m_screen = std::make_unique<Screen>();
    if (!m_container) {
        m_container = std::make_unique<ContainerWorkspace>(std::filesystem::current_path());
        const auto config = m_container->loadConfig();
        if (config == ContainerWorkspace::Config::Unusable) {
            m_notifications->add("Unable to load " + ContainerWorkspace::kConfigName + ": see the Container page", "WARNING");
        } else if (config == ContainerWorkspace::Config::Loaded) {
            m_notifications->add("Loaded " + ContainerWorkspace::kConfigName + " for the Container page", "INFO");
        }
    }
    m_screen->setTheme(m_themes->current());
    m_keyMapper = std::make_unique<KeyMapper>();
    {
        glia::config::Config keyCfg;
        if (keyCfg.load("config.yaml")) {
            for (const auto& entry : keyCfg.keyBindings) {
                m_keyMapper->remap(entry.first, entry.second);
            }
        }
    }
    if (!m_undoRedo) m_undoRedo = std::make_unique<UndoRedoManager>();
    if (!m_macro) m_macro = std::make_unique<MacroRecorder>();
    m_context.bookmarks = parseListState(State::get("tui_bookmarks", ""));
    m_context.healthHistory = parseHealthHistory(State::get("tui_health_history", ""));
    const std::string savedWidth = State::get("tui_pane_width", "80");
    try {
        size_t parsed = 0;
        const int width = std::stoi(savedWidth, &parsed);
        if (parsed == savedWidth.size() && width >= 20 && width <= 500) {
            m_context.paneWidth = width;
        } else {
            m_context.paneWidth = 80;
            m_notifications->add("Ignoring out-of-range tui_pane_width in state.json: " + savedWidth, "WARNING");
        }
    } catch (const std::exception&) {
        m_context.paneWidth = 80;
        m_notifications->add("Ignoring invalid tui_pane_width in state.json: " + savedWidth, "WARNING");
    }
    m_context.denseMode = (State::get("tui_dense_mode", "0") == "1");
    m_context.absoluteTime = (State::get("tui_time_format", "absolute") != "relative");
    m_context.useUtc = (State::get("tui_timezone", "local") == "utc");
    BenchmarkTimer::stop("tui_init");

    bool running = true;
    TuiMode mode = TuiMode::Normal;
    TuiView view = TuiView::Dashboard;
    long long lastLatency = 0;
    double health = 1.0;
    m_undoRedo->push(std::to_string(static_cast<int>(view)));  // so undo can return to the first view

    auto goTo = [&](TuiView target) {
        view = target;
        m_context.viewHistory.push_back(view);
        m_undoRedo->push(std::to_string(static_cast<int>(view)));
    };

    // Scanning the repository is too slow to repeat every frame, so this runs at start
    // and after a command that may have changed something. Negative means no score.
    auto calculateHealth = [&]() {
        auto* scoreCmd = m_registry ? dynamic_cast<ScoreCommand*>(m_registry->getCommand("score")) : nullptr;
        if (!scoreCmd) return -1.0;
        try {
            return scoreCmd->compute().healthIndex;
        } catch (const std::exception& e) {
            m_notifications->add(std::string("Unable to score the repository: ") + e.what(), "ERROR");
            return -1.0;
        }
    };
    auto recordHealth = [&](double value) {
        if (value < 0.0) return;
        m_context.healthHistory.push_back(value);
        if (m_context.healthHistory.size() > 20) m_context.healthHistory.erase(m_context.healthHistory.begin());
        State::set("tui_health_history", serializeHealthHistory(m_context.healthHistory));
    };

    std::atomic<bool> cancelHealth{false};
    std::future<double> pendingHealth;
    struct HealthGuard {
        std::atomic<bool>& flag;
        std::future<double>& fut;
        ~HealthGuard() {
            flag.store(true);
            if (fut.valid()) fut.wait();
        }
    } healthGuard{cancelHealth, pendingHealth};

    if (m_screen->interactive) {
        health = -1.0;
        auto* scoreCmd = m_registry ? dynamic_cast<ScoreCommand*>(m_registry->getCommand("score")) : nullptr;
        if (scoreCmd) {
            pendingHealth = std::async(std::launch::async, [scoreCmd, &cancelHealth]() {
                double score = -1.0;
                try {
                    score = scoreCmd->compute(&cancelHealth).healthIndex;
                } catch (const std::exception&) {
                    score = -1.0;
                }
                return score;
            });
        }
    } else {
        health = calculateHealth();
        recordHealth(health);
    }

    auto pollPendingHealth = [&]() {
        if (!pendingHealth.valid()) return false;
        if (pendingHealth.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return false;
        health = pendingHealth.get();
        recordHealth(health);
        return true;
    };

    std::string pending;  // a feature picked in the navigation bar of another page
    std::deque<std::string> replayQueue;

    auto runCommand = [&](const std::string& name, const std::string& label) {
        bool dryRun = false;
        bool run = false;
        const long long usualMs = glia::trigger::TriggerEngine::averageDurationMs(name);
        const std::string timingNote = usualMs >= 0 ? ("\nUsual duration: " + std::to_string(usualMs) + "ms") : "";
        if (m_screen->interactive) {
            const std::string answer = m_screen->choose(
                "Run " + name, m_registry->getCommand(name)->description() + timingNote,
                {{"n", "Cancel", "Go back. Nothing is run.", false}, {"d", "Dry run", "Only say what would be run.", false},
                 {"y", "Run", "Run the command.", true}});
            if (answer == "n") return;
            dryRun = answer == "d";
            run = answer == "y";
        } else {
            dryRun = m_screen->confirm("Execute as dry-run?");
            run = !dryRun && m_screen->confirm("Are you sure you want to execute " + name + "?" + timingNote);
        }
        if (dryRun || run) m_screen->leave();
        if (dryRun) {
            m_notifications->add("Dry-run: " + name, "INFO");
            std::cout << " [DRY-RUN] Command " << name << " would be executed.\n";
        } else if (run) {
            const auto cmdStart = std::chrono::steady_clock::now();
            auto res = m_registry->getCommand(name)->execute({name});
            const auto cmdMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - cmdStart).count();
            glia::trigger::TriggerEngine::record({name, static_cast<int>(res.code), cmdMs});
            m_notifications->add(label + name, res.code == glia::core::ExitCode::Success ? "SUCCESS" : "ERROR");
            health = calculateHealth();
            recordHealth(health);
        }
        m_screen->pause("Press Enter to return");
    };

    auto openPalette = [&]() {
        mode = TuiMode::Palette;
        if (m_context.tutorialStep == 1) m_context.tutorialStep = 2;
        auto paletteFrame = [&](const std::string& query) {
            Frame frame = makeFrame(view, mode, health, lastLatency, [&] { renderPalette(query); });
            frame.id = -1;
            return frame;
        };
        Frame search = paletteFrame("");
        search.help = "Letters of a command's name in order, or /pattern/ for a regular expression.";
        search.status += " Help: " + search.help + "\n";  // for plain output
        const std::string query = m_screen->ask(search, "Palette Search (Regex with /pattern/)");
        std::string selection = query;
        if (!startsWith(query, kNavPrefix) && !startsWith(query, kRunPrefix) &&
            !startsWith(query, kBmkPrefix) && !startsWith(query, kUnbmkPrefix)) {
            if (!glia::util::isValidPattern(query)) m_notifications->add("Invalid search pattern: " + query, "WARNING");
            Frame results = paletteFrame(query);
            results.help = "The number of a command in the list. Enter alone goes back.";
            results.status += " Help: " + results.help + "\n";  // for plain output
            selection = m_screen->ask(results, "Select number to run or [Enter] to cancel");
        }

        if (startsWith(selection, kNavPrefix) || startsWith(selection, kBmkPrefix) || startsWith(selection, kUnbmkPrefix)) {
            pending = selection;
        } else if (!selection.empty()) {
            try {
                std::string cmdName;
                if (startsWith(selection, kRunPrefix)) {
                    cmdName = selection.substr(kRunPrefix.size());
                } else {
                    const int selIdx = std::stoi(selection);
                    auto allCmds = m_registry->listCommands();
                    std::sort(allCmds.begin(), allCmds.end());
                    std::vector<std::string> matches;
                    for (const auto& name : allCmds) {
                        if (glia::util::fuzzyMatch(query, name)) matches.push_back(name);
                    }
                    if (selIdx > 0 && selIdx <= static_cast<int>(matches.size())) cmdName = matches[selIdx - 1];
                }
                if (cmdName != "status" && m_registry->getCommand(cmdName)) runCommand(cmdName, "Executed ");
            } catch (...) {
                m_notifications->add("Palette execution failed", "CRITICAL");
            }
        }
        mode = TuiMode::Normal;
    };

    auto renderView = [&]() {
    if (view == TuiView::Dashboard && m_screen->interactive) renderDashboardCards(health);
    else if (view == TuiView::Dashboard) {
        std::cout << "--- Split-Pane Dashboard ---\n";
        renderDashboard();
        std::cout << "\n";
        renderNotifications();
    }
    else if (view == TuiView::Workspace) renderWorkspaceView();
    else if (view == TuiView::Notifications) renderNotifications();
    else if (view == TuiView::AuditTrail) {
        std::cout << "--- Session Audit Trail ---\n";
        if (!m_context.auditFilter.empty()) std::cout << " Filter: " << m_context.auditFilter << "\n";
        std::cout << " Type filter:TEXT to search, or filter: to clear.\n\n";
        std::vector<std::string> auditHeaders = {"Timestamp", "Action", "Source"};
        std::vector<std::vector<std::string>> auditRows;
        for (const auto& led : glia::audit::Audit::search(m_context.auditFilter)) {
            auditRows.push_back({trim(led.timestamp), trim(led.action) + " " + trim(led.target), "ledger"});
        }
        for (const auto& entry : m_context.auditTrail) {
            if (!m_context.auditFilter.empty() && entry.action.find(m_context.auditFilter) == std::string::npos) continue;
            auditRows.push_back({formatTimestamp(entry.created, m_context.absoluteTime, m_context.useUtc), entry.action, "session"});
        }
        if (auditRows.empty()) {
            std::cout << " (No matching audit entries; session actions: " << m_context.auditTrail.size() << ")\n";
        } else {
            Terminal::printTable(auditHeaders, auditRows);
        }
    }
    else if (view == TuiView::Explorer) renderTreeExplorer();
    else if (view == TuiView::Plugins) renderPluginManager();
    else if (view == TuiView::Analytics) renderAnalytics();
    else if (view == TuiView::Benchmarks) renderBenchmarks();
    else if (view == TuiView::Alerts) {
        std::cout << "--- Threshold Alerts & Monitoring ---\n";
        glia::config::Config alertCfg;
        alertCfg.load("config.yaml");
        const std::string opened = formatTimestamp(std::chrono::system_clock::now(), m_context.absoluteTime, m_context.useUtc);
        std::vector<std::string> headers = {"ID", "Source", "Level", "Opened", "Status"};
        std::vector<std::vector<std::string>> rows;
        std::vector<std::string> openIds;
        auto pushAlert = [&](const std::string& id, const std::string& src, const std::string& lvl) {
            const bool acked = m_context.acknowledgedAlerts.count(id) > 0;
            if (!acked) openIds.push_back(id);
            rows.push_back({id, src, lvl, opened, acked ? "ACK" : "OPEN"});
        };
        for (const auto& check : runSystemChecks()) {
            if (!check.ok) pushAlert("CHK:" + check.module, check.module, "WARNING");
        }
        if (health >= 0 && health < alertCfg.alertHealthMin) {
            pushAlert("HEALTH", "SystemHealth", "CRITICAL");
        }
        int failedCmds = 0;
        for (const auto& h : glia::trigger::TriggerEngine::load()) {
            if (h.exitCode != 0) ++failedCmds;
        }
        if (failedCmds >= alertCfg.alertFailureLimit) {
            pushAlert("FAILURES", "CommandHistory", "WARNING");
        }
        if (rows.empty()) {
            std::cout << " No open alerts.\n";
        } else {
            glia::cli::Terminal::printTable(headers, rows);
            if (!openIds.empty()) {
                std::cout << "\n Acknowledge: ";
                for (const auto& id : openIds) {
                    std::cout << link(kAckPrefix + id, "Acknowledge alert " + id, "[" + kAckPrefix + id + "]") << " ";
                }
                std::cout << "\n";
            }
        }
    }
    else if (view == TuiView::History) {
        std::cout << "--- Command History Search ---\n";
        if (!m_context.historyFilter.empty()) std::cout << " Filter: " << m_context.historyFilter << "\n";
        std::cout << " Type filter:TEXT to search, filter: to clear, or click a command to run it again.\n\n";
        const auto recorded = glia::trigger::TriggerEngine::load();
        if (!recorded.empty()) {
            std::vector<std::string> histHeaders = {"#", "Command", "Exit", "Duration", "Time"};
            std::vector<std::vector<std::string>> histRows;
            int idx = 1;
            for (const auto& entry : recorded) {
                if (!m_context.historyFilter.empty() && entry.command.find(m_context.historyFilter) == std::string::npos) continue;
                histRows.push_back({std::to_string(idx++), entry.command, std::to_string(entry.exitCode),
                                    std::to_string(entry.durationMs) + "ms", entry.timestamp});
            }
            Terminal::printTable(histHeaders, histRows);
            std::cout << "\n Re-run: ";
            std::set<std::string> shown;
            for (const auto& entry : recorded) {
                if (!m_context.historyFilter.empty() && entry.command.find(m_context.historyFilter) == std::string::npos) continue;
                if (m_registry && m_registry->getCommand(entry.command) && shown.insert(entry.command).second) {
                    std::cout << link(kRunPrefix + entry.command, "Run " + entry.command + " again", "[" + entry.command + "]") << " ";
                }
            }
            std::cout << "\n";
        }
        std::vector<std::string> sessionHeaders = {"#", "Session Input"};
        std::vector<std::vector<std::string>> sessionRows;
        for (size_t i = 0; i < m_context.commandHistory.size(); ++i) {
            if (!m_context.historyFilter.empty() && m_context.commandHistory[i].find(m_context.historyFilter) == std::string::npos) continue;
            sessionRows.push_back({std::to_string(i + 1), m_context.commandHistory[i]});
        }
        if (!sessionRows.empty()) {
            std::cout << "\n Session Inputs:\n";
            Terminal::printTable(sessionHeaders, sessionRows);
        }
    }
    else if (view == TuiView::Diff) renderDiff();
    else if (view == TuiView::Settings) renderSettings();
    else if (view == TuiView::Changelog) {
        std::cout << "--- System Changelog ---\n";
        std::ifstream f("CHANGELOG.md");
        if (f.is_open()) {
            std::string line;
            int count = 0;
            while (std::getline(f, line) && count++ < 40) std::cout << line << "\n";
        } else {
            std::cout << builtInChangelog();
        }
    }
    };

    while (running) {
        std::string input = pending;
        pending.clear();
        if (input.empty() && !replayQueue.empty()) {
            input = replayQueue.front();
            replayQueue.pop_front();
        }
        if (input.empty()) {
            static int tipIdx = 0;
            const int tip = tipIdx++;
            auto mainFrame = [&] {
                Frame frame = makeFrame(view, mode, health, lastLatency, [&] {
                    renderView();
                    static const std::vector<std::string> tasks = {
                        "Press [2] to visit the Workspace view.", "Press [P] to open the Command Palette.",
                        "Press [T] to switch themes.", "Press [u] to undo navigation.", "Press [V] to enter Vim mode.",
                        "Press [H] to see the cheat sheet."};
                    const size_t step = static_cast<size_t>(m_context.tutorialStep);
                    if (m_screen->interactive) {  // the bottom of the screen has the rest of the help
                        if (step < tasks.size()) {
                            std::cout << "\n" << m_screen->style().paint(&Theme::dim, "Getting started " + std::to_string(step + 1) +
                                                                          "/6: " + tasks[step]) << "\n";
                        }
                        return;
                    }
                    renderHelpPane(view);
                    static const std::vector<std::string> tips = {
                        "Power Tip: Use /regex/ in the palette search for complex filtering.",
                        "Power Tip: Use [u/r] to quickly jump between visited views."
                    };
                    std::cout << "\n " << tips[tip % tips.size()] << "\n";
                    if (step < 7) {
                        std::cout << "\n--- Glia Onboarding Tutorial (Step " << step + 1 << "/7) ---\n "
                                  << (step < tasks.size() ? "TASK: " + tasks[step]
                                                          : "Tutorial Complete! Use [Q] to exit or [1-9] to explore.") << "\n";
                    }
                });
                frame.status += "\n Action: ";
                if (m_registry) {
                    frame.status += " (HINT: ";
                    auto all = m_registry->listCommands();
                    for (int i=0; i<3 && i<(int)all.size(); ++i) frame.status += all[i] + " ";
                    frame.status += "... ) ";
                }
                    if (view == TuiView::Diff) frame.fields = {m_diff.original.key, m_diff.modified.key};
                return frame;
            };
            const Frame frame = mainFrame();
            // The workspace takes too long to look at again for each step of a resize.
            input = m_screen->ask(frame, "Glia", view == TuiView::Workspace ? std::function<Frame()>() : mainFrame,
                                  pollPendingHealth, pendingHealth.valid() ? 150 : 250);
        }
        const bool fromBar = startsWith(input, kNavPrefix);
        if (fromBar) input = input.substr(kNavPrefix.size());
        if (!std::cin) {  // end of input: nothing can ever arrive, so don't redraw forever
            State::set("tui_pane_width", std::to_string(m_context.paneWidth));
            break;
        }

        auto start = std::chrono::steady_clock::now();

        m_context.commandHistory.push_back(input);
        if (input != "m" && input != "M") m_macro->record(input);
        auto now = std::chrono::system_clock::now();
        m_context.auditTrail.push_back({input, formatTimestamp(now, true, m_context.useUtc), now});

        std::string action = m_keyMapper->getAction(input);
        if (action.empty()) action = input; // Fallback to raw input if no mapping

        if (action == "quit" && !m_quitting && !confirmQuit()) continue;
        if (action == "quit") {
            State::set("tui_pane_width", std::to_string(m_context.paneWidth));
            running = false;
        } else if (input == "+" || input == "=") {
            m_context.paneWidth += 5;
            m_notifications->add("Pane resized: " + std::to_string(m_context.paneWidth), "INFO");
        } else if (input == "-") {
            if (m_context.paneWidth > 20) m_context.paneWidth -= 5;
            m_notifications->add("Pane resized: " + std::to_string(m_context.paneWidth), "INFO");
        } else if (input == "g") {
            m_screen->scrollToTop();
            m_context.selectionIndex = 0;
            m_notifications->add("Jump to Top", "INFO");
        } else if (input == "G") {
            m_screen->scrollToBottom();
            m_context.selectionIndex = std::numeric_limits<int>::max();
            m_notifications->add("Jump to Bottom", "INFO");
        } else if (input == "x" || input == "X") {
            if (view == TuiView::Alerts) {
                for (const auto& check : runSystemChecks()) {
                    const std::string id = "CHK:" + check.module;
                    if (!check.ok && !m_context.acknowledgedAlerts.count(id)) {
                        m_context.acknowledgedAlerts.insert(id);
                        m_notifications->add("Acknowledged alert " + id, "SUCCESS");
                        break;
                    }
                }
            } else {
                m_notifications->add("Use x on Alerts to acknowledge, or Enter to select", "INFO");
            }
        } else if (input == "L" || input == "l") {
            if (m_context.pin.empty()) {
                const auto chosenPin = m_screen->askField(
                    "Set session PIN", "Hides the screen only; kept in memory and not saved. Blank cancels.", pending);
                if (!chosenPin || trim(*chosenPin).empty()) {
                    m_notifications->add("Lock cancelled: no PIN set", "INFO");
                    continue;
                }
                m_context.pin = trim(*chosenPin);
            }
            m_notifications->add("Session locked", "WARNING");
            Frame lock;  // without a navigation bar, so nothing else can be reached
            lock.id = -2;
            lock.title = " GLIA SESSION LOCKED";
            lock.banner = "\033[2J\033[H==========================================================\n"
                          "  GLIA SESSION LOCKED\n"
                          "==========================================================\n";
            bool unlocked = false;
            while (!unlocked) {
                m_screen->show(lock);
                unlocked = m_screen->askField("Enter PIN to unlock", "The session PIN.", pending) == m_context.pin;
                if (!std::cin) break;  // ends the session without unlocking it
                lock.body = "Invalid PIN. Access Denied.\n";
            }
            if (!unlocked) break;
            m_notifications->add("Session unlocked", "SUCCESS");
        } else if (action == "undo") {
            std::string stateStr = m_undoRedo->undo();
            if (!stateStr.empty()) view = static_cast<TuiView>(std::stoi(stateStr));
            if (m_context.tutorialStep == 3) m_context.tutorialStep = 4;
        } else if (action == "redo") {
            std::string stateStr = m_undoRedo->redo();
            if (!stateStr.empty()) view = static_cast<TuiView>(std::stoi(stateStr));
        } else if (action == "view_dashboard" || input == "1") {
            goTo(TuiView::Dashboard);
        } else if (action == "view_workspace" || input == "2") {
            goTo(TuiView::Workspace);
            if (m_context.tutorialStep == 0) m_context.tutorialStep = 1;
        } else if (action == "view_notifications" || input == "3") {
            goTo(TuiView::Notifications);
        } else if (input == "4") {
            goTo(TuiView::AuditTrail);
        } else if (input == "5") {
            goTo(TuiView::Explorer);
        } else if (input == "6") {
            goTo(TuiView::Plugins);
        } else if (input == "7") {
            goTo(TuiView::Changelog);
        } else if (input == "8") {
            goTo(TuiView::History);
        } else if (input == "9") {
            goTo(TuiView::Diff);
        } else if (input == "y") {
            m_context.clipboardRing.push_back(std::to_string(static_cast<int>(view)));
            m_notifications->add("Yanked view state to clipboard", "INFO");
        } else if (input == "p") {
            if (!m_context.clipboardRing.empty()) {
                view = static_cast<TuiView>(std::stoi(m_context.clipboardRing.back()));
                m_notifications->add("Pasted view state from clipboard", "INFO");
            }
        } else if (input == "D" || input == "d") {
            m_context.denseMode = !m_context.denseMode;
            State::set("tui_dense_mode", m_context.denseMode ? "1" : "0");
            m_notifications->add(m_context.denseMode ? "Dense Mode" : "Comfortable Mode", "INFO");
        } else if (action == "open_palette") {
            openPalette();
        } else if (input == "C" || input == "c") {
            pending = runContainerWorkspace(health, lastLatency);
        } else if (input == "0") {
            pending = runPlanningPanel(health, lastLatency);
        } else if (input == "N" || input == "n") {
            Frame frame = makeFrame(view, mode, health, lastLatency, [&] { renderNotifications(); });
            frame.id = -3;
            const std::string reply = m_screen->ask(frame, "Press Enter to return");
            if (startsWith(reply, kNavPrefix)) pending = reply;
        } else if (input == "H" || input == "h") {
            if (m_context.tutorialStep == 5) m_context.tutorialStep = 6;
            std::vector<std::string> helpHeaders = {"Key", "Action", "Description"};
            Frame frame = makeFrame(view, mode, health, lastLatency, [&] {
                std::cout << "--- Keyboard Cheat Sheet ---\n";
                Terminal::printTable(helpHeaders, keyRows());
            });
            frame.id = -4;
            const std::string reply = m_screen->ask(frame, "Press Enter to return");
            if (startsWith(reply, kNavPrefix)) pending = reply;
        } else if (input == "S" || input == "s") {
            goTo(TuiView::Settings);
        } else if (input == "A" || input == "a") {
            goTo(TuiView::Analytics);
        } else if (input == "!" ) {
            goTo(TuiView::Alerts);
        } else if (input == "*" ) {
            goTo(TuiView::Benchmarks);
        } else if (input == "m") {
            if (m_macro->isActive()) {
                m_macro->stop();
                m_notifications->add("Macro stopped (" + std::to_string(m_macro->getMacro().size()) + " steps)", "INFO");
            } else {
                m_macro->start();
                m_notifications->add("Macro recording started (press m to stop, M to replay)", "INFO");
            }
        } else if (input == "M") {
            if (m_macro->isActive()) m_macro->stop();
            const auto& keys = m_macro->getMacro();
            if (keys.empty()) {
                m_notifications->add("No macro recorded (press m to start/stop recording)", "WARNING");
            } else {
                for (const auto& stepKey : keys) replayQueue.push_back(stepKey);
                m_notifications->add("Replaying macro (" + std::to_string(keys.size()) + " steps)", "INFO");
            }
        } else if (view == TuiView::Diff && (input == m_diff.original.key || input == m_diff.modified.key)) {
            auto& side = input == m_diff.original.key ? m_diff.original : m_diff.modified;
            std::optional<std::string> entered;
            if (!m_screen->interactive) {
                entered = m_screen->askField(side.label + " file", side.help + " Blank leaves this side out.", pending);
            } else {
                const bool replace = m_screen->selection == Screen::Selection::Text;
                m_screen->focus = side.key;
                const auto typing = [&](const std::string* text, size_t cursor) {
                    const DiffViewer::Editing editing{side.key, printable(text->substr(0, cursor)) + kCursorMark + printable(text->substr(cursor))};
                    return makeFrame(view, mode, health, lastLatency, [&] { renderDiff(&editing); });
                };
                const auto edit = m_screen->edit(replace ? "" : side.path, side.help + " Enter shows it, Esc cancels.", typing);
                if (edit.accepted) entered = edit.text;
                if (edit.advance) m_screen->focus = &side == &m_diff.original ? m_diff.modified.key : "";
                pending = edit.next;
            }
            if (entered && trim(*entered) != side.path) {
                side.path = trim(*entered);
                if (!m_diff.load(*m_container)) m_notifications->add("Unable to show the files: see the Diff page", "WARNING");
            }
        } else if (view == TuiView::Diff && input == "R") {
            if (!m_diff.load(*m_container)) m_notifications->add("Unable to show the files: see the Diff page", "WARNING");
        } else if (view == TuiView::Diff && (input == "[" || input == "]")) {
            auto& side = input == "[" ? m_diff.original : m_diff.modified;
            m_diff.toggleSource(side);
            if (!side.path.empty() && !m_diff.load(*m_container)) {
                m_notifications->add("Unable to show the files: see the Diff page", "WARNING");
            }
        } else if (view == TuiView::Diff && (input == "f" || input == "F")) {
            m_diff.onlyChanges = !m_diff.onlyChanges;
        } else if (action == "switch_theme") {
            if (m_context.tutorialStep == 2) m_context.tutorialStep = 3;
            nextTheme();
        } else if (startsWith(input, kThemePrefix)) {
            useTheme(input.substr(kThemePrefix.size()));
        } else if (startsWith(input, kSetPrefix)) {
            const std::string setting = input.substr(kSetPrefix.size());
            if (setting == "time") {
                m_context.absoluteTime = !m_context.absoluteTime;
                State::set("tui_time_format", m_context.absoluteTime ? "absolute" : "relative");
                m_notifications->add(std::string("Time format: ") + (m_context.absoluteTime ? "ABSOLUTE" : "RELATIVE"), "INFO");
            } else if (setting == "tz") {
                m_context.useUtc = !m_context.useUtc;
                State::set("tui_timezone", m_context.useUtc ? "utc" : "local");
                m_notifications->add("Time zone: " + timezoneLabel(m_context.useUtc), "INFO");
            } else if (setting == "dense") {
                m_context.denseMode = !m_context.denseMode;
                State::set("tui_dense_mode", m_context.denseMode ? "1" : "0");
                m_notifications->add(m_context.denseMode ? "Dense Mode" : "Comfortable Mode", "INFO");
            } else if (setting == "pin") {
                if (!m_context.pin.empty()) {
                    m_context.pin.clear();
                    m_notifications->add("Session PIN cleared", "INFO");
                } else {
                    const auto chosenPin = m_screen->askField(
                        "Set session PIN", "Hides the screen only; kept in memory and not saved. Blank cancels.", pending);
                    if (chosenPin && !trim(*chosenPin).empty()) {
                        m_context.pin = trim(*chosenPin);
                        m_notifications->add("Session PIN set in memory", "SUCCESS");
                    }
                }
            } else {
                m_notifications->add("Unknown setting: " + setting, "WARNING");
            }
        } else if (startsWith(input, kAckPrefix)) {
            const std::string id = trim(input.substr(kAckPrefix.size()));
            if (!id.empty()) {
                m_context.acknowledgedAlerts.insert(id);
                m_notifications->add("Acknowledged alert " + id, "SUCCESS");
            }
        } else if (startsWith(input, kFilterPrefix)) {
            const std::string query = trim(input.substr(kFilterPrefix.size()));
            if (view == TuiView::AuditTrail) m_context.auditFilter = query;
            else if (view == TuiView::History) m_context.historyFilter = query;
            m_notifications->add(query.empty() ? "Filter cleared" : "Filter set: " + query, "INFO");
        } else if (startsWith(input, kBmkPrefix)) {
            try {
                const int target = std::stoi(input.substr(kBmkPrefix.size()));
                if (target >= 0 && target <= static_cast<int>(TuiView::Planning)) {
                    goTo(static_cast<TuiView>(target));
                    m_notifications->add("Opened bookmark", "INFO");
                }
            } catch (const std::exception&) {
                m_notifications->add("Invalid bookmark", "WARNING");
            }
        } else if (startsWith(input, kUnbmkPrefix)) {
            const std::string id = input.substr(kUnbmkPrefix.size());
            m_context.bookmarks.erase(std::remove(m_context.bookmarks.begin(), m_context.bookmarks.end(), id),
                                      m_context.bookmarks.end());
            State::set("tui_bookmarks", serializeListState(m_context.bookmarks));
            m_notifications->add("Removed bookmark", "INFO");
        } else if (startsWith(input, kRunPrefix)) {
            const std::string cmdToRun = input.substr(kRunPrefix.size());
            if (cmdToRun != "status" && m_registry && m_registry->getCommand(cmdToRun)) {
                runCommand(cmdToRun, "Re-ran ");
            }
        } else if (input == "B" || input == "b") {
            const std::string id = std::to_string(static_cast<int>(view));
            if (std::find(m_context.bookmarks.begin(), m_context.bookmarks.end(), id) == m_context.bookmarks.end()) {
                m_context.bookmarks.push_back(id);
                State::set("tui_bookmarks", serializeListState(m_context.bookmarks));
                m_notifications->add("Bookmarked current view", "SUCCESS");
            } else {
                m_notifications->add("View already bookmarked", "INFO");
            }
        } else if (input == "E" || input == "e") {
            const auto chosenFormat = m_screen->askField("Format (md/csv/json)", "File type of the export: md, csv or json. Blank means md.", pending);
            if (!chosenFormat) continue;
            const std::string format = *chosenFormat;
            if (format != "md" && format != "csv" && format != "json" && !format.empty()) {
                m_notifications->add("Invalid format", "ERROR");
                continue;
            }
            const auto chosenName = m_screen->askField("Enter filename (or leave blank for default)", "Where to save. Blank makes glia_export_DATE_TIME here.", pending);
            if (!chosenName) continue;
            std::string filename = *chosenName;
            if (filename.empty()) {
                auto now = std::chrono::system_clock::now();
                std::time_t now_c = std::chrono::system_clock::to_time_t(now);
                std::stringstream ss; ss << "glia_export_" << std::put_time(std::localtime(&now_c), "%Y%m%d_%H%M%S") << "." << (format.empty() ? "md" : format);
                filename = ss.str();
            }
            std::ofstream out(filename);
            if (format == "json") {
                out << "{\n  \"view\": \"" << static_cast<int>(view) << "\",\n";
                out << "  \"audit_trail\": [\n";
                for (size_t i = 0; i < m_context.auditTrail.size(); ++i) {
                    const std::string ts = formatTimestamp(m_context.auditTrail[i].created, true, m_context.useUtc);
                    out << "    {\"timestamp\": \"" << ts << "\", \"action\": \"" << m_context.auditTrail[i].action << "\"}";
                    if (i < m_context.auditTrail.size() - 1) out << ",";
                    out << "\n";
                }
                out << "  ]\n}\n";
            } else if (format == "csv") {
                out << "Timestamp,Action\n";
                for (const auto& entry : m_context.auditTrail) {
                    out << formatTimestamp(entry.created, true, m_context.useUtc) << "," << entry.action << "\n";
                }
            } else {
                out << "# Glia TUI View Export\n\n";
                out << "Generated: " << formatTimestamp(std::chrono::system_clock::now(), true, m_context.useUtc) << "\n";
                out << "View ID: " << static_cast<int>(view) << "\n\n";
                out << "## Audit Trail\n";
                for (const auto& entry : m_context.auditTrail) {
                    out << "* [" << formatTimestamp(entry.created, true, m_context.useUtc) << "] " << entry.action << "\n";
                }
            }
            out.close();
            m_notifications->add("Exported view to " + filename, "SUCCESS");
        } else if (input == "V" || input == "v") {
             mode = TuiMode::Vim;
             if (m_context.tutorialStep == 4) m_context.tutorialStep = 5;
             m_notifications->add("Vim mode activated", "INFO");
             while (mode == TuiMode::Vim) {
                 const auto vimFrame = [&] {
                     Frame frame = makeFrame(view, mode, health, lastLatency, renderView);
                     frame.help = "Vim mode: 1-5 open a view, : opens the palette, i or q leaves.";
                     return frame;
                 };
                 const std::string vcmd = m_screen->ask(vimFrame(), "(Vim)",
                                                        view == TuiView::Workspace ? std::function<Frame()>() : vimFrame);
                 if (!std::cin) { mode = TuiMode::Normal; break; }
                 if (vcmd == "j") m_screen->scrollBy(1);
                 else if (vcmd == "k") m_screen->scrollBy(-1);
                 else if (vcmd == "g") m_screen->scrollToTop();
                 else if (vcmd == "G") m_screen->scrollToBottom();
                 else if (vcmd == "i") mode = TuiMode::Normal;
                 else if (vcmd == "q" || vcmd == "\x1B" || vcmd == "ESC") mode = TuiMode::Normal;
                 else if (vcmd == ":") { openPalette(); mode = pending.empty() ? TuiMode::Vim : TuiMode::Normal; }
                 else if (vcmd == "1") goTo(TuiView::Dashboard);
                 else if (vcmd == "2") goTo(TuiView::Workspace);
                 else if (vcmd == "3") goTo(TuiView::Notifications);
                 else if (vcmd == "4") goTo(TuiView::AuditTrail);
                 else if (vcmd == "5") goTo(TuiView::Explorer);
                 else if (startsWith(vcmd, kNavPrefix) || m_screen->selection == Screen::Selection::Clicked || (m_registry && m_registry->getCommand(vcmd))) {
                     pending = vcmd;
                     mode = TuiMode::Normal;
                 }
             }
        } else if (!input.empty() && m_registry) {
            auto* targetCmd = m_registry->getCommand(input);
            if (targetCmd && input != "status") {
                runCommand(input, "Direct Execution: ");
            } else if (!targetCmd) {
                m_notifications->add("Unknown command: " + input, "WARNING");
            }
        }

        auto end = std::chrono::steady_clock::now();
        lastLatency = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    }

    m_screen->leave();
    return {glia::core::ExitCode::Success, Translator::t("msg_done")};
}

}
