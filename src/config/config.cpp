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
}

Config::Config()
    : knowledgeBase("./knowledge_base")
    , repoCache("./repo_cache")
    , statePath("state.json")
    , maxRepos(10)
    , logLevel("INFO")
    , maxDepth(5)
    , maxLinesPerFile(500)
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

        size_t sepPos = line.find('=');
        if (sepPos == std::string::npos) sepPos = line.find(':');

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
        }
    }
    return true;
}

} // namespace glia::config
