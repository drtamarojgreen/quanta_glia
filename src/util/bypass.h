#ifndef GLIA_UTIL_BYPASS_H
#define GLIA_UTIL_BYPASS_H

// Exceptions to the SDD rules for one repository, from <repo root>/data/bypass.xml.
//
// Rules are global: every repository using glia gets the same ~/.glia/rules.xml. A
// bypass only changes what is counted in the repository that holds the file, and
// names specific instances, so it can't act as a rule change:
//
//   <bypasses>
//     <bypass rule="Raw Pointer Management" file="src/a.cpp" contains="the new tests">
//       <reason>The word is in a comment, not a new expression.</reason>
//     </bypass>
//     <bypass card="qprocess">
//       <reason>This repository doesn't use QProcess.</reason>
//     </bypass>
//   </bypasses>
//
// "rule" is the name of a violation rule, or the full pattern of a waste-scan rule.
// "file" is relative to the repository root. "contains" narrows the entry to matching
// code text; without it, the entry covers that rule throughout the file. An entry with
// no reason, or a rule with no file, is invalid and has no effect.

#include "data_files.h"
#include "fs_utils.h"
#include "string_utils.h"
#include "xml_parser.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <vector>

namespace glia::util {

class Bypass {
public:
    struct Entry {
        std::string rule, file, contains, card, reason;
        bool used = false;
    };

    static Bypass load(const std::string& root = findRepoRoot()) {
        Bypass bypass;
        bypass.m_root = root;
        const fs::path path = fs::path(root) / "data" / "bypass.xml";
        bypass.m_path = path.string();
        // Records of the bypasses table, where the TissDB plugin keeps the data directory.
        if (const auto held = data::records(path, "bypasses")) {
            if (!held->problem.empty()) bypass.m_invalid.push_back(held->problem);
            for (const auto& record : held->records) {
                const auto at = [&](const char* column) {
                    const auto found = record.find(column);
                    return found == record.end() ? std::string() : found->second;
                };
                Entry entry{at("rule"), at("file"), at("contains"), at("card"), trim(at("reason"))};
                const std::string problem = validate(entry);
                if (problem.empty()) bypass.m_entries.push_back(entry);
                else bypass.m_invalid.push_back(problem + " (" + describe(entry) + ")");
            }
            return bypass;
        }
        if (!fs::exists(path)) return bypass;

        auto xml = XmlParser::parse(path.string());
        if (!xml || xml->name != "bypasses") {
            bypass.m_invalid.push_back("Not a <bypasses> file: " + path.string());
            return bypass;
        }
        for (const auto& node : xml->children) {
            if (node->name != "bypass") continue;
            Entry entry;
            entry.rule = node->getAttribute("rule");
            entry.file = node->getAttribute("file");
            entry.contains = node->getAttribute("contains");
            entry.card = node->getAttribute("card");
            for (const auto& child : node->children) {
                if (child->name == "reason") entry.reason = trim(child->content);
            }
            const std::string problem = validate(entry);
            if (problem.empty()) bypass.m_entries.push_back(entry);
            else bypass.m_invalid.push_back(problem + " (" + describe(entry) + ")");
        }
        return bypass;
    }

    // True, and counted, if this repository bypasses the rule for this code.
    bool covers(const std::string& rule, const fs::path& file, const std::string& text) {
        const std::string relative = fs::relative(fs::absolute(file), m_root).generic_string();
        bool covered = false;
        for (auto& entry : m_entries) {
            if (entry.rule.empty() || entry.rule != rule || entry.file != relative) continue;
            if (!entry.contains.empty() && text.find(entry.contains) == std::string::npos) continue;
            entry.used = true;  // every match, so an overlapping entry isn't reported as stale
            covered = true;
        }
        if (covered) ++m_bypassed;
        return covered;
    }

    const Entry* cardEntry(const std::string& card) const {
        for (const auto& entry : m_entries) {
            if (entry.card == card) return &entry;
        }
        return nullptr;
    }

    const std::string& path() const { return m_path; }
    const std::vector<Entry>& entries() const { return m_entries; }
    const std::vector<std::string>& invalid() const { return m_invalid; }
    int bypassed() const { return m_bypassed; }

    // Violation entries that matched nothing, so the code has changed since they were written.
    int unused() const {
        return static_cast<int>(std::count_if(m_entries.begin(), m_entries.end(), [](const Entry& entry) {
            return !entry.rule.empty() && !entry.used;
        }));
    }

private:
    static std::string describe(const Entry& entry) {
        if (!entry.card.empty()) return "card=" + entry.card;
        return "rule=" + entry.rule + " file=" + entry.file;
    }

    static std::string validate(const Entry& entry) {
        if (entry.reason.empty()) return "Missing <reason>";
        if (entry.card.empty() == entry.rule.empty()) return "Needs either rule or card";
        if (!entry.card.empty()) {
            return entry.file.empty() && entry.contains.empty() ? "" : "A card entry takes no file or contains";
        }
        if (entry.file.empty()) return "A rule entry needs a file: rule changes belong in rules.xml";
        const fs::path file(entry.file);
        if (file.is_absolute() || std::find(file.begin(), file.end(), fs::path("..")) != file.end()) {
            return "File must be inside the repository";
        }
        return "";
    }

    std::string m_root, m_path;
    std::vector<Entry> m_entries;
    std::vector<std::string> m_invalid;
    int m_bypassed = 0;
};

}
#endif
