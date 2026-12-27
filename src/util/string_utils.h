#ifndef GLIA_UTIL_STRING_UTILS_H
#define GLIA_UTIL_STRING_UTILS_H
#include <string>
#include <vector>
#include <algorithm>
#include <regex>
#include <cctype>
#include <iterator>

namespace glia::util {

    struct Violation {
        int line;
        std::string snippet;
    };
    inline std::string trim(const std::string& s) {
        if (s.empty()) return s;
        auto start = s.begin();
        while (start != s.end() && std::isspace(static_cast<unsigned char>(*start))) start++;
        if (start == s.end()) return "";
        auto end = s.end();
        do { end--; } while (std::distance(start, end) > 0 && std::isspace(static_cast<unsigned char>(*end)));
        return std::string(start, end + 1);
    }

    inline bool startsWith(const std::string& text, const std::string& prefix) {
        if (text.size() < prefix.size()) return false;
        return std::equal(prefix.begin(), prefix.end(), text.begin());
    }

    inline std::string toLower(std::string text) {
        for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    // Text from a container or a repository is drawn on this terminal, so it can't carry
    // escape sequences.
    inline std::string printable(const std::string& text) {
        std::string out;
        for (unsigned char c : text) {
            if (c == '\t') out += ' ';
            else if (c >= 0x20 && c != 0x7f) out += static_cast<char>(c);
        }
        return out;
    }

    inline std::vector<Violation> findViolations(const std::string& name, const std::string& content, const std::regex& regex) {
        std::vector<Violation> violations;
        size_t countedPos = 0;
        int currentLine = 1;
        auto lineAt = [&](size_t pos) {
            if (pos > countedPos) {
                currentLine += static_cast<int>(std::count(content.begin() + static_cast<std::ptrdiff_t>(countedPos),
                                                           content.begin() + static_cast<std::ptrdiff_t>(pos), '\n'));
                countedPos = pos;
            }
            return currentLine;
        };
        if (name.find("Catch") != std::string::npos) {
            static const std::regex commentRegex("\\/\\/[^\\n]*|\\/\\*.*?\\*\\/", std::regex::optimize);
            auto it = std::sregex_iterator(content.begin(), content.end(), regex);
            auto end = std::sregex_iterator();
            for (; it != end; ++it) {
                std::smatch match = *it;
                std::string body = match[1].str();
                std::string stripped = std::regex_replace(body, commentRegex, "");
                stripped.erase(std::remove_if(stripped.begin(), stripped.end(), [](unsigned char ch){ return std::isspace(ch); }), stripped.end());
                if (stripped.empty()) {
                    int lineNum = lineAt(static_cast<size_t>(match.position()));
                    violations.push_back({lineNum, match.str().substr(0, 40)});
                }
            }
        } else {
            auto it = std::sregex_iterator(content.begin(), content.end(), regex);
            auto end = std::sregex_iterator();
            for (; it != end; ++it) {
                std::smatch match = *it;
                int lineNum = lineAt(static_cast<size_t>(match.position()));
                // Find start and end of line for snippet
                size_t start = content.find_last_of("\n", match.position());
                start = (start == std::string::npos) ? 0 : start + 1;
                size_t next_line = content.find("\n", match.position());
                size_t len = (next_line == std::string::npos) ? content.length() - start : next_line - start;
                violations.push_back({lineNum, trim(content.substr(start, len))});
            }
        }
        return violations;
    }

    // A /pattern/ query must compile; any other query is a plain fuzzy search.
    inline bool isValidPattern(const std::string& query) {
        if (query.size() <= 2 || query.front() != '/' || query.back() != '/') return true;
        try {
            std::regex re(query.substr(1, query.size() - 2));
            return true;
        } catch (const std::regex_error&) {
            return false;
        }
    }

    inline bool fuzzyMatch(const std::string& query, const std::string& target, bool caseSensitive = false) {
        if (query.empty()) return true;
        if (query.size() > 2 && query.front() == '/' && query.back() == '/') {
            try {
                auto flags = caseSensitive ? std::regex::ECMAScript : std::regex::icase;
                std::regex re(query.substr(1, query.size() - 2), flags);
                return std::regex_search(target, re);
            } catch (const std::regex_error&) { return false; }
        }
        size_t queryIdx = 0;
        size_t targetIdx = 0;
        while (queryIdx < query.length() && targetIdx < target.length()) {
            char qc = caseSensitive ? query[queryIdx] : std::tolower(static_cast<unsigned char>(query[queryIdx]));
            char tc = caseSensitive ? target[targetIdx] : std::tolower(static_cast<unsigned char>(target[targetIdx]));
            if (qc == tc) {
                queryIdx++;
            }
            targetIdx++;
        }
        return queryIdx == query.length();
    }
}
#endif
