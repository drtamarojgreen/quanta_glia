#include "tui_panels.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <map>
#include <numeric>
#include <set>
#include <sstream>

namespace glia::app::panels {

using glia::util::printable;
using glia::util::startsWith;
using glia::util::trim;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trCount;
using glia::util::i18n::trText;

namespace {
using Color = const std::string Theme::*;

constexpr int kGap = 2;              // between columns
constexpr int kNarrowestColumn = 4;
constexpr int kNarrowestWrapped = 14;
constexpr int kCommandName = 19;     // with the space after it
constexpr int kLeastDescription = 10;
constexpr int kChartAxis = 5;
constexpr int kLongestChangelog = 2000;

struct Column {
    std::string title;
    bool wraps = false;  // takes the width that is left, and more rows if that isn't enough
};

struct Row {
    std::vector<std::string> cells;
    std::vector<Color> colors;
    std::string input;
    std::string help;
};

struct Table {
    std::string heading;
    std::vector<std::string> lines;
};

Table table(const Style& style, const std::vector<Column>& columns, const std::vector<Row>& rows, int width) {
    const size_t count = columns.size();
    std::vector<int> widths;
    size_t flexible = count;
    for (size_t i = 0; i < count; ++i) {
        int natural = displayWidth(columns[i].title);
        for (const auto& row : rows) {
            if (i < row.cells.size()) natural = std::max(natural, displayWidth(row.cells[i]));
        }
        widths.push_back(natural);
        if (columns[i].wraps) flexible = i;
    }
    const int room = std::max(static_cast<int>(count), width - kGap * static_cast<int>(count - 1));
    int total = std::accumulate(widths.begin(), widths.end(), 0);
    if (total > room && flexible < count) {
        const int cut = std::max(0, std::min(total - room, widths[flexible] - kNarrowestWrapped));
        widths[flexible] -= cut;
        total -= cut;
    }
    while (total > room) {
        auto widest = std::max_element(widths.begin(), widths.end());
        if (*widest <= 1) break;
        --*widest;
        --total;
    }
    if (total < room) {
        if (flexible < count) {
            widths[flexible] += room - total;
        } else {
            // Short tables spread out, but not so far that a row is hard to follow.
            const int each = std::min(kNarrowestColumn * 2, (room - total) / static_cast<int>(count));
            for (size_t i = 0; i + 1 < count; ++i) widths[i] += each;
        }
    }

    Table result;
    std::string heading;
    for (size_t i = 0; i < count; ++i) {
        heading += padText(fitText(columns[i].title, widths[i]), widths[i] + (i + 1 < count ? kGap : 0));
    }
    result.heading = style.paint(&Theme::header, heading);
    for (const auto& row : rows) {
        std::vector<std::vector<std::string>> cells;
        size_t height = 1;
        for (size_t i = 0; i < count; ++i) {
            const std::string text = i < row.cells.size() ? row.cells[i] : "";
            cells.push_back(columns[i].wraps ? wrapWords(text, widths[i]) : std::vector<std::string>{fitText(text, widths[i])});
            height = std::max(height, cells.back().size());
        }
        for (size_t line = 0; line < height; ++line) {
            std::string shown;
            for (size_t i = 0; i < count; ++i) {
                std::string text = line < cells[i].size() ? cells[i][line] : "";
                const int padding = widths[i] + (i + 1 < count ? kGap : 0) - displayWidth(text);
                if (i < row.colors.size() && row.colors[i] && !text.empty()) text = style.paint(row.colors[i], text);
                shown += text + std::string(static_cast<size_t>(std::max(0, padding)), ' ');
            }
            result.lines.push_back(row.input.empty() ? shown : link(row.input, row.help, padText(shown, width)));
        }
    }
    return result;
}

void addWrapped(const Style& style, std::vector<std::string>& to, const std::string& text, int width, Color color = nullptr) {
    for (const auto& row : wrapWords(text, width)) to.push_back(color ? style.paint(color, row) : row);
}

Color severityColor(const std::string& severity) {
    if (severity == "CRITICAL" || severity == "ERROR") return &Theme::error;
    return severity == "WARNING" ? &Theme::warning : &Theme::success;
}

std::string percent(double value) {
    const int whole = static_cast<int>(value * 100 + 0.5);
    return std::to_string(whole) + "%";
}

std::string repeated(const std::string& glyph, int count) {
    std::string run;
    for (int i = 0; i < count; ++i) run += glyph;
    return run;
}

std::string timeOf(const Toast& toast, const TuiContext& context) {
    const std::string shown = formatTimestamp(toast.created, context.absoluteTime, context.useUtc);
    return trText(shown);
}

struct Usage {
    int runs = 0;
    int succeeded = 0;
    int lastExit = 0;
    long long totalMs = 0;
};

std::map<std::string, Usage> usageOf(const std::vector<glia::trigger::HistoryEntry>& recorded) {
    std::map<std::string, Usage> byName;
    for (const auto& entry : recorded) {
        Usage& usage = byName[entry.command];
        ++usage.runs;
        if (entry.exitCode == 0) ++usage.succeeded;
        usage.lastExit = entry.exitCode;
        usage.totalMs += entry.durationMs;
    }
    return byName;
}

std::string milliseconds(double value) {
    std::ostringstream text;
    text.setf(std::ios::fixed);
    text.precision(1);
    text << value << " ms";
    return text.str();
}
}

Panel dashboard(const PanelSpace& space, const Style& style, const std::vector<CommandInfo>& list,
                const std::vector<SystemCheck>& checks, double health, const std::deque<Toast>& toasts,
                const TuiContext& context, const std::string& task, size_t taskCount) {
    Panel panel;
    panel.title = tr("Commands");
    panel.byColumn = true;

    const int width = space.text;
    const int count = static_cast<int>(list.size());
    int longest = 8;
    for (const auto& command : list) longest = std::max(longest, displayWidth(command.name));
    longest = std::min(longest, 24);
    // As few columns as fit the height, and no more than fit the names.
    const int most = std::max(1, (width + kGap) / (longest + kGap));
    int columns = 1;
    while (columns < most && (count + columns - 1) / columns > space.rows) ++columns;
    const int cell = (width - kGap * (columns - 1)) / columns;
    const int perColumn = (count + columns - 1) / columns;
    const int name = std::min(cell, columns == 1 ? std::max(kCommandName, longest + 1) : longest + 1);
    const bool described = cell - name >= kLeastDescription;
    for (int row = 0; row < perColumn; ++row) {
        std::string line;
        for (int column = 0; column < columns; ++column) {
            const int at = column * perColumn + row;
            if (at >= count) break;
            const auto& command = list[at];
            const std::string description = tr(command.description);
            std::string text = padText(style.paint(&Theme::success, fitText(command.name, std::max(1, described ? name - 1 : cell))),
                                       described ? name : cell);
            if (described) text += style.paint(&Theme::dim, fitText(description, cell - name));
            if (column > 0) line += std::string(kGap, ' ');
            line += link(command.name, description, padText(text, cell));
        }
        panel.lines.push_back(line);
    }
    if (list.empty()) addWrapped(style, panel.lines, tr("No commands are installed."), width, &Theme::dim);

    const int side = space.side;
    std::vector<std::string> system;
    for (const auto& check : checks) {
        const std::string dot = check.ok ? (style.lines ? "● " : "* ") : (style.lines ? "● " : "! ");
        const std::string status = fitText(tr(check.status), side / 2);
        const int room = side - 2 - 1 - displayWidth(status);
        const Color color = check.ok ? &Theme::success : &Theme::warning;
        system.push_back(style.paint(color, dot) + padText(fitText(tr(check.module), room), room) + " " + style.paint(color, status));
    }
    if (health >= 0) {  // a gauge, with the number beside it
        const std::string label = fitText(tr("Health"), std::max(6, side / 3));
        const int length = std::max(4, side - displayWidth(label) - 6);
        const int filled = static_cast<int>(health * length + 0.5);
        const Color color = health < 0.5 ? &Theme::error : health < 0.9 ? &Theme::warning : &Theme::success;
        system.push_back(label + " " + style.paint(color, repeated(style.lines ? "━" : "#", filled)) +
                         style.paint(&Theme::border, repeated(style.lines ? "━" : "-", length - filled)) + " " + percent(health));
    } else {
        system.push_back(style.paint(&Theme::dim, fitText(tr("Health: n/a"), side)));
    }
    panel.side.push_back({tr("System"), system});

    if (!task.empty()) {
        std::vector<std::string> start;
        addWrapped(style, start, tr(task), side);
        const size_t step = static_cast<size_t>(context.tutorialStep) + 1;
        start.push_back(style.paint(&Theme::dim, fitText(tr("Step {0} of {1}", {std::to_string(step), std::to_string(taskCount)}), side)));
        panel.side.push_back({tr("Getting started"), start});
    }

    std::vector<std::string> recent;
    for (auto toast = toasts.rbegin(); toast != toasts.rend() && recent.size() < 32; ++toast) {  // newest first
        const std::string level = fitText(tr(toast->severity), side);
        std::string head = style.paint(severityColor(toast->severity), level);
        const int room = side - displayWidth(level) - 1;
        if (room > kNarrowestColumn) head += " " + style.paint(&Theme::dim, fitText(timeOf(*toast, context), room));
        recent.push_back(head);
        for (const auto& row : wrapWords(trText(printable(toast->message)), side - 2)) recent.push_back("  " + row);
    }
    if (recent.empty()) recent.push_back(style.paint(&Theme::dim, fitText(tr("Nothing yet."), side)));
    panel.side.push_back({tr("Notifications"), recent, true});
    return panel;
}

Panel workspace(const PanelSpace& space, const Style& style, const Workspace& data) {
    Panel panel;
    panel.title = tr("Workspace Nodes Status");
    std::vector<Row> rows;
    int modified = 0;
    int unsynced = 0;
    for (const auto& repository : data.repositories) {
        std::string state = tr("No upstream");
        Color color = &Theme::dim;
        if (repository.upstream == Upstream::Current) {
            state = tr("Up to date");
            color = &Theme::success;
        } else if (repository.upstream == Upstream::Ahead) {
            state = tr("Ahead");
            color = &Theme::warning;
        } else if (repository.upstream == Upstream::Behind) {
            state = tr("Behind");
            color = &Theme::warning;
        } else if (repository.upstream == Upstream::Diverged) {
            state = tr("Diverged");
            color = &Theme::error;
        }
        if (repository.modified) ++modified;
        if (repository.upstream != Upstream::Current) ++unsynced;
        rows.push_back({{printable(repository.name), printable(repository.branch), state, repository.modified ? tr("Modified") : tr("No changes")},
                        {nullptr, &Theme::header, color, repository.modified ? &Theme::warning : &Theme::success}, "", ""});
    }
    const auto shown = table(style, {{tr("Repository")}, {tr("Branch")}, {tr("Upstream")}, {tr("Changes")}}, rows, space.text);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    if (!data.registered) {
        addWrapped(style, panel.lines, tr("Workspace status command not registered."), space.text, &Theme::warning);
    } else if (rows.empty()) {
        panel.lines.emplace_back();
        addWrapped(style, panel.lines, data.found ? tr("The workspace directory has no repositories yet.")
                                                  : tr("There is no workspace directory here yet."), space.text);
        panel.lines.emplace_back();
        addWrapped(style, panel.lines, tr("To add a repository, leave Glia and run:"), space.text, &Theme::dim);
        for (const auto& row : wrapText("  glia workflow --repo URL", space.text)) panel.lines.push_back(style.paint(&Theme::header, row));
    }

    std::vector<std::string> summary = factRows(style, {{tr("Repositories"), std::to_string(rows.size())},
                                                        {tr("Modified"), std::to_string(modified)},
                                                        {tr("Not up to date"), std::to_string(unsynced)}}, space.side);
    if (!data.path.empty()) summary.push_back(style.paint(&Theme::dim, fitStart(printable(data.path), space.side)));
    panel.side.push_back({tr("Summary"), summary});

    std::vector<std::string> actions;
    actions.push_back(link("update-local", tr("Mirror a source directory into a local repository, then ask to commit."),
                           style.paint(&Theme::navActive, padText(fitText(" U " + tr("Update Local"), space.side), space.side))));
    const std::vector<std::pair<std::string, std::string>> buttons = {
        {"workspace-sync", tr("Fetch and rebase every repository. Asks first.")},
        {"workspace-status", tr("Print the status of every repository.")},
        {"workspace-mesh", tr("Write the graph of the repositories. Asks first.")},
    };
    for (const auto& [name, help] : buttons) {
        actions.push_back(link(kRunPrefix + name, help, style.paint(&Theme::button, padText(" " + name, space.side))));
    }
    panel.side.push_back({tr("Actions"), actions});
    return panel;
}

Panel notifications(const PanelSpace& space, const Style& style, const std::deque<Toast>& toasts, const TuiContext& context) {
    Panel panel;
    panel.title = tr("Notifications History");
    std::vector<Row> rows;
    std::map<std::string, int> totals;
    for (auto toast = toasts.rbegin(); toast != toasts.rend(); ++toast) {
        ++totals[toast->severity];
        rows.push_back({{timeOf(*toast, context), tr(toast->severity), trText(printable(toast->message))},
                        {&Theme::dim, severityColor(toast->severity), nullptr}, "", ""});
    }
    const auto shown = table(style, {{tr("Time")}, {tr("Level")}, {tr("Message"), true}}, rows, space.text);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    if (rows.empty()) {
        panel.lines.emplace_back();
        addWrapped(style, panel.lines, tr("No notifications yet. What commands and settings do in this session appears here, newest first."),
                   space.text, &Theme::dim);
    }

    std::vector<std::pair<std::string, std::string>> facts;
    for (const char* level : {"ERROR", "WARNING", "SUCCESS", "INFO"}) {
        const int critical = std::string(level) == "ERROR" ? totals["CRITICAL"] : 0;
        facts.emplace_back(tr(level), std::to_string(totals[level] + critical));
    }
    panel.side.push_back({tr("Summary"), factRows(style, facts, space.side)});
    std::vector<std::string> about;
    addWrapped(style, about, tr("The latest one is also in the status bar. The list keeps the last 50."), space.side, &Theme::dim);
    panel.side.push_back({tr("About"), about, true});
    return panel;
}

Panel auditTrail(const PanelSpace& space, const Style& style, const TuiContext& context,
                 const std::vector<glia::audit::AuditEntry>& ledger, const std::function<std::string(const std::string&)>& named) {
    Panel panel;
    panel.title = tr("Session Audit Trail");
    std::vector<Row> rows;
    for (const auto& entry : ledger) {
        rows.push_back({{printable(trim(entry.timestamp)), printable(trim(entry.action) + " " + trim(entry.target)), tr("ledger")},
                        {&Theme::dim, nullptr, &Theme::header}, "", ""});
    }
    const int recorded = static_cast<int>(rows.size());
    for (const auto& entry : context.auditTrail) {
        const std::string action = named(entry.action);
        const std::string& filter = context.auditFilter;
        if (!filter.empty() && entry.action.find(filter) == std::string::npos && action.find(filter) == std::string::npos) continue;
        rows.push_back({{trText(formatTimestamp(entry.created, context.absoluteTime, context.useUtc)), action, tr("session")},
                        {&Theme::dim, nullptr, &Theme::dim}, "", ""});
    }
    const auto shown = table(style, {{tr("Timestamp")}, {tr("Action"), true}, {tr("Source")}}, rows, space.text);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    if (rows.empty()) {
        panel.lines.emplace_back();
        addWrapped(style, panel.lines, tr("No matching audit entries."), space.text, &Theme::dim);
    }

    panel.side.push_back({tr("Summary"), factRows(style, {{tr("From the ledger"), std::to_string(recorded)},
                                                          {tr("This session"), std::to_string(rows.size() - recorded)}}, space.side)});
    std::vector<std::string> filter;
    if (!context.auditFilter.empty()) {
        addWrapped(style, filter, tr("Filter: {0}", {printable(context.auditFilter)}), space.side, &Theme::header);
        filter.push_back(link(kFilterPrefix, tr("Show everything again."),
                              style.paint(&Theme::button, fitText(" " + tr("Clear filter") + " ", space.side))));
    }
    addWrapped(style, filter, tr("Type filter:TEXT to search, or filter: to clear."), space.side, &Theme::dim);
    panel.side.push_back({tr("Filter"), filter});
    return panel;
}

Panel history(const PanelSpace& space, const Style& style, const TuiContext& context,
              const std::vector<glia::trigger::HistoryEntry>& recorded, const std::vector<CommandInfo>& list) {
    Panel panel;
    panel.title = tr("Command History Search");
    std::set<std::string> runnable;
    for (const auto& command : list) runnable.insert(command.name);
    const std::string& filter = context.historyFilter;

    std::vector<Row> rows;
    for (size_t i = recorded.size(); i-- > 0;) {  // newest first
        const auto& entry = recorded[i];
        if (!filter.empty() && entry.command.find(filter) == std::string::npos) continue;
        std::string when = entry.timestamp;
        std::replace(when.begin(), when.end(), 'T', ' ');
        const bool again = runnable.count(entry.command) > 0 && entry.command != "status";
        rows.push_back({{std::to_string(i + 1), printable(entry.command), std::to_string(entry.exitCode),
                         std::to_string(entry.durationMs) + "ms", printable(when)},
                        {&Theme::dim, &Theme::success, entry.exitCode == 0 ? nullptr : &Theme::error, nullptr, &Theme::dim},
                        again ? kRunPrefix + entry.command : "", tr("Run {0} again.", {printable(entry.command)})});
    }
    const auto shown = table(style, {{"#"}, {tr("Command")}, {tr("Exit")}, {tr("Duration")}, {tr("Time")}}, rows, space.text);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    if (rows.empty()) {
        panel.lines.emplace_back();
        addWrapped(style, panel.lines, filter.empty() ? tr("No commands have run here yet. Pick one on the Dashboard or in the Palette.")
                                                      : tr("Nothing matches the filter."), space.text, &Theme::dim);
    }

    std::vector<std::string> help;
    if (!filter.empty()) {
        addWrapped(style, help, tr("Filter: {0}", {printable(filter)}), space.side, &Theme::header);
        help.push_back(link(kFilterPrefix, tr("Show everything again."),
                            style.paint(&Theme::button, fitText(" " + tr("Clear filter") + " ", space.side))));
    }
    addWrapped(style, help, tr("Type filter:TEXT to search. Select a row to run it again."), space.side, &Theme::dim);
    panel.side.push_back({tr("Filter"), help});

    std::vector<std::string> typed;
    for (size_t i = context.commandHistory.size(); i-- > 0;) {
        const std::string& input = context.commandHistory[i];
        if (!filter.empty() && input.find(filter) == std::string::npos) continue;
        typed.push_back(style.paint(&Theme::dim, padText(std::to_string(i + 1), 4)) + fitText(printable(input), space.side - 4));
    }
    if (typed.empty()) typed.push_back(style.paint(&Theme::dim, fitText(tr("Nothing yet."), space.side)));
    panel.side.push_back({tr("Session Inputs"), typed, true});
    return panel;
}

namespace {
// One hue, because the height tells the value. The latest has its number.
std::vector<std::string> healthChart(const Style& style, const std::vector<double>& values, int width, int height) {
    const int plot = std::max(2, width - kChartAxis - 1);
    const int most = static_cast<int>(values.size());
    int bar = std::max(1, std::min(4, plot / std::max(1, most) - 1));
    if (most * 2 > plot) bar = 1;
    const int shown = std::min(most, plot / (bar + 1));
    const std::vector<std::string> partial = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};

    std::vector<std::string> rows;
    for (int row = height; row > 0; --row) {
        std::string label;
        if (row == height) label = "100%";
        else if (height % 2 == 0 && row == height / 2) label = "50%";
        std::string line = style.paint(&Theme::dim, std::string(static_cast<size_t>(kChartAxis - 1) - label.size(), ' ') + label) +
                           style.paint(&Theme::border, style.lines ? " │" : " |");
        for (int i = most - shown; i < most; ++i) {
            const int eighths = static_cast<int>(values[i] * height * 8 + 0.5) - (row - 1) * 8;
            std::string glyph = " ";
            if (style.lines && eighths > 0) glyph = partial[static_cast<size_t>(std::min(8, eighths) - 1)];
            else if (!style.lines && eighths >= 4) glyph = "#";
            line += (glyph == " " ? std::string(bar, ' ') : style.paint(&Theme::header, repeated(glyph, bar))) + " ";
        }
        rows.push_back(line);
    }
    rows.push_back(style.paint(&Theme::dim, "  0% ") + style.paint(&Theme::border, std::string(style.lines ? "└" : "+") +
                                                   repeated(style.lines ? "─" : "-", std::max(1, width - kChartAxis - 1))));
    return rows;
}
}

Panel analytics(const PanelSpace& space, const Style& style, const TuiContext& context,
                const std::vector<glia::trigger::HistoryEntry>& recorded) {
    Panel panel;
    panel.title = tr("System Health & Performance Analytics");
    const auto& values = context.healthHistory;
    const auto usage = usageOf(recorded);

    panel.lines.push_back(style.bold(fitText(tr("Health history, oldest to latest"), space.text)));
    if (values.empty()) {
        addWrapped(style, panel.lines, tr("No health measurements yet."), space.text, &Theme::dim);
    } else {
        // The chart has the height that the table leaves.
        const int others = 6 + static_cast<int>(std::max<size_t>(1, usage.size()));
        const int height = std::max(4, std::min(16, space.rows - others)) & ~1;
        for (const auto& row : healthChart(style, values, space.text, height)) panel.lines.push_back(row);
        panel.lines.push_back(style.paint(&Theme::dim, fitText(tr("Latest: {0}", {percent(values.back())}), space.text)));
    }
    panel.lines.emplace_back();
    panel.lines.push_back(style.bold(fitText(tr("Command History Summary"), space.text)));
    std::vector<Row> rows;
    for (const auto& [name, item] : usage) {
        rows.push_back({{printable(name), std::to_string(item.runs), std::to_string(item.succeeded * 100 / item.runs) + "%",
                         std::to_string(item.totalMs / item.runs) + "ms"}, {&Theme::success}, "", ""});
    }
    const auto shown = table(style, {{tr("Command")}, {tr("Runs")}, {tr("Success")}, {tr("Avg Duration")}}, rows, space.text);
    panel.lines.push_back(shown.heading);
    panel.lines.insert(panel.lines.end(), shown.lines.begin(), shown.lines.end());
    if (rows.empty()) addWrapped(style, panel.lines, tr("No commands have run here yet."), space.text, &Theme::dim);

    std::string average = tr("n/a");
    std::string best = average;
    std::string worst = average;
    std::string trend = average;
    if (!values.empty()) {
        average = percent(std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size()));
        best = percent(*std::max_element(values.begin(), values.end()));
        worst = percent(*std::min_element(values.begin(), values.end()));
    }
    if (values.size() >= 2) {
        const double change = values.back() - values[values.size() - 2];
        trend = change > 0.001 ? tr("UP") : change < -0.001 ? tr("DOWN") : tr("STEADY");
    }
    panel.side.push_back({tr("Health"), factRows(style, {{tr("Average"), average}, {tr("Highest"), best}, {tr("Lowest"), worst},
                                                         {tr("Trend"), trend}, {tr("Measurements"), std::to_string(values.size())}},
                                                 space.side)});
    panel.side.push_back({tr("This session"), factRows(style, {{tr("Session Actions"), std::to_string(context.auditTrail.size())},
                                                              {tr("Session Depth"), std::to_string(context.viewHistory.size())}},
                                                       space.side)});
    return panel;
}

Panel alerts(const PanelSpace& space, const Style& style, const std::vector<Alert>& list, const std::string& opened,
             double healthMin, int failureLimit) {
    Panel panel;
    panel.title = tr("Threshold Alerts & Monitoring");
    std::vector<Row> rows;
    int open = 0;
    for (const auto& alert : list) {
        if (!alert.acknowledged) ++open;
        rows.push_back({{tr(alert.source), tr(alert.level), trText(opened), alert.acknowledged ? tr("ACK") : tr("OPEN")},
                        {nullptr, severityColor(alert.level), &Theme::dim, alert.acknowledged ? &Theme::success : &Theme::warning},
                        alert.acknowledged ? "" : kAckPrefix + alert.id, tr("Acknowledge alert {0}", {tr(alert.source)})});
    }
    const auto shown = table(style, {{tr("Source"), true}, {tr("Level")}, {tr("Opened")}, {tr("Status")}}, rows, space.text);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    panel.lines.emplace_back();
    addWrapped(style, panel.lines, rows.empty() ? tr("No open alerts.")
                                   : open > 0   ? tr("Select an alert to acknowledge it, or press x for the next system check.")
                                                : tr("Every alert is acknowledged."), space.text, &Theme::dim);

    panel.side.push_back({tr("Summary"), factRows(style, {{tr("Open alerts"), std::to_string(open)},
                                                          {tr("Acknowledged"), std::to_string(list.size() - open)}}, space.side)});
    auto limits = factRows(style, {{tr("Health below"), percent(healthMin)}, {tr("Failed commands"), std::to_string(failureLimit)}},
                           space.side);
    addWrapped(style, limits, tr("Set these with alert_health_min and alert_failure_limit in config.yaml."), space.side, &Theme::dim);
    panel.side.push_back({tr("Thresholds"), limits});
    return panel;
}

Panel benchmarks(const PanelSpace& space, const Style& style, const Timings& timings) {
    Panel panel;
    panel.title = tr("System Benchmarks & Startup Profile");
    const std::vector<std::pair<std::string, double>> timers = {
        {tr("Boot sequence"), timings.boot}, {tr("XML Registry"), timings.xml}, {tr("TUI Init"), timings.tui}};
    double slowest = 0.001;
    for (const auto& timer : timers) slowest = std::max(slowest, timer.second);
    const int length = std::max(1, space.text);
    for (const auto& [name, value] : timers) {
        const std::string number = milliseconds(value);
        const int room = std::max(1, space.text - displayWidth(number) - 1);
        panel.lines.push_back(padText(fitText(name, room), room) + " " + style.bold(number));
        const int filled = std::max(value > 0 ? 1 : 0, static_cast<int>(value / slowest * length + 0.5));
        panel.lines.push_back(style.paint(&Theme::header, repeated(style.lines ? "▀" : "#", filled)) +
                              style.paint(&Theme::border, repeated(style.lines ? "─" : ".", length - filled)));
        panel.lines.emplace_back();
    }
    addWrapped(style, panel.lines, tr("The bars compare the timers with the slowest one. They are measured once, when Glia starts."),
               space.text, &Theme::dim);

    std::ostringstream cpu;
    cpu.setf(std::ios::fixed);
    cpu.precision(1);
    cpu << timings.cpuSeconds << "s";
    panel.side.push_back({tr("Process"), factRows(style, {{tr("Memory"), std::to_string(timings.memoryKb) + "KB"},
                                                          {tr("CPU time"), cpu.str()}}, space.side)});
    panel.side.push_back({tr("Terminal"), factRows(style, {{tr("Columns"), std::to_string(timings.columns)},
                                                           {tr("Rows"), std::to_string(timings.rows)},
                                                           {tr("Line characters"), style.lines ? tr("ON") : tr("OFF")}}, space.side)});
    return panel;
}

Panel explorer(const PanelSpace& space, const Style& style, const std::shared_ptr<glia::util::XmlNode>& root, const std::string& path) {
    Panel panel;
    panel.title = tr("Data Tree Explorer");
    if (!root) {
        addWrapped(style, panel.lines, tr("Error loading {0}", {printable(path)}), space.text, &Theme::error);
        return panel;
    }
    using glia::util::XmlNode;
    const auto labelOf = [](const XmlNode& node) {
        std::string label = node.getAttribute("key");
        if (label.empty()) label = node.getAttribute("name");
        if (label.empty()) label = node.name;
        return printable(label);
    };
    const auto valueOf = [](const XmlNode& node) {
        std::string value = node.getAttribute("value");
        if (value.empty()) value = node.getAttribute("description");
        if (value.empty() && node.children.empty()) value = trim(node.content);
        return printable(value);
    };
    std::map<std::string, int> counts;
    const std::string branch = style.lines ? "├─ " : "|- ";
    const std::string end = style.lines ? "└─ " : "`- ";
    const std::string trunk = style.lines ? "│  " : "|  ";

    std::function<void(const XmlNode&, const std::string&)> addChildren = [&](const XmlNode& parent, const std::string& indent) {
        int names = 0;
        for (const auto& child : parent.children) names = std::max(names, displayWidth(labelOf(*child)));
        names = std::min(names, std::max(6, space.text / 3));
        for (size_t i = 0; i < parent.children.size(); ++i) {
            const XmlNode& node = *parent.children[i];
            ++counts[node.name];
            const bool last = i + 1 == parent.children.size();
            const std::string below = indent + (last ? "   " : trunk);
            const std::string label = fitText(labelOf(node), names);
            const std::string value = valueOf(node);
            const std::string head = style.paint(&Theme::border, indent + (last ? end : branch)) +
                                     style.paint(node.children.empty() ? &Theme::success : &Theme::header, label);
            const int room = space.text - displayWidth(indent) - 3 - names - 2;
            if (value.empty()) {
                panel.lines.push_back(head);
            } else if (room >= kNarrowestWrapped) {
                const auto rows = wrapWords(value, room);
                for (size_t row = 0; row < rows.size(); ++row) {
                    const std::string rule = node.children.empty() ? "" : trunk;
                    const std::string lead =
                        row == 0 ? padText(head, displayWidth(indent) + 3 + names + 2)
                                 : padText(style.paint(&Theme::border, below + rule), displayWidth(indent) + 3 + names + 2);
                    panel.lines.push_back(lead + rows[row]);
                }
            } else {
                panel.lines.push_back(head);
                const int narrow = std::max(2, space.text - displayWidth(below) - 2);
                for (const auto& row : wrapWords(value, narrow)) panel.lines.push_back(style.paint(&Theme::border, below) + "  " + row);
            }
            addChildren(node, below);
        }
    };
    panel.lines.push_back(style.paint(&Theme::header, printable(root->name)));
    addChildren(*root, "");

    panel.side.push_back({tr("File"), {style.paint(&Theme::dim, fitStart(printable(path), space.side))}});
    std::vector<std::pair<std::string, std::string>> facts;
    for (const auto& [name, count] : counts) facts.emplace_back(printable(name), std::to_string(count));
    panel.side.push_back({tr("Elements"), factRows(style, facts, space.side), true});
    return panel;
}

Panel commands(const PanelSpace& space, const Style& style, const std::vector<CommandInfo>& list,
               const std::vector<glia::trigger::HistoryEntry>& recorded) {
    Panel panel;
    panel.title = tr("Installed Commands");
    const auto usage = usageOf(recorded);
    std::vector<Row> rows;
    for (const auto& command : list) {
        const auto used = usage.find(command.name);
        const bool ran = used != usage.end();
        const bool ok = !ran || used->second.lastExit == 0;
        const std::string last = !ran ? "-" : ok ? tr("OK") : tr("Failed");
        const std::string description = tr(command.description);
        rows.push_back({{command.name, description, ran ? std::to_string(used->second.runs) : "-", last},
                        {&Theme::success, nullptr, &Theme::dim, !ran ? &Theme::dim : ok ? &Theme::success : &Theme::error},
                        command.name == "status" ? "" : kRunPrefix + command.name, description});
    }
    std::vector<Column> columns = {{tr("Command")}, {tr("Description"), true}};
    const bool plugged = std::any_of(list.begin(), list.end(), [](const CommandInfo& command) {
        const bool from = !command.plugin.empty();
        return from;
    });
    if (plugged) {  // then where each comes from is worth a column
        columns.push_back({tr("Plugin")});
        for (size_t i = 0; i < rows.size(); ++i) {
            rows[i].cells.insert(rows[i].cells.begin() + 2, list[i].plugin.empty() ? "-" : printable(list[i].plugin));
            rows[i].colors.insert(rows[i].colors.begin() + 2, list[i].plugin.empty() ? &Theme::dim : &Theme::header);
        }
    }
    columns.push_back({tr("Runs")});
    columns.push_back({tr("Last")});
    const auto shown = table(style, columns, rows, space.text);
    const std::string note = tr("{0} installed. Select one, or type its name. Glia asks before it runs.", {std::to_string(list.size())});
    addWrapped(style, panel.pinned, note, space.text, &Theme::dim);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    return panel;
}

Panel changelog(const PanelSpace& space, const Style& style, const std::string& notes, bool builtIn) {
    Panel panel;
    panel.title = tr("System Changelog");
    std::vector<std::string> releases;
    std::istringstream in(notes);
    int count = 0;
    for (std::string raw; count < kLongestChangelog && std::getline(in, raw); ++count) {
        const std::string line = printable(raw);
        if (line.empty()) {
            panel.lines.emplace_back();
            continue;
        }
        const size_t level = line.find_first_not_of('#');
        if (level > 0 && level != std::string::npos && line[level] == ' ') {
            const std::string heading = line.substr(level + 1);
            if (level == 2) releases.push_back(heading);
            for (const auto& row : wrapWords(builtIn ? trText(heading) : heading, space.text)) {
                panel.lines.push_back(style.paint(&Theme::header, row));
            }
        } else if (startsWith(line, "- ") || startsWith(line, "* ")) {
            const std::string item = line.substr(2);
            std::string lead = style.paint(&Theme::header, style.lines ? "• " : "- ");
            for (const auto& row : wrapWords(builtIn ? trText(item) : item, space.text - 2)) {
                panel.lines.push_back(lead + row);
                lead = "  ";
            }
        } else {
            addWrapped(style, panel.lines, builtIn ? trText(line) : line, space.text);
        }
    }
    std::vector<std::string> versions;
    for (const auto& release : releases) versions.push_back(style.paint(&Theme::success, fitText(release, space.side)));
    if (versions.empty()) versions.push_back(style.paint(&Theme::dim, fitText(tr("No versions are listed."), space.side)));
    panel.side.push_back({tr("Versions"), versions, true});
    std::vector<std::string> source;
    addWrapped(style, source, builtIn ? tr("Built-in release notes. A CHANGELOG.md in the current directory replaces them.")
                                      : tr("From CHANGELOG.md in the current directory."), space.side, &Theme::dim);
    panel.side.push_back({tr("Source"), source});
    return panel;
}

Panel settings(const PanelSpace& space, const Style& style, const ThemeManager& themes, const TuiContext& context,
               const std::vector<glia::util::i18n::Language>& languages, size_t plugins, size_t pluginsOn) {
    Panel panel;
    panel.title = tr("System Settings & Configuration");
    const int width = space.text;
    struct Option {
        std::string input;
        std::string label;
        std::string value;
        std::string help;
    };
    const std::vector<Option> options = {
        {"time", tr("Time Format"), context.absoluteTime ? tr("ABSOLUTE") : tr("RELATIVE"),
         tr("Toggle absolute or relative timestamps in Audit Trail and Notifications.")},
        {"tz", tr("Time Zone"), trText(timezoneLabel(context.useUtc)), tr("Toggle local time or UTC for timestamps and exports.")},
        {"dense", tr("Dense Mode"), context.denseMode ? tr("ON") : tr("OFF"), tr("Toggle dense or comfortable layout spacing.")},
        {"plugins", tr("Plugins"), plugins == 0 ? tr("None installed") : tr("{0} of {1} on", {std::to_string(pluginsOn), std::to_string(plugins)}),
         tr("Select which plugins are on.")},
        {"pin", tr("Session PIN"), context.pin.empty() ? tr("(not set; prompted on lock)") : tr("(set in memory)"),
         tr("Set or clear the in-memory lock PIN (hides screen only; never saved).")},
    };
    int names = 0;
    for (const auto& option : options) names = std::max(names, displayWidth(option.label));
    names = std::min(names, width / 2);
    for (const auto& option : options) {
        const int room = std::max(1, width - names - 2);
        panel.lines.push_back(link(kSetPrefix + option.input, option.help,
                                   padText(padText(fitText(option.label, names), names + 2) +
                                               style.paint(&Theme::header, fitText(option.value, room)), width)));
    }
    if (!context.denseMode) panel.lines.emplace_back();
    panel.lines.push_back(style.bold(fitText(tr("Color Themes"), width)));

    int themeNames = 0;
    for (const auto& theme : themes.themes) themeNames = std::max(themeNames, displayWidth(theme.name));
    const auto sample = [](const std::string& color, const std::string& text) {
        const std::string start = "\033[" + color + "m";
        return start + text + "\033[0m";
    };
    for (const auto& theme : themes.themes) {
        const bool current = theme.name == themes.currentName();
        const std::string description = tr(theme.description);
        const std::string input = kThemePrefix + theme.name;
        const std::string help = tr("{0}. Enter or click to use it.", {description});
        const std::string name = link(input, help, std::string(current ? "(*) " : "( ) ") + padText(theme.name, themeNames + 1));
        const int room = width - 4 - themeNames - 1;
        if (displayWidth(description) <= room) {
            panel.lines.push_back(name + style.paint(&Theme::dim, description));
        } else {
            panel.lines.push_back(name);
            for (const auto& row : wrapWords(description, width - 4)) panel.lines.push_back("    " + style.paint(&Theme::dim, row));
        }
        const std::vector<std::string> samples = {
            sample(theme.base, " Aa "),
            sample(theme.navActive, " " + tr("Open") + " "),
            sample(theme.highlight, " " + tr("Pick") + " "),
            sample(theme.button, " " + tr("Button") + " "),
            sample(theme.base + ";" + theme.success, " " + tr("success") + " "),
            sample(theme.base + ";" + theme.warning, " " + tr("warning") + " "),
            sample(theme.base + ";" + theme.error, " " + tr("error") + " "),
        };
        for (const auto& row : flow(samples, width - 4)) panel.lines.push_back("    " + row);
    }

    std::vector<std::string> list;
    const std::string current = glia::util::i18n::language().code;
    for (const auto& language : languages) {
        const std::string text = std::string(language.code == current ? "(*) " : "( ) ") + padText(language.code, 4) + language.name;
        list.push_back(link(kLanguagePrefix + language.code, tr("Use {0} for the interface.", {language.name}),
                            padText(fitText(text, space.side), space.side)));
    }
    panel.side.push_back({tr("Language"), list});
    std::vector<std::string> note;
    addWrapped(style, note, tr("The language is kept for every directory. Command output stays in English."), space.side, &Theme::dim);
    panel.side.push_back({tr("About"), note, true});
    return panel;
}

Panel keys(const PanelSpace& space, const Style& style, const std::vector<std::vector<std::string>>& rows) {
    Panel panel;
    panel.title = tr("Keyboard Cheat Sheet");
    std::vector<Row> shownRows;
    for (const auto& row : rows) shownRows.push_back({{tr(row[0]), tr(row[2])}, {&Theme::header, nullptr}, "", ""});
    const auto shown = table(style, {{tr("Key")}, {tr("Description"), true}}, shownRows, space.text);
    panel.pinned.push_back(shown.heading);
    panel.lines = shown.lines;
    return panel;
}

Panel palette(const PanelSpace& space, const Style& style, const std::string& query, const std::vector<CommandInfo>& found,
              const std::vector<Bookmark>& bookmarks) {
    Panel panel;
    panel.title = tr("Palette Search: {0}", {printable(query)});
    const int width = space.text;
    int names = 0;
    for (size_t i = 0; i < found.size(); ++i) {
        names = std::max(names, displayWidth("[" + std::to_string(i + 1) + "] " + found[i].name));
    }
    names = std::min(names, width);
    for (size_t i = 0; i < found.size(); ++i) {
        const std::string description = tr(found[i].description);
        std::string text = padText(fitText("[" + std::to_string(i + 1) + "] " + found[i].name, names), names);
        if (width - names > kLeastDescription) text += "  " + style.paint(&Theme::dim, fitText(description, width - names - 2));
        panel.lines.push_back(link(kRunPrefix + found[i].name, description, padText(text, width)));
    }
    if (found.empty()) addWrapped(style, panel.lines, tr("No command matches."), width, &Theme::dim);

    std::vector<std::string> saved;
    for (const auto& bookmark : bookmarks) {
        const std::string removeLabel = " x ";
        const int room = space.side - displayWidth(removeLabel) - 1;
        saved.push_back(link(kBmkPrefix + bookmark.id, tr("Open bookmarked view {0}", {bookmark.label}),
                             padText(fitText(bookmark.label, room), room)) + " " +
                        link(kUnbmkPrefix + bookmark.id, tr("Remove bookmark {0}", {bookmark.label}),
                             style.paint(&Theme::button, removeLabel)));
    }
    if (saved.empty()) addWrapped(style, saved, tr("No bookmarks. B on a panel adds one."), space.side, &Theme::dim);
    panel.side.push_back({tr("Bookmarks"), saved});
    return panel;
}

}
