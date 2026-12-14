#ifndef SORREL_SDD_UTIL_FACT_UTILS_H
#define SORREL_SDD_UTIL_FACT_UTILS_H

#include <iostream>
#include <fstream>
#include <string>
#include <map>
#include <algorithm>
#include <cstdlib>
#include <streambuf>
#include <vector>

namespace Sorrel::Sdd::Util {

inline std::string trim(const std::string& s) {
    auto start = s.begin();
    while (start != s.end() && std::isspace(*start)) {
        start++;
    }
    auto end = s.end();
    do {
        end--;
    } while (std::distance(start, end) > 0 && std::isspace(*end));
    return std::string(start, end + 1);
}

struct Fact {
    std::string key;
    std::string comparison;  // =, !=, >, >=, < or <=
    std::string value;
    std::string file;
};

// Numbers are compared as numbers, and everything else as text.
inline bool holds(const Fact& fact, const std::string& measured) {
    char* measuredEnd = nullptr;
    char* valueEnd = nullptr;
    const double left = std::strtod(measured.c_str(), &measuredEnd);
    const double right = std::strtod(fact.value.c_str(), &valueEnd);
    const bool numbers = !measured.empty() && !fact.value.empty() && *measuredEnd == 0 && *valueEnd == 0;
    if (fact.comparison == "=") return numbers ? left == right : measured == fact.value;
    if (fact.comparison == "!=") return numbers ? left != right : measured != fact.value;
    if (!numbers) return false;
    if (fact.comparison == ">") return left > right;
    if (fact.comparison == ">=") return left >= right;
    if (fact.comparison == "<") return left < right;
    return fact.comparison == "<=" && left <= right;
}

// Passes output on, and keeps the first "key = value" of each key.
class MeasurementRecorder : public std::streambuf {
public:
    explicit MeasurementRecorder(std::ostream& stream) : m_stream(stream), m_original(stream.rdbuf(this)) {}
    ~MeasurementRecorder() override { m_stream.rdbuf(m_original); }
    std::map<std::string, std::string> measurements;

protected:
    int overflow(int c) override {
        if (c == traits_type::eof()) return 0;
        if (c == '\n') record();
        else m_line += static_cast<char>(c);
        return m_original->sputc(static_cast<char>(c));
    }
    int sync() override {
        const int result = m_original->pubsync();
        return result;
    }

private:
    void record() {
        // A prompt can be on the same line, before the key.
        const size_t equals = m_line.rfind(" = ");
        if (equals != std::string::npos) {
            const size_t before = m_line.find_last_of(" \t", equals == 0 ? 0 : equals - 1);
            const size_t start = before == std::string::npos ? 0 : before + 1;
            measurements.emplace(m_line.substr(start, equals - start), m_line.substr(equals + 3));
        }
        m_line.clear();
    }

    std::ostream& m_stream;
    std::streambuf* m_original;
    std::string m_line;
};

class FactReader {
public:
    // Every fact in the file, with its comparison. A line that isn't one is a fact without
    // a comparison, so that a typing mistake can't switch a check off.
    static std::vector<Fact> readAll(const std::string& filepath) {
        std::vector<Fact> facts;
        std::ifstream file(filepath);
        for (std::string line; std::getline(file, line);) {
            if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
            line = trim(line);
            if (line[0] == '#' || line.find("Situation:") == 0) continue;
            const size_t level = line.find(' ');
            const size_t key = level == std::string::npos ? level : line.find(' ', level + 1);
            const size_t comparison = key == std::string::npos ? key : line.find(' ', key + 1);
            if (comparison == std::string::npos) {
                facts.push_back({line, "", "", filepath});
                continue;
            }
            facts.push_back({line.substr(level + 1, key - level - 1), line.substr(key + 1, comparison - key - 1),
                             trim(line.substr(comparison + 1)), filepath});
        }
        return facts;
    }

    static std::map<std::string, std::string> readFacts(const std::string& filepath) {
        std::map<std::string, std::string> facts;
        std::ifstream file(filepath);
        if (!file.is_open()) return facts;

        std::string line;
        while (std::getline(file, line)) {
            std::string trimmed = trim(line);
            if (trimmed.empty() || trimmed[0] == '#' || trimmed.find("Situation:") == 0) continue;

            // Handle "Is key = value", "Needs key = value", "Results key = value"
            size_t space_pos = trimmed.find(' ');
            if (space_pos == std::string::npos) continue;

            std::string rest = trimmed.substr(space_pos + 1);
            size_t eq_pos = rest.find('=');
            if (eq_pos != std::string::npos) {
                std::string key = trim(rest.substr(0, eq_pos));
                std::string value = trim(rest.substr(eq_pos + 1));
                facts[key] = value;
            }
        }
        return facts;
    }
};

} // namespace Sorrel::Sdd::Util

#endif // SORREL_SDD_UTIL_FACT_UTILS_H
