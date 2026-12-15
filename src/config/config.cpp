#include "config.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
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
}

Config::Config()
    : knowledgeBase("./knowledge_base")
    , repoCache("./repo_cache")
    , statePath("state.json")
    , maxRepos(10)
    , logLevel("INFO")
    , maxDepth(5)
    , maxLinesPerFile(500)
    , alertHealthMin(0.9)
    , alertFailureLimit(3)
{
    targetTopics = {"README", "LICENSE", "CONTRIBUTING"};
    searchPaths = {"/"};
}

bool Config::load(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    std::ifstream file(path);
    if (!file.is_open()) return false;

    std::string line;
    int lineNum = 0;
    while (std::getline(file, line)) {
        ++lineNum;
        line = glia::util::trim(line);
        if (line.empty() || line[0] == '#') continue;

        const size_t eqPos = line.find('=');
        const size_t colonPos = line.find(':');
        size_t sepPos = std::string::npos;
        if (eqPos != std::string::npos && colonPos != std::string::npos) sepPos = std::min(eqPos, colonPos);
        else if (eqPos != std::string::npos) sepPos = eqPos;
        else sepPos = colonPos;

        if (sepPos != std::string::npos) {
            std::string key = glia::util::trim(line.substr(0, sepPos));
            std::string value = glia::util::trim(line.substr(sepPos + 1));

            if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') || (value.front() == '\'' && value.back() == '\''))) {
                value = value.substr(1, value.size() - 2);
            } else {
                const size_t commentPos = value.find(" #");
                if (commentPos != std::string::npos) value = glia::util::trim(value.substr(0, commentPos));
            }

            if (key == "knowledge_base") knowledgeBase = value;
            else if (key == "repo_cache") repoCache = value;
            else if (key == "state_path") statePath = value;
            else if (key == "max_repos") {
                if (!parsePositiveInt(value, maxRepos)) {
                    std::cerr << "Ignoring invalid max_repos in " << path << " line " << lineNum << "\n";
                }
            }
            else if (key == "log_level") logLevel = value;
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
            else if (key == "target_topics") {
                targetTopics.clear();
                std::stringstream ss(value);
                std::string item;
                while (std::getline(ss, item, ',')) targetTopics.push_back(glia::util::trim(item));
            }
            else if (key == "search_paths") {
                searchPaths.clear();
                std::stringstream ss(value);
                std::string item;
                while (std::getline(ss, item, ',')) searchPaths.push_back(glia::util::trim(item));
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
        }
    }
    return true;
}

} // namespace glia::config
