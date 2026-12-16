#ifndef GLIA_APP_GLIA_SCORE_CMDS_H
#define GLIA_APP_GLIA_SCORE_CMDS_H
#include "command.h"
#include <atomic>
#include <map>
#include <string>
#include <vector>

namespace glia::app {

class RestrictionsCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

struct ScoreResult {
    long long signal = 0;
    double noise = 0;
    int violations = 0;
    int bypassed = 0;
    int unusedBypasses = 0;
    std::vector<std::string> invalidBypasses;
    double healthIndex = 0;
    double signalNoiseRatio = 0;
    double finalScore = 0;
    std::string action;
};

class ScoreCommand : public Command {
public:
    // Measures the repository without printing, for callers such as the dashboard.
    ScoreResult compute(const std::atomic<bool>* cancel = nullptr) const;
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}
#endif
