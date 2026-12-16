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

namespace {
double parseParamDouble(const std::map<std::string, std::string>& params, const std::string& key, double initial) {
    if (!params.count(key)) return initial;
    double result = initial;
    try {
        size_t parsed = 0;
        const std::string& raw = params.at(key);
        const double value = std::stod(raw, &parsed);
        if (parsed == raw.size() && std::isfinite(value)) result = value;
    } catch (const std::exception&) {
        result = initial;
    }
    return result;
}
}

int countViolations(const RuleGlobals& globals, const std::vector<std::pair<std::string, std::regex>>& violations, glia::util::Bypass& bypass, const std::atomic<bool>* cancel = nullptr) {
    int totalViolations = 0;
    std::string root = glia::util::findRepoRoot();
    glia::util::forEachSourceFile(root, globals.ignoredDirs, globals.extensions, true, [&](const fs::path& filePath) {
        if (cancel && cancel->load()) return;
        std::ifstream file(filePath);
        if (!file.is_open()) return;
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        for (const auto& [name, regex] : violations) {
            if (cancel && cancel->load()) return;
            for (const auto& v : glia::util::findViolations(name, content, regex)) {
                if (!bypass.covers(name, filePath, v.snippet)) totalViolations++;
            }
        }
    }, 512 * 1024, 50000, cancel);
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
    glia::util::forEachSourceFile(root, globals.ignoredDirs, globals.extensions, true, [&](const fs::path& filePath) {
        std::ifstream file(filePath);
        if (!file.is_open()) return;
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        for (const auto& [name, regex] : violations) {
            auto found = glia::util::findViolations(name, content, regex);
            for (const auto& v : found) {
                if (bypass.covers(name, filePath, v.snippet)) continue;
                std::cout << "RESTRICTION_VIOLATION [" << name << "] in " << filePath.string() << " line " << v.line << std::endl;
                totalViolations++;
            }
        }
    });

    std::cout << "total_restrictions_violations = " << totalViolations << std::endl;
    std::cout << "bypassed_violations = " << bypass.bypassed() << std::endl;
    return {totalViolations == 0 ? glia::core::ExitCode::Success : glia::core::ExitCode::InternalFailure,
            totalViolations == 0 ? "Restrictions met" : "Structural violations detected"};
}

ScoreResult ScoreCommand::compute(const std::atomic<bool>* cancel) const {
    std::string rulesPath = glia::util::findRulesXml();
    auto globals = CommandLoader::loadGlobals(rulesPath);
    auto allCommands = CommandLoader::loadFromXml(rulesPath);
    // 1. Signal Calculation (LOC in src/ and include/)
    long long signal = 0;
    std::string root = glia::util::findRepoRoot();
    std::vector<fs::path> scanDirs = {fs::path(root) / "src", fs::path(root) / "include"};
    for (const auto& dir : scanDirs) {
        if (cancel && cancel->load()) break;
        glia::util::forEachSourceFile(dir, globals.ignoredDirs, globals.extensions, false, [&](const fs::path& filePath) {
            if (cancel && cancel->load()) return;
            std::ifstream file(filePath);
            std::string line;
            while (std::getline(file, line)) {
                std::string t = glia::util::trim(line);
                if (t.empty()) continue;
                if (t.find("//") == 0 || t.find("/*") == 0) continue;
                signal++;
            }
        }, 512 * 1024, 50000, cancel);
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
    int violations = countViolations(globals, violationPatterns, bypass, cancel);

    // 3. Noise Calculation (Commands + Violations weight)
    double noise = static_cast<double>(allCommands.size()) + (violations * 2.0);
    if (noise == 0) noise = 1.0; // Prevent div by zero

    // 4. Health Index Calculation
    double violation_threshold = parseParamDouble(m_meta.params, "violation_threshold", 100.0);
    if (violation_threshold <= 0.0) violation_threshold = 100.0;
    double multiplier = parseParamDouble(m_meta.params, "multiplier", 1.0);
    double penalty_per_violation = parseParamDouble(m_meta.params, "penalty_per_violation", 1.0);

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
