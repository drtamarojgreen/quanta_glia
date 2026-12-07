#include "glia_score_cmds.h"
#include "../cli/cli.h"
#include "../util/translator.h"
#include "../util/string_utils.h"
#include "../util/bypass.h"
#include "../util/fs_utils.h"
#include "command_loader.h"
#include <iostream>
#include <filesystem>
#include <fstream>
#include <regex>
#include <numeric>
#include <cmath>
#include <algorithm>
#include <iterator>

namespace fs = std::filesystem;
using glia::util::Translator;

namespace glia::app {

int countViolations(const RuleGlobals& globals, const std::vector<std::pair<std::string, std::regex>>& violations, glia::util::Bypass& bypass) {
    int totalViolations = 0;
    std::string root = glia::util::findRepoRoot();
    const std::string workspace = (fs::path(root) / "workspace").string() + "/";
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        // Repositories cloned into workspace/ aren't part of this project.
        if (entry.path().string().rfind(workspace, 0) == 0) continue;

        bool ignored = false;
        for (const auto& idir : globals.ignoredDirs) {
            if (entry.path().string().find("/" + idir + "/") != std::string::npos ||
                entry.path().string().find("./" + idir + "/") == 0) {
                ignored = true;
                break;
            }
        }
        if (ignored) continue;

        std::string ext = entry.path().extension().string();
        bool validExt = false;
        for (const auto& e : globals.extensions) if (e == ext) { validExt = true; break; }
        if (!validExt) continue;

        std::ifstream file(entry.path());
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        for (const auto& [name, regex] : violations) {
            for (const auto& v : glia::util::findViolations(name, content, regex)) {
                if (!bypass.covers(name, entry.path(), v.snippet)) totalViolations++;
            }
        }
    }
    return totalViolations;
}

glia::core::CommandResult RestrictionsCommand::execute(const std::vector<std::string>& args) {
    auto globals = CommandLoader::loadGlobals(glia::util::findRulesXml());
    std::vector<std::pair<std::string, std::regex>> violations;
    if (m_meta.lists.count("violations")) {
        for (const auto& v : m_meta.lists.at("violations")) {
            size_t sep = v.find('|');
            if (sep != std::string::npos) {
                violations.push_back({v.substr(0, sep), std::regex(v.substr(sep+1), std::regex::ECMAScript)});
            }
        }
    }

    int totalViolations = 0;
    std::string root = glia::util::findRepoRoot();
    auto bypass = glia::util::Bypass::load(root);
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;

        bool ignored = false;
        for (const auto& idir : globals.ignoredDirs) {
            if (entry.path().string().find("/" + idir + "/") != std::string::npos ||
                entry.path().string().find("./" + idir + "/") == 0) {
                ignored = true;
                break;
            }
        }
        if (ignored) continue;

        std::string ext = entry.path().extension().string();
        bool validExt = false;
        for (const auto& e : globals.extensions) if (e == ext) { validExt = true; break; }
        if (!validExt) continue;

        std::ifstream file(entry.path());
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        for (const auto& [name, regex] : violations) {
            auto found = glia::util::findViolations(name, content, regex);
            for (const auto& v : found) {
                if (bypass.covers(name, entry.path(), v.snippet)) continue;
                std::cout << "RESTRICTION_VIOLATION [" << name << "] in " << entry.path().string() << " line " << v.line << std::endl;
                totalViolations++;
            }
        }
    }

    std::cout << "total_restrictions_violations = " << totalViolations << std::endl;
    std::cout << "bypassed_violations = " << bypass.bypassed() << std::endl;
    return {totalViolations == 0 ? glia::core::ExitCode::Success : glia::core::ExitCode::InternalFailure,
            totalViolations == 0 ? "Restrictions met" : "Structural violations detected"};
}

ScoreResult ScoreCommand::compute() const {
    std::string rulesPath = glia::util::findRulesXml();
    auto globals = CommandLoader::loadGlobals(rulesPath);
    auto allCommands = CommandLoader::loadFromXml(rulesPath);
    // 1. Signal Calculation (LOC in src/ and include/)
    long long signal = 0;
    std::string root = glia::util::findRepoRoot();
    std::vector<std::string> scanDirs = {root + "/src", root + "/include"};
    for (const auto& dir : scanDirs) {
        if (!fs::exists(dir)) continue;
        for (const auto& entry : fs::recursive_directory_iterator(dir)) {
            if (!entry.is_regular_file()) continue;

            bool ignored = false;
            for (const auto& idir : globals.ignoredDirs) {
                if (entry.path().string().find("/" + idir + "/") != std::string::npos ||
                    entry.path().string().find("./" + idir + "/") == 0) {
                    ignored = true;
                    break;
                }
            }
            if (ignored) continue;

            std::string ext = entry.path().extension().string();
            bool validExt = false;
            for (const auto& e : globals.extensions) if (e == ext) { validExt = true; break; }
            if (!validExt) continue;

            std::ifstream file(entry.path());
            std::string line;
            while (std::getline(file, line)) {
                std::string t = glia::util::trim(line);
                if (t.empty()) continue;
                if (t.find("//") == 0 || t.find("/*") == 0) continue;
                signal++;
            }
        }
    }

    // 2. Violations Calculation
    std::vector<std::pair<std::string, std::regex>> violationPatterns;
    for (const auto& cmd : allCommands) {
        if (cmd.name == "restrictions" || cmd.name == "verify-structure" || cmd.name == "waste-scan") {
            if (cmd.lists.count("violations")) {
                for (const auto& v : cmd.lists.at("violations")) {
                    size_t sep = v.find('|');
                    if (sep != std::string::npos) {
                        violationPatterns.push_back({v.substr(0, sep), std::regex(v.substr(sep+1), std::regex::ECMAScript)});
                    }
                }
            }
            // Unlike "violations", these have no "name|" prefix: every "|" is part of the pattern.
            if (cmd.lists.count("patterns")) {
                for (const auto& p : cmd.lists.at("patterns")) {
                    violationPatterns.push_back({p, std::regex(p, std::regex::icase)});
                }
            }
        }
    }
    auto bypass = glia::util::Bypass::load(root);
    int violations = countViolations(globals, violationPatterns, bypass);

    // 3. Noise Calculation (Commands + Violations weight)
    double noise = static_cast<double>(allCommands.size()) + (violations * 2.0);
    if (noise == 0) noise = 1.0; // Prevent div by zero

    // 4. Health Index Calculation
    double violation_threshold = 100.0;
    if (m_meta.params.count("violation_threshold")) {
        violation_threshold = std::stod(m_meta.params.at("violation_threshold"));
    }
    double multiplier = 1.0;
    if (m_meta.params.count("multiplier")) {
        multiplier = std::stod(m_meta.params.at("multiplier"));
    }

    double penalty_per_violation = 1.0;
    if (m_meta.params.count("penalty_per_violation")) {
        penalty_per_violation = std::stod(m_meta.params.at("penalty_per_violation"));
    }

    double health_index = 1.0 - (static_cast<double>(violations) * penalty_per_violation / violation_threshold) * multiplier;
    if (health_index < 0) health_index = 0;
    if (health_index > 1.0) health_index = 1.0;

    ScoreResult result;
    result.signal = signal;
    result.noise = noise;
    result.violations = violations;
    result.bypassed = bypass.bypassed();
    result.unusedBypasses = bypass.unused();
    result.invalidBypasses = bypass.invalid();
    result.healthIndex = health_index;
    result.signalNoiseRatio = static_cast<double>(signal) / noise;
    result.finalScore = result.signalNoiseRatio * health_index;
    result.action = (health_index < 0.5) ? "PRUNE_TRIGGERED" : "STABLE";
    return result;
}

glia::core::CommandResult ScoreCommand::execute(const std::vector<std::string>& args) {
    const ScoreResult result = compute();
    for (const auto& problem : result.invalidBypasses) std::cerr << "Ignoring invalid bypass: " << problem << "\n";

    // Output for SDD Facts
    std::cout << "total_restrictions_violations = " << result.violations << std::endl;
    std::cout << "bypassed_violations = " << result.bypassed << std::endl;
    std::cout << "bypass_unused_entries = " << result.unusedBypasses << std::endl;
    std::cout << "glia_signal_noise_ratio = " << result.signalNoiseRatio << std::endl;
    std::cout << "glia_health_index = " << result.healthIndex << std::endl;
    std::cout << "glia_final_score = " << result.finalScore << std::endl;
    std::cout << "glia_scoring_action = " << result.action << std::endl;

    // Legacy outputs for compatibility if needed
    std::cout << "SIGNAL = " << result.signal << std::endl;
    std::cout << "NOISE = " << result.noise << std::endl;
    std::cout << "SIGNAL_NOISE_RATIO = " << result.signalNoiseRatio << std::endl;
    std::cout << "VIOLATIONS = " << result.violations << std::endl;
    std::cout << "HEALTH_INDEX = " << result.healthIndex << std::endl;
    std::cout << "FINAL_SCORE = " << result.finalScore << std::endl;
    std::cout << "ACTION = " << result.action << std::endl;

    return {glia::core::ExitCode::Success, "Scoring complete"};
}

}
