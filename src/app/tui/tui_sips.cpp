#include "tui_sips.h"
#include "../../util/fs_utils.h"
#include "../../util/i18n.h"
#include "../../util/programs.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace glia::app {

using glia::util::printable;
using glia::util::trim;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trText;

namespace {
constexpr size_t kSipValues = 11;

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> values;
    size_t start = 0;
    for (size_t tab; (tab = line.find('\t', start)) != std::string::npos; start = tab + 1) {
        values.push_back(line.substr(start, tab - start));
    }
    values.push_back(line.substr(start));
    return values;
}

// Markdown's backticks and emphasis are only noise in a panel.
std::string plainText(const std::string& text) {
    std::string shown;
    for (const char c : text) {
        if (c != '`') shown += c;
    }
    return printable(shown);
}
}

SipsViewer::SipsViewer(std::filesystem::path directory) : m_directory(std::move(directory)) {}

const std::string& SipsViewer::problem() const {
    const std::string& problem = m_problem;
    return problem;
}

int SipsViewer::count() const {
    const int count = static_cast<int>(m_sips.size());
    return count;
}

int SipsViewer::selected() const {
    const int index = m_selected;
    return index;
}

void SipsViewer::choose(const std::string& typed) {
    m_wanted = glia::util::expandUser(trim(typed));
    m_selected = 0;
}

bool SipsViewer::load() {
    m_sips.clear();
    m_failed = 0;
    m_file.clear();
    m_problem.clear();
    try {
        glia::util::Invocation sorrel;
        sorrel.program = glia::util::findCompanion("sorrel");
        if (sorrel.program.empty()) {
            m_problem = mark("The sorrel program wasn't found beside glia or on PATH. Build it with: make sorrel");
            return false;
        }
        sorrel.arguments = {"sips"};
        // In full, as a name that starts with a dash would be taken for an option.
        if (!m_wanted.empty()) sorrel.arguments.push_back((m_directory / m_wanted).string());
        sorrel.arguments.push_back("--porcelain");
        sorrel.directory = m_directory;
        const auto result = glia::util::run(sorrel);
        if (result.exitCode != 0) {
            std::string said = trim(result.errors.substr(0, result.errors.find('\n')));
            if (said.rfind("Error: ", 0) == 0) said.erase(0, 7);
            m_problem = said.empty() ? mark("sorrel didn't list the sips") : said;
            return false;
        }
        std::istringstream lines(result.output);
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto values = splitTabs(line);
            if (values[0] == "file" && values.size() == 2) m_file = values[1];
            else if (values[0] == "failed" && values.size() == 2) m_failed = std::atoi(values[1].c_str());
            else if (values[0] == "sip" && values.size() == kSipValues) {
                m_sips.push_back({std::atoi(values[1].c_str()), values[2], values[3], values[4], values[5], values[6], values[7],
                                  values[8], values[9], values[10]});
            }
        }
    } catch (const std::exception& error) {
        m_problem = error.what();
        return false;
    }
    // An older sorrel takes sips for something else, and mustn't pass for an empty ledger.
    if (m_file.empty()) {
        m_problem = mark("sorrel didn't list the sips");
        return false;
    }
    m_selected = std::max(0, std::min(m_selected, count() - 1));
    return true;
}

bool SipsViewer::select(int index) {
    if (index < 0 || index >= count()) return false;
    m_selected = index;
    return true;
}

void SipsViewer::selectNext(int step) {
    m_selected = std::max(0, std::min(count() - 1, m_selected + step));
}

std::vector<std::pair<std::string, std::string>> SipsViewer::fieldsOf(const glia::util::sips::Sip& sip) const {
    std::vector<std::pair<std::string, std::string>> fields;
    const auto add = [&](const std::string& title, const std::string& text) {
        if (!text.empty()) fields.emplace_back(title, plainText(text));
    };
    if (!sip.completed.empty()) add(tr("Completed at"), sip.completed);
    if (!sip.duration.empty()) add(tr("Time taken"), sip.duration);
    if (!sip.started.empty()) add(tr("Started at"), sip.started);
    add(tr("Observation"), sip.observation);
    add(tr("Measurement"), sip.measurement);
    add(tr("Artifacts"), sip.artifacts);
    add(tr("Summary"), sip.summary);
    add(tr("Notes"), sip.notes);
    return fields;
}

std::string SipsViewer::details(int width) const {
    if (m_sips.empty()) return trText(m_problem);
    const auto& sip = m_sips[static_cast<size_t>(m_selected)];
    std::string text;
    for (const auto& row : wrapWords(plainText(sip.name), width)) text += row + "\n";
    for (const auto& [title, value] : fieldsOf(sip)) {
        text += "\n" + title + "\n";
        for (const auto& row : wrapWords(value, width - 2)) text += "  " + row + "\n";
    }
    text += "\n" + tr("Line {0}", {std::to_string(sip.line)});
    return text;
}

Panel SipsViewer::panel(const PanelSpace& space, const Style& style) const {
    Panel panel;
    panel.title = tr("Completed Sips");
    const auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string shown = fitText(" " + key + " " + label + " ", space.text);
        return link(key, help, style.paint(&Theme::button, shown));
    };
    panel.pinned = flow({button("r", tr("Reload"), tr("Ask sorrel for the sips again.")),
                         button("f", tr("File"), tr("Choose another sorrel_checkouts.md, or a directory that has one.")),
                         button("v", tr("Details"), tr("Show all of the selected sip."))},
                        space.text);
    panel.pinned.emplace_back();

    const std::string tick = style.lines ? "✓ " : "x ";
    const int digits = static_cast<int>(std::to_string(count()).size());
    int timeWidth = 0;
    int timed = 0;
    for (const auto& sip : m_sips) {
        if (sip.duration.empty()) continue;
        timeWidth = std::max(timeWidth, std::min(displayWidth(plainText(sip.duration)) + 1, space.text / 3));
        ++timed;
    }
    const int room = std::max(1, space.text - digits - 5 - timeWidth);
    for (int i = 0; i < count(); ++i) {
        const auto& sip = m_sips[static_cast<size_t>(i)];
        const bool chosen = i == m_selected;
        const std::string number = std::to_string(i + 1);
        std::string name = padText(fitText(plainText(sip.name), room), room);
        if (chosen) name = style.paint(&Theme::navActive, name);
        if (timeWidth > 1) {
            const std::string took = fitText(plainText(sip.duration), timeWidth - 1);
            name += std::string(static_cast<size_t>(std::max(0, timeWidth - displayWidth(took))), ' ') + style.paint(&Theme::dim, took);
        }
        const std::string row = std::string(static_cast<size_t>(digits) - number.size(), ' ') + style.paint(&Theme::dim, number) + " " +
                                style.paint(&Theme::success, tick) + name;
        panel.lines.push_back(link(sipsview::kSip + number, tr("Select this sip. Select it again to see all of it."), row));
    }
    if (!m_problem.empty()) {
        for (const auto& row : wrapWords(trText(printable(m_problem)), space.text)) {
            panel.lines.push_back(style.paint(&Theme::warning, row));
        }
    } else if (m_sips.empty()) {
        panel.lines.push_back(style.paint(&Theme::dim, fitText(tr("No sips are completed in this file."), space.text)));
    }

    std::vector<std::string> summary = factRows(style, {{tr("Completed"), std::to_string(m_sips.size())},
                                                        {tr("Timed"), std::to_string(timed)},
                                                        {tr("Failed, not shown"), std::to_string(m_failed)}}, space.side);
    if (!m_file.empty()) summary.push_back(style.paint(&Theme::dim, fitStart(printable(m_file), space.side)));
    panel.side.push_back({tr("Summary"), summary});

    if (!m_sips.empty()) {
        std::vector<std::string> about;
        for (const auto& [title, value] : fieldsOf(m_sips[static_cast<size_t>(m_selected)])) {
            about.push_back(style.paint(&Theme::header, fitText(title, space.side)));
            for (const auto& row : wrapWords(value, space.side)) about.push_back(row);
        }
        panel.side.push_back({tr("Selected Sip"), about, true});
    }
    return panel;
}

void SipsViewer::render(std::ostream& out) const {
    out << "--- Completed Sips ---\n";
    if (!m_problem.empty()) out << " Problem: " << printable(m_problem) << "\n";
    if (!m_file.empty()) {
        out << " File: " << printable(m_file) << "\n";
        out << " Completed: " << m_sips.size() << "  Failed, not shown: " << m_failed << "\n\n";
    }
    for (int i = 0; i < count(); ++i) {
        const std::string number = std::to_string(i + 1);
        out << " " << (i == m_selected ? ">" : " ") << " " << number << ". "
            << link(sipsview::kSip + number, "Select this sip.", plainText(m_sips[static_cast<size_t>(i)].name));
        if (!m_sips[static_cast<size_t>(i)].duration.empty()) out << "  (" << plainText(m_sips[static_cast<size_t>(i)].duration) << ")";
        out << "\n";
    }
    if (!m_sips.empty()) {
        out << "\n--- Selected Sip ---\n";
        for (const auto& [title, value] : fieldsOf(m_sips[static_cast<size_t>(m_selected)])) out << " " << title << ": " << value << "\n";
    }
    out << "\n Commands: sip:N  file:PATH  r (reload)  q\n";
}

}
