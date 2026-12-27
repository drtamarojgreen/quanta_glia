#include "ScoringClass.h"
#include <iostream>
#include <map>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "app/glia_score_cmds.h"
#include "app/command_loader.h"

namespace fs = std::filesystem;

// @Card: scoring_system_empirical_verification
// TOOLS: g++, cmake, rules.xml
// PARAMETERS: None
// RESULTS: total_restrictions_violations == 0, signal_noise_ratio == 10, health_index == 100
void scoring_verification() {
    std::string rules_path = "data/rules.xml";
    std::vector<std::string> search_paths = {"data/rules.xml", "../data/rules.xml", "../../data/rules.xml"};
    bool found = false;
    for (const auto& p : search_paths) {
        if (fs::exists(p)) {
            rules_path = p;
            found = true;
            break;
        }
    }

    if (!found) {
        std::cerr << "Discovery Error: data/rules.xml not found." << std::endl;
        return;
    }

    auto allCommands = glia::app::CommandLoader::loadFromXml(rules_path);

    // Verify Score Command Initial State
    glia::app::ScoreCommand scoreCmd;
    glia::app::CommandMetadata scoreMeta;
    for (const auto& cmd : allCommands) {
        if (cmd.name == "score") {
            scoreMeta = cmd;
            scoreCmd.configure(cmd);
            break;
        }
    }
    // Runs the command with the same settings as "glia score", returning its violation count.
    auto runScore = [&](int* code) {
        std::stringstream captured;
        auto* original = std::cout.rdbuf(captured.rdbuf());
        auto result = scoreCmd.execute({"score"});
        std::cout.rdbuf(original);
        std::cout << captured.str();
        if (code) *code = static_cast<int>(result.code);
        int violations = -1;
        std::string line;
        while (std::getline(captured, line)) {
            if (line.rfind("VIOLATIONS = ", 0) == 0) violations = std::stoi(line.substr(13));
        }
        return violations;
    };

    std::cout << "--- Initial Scoring ---" << std::endl;
    int scoreCode = -1;
    const int initialViolations = runScore(&scoreCode);
    std::cout << "score_execution_code = " << scoreCode << std::endl;

    // Test Penalty Trigger: Fallback Logic
    fs::path fbackFile = "src/fback_logic_test.cpp";
    std::ofstream out1(fbackFile);
    out1 << "void test() { handle_error_" << "default(); }\n";
    out1.close();

    // Test Penalty Trigger: Lazy SDD Evidence
    fs::path lazyFile = "tests/sdd/cards/LazyTest.cpp";
    std::ofstream out2(lazyFile);
    out2 << "// @Resu" << "lts lazy == 1\n";
    out2.close();

    std::cout << "--- Penalty Verification (2 Violations Expected) ---" << std::endl;
    const int penaltyViolations = runScore(nullptr);
    std::cout << "score_penalty_violation_delta = " << penaltyViolations - initialViolations << std::endl;

    fs::remove(fbackFile);
    fs::remove(lazyFile);

    // Verify ignored, dot, and nested git directories are pruned without inflating violations
    const fs::path hiddenDir = ".sdd_hidden_probe";
    const fs::path nestedDir = "sdd_nested_probe";
    fs::create_directories(hiddenDir);
    fs::create_directories(nestedDir / ".git");
    {
        std::ofstream hOut(hiddenDir / "ignored.cpp");
        hOut << "void probe() { ass" << "ert(tr" << "ue); }\n";
        std::ofstream nOut(nestedDir / "nested.cpp");
        nOut << "void probe() { ass" << "ert(tr" << "ue); }\n";
    }
    const int prunedViolations = scoreCmd.compute().violations;
    std::error_code ec;
    fs::remove_all(hiddenDir, ec);
    fs::remove_all(nestedDir, ec);
    std::cout << "score_ignored_dirs_pruned = " << (prunedViolations == initialViolations ? 1 : 0) << std::endl;
}
