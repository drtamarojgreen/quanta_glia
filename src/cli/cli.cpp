#include "cli.h"
#include "../util/unicode.h"
#include <iomanip>
#include <iostream>
#include <algorithm>

namespace glia::cli {

namespace {
// Pads by the columns that the text takes up, which aren't its bytes.
void printCell(const std::string& text, size_t width) {
    std::string cell = text;
    if (static_cast<size_t>(glia::util::textWidth(cell)) > width) {
        const int room = width > 0 ? static_cast<int>(width) - 1 : 0;
        cell = cell.substr(0, glia::util::byteAtColumn(cell, room)) + ".";
    }
    const size_t used = static_cast<size_t>(glia::util::textWidth(cell));
    std::cout << cell << std::string(width + 2 > used ? width + 2 - used : 0, ' ');
}
}

void Terminal::color(const std::string& code) { std::cout << "\033[" << code << "m"; }
void Terminal::reset() { std::cout << "\033[0m"; }

void Terminal::printTable(const std::vector<std::string>& headers, const std::vector<std::vector<std::string>>& rows, bool sortRows, int maxRows) {
    auto sortedRows = rows;
    if (sortRows) {
        // Simple alphabetical sort on the first column
        std::sort(sortedRows.begin(), sortedRows.end(), [](const auto& a, const auto& b) {
            if (a.empty() || b.empty()) return false;
            return a[0] < b[0];
        });
    }

    std::vector<size_t> widths;
    for (const auto& h : headers) widths.push_back(static_cast<size_t>(glia::util::textWidth(h)));
    int rendered = 0;
    for (const auto& row : sortedRows) {
        if (rendered++ >= maxRows) break;
        for (size_t i = 0; i < row.size(); ++i) {
            if (i < widths.size()) widths[i] = std::max(widths[i], static_cast<size_t>(glia::util::textWidth(row[i])));
        }
    }

    std::cout << std::left;  // for what is printed with setw after a table, as before
    for (size_t i = 0; i < headers.size(); ++i) {
        printCell(headers[i], widths[i]);
    }
    std::cout << "\n";
    for (auto w : widths) std::cout << std::string(w + 1, '-') << " ";
    std::cout << "\n";
    rendered = 0;
    for (const auto& row : sortedRows) {
        if (rendered++ >= maxRows) break;
        for (size_t i = 0; i < row.size(); ++i) {
            if (i < widths.size()) printCell(row[i], widths[i]);
        }
        std::cout << "\n";
    }
    if (!sortedRows.empty()) {
        std::cout << " (Row Count: " << sortedRows.size() << ")\n";
    }
}

void ArgumentParser::addOption(const std::string& name, const std::string& alias, const std::string& description) {
    aliases[alias] = name;
    descriptions[name] = description;
}

bool ArgumentParser::parse(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--") {
            for (int j = i + 1; j < argc; ++j) positional.push_back(argv[j]);
            break;
        }
        if (arg.size() > 1 && arg[0] == '-') {
            std::string name = arg;
            auto eq = name.find('=');
            if (name.rfind("--", 0) == 0 && eq != std::string::npos) {
                std::string key = name.substr(0, eq);
                if (aliases.count(key)) key = aliases[key];
                options[key] = name.substr(eq + 1);
                continue;
            }
            if (aliases.count(name)) name = aliases[name];
            if (i + 1 < argc && argv[i+1][0] != '-') options[name] = argv[++i];
            else flags[name] = true;
        } else positional.push_back(arg);
    }
    return true;
}

std::string ArgumentParser::getOption(const std::string& name) const { return options.count(name) ? options.at(name) : ""; }
bool ArgumentParser::hasFlag(const std::string& name) const { return flags.count(name); }
std::vector<std::string> ArgumentParser::getPositional() const { return positional; }
std::map<std::string, std::string> ArgumentParser::getOptions() const {
    std::map<std::string, std::string> all = options;
    for (const auto& [name, set] : flags) if (set && !all.count(name)) all[name] = "";
    return all;
}

void ArgumentParser::printHelp() const {
    std::cout << "Options:\n";
    for (const auto& [name, desc] : descriptions) {
        std::cout << "  " << std::left << std::setw(20) << name << desc << "\n";
    }
}

bool Prompter::confirm(const std::string& message) {
    std::cout << message << " [y/N]: ";
    std::string line; std::getline(std::cin, line);
    return !line.empty() && (line[0] == 'y' || line[0] == 'Y');
}

std::string Prompter::ask(const std::string& message) {
    std::cout << message << ": ";
    std::string line; std::getline(std::cin, line);
    return line;
}

}
