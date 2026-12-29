#include "tui_visionlint.h"
#include "../../util/fs_utils.h"
#include "../../util/i18n.h"
#include "../../util/programs.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

namespace glia::app {

namespace fs = std::filesystem;
using glia::util::printable;
using glia::util::trim;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trText;

namespace {
constexpr size_t kMostShown = 2000;
const char* const kNotFound = mark("The visionlint program wasn't found beside glia or on PATH. Build it with: make visionlint");
// What visionlint reads from the directory it runs in.
const char* const kSettings[] = {"resolutions.yaml", "alternative_types.yaml", "extraction_patterns.yaml"};

std::string lastLine(const std::string& text) {
    std::istringstream lines(text);
    std::string last;
    for (std::string line; std::getline(lines, line);) {
        if (!trim(line).empty()) last = trim(line);
    }
    return printable(last);
}

std::string location(const std::string& file, int line) {
    std::string where = file;
    if (line > 0) where += ":" + std::to_string(line);
    return printable(where);
}

std::string absolutePath(const fs::path& directory, const std::string& typed) {
    const std::string expanded = glia::util::expandUser(trim(typed));
    if (expanded.empty()) return expanded;
    const fs::path full = (directory / expanded).lexically_normal();
    return full.string();
}

const std::string Theme::*colorOf(const std::string& type) {
    if (type == "WARNING") return &Theme::warning;
    return &Theme::error;
}
}

VisionLintViewer::VisionLintViewer(fs::path directory) : m_directory(std::move(directory)), m_source(m_directory.string()) {}

const std::string& VisionLintViewer::log() const {
    const std::string& path = m_log;
    return path;
}

const std::string& VisionLintViewer::source() const {
    const std::string& path = m_source;
    return path;
}

const std::string& VisionLintViewer::problem() const {
    const std::string& problem = m_problem;
    return problem;
}

bool VisionLintViewer::linted() const {
    const bool linted = m_linted;
    return linted;
}

int VisionLintViewer::findingCount() const {
    const int count = static_cast<int>(m_findings.size());
    return count;
}

int VisionLintViewer::countOf(const std::string& name) const {
    const auto found = m_counts.find(name);
    return found == m_counts.end() ? 0 : found->second;
}

void VisionLintViewer::setLog(const std::string& typed) {
    m_log = absolutePath(m_directory, typed);
    m_linted = false;
    m_tried = false;
    m_problem.clear();
    m_counts.clear();
    m_findings.clear();
    m_trials.clear();
}

void VisionLintViewer::setSource(const std::string& typed) {
    m_source = trim(typed).empty() ? m_directory.string() : absolutePath(m_directory, typed);
    m_problem.clear();
    m_tried = false;
    m_trials.clear();
}

bool VisionLintViewer::lint() {
    const std::string log = m_log;
    setLog(log);
    if (m_log.empty()) {
        m_problem = mark("Choose a build or test log first: l");
        return false;
    }
    try {
        glia::util::Invocation visionlint;
        visionlint.program = glia::util::findCompanion("visionlint");
        if (visionlint.program.empty()) {
            m_problem = kNotFound;
            return false;
        }
        visionlint.arguments = {"--report", m_log};
        const auto result = glia::util::run(visionlint);
        if (result.exitCode != 0) {
            const std::string said = lastLine(result.errors);
            m_problem = said.empty() ? mark("visionlint didn't finish") : said;
            return false;
        }
        std::istringstream lines(result.output);
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream record(line);
            std::string kind, first, second, third, text;
            std::getline(record, kind, '\t');
            std::getline(record, first, '\t');
            std::getline(record, second, '\t');
            if (kind == "summary") {
                m_counts[first] = std::atoi(second.c_str());
            } else if (kind == "finding") {
                std::getline(record, third, '\t');
                std::getline(record, text);
                m_findings.push_back({first, second, std::atoi(third.c_str()), text});
            }
        }
    } catch (const std::exception& error) {
        m_problem = error.what();
        return false;
    }
    // An older visionlint mustn't pass for a log without errors.
    if (m_counts.empty()) {
        m_problem = mark("visionlint didn't finish");
        return false;
    }
    m_linted = true;
    return true;
}

bool VisionLintViewer::tryFixes() {
    m_problem.clear();
    m_tried = false;
    m_trials.clear();
    try {
        std::error_code error;
        if (!fs::is_directory(m_source, error)) {
            m_problem = mark("The source directory doesn't exist");
            return false;
        }
        glia::util::Invocation visionlint;
        visionlint.program = glia::util::findCompanion("visionlint");
        if (visionlint.program.empty()) {
            m_problem = kNotFound;
            return false;
        }
        // It runs in a directory of its own, so that its copies and its report don't land in the project.
        const glia::util::ScratchDirectory scratch;
        const fs::path source = fs::canonical(m_source);
        const fs::path work = fs::canonical(scratch.path());
        // Copies made inside what is being copied would never end.
        if (std::mismatch(source.begin(), source.end(), work.begin(), work.end()).first == source.end()) {
            m_problem = mark("The source directory holds the temporary directory, so it can't be copied there");
            return false;
        }
        for (const char* name : kSettings) {
            if (fs::is_regular_file(m_directory / name, error)) fs::copy_file(m_directory / name, work / name);
        }
        std::ofstream(work / "config.yaml") << "temp_base_dir: \"" << (work / "runs").string() << "\"\n";

        visionlint.arguments = {m_log, source.string()};
        visionlint.directory = work;
        const auto result = glia::util::run(visionlint);
        if (result.exitCode != 0) {
            const std::string said = lastLine(result.errors);
            m_problem = said.empty() ? mark("visionlint didn't finish") : said;
            return false;
        }
        // ErrorCode,"Name",Confidence,Filename,StartLine,EndLine,Success
        std::ifstream report(work / "data" / "test_runs.csv");
        std::string row;
        std::getline(report, row);
        while (std::getline(report, row)) {
            const size_t opens = row.find(",\"");
            const size_t closes = row.find("\",", opens + 2);
            if (opens == std::string::npos || closes == std::string::npos) continue;
            std::istringstream rest(row.substr(closes + 2));
            std::string confidence, file, first, last, success;
            std::getline(rest, confidence, ',');
            std::getline(rest, file, ',');
            std::getline(rest, first, ',');
            std::getline(rest, last, ',');
            std::getline(rest, success);
            m_trials.push_back({row.substr(opens + 2, closes - opens - 2), location(file, std::atoi(first.c_str())), success == "true"});
        }
    } catch (const std::exception& error) {
        m_problem = error.what();
        return false;
    }
    m_tried = true;
    return true;
}

std::string VisionLintViewer::details(int index, int width) const {
    std::string text;
    if (index < 0 || index >= findingCount()) return text;
    const Finding& finding = m_findings[static_cast<size_t>(index)];
    text = finding.type;
    if (!finding.file.empty()) text += "  " + location(finding.file, finding.line);
    text += "\n";
    for (const auto& row : wrapWords(printable(finding.text), width)) text += "\n" + row;
    return text;
}

Panel VisionLintViewer::panel(const PanelSpace& space, const Style& style) const {
    Panel panel;
    panel.title = tr("VisionLint Results");
    const auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string shown = fitText(" " + key + " " + label + " ", space.text);
        return link(key, help, style.paint(&Theme::button, shown));
    };
    panel.pinned = flow({button("l", tr("Log"), tr("Choose the build or test log to lint.")),
                         button("r", tr("Lint Again"), tr("Run visionlint on the log again.")),
                         button("d", tr("Source"), tr("Choose the directory of the project that the log is of.")),
                         button("x", tr("Try Fixes"), tr("Build each alternative in a copy of the source. Asks first."))},
                        space.text);
    panel.pinned.emplace_back();

    const auto wrapped = [&](const std::string& text, const std::string Theme::*color) {
        for (const auto& row : wrapWords(text, space.text)) panel.lines.push_back(style.paint(color, row));
    };
    if (!m_problem.empty()) wrapped(trText(printable(m_problem)), &Theme::error);

    if (m_tried) {
        panel.lines.push_back(style.paint(&Theme::header, fitText(tr("Alternatives tried"), space.text)));
        if (m_trials.empty()) wrapped(tr("None of the alternatives could be applied."), &Theme::dim);
        const std::string yes = tr("builds");
        const std::string no = tr("fails");
        const int verdict = std::max(displayWidth(yes), displayWidth(no));
        const int room = std::max(4, space.text - verdict - 1);
        for (size_t i = 0; i < std::min(m_trials.size(), kMostShown); ++i) {
            const Trial& trial = m_trials[i];
            panel.lines.push_back(style.paint(trial.builds ? &Theme::success : &Theme::error, padText(trial.builds ? yes : no, verdict)) +
                                  " " + fitText(printable(trial.name) + "  " + trial.where, room));
        }
        panel.lines.emplace_back();
        panel.lines.push_back(style.paint(&Theme::header, fitText(tr("Findings"), space.text)));
    }

    if (!m_linted && m_problem.empty()) wrapped(tr("Choose a build or test log with l, and visionlint's findings are shown here."), &Theme::dim);
    if (m_linted && m_findings.empty()) wrapped(tr("No errors or warnings were found in the log."), &Theme::success);
    const int typeWidth = 8;
    for (size_t i = 0; i < std::min(m_findings.size(), kMostShown); ++i) {
        const Finding& finding = m_findings[i];
        // A line starts with its file and line number already.
        const int room = std::max(4, space.text - typeWidth);
        const std::string text = padText(fitText(printable(finding.text), room), room);
        panel.lines.push_back(link(visionview::kFinding + std::to_string(i + 1), tr("Show all of this finding."),
                                   style.paint(colorOf(finding.type), padText(finding.type, typeWidth)) + text));
    }
    if (m_findings.size() > kMostShown) wrapped(tr("and {0} more", {std::to_string(m_findings.size() - kMostShown)}), &Theme::dim);

    const auto number = [&](const char* name) {
        const std::string shown = m_linted ? std::to_string(countOf(name)) : std::string("-");
        return shown;
    };
    panel.side.push_back({tr("Summary"), factRows(style, {{tr("Errors"), number("errors")},
                                                          {tr("Warnings"), number("warnings")},
                                                          {tr("Type errors"), number("type")},
                                                          {tr("Value errors"), number("value")},
                                                          {tr("Syntax errors"), number("syntax")},
                                                          {tr("Import errors"), number("import")},
                                                          {tr("Other errors"), number("other")}}, space.side)});
    std::vector<std::string> files;
    files.push_back(style.paint(&Theme::header, fitText(tr("Log"), space.side)));
    files.push_back(m_log.empty() ? style.paint(&Theme::dim, fitText(tr("(not chosen)"), space.side)) : fitStart(printable(m_log), space.side));
    files.push_back(style.paint(&Theme::header, fitText(tr("Source"), space.side)));
    files.push_back(fitStart(printable(m_source), space.side));
    panel.side.push_back({tr("Input"), files, true});
    return panel;
}

void VisionLintViewer::render(std::ostream& out) const {
    out << "--- VisionLint Results ---\n";
    out << " Log: " << (m_log.empty() ? "(not chosen)" : printable(m_log)) << "\n";
    out << " Source: " << printable(m_source) << "\n";
    if (!m_problem.empty()) out << " Problem: " << printable(m_problem) << "\n";
    if (m_linted) {
        out << " Errors: " << countOf("errors") << "  Warnings: " << countOf("warnings") << "  Type: " << countOf("type")
            << "  Value: " << countOf("value") << "  Syntax: " << countOf("syntax") << "  Import: " << countOf("import")
            << "  Other: " << countOf("other") << "\n\n";
        if (m_findings.empty()) out << " No errors or warnings were found in the log.\n";
    }
    for (size_t i = 0; i < std::min(m_findings.size(), kMostShown); ++i) {
        const Finding& finding = m_findings[i];
        out << " " << i + 1 << ". [" << finding.type << "] " << printable(finding.text) << "\n";
    }
    if (m_tried) {
        out << "\n--- Alternatives tried ---\n";
        if (m_trials.empty()) out << " None of the alternatives could be applied.\n";
        for (const auto& trial : m_trials) {
            out << " [" << (trial.builds ? "builds" : "fails") << "] " << printable(trial.name) << "  " << trial.where << "\n";
        }
    }
    out << "\n Commands: log:PATH  src:PATH  r (lint again)  x (try fixes, asks)  q\n";
}

}
