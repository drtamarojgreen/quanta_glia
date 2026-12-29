#include "config_cmd.h"
#include "../config/config.h"
#include "../util/fs_utils.h"
#include "../util/translator.h"
#include <iostream>
#include <utility>
#include <vector>
namespace glia::app {
namespace {
std::string join(const std::vector<std::string>& items) {
    std::string out;
    for (const auto& item : items) out += (out.empty() ? "" : ",") + item;
    return out;
}
}

// Shows the settings in effect: config.yaml in the current directory, over the defaults.
glia::core::CommandResult ConfigCommand::execute(const std::vector<std::string>& args) {
    glia::config::Config config;
    const bool loaded = config.load("config.yaml");
    const std::vector<std::pair<std::string, std::string>> settings = {
        {"config_file", loaded ? "config.yaml" : "(none, using defaults)"},
        {"glia_home", glia::util::gliaHome()},
        {"rules", glia::util::findRulesXml()},
        {"knowledge_base", config.knowledgeBase},
        {"repo_cache", config.repoCache},
        {"state_path", config.statePath},
        {"max_repos", std::to_string(config.maxRepos)},
        {"log_level", config.logLevel},
        {"age_threshold_days", config.ageThresholdValid ? std::to_string(config.ageThresholdDays) : "(invalid, so prune refuses)"},
        {"max_depth", std::to_string(config.maxDepth)},
        {"max_lines_per_file", std::to_string(config.maxLinesPerFile)},
        {"target_topics", join(config.targetTopics)},
        {"search_paths", join(config.searchPaths)},
    };
    if (args.size() > 1) {
        for (const auto& [key, value] : settings) {
            if (key == args[1]) {
                std::cout << value << "\n";
                return {glia::core::ExitCode::Success, ""};
            }
        }
        return {glia::core::ExitCode::UsageError, "Unknown setting: " + args[1]};
    }
    for (const auto& [key, value] : settings) std::cout << key << " = " << value << "\n";
    return {glia::core::ExitCode::Success, ""};
}
}
