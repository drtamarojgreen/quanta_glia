#include "config.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <system_error>
#include "../util/string_utils.h"

namespace glia::config {

namespace {
bool parsePositiveInt(const std::string& value, int& target) {
    bool ok = false;
    try {
        size_t parsed = 0;
        const int num = std::stoi(value, &parsed);
        if (parsed == value.size()) {
            target = num;
            ok = true;
        }
    } catch (const std::exception&) {
        ok = false;
    }
    return ok;
}

bool parseDouble(const std::string& value, double& target) {
    bool ok = false;
    try {
        size_t parsed = 0;
        const double num = std::stod(value, &parsed);
        if (parsed == value.size()) {
            target = num;
            ok = true;
        }
    } catch (const std::exception&) {
        ok = false;
    }
    return ok;
}

// A value as written: the text inside its quotes, or up to a comment.
std::string plainValue(const std::string& written) {
    if (!written.empty() && (written[0] == '"' || written[0] == '\'')) {
        for (size_t end = written.find(written[0], 1); end != std::string::npos; end = written.find(written[0], end + 1)) {
            const std::string rest = glia::util::trim(written.substr(end + 1));
            if (rest.empty() || rest[0] == '#') return written.substr(1, end - 1);
        }
    }
    size_t comment = written.find('#');
    while (comment != std::string::npos && comment > 0 && written[comment - 1] != ' ' && written[comment - 1] != '\t') {
        comment = written.find('#', comment + 1);
    }
    if (comment == 0 || comment == std::string::npos) return written;
    const std::string value = glia::util::trim(written.substr(0, comment));
    return value;
}

// The items of "a, b" or of [a, "b"].
std::vector<std::string> listItems(std::string value) {
    if (value.size() > 1 && value.front() == '[' && value.back() == ']') value = value.substr(1, value.size() - 2);
    std::vector<std::string> items;
    std::stringstream parts(value);
    for (std::string item; std::getline(parts, item, ',');) items.push_back(plainValue(glia::util::trim(item)));
    return items;
}
}

Config::Config()
    : knowledgeBase("./knowledge_base")
    , repoCache("./repo_cache")
    , statePath("state.json")
    , maxRepos(10)
    , logLevel("INFO")
    , maxDepth(5)
    , maxLinesPerFile(500)
    , ageThresholdDays(365)
    , ageThresholdSet(false)
    , ageThresholdValid(true)
    , alertHealthMin(0.9)
    , alertFailureLimit(3)
{
    targetTopics = {"README", "LICENSE", "CONTRIBUTING"};
    searchPaths = {"/"};
}

bool Config::load(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        ageThresholdValid = false;  // it could set a limit
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (content.compare(0, 3, "\xef\xbb\xbf") == 0) content.erase(0, 3);
    if (content.find('\0') != std::string::npos) {
        std::cerr << "Unable to read " << path << ": it isn't UTF-8 text\n";
        ageThresholdValid = false;
        return false;
    }
    if (content.find('\n') == std::string::npos) std::replace(content.begin(), content.end(), '\r', '\n');

    std::istringstream lines(content);
    std::vector<std::string>* listBelow = nullptr;  // of the key before, which had no value
    std::string line;
    int lineNum = 0;
    while (std::getline(lines, line)) {
        ++lineNum;
        line = glia::util::trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (listBelow && line.compare(0, 2, "- ") == 0) {
            listBelow->push_back(plainValue(glia::util::trim(line.substr(2))));
            continue;
        }
        listBelow = nullptr;

        const size_t eqPos = line.find('=');
        const size_t colonPos = line.find(':');
        size_t sepPos = std::string::npos;
        if (eqPos != std::string::npos && colonPos != std::string::npos) sepPos = std::min(eqPos, colonPos);
        else if (eqPos != std::string::npos) sepPos = eqPos;
        else sepPos = colonPos;

        if (sepPos != std::string::npos) {
            std::string key = glia::util::trim(line.substr(0, sepPos));
            std::string value = glia::util::trim(line.substr(sepPos + 1));

            value = plainValue(value);
            if (key.size() > 1 && key.front() == key.back() && (key.front() == '"' || key.front() == '\'')) {
                key = key.substr(1, key.size() - 2);
            }
            const bool listFollows = value.empty() || value[0] == '#';

            if (key == "knowledge_base") knowledgeBase = value;
            else if (key == "repo_cache") repoCache = value;
            else if (key == "state_path") statePath = value;
            else if (key == "max_repos") {
                if (!parsePositiveInt(value, maxRepos)) {
                    std::cerr << "Ignoring invalid max_repos in " << path << " line " << lineNum << "\n";
                }
            }
            else if (key == "log_level") logLevel = value;
            else if (key == "age_threshold_days") {
                // Not ignored when it is wrong, as the default would archive far sooner than was meant.
                int days = 0;
                ageThresholdSet = true;
                ageThresholdValid = parsePositiveInt(value, days) && days > 0;  // the last one counts
                if (ageThresholdValid) ageThresholdDays = days;
            }
            else if (key == "max_depth") {
                if (!parsePositiveInt(value, maxDepth)) {
                    std::cerr << "Ignoring invalid max_depth in " << path << " line " << lineNum << "\n";
                }
            }
            else if (key == "max_lines_per_file") {
                if (!parsePositiveInt(value, maxLinesPerFile)) {
                    std::cerr << "Ignoring invalid max_lines_per_file in " << path << " line " << lineNum << "\n";
                }
            }
            else if (key == "alert_health_min") {
                if (!parseDouble(value, alertHealthMin) || alertHealthMin < 0.0 || alertHealthMin > 1.0) {
                    alertHealthMin = 0.9;
                    std::cerr << "Ignoring invalid alert_health_min in " << path << " line " << lineNum << "\n";
                }
            }
            else if (key == "alert_failure_limit") {
                if (!parsePositiveInt(value, alertFailureLimit) || alertFailureLimit < 1) {
                    alertFailureLimit = 3;
                    std::cerr << "Ignoring invalid alert_failure_limit in " << path << " line " << lineNum << "\n";
                }
            }
            else if (key == "target_topics" || key == "search_paths") {
                auto& list = key == "target_topics" ? targetTopics : searchPaths;
                list.clear();
                if (listFollows) listBelow = &list;
                else list = listItems(value);
            }
            else if (key == "keymap" || key == "key_bindings") {
                std::stringstream ss(value);
                std::string item;
                while (std::getline(ss, item, ',')) {
                    item = glia::util::trim(item);
                    const size_t bindSep = item.find('=');
                    if (bindSep == std::string::npos) continue;
                    const std::string bindKey = glia::util::trim(item.substr(0, bindSep));
                    const std::string bindAction = glia::util::trim(item.substr(bindSep + 1));
                    if (!bindKey.empty() && !bindAction.empty()) keyBindings[bindKey] = bindAction;
                }
            }
        } else if (glia::util::startsWith(line, "age_threshold_days")) {
            ageThresholdValid = false;  // the limit, without its colon
        }
    }
    return true;
}

} // namespace glia::config
