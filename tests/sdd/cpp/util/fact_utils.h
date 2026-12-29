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
    const auto first = s.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n\f\v");
    return s.substr(first, last - first + 1);
}

struct Fact {
    std::string key;
    std::string comparison;  // =, !=, >, >=, < or <=
    std::string value;
    std::string file;
    std::string line;  // of a malformed fact, to say which it is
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
    // Return only Results constraints. Missing or malformed Situation/Is/Needs/Results
    // data creates an invalid fact, which the cardrunner reports as an unmet requirement.
    static std::vector<Fact> readAll(const std::string& filepath) {
        std::vector<Fact> facts;
        std::ifstream file(filepath);
        bool hasSituation = false;
        bool hasIs = false;
        bool hasNeeds = false;
        bool hasResult = false;
        auto recordMalformedSituation = [&] {
            if (hasSituation && (!hasIs || !hasNeeds || !hasResult)) {
                facts.push_back({"", "", "", filepath, "a Situation without Is:, Needs: or a Results line"});
            }
        };
        for (std::string line; std::getline(file, line);) {
            if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
            line = trim(line);
            if (line[0] == '#') continue;
            if (line.find("Situation:") == 0) {
                recordMalformedSituation();
                hasSituation = line.size() > std::string("Situation:").size();
                hasIs = hasNeeds = hasResult = false;
                continue;
            }
            if (line.find("Is:") == 0) { hasIs = line.size() > 3; continue; }
            if (line.find("Needs:") == 0) { hasNeeds = line.size() > 6; continue; }
            if (line.find("Is ") == 0 || line.find("Needs ") == 0) continue;
            if (line.find("Results ") != 0 || !hasSituation) {
                facts.push_back({"", "", "", filepath, line});
                continue;
            }
            const std::string result = trim(line.substr(std::string("Results ").size()));
            size_t comparison = std::string::npos;
            size_t comparisonLength = 0;
            std::string comparisonValue;
            for (const std::string& candidate : {"!=", ">=", "<=", "=", ">", "<"}) {
                const size_t found = result.find(candidate);
                if (found != std::string::npos && (comparison == std::string::npos || found < comparison)) {
                    comparison = found;
                    comparisonLength = candidate.size();
                    comparisonValue = candidate;
                }
            }
            const std::string key = comparison == std::string::npos ? "" : trim(result.substr(0, comparison));
            const std::string value = comparison == std::string::npos ? "" : trim(result.substr(comparison + comparisonLength));
            if (key.empty() || value.empty() || comparisonValue.empty()) {
                facts.push_back({"", "", "", filepath, line});
                continue;
            }
            facts.push_back({key, comparisonValue, value, filepath});
            hasResult = true;
        }
        recordMalformedSituation();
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

            // Results are the expected values. Is/Needs describe the situation and method.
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

inline int validateMeasurements(const std::string& filepath,
                                const std::map<std::string, std::string>& measurements) {
    const auto facts = FactReader::readAll(filepath);
    if (facts.empty()) {
        std::cerr << "No Results found in " << filepath << std::endl;
        return 2;
    }
    int mismatched = 0;
    for (const auto& fact : facts) {
        const auto measured = measurements.find(fact.key);
        if (fact.key.empty() || measured == measurements.end()) {
            ++mismatched;
            std::cerr << "FACT_NOT_MEASURED " << fact.key << " (" << filepath << ")" << std::endl;
        } else if (!holds(fact, measured->second)) {
            ++mismatched;
            std::cerr << "FACT_MISMATCH " << fact.key << ": expected " << fact.comparison << " " << fact.value
                      << ", measured " << measured->second << " (" << filepath << ")" << std::endl;
        }
    }
    return mismatched == 0 ? 0 : 1;
}

} // namespace Sorrel::Sdd::Util

#endif // SORREL_SDD_UTIL_FACT_UTILS_H
