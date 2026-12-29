#include "tui_widgets.h"
#include "tui_screen.h"
#include "../../util/unicode.h"
#include <algorithm>
#include <iostream>

namespace glia::app {

std::string Style::paint(const std::string Theme::*color, const std::string& text) const {
    if (!theme) return text;
    return "\033[" + theme->*color + "m" + text + "\033[0m";
}

std::string Style::bold(const std::string& text) const {
    if (!theme) return text;
    return "\033[1m" + text + "\033[0m";
}

namespace {
std::string repeat(const std::string& glyph, int count) {
    std::string text;
    for (int i = 0; i < count; ++i) text += glyph;
    return text;
}
}

std::vector<std::string> card(const Style& style, const std::string& title, const std::vector<std::string>& lines, int width,
                              size_t minRows) {
    std::vector<std::string> rows;
    std::vector<std::string> text = lines;
    text.resize(std::max(lines.size(), minRows));
    const std::string shown = fitText(title, std::max(1, width - 5));
    const std::string heading = style.paint(&Theme::header, shown);
    const int rest = width - displayWidth(shown);
    if (!style.lines) {
        const std::string side = style.paint(&Theme::border, ":");
        rows.push_back(style.paint(&Theme::border, "+- ") + heading + style.paint(&Theme::border, " " + repeat("-", rest - 5) + "+"));
        for (const auto& line : text) rows.push_back(side + " " + padText(line, width - 4) + " " + side);
        rows.push_back(style.paint(&Theme::border, "+" + repeat("-", width - 2) + "+"));
        return rows;
    }

    // A raised panel: a background of its own, and a shaded shadow on the right and below.
    const std::string panel = "\033[" + style.theme->surface + "m";
    const std::string shade = "\u2592";
    rows.push_back(panel + "  " + heading + panel + repeat(" ", rest - 3) + "\033[0m ");
    for (std::string line : text) {
        line = padText(line, width - 4);
        if (panel != "\033[0m") {
            for (size_t at = line.find("\033[0m"); at != std::string::npos;
                 at = line.find("\033[0m", at + 4 + panel.size())) {
                line.insert(at + 4, panel);
            }
        }
        rows.push_back(panel + "  " + line + " \033[0m" + style.paint(&Theme::border, shade));
    }
    rows.push_back(" " + style.paint(&Theme::border, repeat(shade, width - 1)));
    return rows;
}

std::vector<std::string> beside(const std::vector<std::string>& left, int leftWidth, const std::vector<std::string>& right) {
    std::vector<std::string> rows;
    for (size_t i = 0; i < std::max(left.size(), right.size()); ++i) {
        rows.push_back(padText(i < left.size() ? left[i] : "", leftWidth) + " " + (i < right.size() ? right[i] : ""));
    }
    return rows;
}

std::vector<std::string> flow(const std::vector<std::string>& items, int width) {
    std::vector<std::string> rows;
    std::string row;
    for (const auto& item : items) {
        if (!row.empty() && displayWidth(row) + 1 + displayWidth(item) > width) {
            rows.push_back(row);
            row.clear();
        }
        row += (row.empty() ? "" : " ") + item;
    }
    if (!row.empty()) rows.push_back(row);
    return rows;
}

std::string fitStart(const std::string& text, int width) {
    int used = displayWidth(text);
    if (used <= width) return text;
    size_t start = 0;
    while (start < text.size() && used + 2 > width) {
        const size_t next = glia::util::nextCluster(text, start);
        used -= glia::util::textWidth(text.substr(start, next - start));
        start = next;
    }
    return fitText(".." + text.substr(start), width);
}

std::vector<std::string> factRows(const Style& style, const std::vector<std::pair<std::string, std::string>>& facts, int width) {
    int names = 0;
    for (const auto& fact : facts) names = std::max(names, displayWidth(fact.first));
    names = std::min(names, width * 3 / 5);
    std::vector<std::string> rows;
    for (const auto& [name, value] : facts) {
        const std::string label = style.paint(&Theme::dim, fitText(name, names));
        if (names + 2 + displayWidth(value) <= width) {
            rows.push_back(padText(label, names + 2) + value);
            continue;
        }
        rows.push_back(style.paint(&Theme::dim, fitText(name, width)));
        if (value.find('\033') != std::string::npos) {
            rows.push_back(value);
            continue;
        }
        for (const auto& row : wrapWords(value, width - 2)) rows.push_back("  " + row);
    }
    return rows;
}

ThemeManager::ThemeManager() {
    // Success, warning and error are blue, yellow and orange rather than green and red,
    // which are hard to tell apart with the common kinds of color blindness.
    themes = {
        {"default", "Soft blue on slate",
         "38;5;252;48;5;234", "38;5;254;48;5;236", "38;5;239", "1;38;5;117", "38;5;246", "38;5;250", "38;5;250;48;5;236", "1;38;5;16;48;5;117",
         "38;5;250;48;5;236", "38;5;16;48;5;222", "38;5;254;48;5;239", "38;5;255;48;5;233", "38;5;246;48;5;236", "38;5;75", "38;5;228", "1;38;5;208", "1;38;5;231;48;5;160"},
        {"high-contrast", "White and yellow on black",
         "38;5;231;48;5;16", "38;5;231;48;5;16", "38;5;231", "1;38;5;226", "38;5;231", "1;38;5;231", "1;38;5;16;48;5;231", "1;38;5;16;48;5;226",
         "38;5;231;48;5;16", "1;38;5;16;48;5;51", "1;38;5;16;48;5;231", "4;1;38;5;231;48;5;16", "38;5;231;48;5;16", "1;38;5;51", "1;38;5;226", "1;38;5;208", "1;38;5;231;48;5;196"},
        {"colorblind-safe", "The Okabe-Ito palette on gray",
         "38;5;254;48;5;234", "38;5;255;48;5;237", "38;5;241", "1;38;5;117", "38;5;250", "38;5;252", "38;5;231;48;5;24", "1;38;5;16;48;5;214",
         "38;5;231;48;5;24", "38;5;16;48;5;227", "38;5;16;48;5;74", "38;5;231;48;5;233", "38;5;250;48;5;237", "38;5;74", "38;5;227", "1;38;5;202", "1;38;5;16;48;5;202"},
        {"light", "Blue on white",
         "38;5;236;48;5;231", "38;5;235;48;5;255", "38;5;249", "1;38;5;25", "38;5;241", "38;5;240", "38;5;238;48;5;254", "1;38;5;231;48;5;25",
         "38;5;238;48;5;254", "38;5;16;48;5;222", "38;5;235;48;5;252", "38;5;16;48;5;231", "38;5;241;48;5;254", "38;5;25", "38;5;130", "1;38;5;125", "1;38;5;231;48;5;160"},
        {"monochrome", "No colors, only bold, underline and reverse",
         "0", "0", "0", "1", "2", "0", "7", "1;7",
         "0", "1;7", "1;4", "4", "2", "0", "4", "1;7", "7"},
        {"ocean", "Aqua on deep teal gray",
         "38;5;253;48;5;235", "38;5;254;48;5;238", "38;5;66", "1;38;5;80", "38;5;109", "38;5;152", "38;5;255;48;5;23", "1;38;5;16;48;5;80",
         "38;5;255;48;5;23", "38;5;16;48;5;222", "38;5;231;48;5;24", "38;5;255;48;5;234", "38;5;152;48;5;237", "38;5;81", "38;5;228", "1;38;5;208", "1;38;5;231;48;5;160"},
        {"sunset", "Gold and violet on charcoal",
         "38;5;254;48;5;235", "38;5;255;48;5;238", "38;5;96", "1;38;5;215", "38;5;182", "38;5;223", "38;5;255;48;5;53", "1;38;5;16;48;5;215",
         "38;5;255;48;5;53", "38;5;16;48;5;229", "38;5;231;48;5;60", "38;5;255;48;5;234", "38;5;182;48;5;237", "38;5;147", "38;5;229", "1;38;5;208", "1;38;5;231;48;5;160"},
    };
}

bool ThemeManager::setTheme(const std::string& name) {
    for (size_t i = 0; i < themes.size(); ++i) {
        if (themes[i].name != name) continue;
        m_current = i;
        return true;
    }
    return false;
}

void ThemeManager::next() {
    m_current = (m_current + 1) % themes.size();
}

const Theme& ThemeManager::current() const {
    return themes[m_current];
}

std::string ThemeManager::currentName() const {
    return current().name;
}

}
