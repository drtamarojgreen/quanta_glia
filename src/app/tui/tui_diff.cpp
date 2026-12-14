#include "tui_diff.h"
#include "tui_screen.h"
#include "../../util/fs_utils.h"
#include "../../util/repo_archive.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace glia::app {

namespace fs = std::filesystem;

namespace {
constexpr size_t kContext = 3;  // lines around a change when only changes are shown
constexpr size_t kTabWidth = 4;

std::string joined(const std::vector<std::string>& lines) {
    std::string text;
    for (const auto& line : lines) text += line + "\n";
    return text;
}

// A line as it is drawn: tabs line up, and nothing in it can control the terminal.
std::string drawable(const std::string& line) {
    std::string spaced;
    for (char c : line) {
        if (c == '\t') spaced.append(kTabWidth - static_cast<size_t>(displayWidth(spaced)) % kTabWidth, ' ');
        else spaced += c;
    }
    return glia::util::printable(spaced);
}
}

bool DiffViewer::load(const ContainerWorkspace& container) {
    m_rows.clear();
    m_problem.clear();
    for (Side* side : {&original, &modified}) {
        side->lines.clear();
        side->problem.clear();
        if (side->path.empty()) continue;
        std::string content;
        side->problem = container.readFile(side->path, content);
        std::stringstream stream(content);
        for (std::string line; std::getline(stream, line);) side->lines.push_back(line);
    }
    if (!original.problem.empty() || !modified.problem.empty()) return false;
    if (!original.path.empty() && !modified.path.empty()) return compare();

    for (size_t i = 1; i <= original.lines.size(); ++i) m_rows.push_back({i, 0, false});
    for (size_t i = 1; i <= modified.lines.size(); ++i) m_rows.push_back({0, i, false});
    return true;
}

// Finds the differences with git, and puts the lines that belong together in the same row.
bool DiffViewer::compare() {
    const fs::path directory = glia::util::createPrivateDirectory("glia_diff_");
    if (directory.empty()) {
        m_problem = "Unable to create a temporary directory";
        return false;
    }
    bool written = true;
    for (const Side* side : {&original, &modified}) {
        std::ofstream file(directory / (side == &original ? "original" : "modified"), std::ios::binary);
        file << joined(side->lines);
        file.close();
        written = written && !file.fail();
    }
    const auto result = glia::util::runProgram({"git", "diff", "--no-index", "--no-ext-diff", "--no-textconv", "--no-color", "--text",
                                                "-U0", (directory / "original").string(), (directory / "modified").string()}, false);
    std::error_code error;
    fs::remove_all(directory, error);
    if (!written || (result.exitCode != 0 && result.exitCode != 1)) {
        m_problem = written ? "Unable to compare the files with git" : "Unable to write the temporary files to compare";
        return false;
    }

    size_t left = 0;
    size_t right = 0;
    auto sameUntil = [&](size_t end) {
        while (left < end && right < modified.lines.size()) m_rows.push_back({++left, ++right, false});
    };
    std::stringstream output(result.output);
    for (std::string line; std::getline(output, line);) {
        if (!glia::util::startsWith(line, "@@ -")) continue;  // "@@ -start,count +start,count @@", without a count of 1
        size_t start = 0, removed = 1, added = 1;
        const size_t plus = line.find('+');
        std::sscanf(line.c_str(), "@@ -%zu,%zu", &start, &removed);
        std::sscanf(line.c_str() + plus, "+%*u,%zu", &added);
        sameUntil(removed > 0 ? start - 1 : start);
        for (size_t i = 0; i < std::max(removed, added); ++i) {
            m_rows.push_back({i < removed ? left + i + 1 : 0, i < added ? right + i + 1 : 0, true});
        }
        left += removed;
        right += added;
    }
    sameUntil(original.lines.size());
    return true;
}

std::string DiffViewer::summary() const {
    if (!m_problem.empty()) return m_problem;
    if (original.path.empty() && modified.path.empty()) return "Enter a file to view it, or two to compare them.";
    if (!original.problem.empty() || !modified.problem.empty()) return "";
    const auto lines = [](size_t count) {
        const std::string unit = count == 1 ? " line" : " lines";
        return std::to_string(count) + unit;
    };
    if (original.path.empty() || modified.path.empty()) return lines(m_rows.size());

    size_t changed = 0, added = 0, removed = 0;
    for (const auto& row : m_rows) {
        if (!row.changed) continue;
        if (row.left == 0) ++added;
        else if (row.right == 0) ++removed;
        else ++changed;
    }
    if (changed + added + removed == 0) return "The files are the same.";
    return lines(changed) + " changed, " + std::to_string(added) + " added, " + std::to_string(removed) + " removed";
}

// Each side is a column of line numbers and the text, so nothing has to divide them.
void DiffViewer::renderRow(std::ostream& out, const Row& row, int width, const Style& style) const {
    const bool both = !original.path.empty() && !modified.path.empty();
    const int numbers = static_cast<int>(std::to_string(std::max(original.lines.size(), modified.lines.size())).size()) + 2;
    const int leftWidth = both ? (width - 2) / 2 : width;
    const int rightWidth = both ? width - 2 - leftWidth : width;
    const int mark = both ? 2 : 0;

    auto text = [&](const Side& side, size_t number, const char* changed, int columns) {
        if (number == 0) return std::vector<std::string>();
        auto rows = wrapText(drawable(side.lines[number - 1]), std::max(1, columns - numbers - 1 - mark));
        for (auto& part : rows) part = (!both ? "" : row.changed ? changed : "  ") + part;
        return rows;
    };
    auto left = text(original, row.left, "- ", leftWidth);
    auto right = text(modified, row.right, "+ ", rightWidth);
    auto draw = [&](const std::vector<std::string>& rows, size_t i, size_t number, const std::string Theme::*color, int columns) {
        const std::string label = i == 0 && number > 0 ? std::to_string(number) : "";  // a wrapped line has one number
        const std::string gutter = std::string(numbers - 1 - static_cast<int>(label.size()), ' ') + label + " ";
        const std::string line = " " + padText(i < rows.size() ? rows[i] : "", columns - numbers - 1);
        out << style.paint(&Theme::gutter, gutter) << style.paint(row.changed ? color : &Theme::base, line);
    };
    for (size_t i = 0; i < std::max(left.size(), right.size()); ++i) {
        if (!original.path.empty()) draw(left, i, row.left, &Theme::error, leftWidth);
        if (both) out << "  ";
        if (!modified.path.empty()) draw(right, i, row.right, &Theme::success, rightWidth);
        out << "\n";
    }
}

void DiffViewer::render(std::ostream& out, int width, const Style& style, bool links, const std::string& containerId,
                        const Editing* editing) const {
    width = std::max(40, width);
    const int leftWidth = (width - 2) / 2;
    const int rightWidth = width - 2 - leftWidth;
    auto field = [&](const Side& side, int columns) {
        const bool edited = editing && editing->key == side.key;
        const std::string key = links ? style.paint(&Theme::header, side.key) + " " : "[" + side.key + "] ";
        std::vector<std::string> rows = {link(side.key, side.help, padText(key + style.bold(side.label), columns))};
        const std::string shown = edited ? editing->text : side.path.empty() ? "(empty)" : glia::util::printable(side.path);
        for (const auto& row : wrapText(shown, columns - 2)) {
            rows.push_back(link(side.key, side.help, style.paint(&Theme::field, padText(" " + row, columns))));
        }
        for (const auto& row : wrapWords(side.problem, columns)) {
            if (!row.empty()) rows.push_back(style.paint(&Theme::error, row));
        }
        return rows;
    };
    const auto left = field(original, leftWidth);
    const auto right = field(modified, rightWidth);

    out << "--- Side-by-Side Diff Viewer ---\n\n";
    for (size_t i = 0; i < std::max(left.size(), right.size()); ++i) {
        out << padText(i < left.size() ? left[i] : "", leftWidth) << "  " << (i < right.size() ? right[i] : "") << "\n";
    }
    auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string text = links ? " " + key + " " + label + " " : "[" + key + "] " + label;
        return link(key, help, style.paint(&Theme::button, text));
    };
    out << "\n" << button("R", "Reload", "Read the files from the container again.") << " "
        << button("f", onlyChanges ? "Show whole files" : "Show only changes", "Switch between whole files and the lines around changes.")
        << "  " << style.paint(&Theme::dim, containerId.empty() ? "No container: enter its ID on the Container page (C)."
                                                                 : "Container: " + glia::util::printable(containerId)) << "\n";
    if (!summary().empty()) out << style.bold(summary()) << "\n";
    out << "\n";

    const bool filter = onlyChanges && !original.path.empty() && !modified.path.empty();
    std::vector<bool> shown(m_rows.size(), !filter);
    for (size_t i = 0; filter && i < m_rows.size(); ++i) {
        if (!m_rows[i].changed) continue;
        const size_t end = std::min(m_rows.size(), i + kContext + 1);
        for (size_t near = i - std::min(i, kContext); near < end; ++near) shown[near] = true;
    }
    size_t hidden = 0;
    auto tellHidden = [&] {
        if (hidden > 0) out << style.paint(&Theme::dim, "  ... " + std::to_string(hidden) + " unchanged") << "\n";
        hidden = 0;
    };
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (!shown[i]) {
            ++hidden;
            continue;
        }
        tellHidden();
        renderRow(out, m_rows[i], width, style);
    }
    tellHidden();
}

}
