#ifndef GLIA_CONFIG_CONFIG_H
#define GLIA_CONFIG_CONFIG_H

#include <string>
#include <vector>
#include <map>

namespace glia::config {

class Config {
public:
    Config();
    bool load(const std::string& path);

    std::string knowledgeBase;
    std::string repoCache;
    std::string statePath;
    int maxRepos;
    std::string logLevel;
    std::vector<std::string> searchPaths;
    int maxDepth;
    int maxLinesPerFile;
    int ageThresholdDays;     // pruning.age_threshold_days
    bool ageThresholdSet;     // then nothing younger is archived or removed
    bool ageThresholdValid;   // otherwise nothing is pruned at all
    double alertHealthMin;
    int alertFailureLimit;
    std::vector<std::string> targetTopics;
    std::map<std::string, std::string> keyBindings;
};

} // namespace glia::config

#endif
