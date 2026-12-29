#include "config.h"
#include <fstream>
#include <sstream>
#include <algorithm> // For std::remove_if
#include <cctype>    // For std::isspace

// Helper to trim leading/trailing whitespace
static std::string trim(const std::string& str) {
    const std::string whitespace = " \t\n\r\f\v"; // Correct string literal
    size_t first = str.find_first_not_of(whitespace);
    if (std::string::npos == first) {
        return ""; // Only whitespace
    }
    size_t last = str.find_last_not_of(whitespace);
    return str.substr(first, (last - first + 1));
}
Config Config::load(const std::string& configFilePath) {
    Config config;
    std::ifstream file(configFilePath);

    if (!file.is_open()) {
        throw std::runtime_error("Failed to open config file: " + configFilePath);
    }

    std::string line;
    bool first = true;
    while (std::getline(file, line)) {
        if (first && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3); // A byte-order mark
        first = false;
        // Ignore empty lines and comments
        line = trim(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }

        size_t colonPos = line.find(':');
        if (colonPos == std::string::npos) {
            // Malformed line, ignore or throw error depending on strictness
            // For now, let's ignore
            continue;
        }

        std::string key = trim(line.substr(0, colonPos));
        std::string value = trim(line.substr(colonPos + 1));
        // As glia's own configuration reads config.yaml: a quoted value is the text inside the
        // quotes, and an unquoted one ends before a comment.
        if (!value.empty() && (value.front() == '"' || value.front() == '\'')) {
            for (size_t end = value.find(value.front(), 1); end != std::string::npos; end = value.find(value.front(), end + 1)) {
                const std::string rest = trim(value.substr(end + 1));
                if (rest.empty()) break;
                if (rest[0] == '#') { // A comment after the quotes
                    value.erase(end + 1);
                    break;
                }
            }
        }
        const bool quoted = value.size() >= 2 && ((value.front() == '"' && value.back() == '"') ||
                                                  (value.front() == '\'' && value.back() == '\''));
        if (quoted) {
            value = value.substr(1, value.size() - 2);
        } else if (value.find(" #") != std::string::npos) {
            value = trim(value.substr(0, value.find(" #")));
        }

        if (!key.empty()) {
            config.values[key] = value;
        }
    }

    return config;
}

static std::vector<std::string> split(const std::string& s, char delimiter) {
    std::vector<std::string> tokens;
    std::string token;
    std::istringstream tokenStream(s);
    while (std::getline(tokenStream, token, delimiter)) {
        tokens.push_back(trim(token));
    }
    return tokens;
}

static void replaceAll(std::string& str, const std::string& from, const std::string& to) {
    size_t start_pos = 0;
    while((start_pos = str.find(from, start_pos)) != std::string::npos) {
        str.replace(start_pos, from.length(), to);
        start_pos += to.length();
    }
}

std::multimap<std::string, Resolution> Config::loadResolutions(const std::string& resolutionsFilePath) {
    std::multimap<std::string, Resolution> resolutions;
    std::ifstream file(resolutionsFilePath);

    if (!file.is_open()) {
        throw std::runtime_error("Failed to open resolutions file: " + resolutionsFilePath);
    }

    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        size_t colonPos = line.find(':');
        if (colonPos == std::string::npos) continue;

        std::string errorCode = trim(line.substr(0, colonPos));
        std::string rest = line.substr(colonPos + 1);

        std::vector<std::string> parts = split(rest, '|');
        if (parts.size() < 2) continue;

        Resolution res;
        res.errorCode = errorCode;
        res.name = parts[0];
        res.templateText = parts[1];
        res.confidence = 5;
        if (parts.size() > 2 && !parts[2].empty() && parts[2].size() < 4 &&
            parts[2].find_first_not_of("0123456789") == std::string::npos) {
            res.confidence = std::stoi(parts[2]);
        }
        res.atLineZero = (parts.size() > 3) ? (parts[3] == "true" || parts[3] == "1") : false;
        res.findText = (parts.size() > 4) ? parts[4] : "";
        res.replaceText = (parts.size() > 5) ? parts[5] : "";

        // Support escaped newlines
        replaceAll(res.templateText, "\\n", "\n");
        replaceAll(res.findText, "\\n", "\n");
        replaceAll(res.replaceText, "\\n", "\n");

        if (!errorCode.empty()) {
            resolutions.insert({errorCode, res});
        }
    }
    return resolutions;
}

std::map<std::string, AlternativeType> Config::loadAlternativeTypes(const std::string& alternativeTypesFilePath) {
    std::map<std::string, AlternativeType> alternativeTypes;
    std::ifstream file(alternativeTypesFilePath);

    if (!file.is_open()) {
        throw std::runtime_error("Failed to open alternative types file: " + alternativeTypesFilePath);
    }

    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        size_t colonPos = line.find(':');
        if (colonPos == std::string::npos) continue;

        std::string type = trim(line.substr(0, colonPos));
        std::string behavior = trim(line.substr(colonPos + 1));

        if (!type.empty()) {
            AlternativeType altType;
            altType.type = type;
            altType.behavior = behavior;
            alternativeTypes[type] = altType;
        }
    }
    return alternativeTypes;
}

std::vector<ExtractionPattern> Config::loadExtractionPatterns(const std::string& filePath) {
    std::vector<ExtractionPattern> patterns;
    std::ifstream file(filePath);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open extraction patterns: " + filePath);
    }
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        size_t colonPos = line.find(':');
        if (colonPos == std::string::npos) continue;

        patterns.push_back({trim(line.substr(0, colonPos)), trim(line.substr(colonPos + 1))});
    }
    return patterns;
}

bool Config::has(const std::string& key) const {
    const bool known = values.count(key) > 0;
    return known;
}

std::string Config::getString(const std::string& key) const {
    auto it = values.find(key);
    if (it == values.end()) {
        throw std::runtime_error("Config key not found: " + key);
    }
    return it->second;
}