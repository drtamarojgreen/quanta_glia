#ifndef GLIA_PRUNE_PRUNER_H
#define GLIA_PRUNE_PRUNER_H

#include <string>
#include <vector>
#include <set>
#include <map>
#include <chrono>

namespace glia::prune {

struct RepoPruneRecord {
    std::string name;
    std::string path;
    std::chrono::system_clock::time_point lastActivity;
    float usageScore;
    float redundancyScore;
    float ethicsRiskScore;
};

class Pruner {
public:
    static std::set<std::string> buildDependencyMap(const std::string& kbPath);
    // When its most recent file was changed, leaving out .git and links. Without a file it is
    // the directory's date. Throws if that can't be read, as then the age isn't known.
    static std::chrono::system_clock::time_point lastChange(const std::string& repoPath);
    static int ageInDays(const RepoPruneRecord& repo);
    // The part for age is whole at ageThresholdDays.
    static float calculateScore(const RepoPruneRecord& repo, const std::map<std::string, float>& weights, int ageThresholdDays = 365);
    static std::string makeDecision(float score, const std::map<std::string, float>& thresholds);
    static bool execute(const std::string& repoPath, const std::string& decision, const std::string& archivePath, bool dryRun);
};

} // namespace glia::prune

#endif
