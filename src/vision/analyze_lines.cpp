#include "analyze_lines.h"
#include <algorithm>
#include <cctype>
#include <regex>

// A name and a line number are at the start of a line. std::regex recurses for each character,
// so the whole of a very long one, such as a linker's, would overflow the stack.
static const size_t kLocationLength = 4096;

static std::string lowered(const std::string& text) {
    std::string lower = text;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower;
}

static bool isWordPart(char c) {
    const bool part = std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    return part;
}

// Whether the line reports the word, "error" or "warning". Not as part of a file name, an option
// or an identifier (error_object.cpp, -Werror, errorCode), nor where it counts none ("0 errors").
// TypeError and the like are errors.
static bool reports(const std::string& line, const std::string& lower, const std::string& word) {
    for (size_t at = lower.find(word); at != std::string::npos; at = lower.find(word, at + 1)) {
        if (at > 0) {
            const char before = line[at - 1];
            const bool camelCase = line[at] == static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
            if (before == '-' || before == '/' || before == '\\') continue;
            if ((isWordPart(before) || before == '.') && !camelCase) continue;
        }
        size_t end = at + word.size();
        bool plural = false;
        if (end < lower.size() && lower[end] == 's') {
            ++end;
            plural = true;
        } else if (lower.compare(end, 3, "(s)") == 0) {
            end += 3;
            plural = true;
        }
        if (end < lower.size()) {
            const char after = lower[end];
            if (isWordPart(after) || after == '-' || after == '/') continue;
            if (after == '.' && end + 1 < lower.size() && isWordPart(lower[end + 1])) continue;
        }
        if (plural) {
            // The word before it: "0 errors", "no errors", "all warnings being treated as errors".
            size_t last = at;
            while (last > 0 && lower[last - 1] == ' ') --last;
            size_t first = last;
            while (first > 0 && isWordPart(lower[first - 1])) --first;
            const std::string before = lower.substr(first, last - first);
            if (before == "0" || before == "no" || before == "zero" || before == "without") continue;
            if (before == "all" && word == "warning") continue;
            // "errors: 0" and "errors = 0".
            const size_t value = lower.find_first_not_of(" :=", end);
            if (value != std::string::npos && value > end && lower[value] == '0' &&
                (value + 1 == lower.size() || !isWordPart(lower[value + 1]))) continue;
        }
        return true;
    }
    return false;
}

// Without the colors that compilers give a terminal or a CI log.
static std::string withoutColors(const std::string& line) {
    std::string plain;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\033' && i + 1 < line.size() && line[i + 1] == '[') {
            i += 2;
            while (i < line.size() && (line[i] < '@' || line[i] > '~')) ++i;
            continue;
        }
        plain += line[i];
    }
    return plain;
}

static bool hasLetter(const std::string& text) {
    for (const char c : text) {
        if (std::isalpha(static_cast<unsigned char>(c))) return true;
    }
    return false;
}

// Heuristic to extract filename from a log line
// Looks for patterns like "file.cpp:line:message", "file.cpp(line):message", or "file.cpp(line) message"
static std::string extractFilename(const std::string& line) {
    // The last form is a name alone, which needs an extension to be told from a word such as "no".
    static const std::regex filename_regex(
        R"(^((?:[A-Za-z]:)?[a-zA-Z0-9_/\\\.+-]+)(?::\d+){1,2}:?|^((?:[A-Za-z]:)?[a-zA-Z0-9_/\\\.+-]+)\(\d+(?:,\d+)?\):?|^([a-zA-Z0-9_/\.+-]+\.[A-Za-z][A-Za-z0-9]*)\s)");
    std::smatch match;
    if (std::regex_search(line, match, filename_regex)) {
        for (size_t form = 1; form < match.size(); ++form) {
            if (!match[form].matched) continue;
            const std::string name = match[form].str();
            if (hasLetter(name)) return name; // A time, such as 10:38:32, has none
        }
    }
    return ""; // Return empty if not found
}

// Heuristic to extract line number from a log line
// Looks for patterns like "file.cpp:line:message" or "file.cpp(line):message"
static int extractLineNumber(const std::string& line) {
    static const std::regex line_regex(R"(^:(\d+)|^\((\d+))"); // What follows a name: :10 or (10) or (10,5)
    std::smatch match;
    if (std::regex_search(line, match, line_regex)) {
        const std::string digits = match[1].matched ? match[1].str() : match[2].str();
        if (digits.size() < 10) return std::stoi(digits); // More can't be a line number
    }
    return 0; // Default to 0 if not found
}

ErrorObject AnalyzeLines::analyze(const std::vector<std::string>& lines) {
    ErrorObject obj;

    for (const auto& original : lines) {
        const std::string line = withoutColors(original);
        const std::string lower = lowered(line);
        const bool warning = reports(line, lower, "warning");
        const bool error = reports(line, lower, "error");
        if (!warning && !error) continue;

        ErrorEntry entry;
        entry.text = line;
        const std::string location = line.substr(0, kLocationLength);
        entry.filename = extractFilename(location);     // Populate filename
        // The line number is the one after the file's name: what has none has no line either.
        entry.lineNumber = entry.filename.empty() ? 0 : extractLineNumber(location.substr(entry.filename.size()));

        if (warning) {
            entry.type = "WARNING";
            obj.warnings++;
            obj.entries.push_back(entry);
        }

        if (error) {
            // By what it says, as a file can be named types.cpp.
            const std::string message = lower.substr(entry.filename.size());
            if (message.find("type") != std::string::npos) {
                entry.type = "TYPE";
                obj.typeErrors++;
            }
            else if (message.find("value") != std::string::npos) {
                entry.type = "VALUE";
                obj.valueErrors++;
            }
            else if (message.find("syntax") != std::string::npos) {
                entry.type = "SYNTAX";
                obj.syntaxErrors++;
            }
            else if (message.find("import") != std::string::npos) {
                entry.type = "IMPORT";
                obj.importErrors++;
            }
            else {
                entry.type = "ERROR";
                obj.otherErrors++;
            }

            obj.entries.push_back(entry);
        }
    }

    obj.totalErrors = obj.typeErrors +
                      obj.valueErrors +
                      obj.syntaxErrors +
                      obj.importErrors +
                      obj.otherErrors;

    return obj;
}
