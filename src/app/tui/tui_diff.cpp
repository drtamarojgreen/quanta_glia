#include "tui_diff.h"
#include "tui_screen.h"
#include "../../util/fs_utils.h"
#include "../../util/repo_archive.h"
#include "../../util/i18n.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace glia::app {

namespace fs = std::filesystem;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trCount;
using glia::util::i18n::trText;

namespace {
constexpr int kMinLabel = 11;  // left of a side's label beside Browse
constexpr size_t kContext = 3;  // lines around a change when only changes are shown
constexpr size_t kTabWidth = 4;
constexpr size_t kLargestHostFile = 1000000;  // matches ContainerWorkspace::readFile limit

std::string sourceLabel(DiffViewer::Source source) {
    const bool isHost = source == DiffViewer::Source::Host;
    return isHost ? "Host" : "Container";
}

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

void DiffViewer::toggleSource(Side& side) {
    side.source = (side.source == Source::Container) ? Source::Host : Source::Container;
    const std::string sideName = (&side == &original) ? "left" : "right";
    if (side.source == Source::Host) {
        side.help = "File on the host for the " + sideName + " side (or prefix container:). Relative paths start here.";
    } else {
        side.help = "File in the container for the " + sideName + " side (or prefix host:). Relative paths start at home.";
    }
}

std::string DiffViewer::readHostFile(const std::string& path, std::string& content) {
    content.clear();
    const fs::path target(glia::util::expandUser(path));
    std::error_code ec;
    const auto status = fs::status(target, ec);
    if (ec || !fs::exists(status)) return "No such file";
    if (fs::is_directory(status)) return "This is a directory";
    if (!fs::is_regular_file(status)) return "Unable to read the file";
    const auto size = fs::file_size(target, ec);
    if (!ec && size > kLargestHostFile) return "The file is larger than 1 MB";

    std::ifstream file(target, std::ios::binary);
    if (!file.is_open()) return "Permission denied";
    std::string data;
    data.resize(kLargestHostFile + 1);
    file.read(&data[0], static_cast<std::streamsize>(data.size()));
    const auto readCount = static_cast<size_t>(file.gcount());
    data.resize(readCount);
    if (file.bad()) return "Unable to read the file";
    if (data.size() > kLargestHostFile) return "The file is larger than 1 MB";
    if (data.find('\0') != std::string::npos) return "This is a binary file";
    content = std::move(data);
    return "";
}

bool DiffViewer::load(const ContainerWorkspace& container) {
    m_rows.clear();
    m_problem.clear();
    for (Side* side : {&original, &modified}) {
        side->lines.clear();
        side->problem.clear();
        if (side->path.empty()) continue;
        std::string content;
        Source effective = side->source;
        std::string cleanPath = side->path;
        if (glia::util::startsWith(cleanPath, "host:")) {
            effective = Source::Host;
            cleanPath = glia::util::trim(cleanPath.substr(5));
        } else if (glia::util::startsWith(cleanPath, "container:")) {
            effective = Source::Container;
            cleanPath = glia::util::trim(cleanPath.substr(10));
        }
        if (cleanPath.empty()) {
            side->problem = "No such file";
            continue;
        }
        side->problem = (effective == Source::Host)
                            ? readHostFile(cleanPath, content)
                            : container.readFile(cleanPath, content);
        std::stringstream stream(content);
        for (std::string line; std::getline(stream, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            side->lines.push_back(line);
        }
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
    if (!m_problem.empty()) return trText(m_problem);
    if (original.path.empty() && modified.path.empty()) return tr("Enter a file to view it, or two to compare them.");
    if (!original.problem.empty() || !modified.problem.empty()) return "";
    const auto count = static_cast<long long>(m_rows.size());
    if (original.path.empty() || modified.path.empty()) return trCount("{0} line", "{0} lines", count);

    size_t changed = 0, added = 0, removed = 0;
    for (const auto& row : m_rows) {
        if (!row.changed) continue;
        if (row.left == 0) ++added;
        else if (row.right == 0) ++removed;
        else ++changed;
    }
    if (changed + added + removed == 0) return tr("The files are the same.");
    return trCount("{0} line changed, {1} added, {2} removed", "{0} lines changed, {1} added, {2} removed",
                   static_cast<long long>(changed), {std::to_string(added), std::to_string(removed)});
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

std::vector<std::string> DiffViewer::fields(int width, const Style& style, bool links, const Editing* editing) const {
    const int leftWidth = (width - 2) / 2;
    const int rightWidth = width - 2 - leftWidth;
    auto field = [&](const Side& side, int columns) {
        const bool edited = editing && editing->key == side.key;
        const std::string key = links ? style.paint(&Theme::header, side.key) + " " : "[" + side.key + "] ";
        const std::string help = trText(side.help);
        const std::string browse = links ? browseButton(style, side.key, columns - kMinLabel) : "";
        const int room = columns - displayWidth(browse);
        const std::string label = links ? fitText(tr(side.label), room - displayWidth(key)) : tr(side.label);
        std::vector<std::string> rows = {link(side.key, help, padText(key + style.bold(label), room)) + browse};
        const std::string shown = edited ? editing->text : side.path.empty() ? tr("(empty)") : glia::util::printable(side.path);
        for (const auto& row : wrapText(shown, columns - 2)) {
            rows.push_back(link(side.key, help, style.paint(&Theme::field, padText(" " + row, columns))));
        }
        for (const auto& row : wrapWords(trText(side.problem), columns)) {
            if (!row.empty()) rows.push_back(style.paint(&Theme::error, row));
        }
        return rows;
    };
    const auto left = field(original, leftWidth);
    const auto right = field(modified, rightWidth);

    std::vector<std::string> rows;
    for (size_t i = 0; i < std::max(left.size(), right.size()); ++i) {
        rows.push_back(padText(i < left.size() ? left[i] : "", leftWidth) + "  " + (i < right.size() ? right[i] : ""));
    }
    return rows;
}

void DiffViewer::render(std::ostream& out, int width, const Style& style, bool links, const std::string& containerId,
                        const Editing* editing) const {
    width = std::max(40, width);
    out << "--- Side-by-Side Diff Viewer ---\n\n";
    for (const auto& row : fields(width, style, links, editing)) out << row << "\n";
    auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string text = links ? " " + key + " " + label + " " : "[" + key + "] " + label;
        return link(key, help, style.paint(&Theme::button, text));
    };
    out << "\n" << button("R", "Reload", "Read the files again.") << " "
        << button("f", onlyChanges ? "Show whole files" : "Show only changes", "Switch between whole files and the lines around changes.")
        << " " << button("[", "Left: " + sourceLabel(original.source), "Switch left side between Container and Host.")
        << " " << button("]", "Right: " + sourceLabel(modified.source), "Switch right side between Container and Host.")
        << "  " << style.paint(&Theme::dim, containerId.empty() ? "No container: enter its ID on the Container page (C), or switch to Host."
                                                                 : "Container: " + glia::util::printable(containerId)) << "\n";
    if (!summary().empty()) out << style.bold(summary()) << "\n";
    out << "\n";
    renderRows(out, width, style);
}

void DiffViewer::renderRows(std::ostream& out, int width, const Style& style) const {
    const bool filter = onlyChanges && !original.path.empty() && !modified.path.empty();
    std::vector<bool> shown(m_rows.size(), !filter);
    for (size_t i = 0; filter && i < m_rows.size(); ++i) {
        if (!m_rows[i].changed) continue;
        const size_t end = std::min(m_rows.size(), i + kContext + 1);
        for (size_t near = i - std::min(i, kContext); near < end; ++near) shown[near] = true;
    }
    size_t hidden = 0;
    auto tellHidden = [&] {
        if (hidden > 0) out << style.paint(&Theme::dim, "  ... " + tr("{0} unchanged", {std::to_string(hidden)})) << "\n";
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

Panel DiffViewer::panel(const PanelSpace& space, const Style& style, const std::string& containerId, const Editing* editing) const {
    Panel panel;
    panel.title = tr("Side-by-Side Diff Viewer");
    const int width = space.text;
    panel.pinned = fields(width, style, true, editing);
    panel.pinned.emplace_back();
    const auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string shown = fitText(" " + key + " " + label + " ", width);
        return link(key, help, style.paint(&Theme::button, shown));
    };
    const auto source = [&](const Side& side) {
        const std::string name = sourceLabel(side.source);
        return tr(name);
    };
    std::vector<std::string> row = {
        button("R", tr("Reload"), tr("Read the files again.")),
        button("f", onlyChanges ? tr("Show whole files") : tr("Show only changes"), tr("Switch between whole files and the lines around changes.")),
        button("[", tr("Left: {0}", {source(original)}), tr("Switch left side between Container and Host.")),
        button("]", tr("Right: {0}", {source(modified)}), tr("Switch right side between Container and Host.")),
    };
    for (const auto& line : flow(row, width)) panel.pinned.push_back(line);

    const bool empty = original.path.empty() && modified.path.empty();
    const bool usesContainer = original.source == Source::Container || modified.source == Source::Container;
    if (usesContainer) {
        const std::string note = containerId.empty() ? tr("No container: enter its ID on the Container page (C), or switch to Host.")
                                                     : tr("Container: {0}", {glia::util::printable(containerId)});
        for (const auto& line : wrapWords(note, width)) panel.pinned.push_back(style.paint(&Theme::dim, line));
    }
    const std::string total = summary();
    if (!empty && !total.empty()) {
        for (const auto& line : wrapWords(total, width)) panel.pinned.push_back(style.bold(line));
    }
    panel.pinned.emplace_back();

    if (empty) {
        const std::vector<std::string> steps = {
            tr("Enter a file to view it, or two to compare them."),
            "",
            tr("1. Use [ and ] to choose Host or Container for each side."),
            tr("2. Select Original or Modified, type a path and press Enter."),
            tr("3. f hides what is unchanged, and R reads the files again."),
            "",
            tr("A path can start with host: or container: to override its side."),
        };
        for (const auto& step : steps) {
            for (const auto& line : wrapWords(step, width)) panel.lines.push_back(line);
        }
        return panel;
    }
    std::ostringstream out;
    renderRows(out, width, style);
    std::istringstream in(out.str());
    for (std::string line; std::getline(in, line);) panel.lines.push_back(line);
    return panel;
}

}
