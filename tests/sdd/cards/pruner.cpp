#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include "../cpp/util/fact_utils.h"
#include "../cpp/util/sandbox.h"

using namespace Sorrel::Sdd::Util;
namespace fs = std::filesystem;

// Everything here runs scripts/pruner.py. None of its logic is repeated in the card, which
// could then pass while the script didn't.
namespace {
#ifdef _WIN32
const char* const kPython = "python -B ";
#else
const char* const kPython = "python3 -B ";
#endif
using Facts = std::map<std::string, std::string>;

struct Outcome {
    int status = -1;
    std::string output;
};

Outcome python(const std::string& arguments) {
    const std::string capture = "pruner_card.out";
    Outcome outcome;
    outcome.status = std::system((kPython + arguments + " > " + capture + " 2>&1").c_str());
    std::ifstream file(capture);
    outcome.output.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return outcome;
}

// A knowledge base of its own, with the configuration as docs/phase_ii_implementation.md has it.
class Fixture {
public:
    Fixture(const std::string& name, const Facts& facts) : m_root("pruner_" + name), m_facts(facts) {
        fs::create_directories(knowledge());
    }

    fs::path knowledge() const {
        const fs::path path = m_root / "kb";
        return path;
    }

    fs::path archive() const {
        const fs::path path = m_root / "kept" / "archive";
        return path;
    }

    // Of that age, with the files that it has.
    void repository(const std::string& name, int ageDays) const {
        const fs::path path = knowledge() / name;
        fs::create_directories(path);
        const auto when = fs::file_time_type::clock::now() - std::chrono::hours(24 * ageDays);
        for (const auto& inside : fs::recursive_directory_iterator(path)) fs::last_write_time(inside.path(), when);
        fs::last_write_time(path, when);
    }

    Outcome run(const std::string& options, const std::string& deleteAt, const std::string& archiveTo) const {
        const fs::path config = m_root / "config.yaml";
        std::ofstream out(config);
        out << "main:\n"
            << "  knowledge_base: \"" << knowledge().generic_string() << "\"\n"
            << "pruning:\n"
            << "  # ... existing settings ...\n"
            << "  default_strategy: \"conservative\"\n"
            << "  archive_path: \"" << archiveTo << "\"\n\n"
            << "  # Weights for the composite score calculation\n"
            << "  scoring_weights:\n"
            << "    usage: " << m_facts.at("usage_weight") << "\n"
            << "    age: " << m_facts.at("age_weight") << "\n"
            << "    redundancy: " << m_facts.at("redundancy_weight") << "\n"
            << "    ethics_risk: " << m_facts.at("ethics_risk_weight") << "\n\n"
            << "  decision_thresholds:\n"
            << "    delete: " << deleteAt << "  # Score >= this -> DELETE (if strategy is aggressive)\n"
            << "    archive: " << m_facts.at("archive_threshold") << " # Score >= this -> ARCHIVE\n"
            << "    review: " << m_facts.at("review_threshold") << "  # Score >= this -> Flag for human review\n";
        out.close();
        const Outcome outcome = python("scripts/pruner.py --config " + config.generic_string() + " " + options);
        return outcome;
    }

    Outcome run(const std::string& options = "") const {
        const Outcome outcome = run(options, m_facts.at("delete_threshold"), archive().generic_string());
        return outcome;
    }

    // With a threshold that an old repository reaches, as usage and age alone don't reach the usual one.
    Outcome runDeleting(const std::string& options = "") const {
        const Outcome outcome = run(options, m_facts.at("archive_threshold"), archive().generic_string());
        return outcome;
    }

    bool kept(const std::string& name) const {
        const bool there = fs::is_directory(knowledge() / name);
        return there;
    }

private:
    fs::path m_root;
    Facts m_facts;
};

bool says(const Outcome& outcome, const std::string& text) {
    const bool found = outcome.output.find(text) != std::string::npos;
    return found;
}

// The functions, for the redundancy and ethics scores that the command doesn't take yet.
int logicScore(const Facts& facts) {
    const auto number = [&](const std::string& key) {
        const std::string value = std::to_string(std::stod(facts.at(key)));
        return value;
    };
    std::ofstream probe("pruner_probe.py");
    probe << "from pathlib import Path\n"
          << "from datetime import datetime\n"
          << "from scripts import pruner as p\n"
          << "w = {'usage': " << number("usage_weight") << ", 'age': " << number("age_weight")
          << ", 'redundancy': " << number("redundancy_weight") << ", 'ethics_risk': " << number("ethics_risk_weight") << "}\n"
          << "t = {'delete': " << number("delete_threshold") << ", 'archive': " << number("archive_threshold")
          << ", 'review': " << number("review_threshold") << "}\n"
          << "r = p.RepoRecord('old', Path('old'), datetime.now(), 0.0, 1.0, 0.0)\n"
          << "score = p.calculate_composite_score(r, int(" << number("max_age_days") << "), w)\n"
          << "print('decision=%s score=%.4f' % (p.make_pruning_decision(score, t)[0], score))\n";
    probe.close();
    const Outcome outcome = python("pruner_probe.py");
    char expected[64];
    std::snprintf(expected, sizeof expected, "decision=DELETE score=%.4f", std::stod(facts.at("delete_threshold")));
    return outcome.status == 0 && says(outcome, expected) ? 100 : 0;
}

int decisionsMatched(const Facts& facts) {
    const int old = std::stoi(facts.at("max_age_days")) + 1;
    int matched = 0;
    {
        const Fixture f("archive", facts);
        f.repository("old", old);
        const Outcome ran = f.run();
        if (ran.status == 0 && !f.kept("old") && fs::is_directory(f.archive() / "old")) ++matched;
    }
    {
        const Fixture f("review", facts);
        f.repository("recent", 30);
        const Outcome ran = f.run();
        if (ran.status == 0 && f.kept("recent") && says(ran, "Flagged for REVIEW: recent")) ++matched;
    }
    {
        const Fixture f("conservative", facts);
        f.repository("old", old);
        const Outcome ran = f.runDeleting();
        if (ran.status == 0 && f.kept("old") && says(ran, "SKIPPED DELETE")) ++matched;
    }
    {
        const Fixture f("aggressive", facts);
        f.repository("old", old);
        const Outcome ran = f.runDeleting("--strategy aggressive");
        if (ran.status == 0 && !f.kept("old") && !fs::exists(f.archive() / "old")) ++matched;
    }
    return matched;
}

int fileDatesFollowed(const Facts& facts) {
    const int old = std::stoi(facts.at("max_age_days")) + 1;
    int followed = 0;
    {
        const Fixture f("file_rewritten", facts);
        const fs::path repository = f.knowledge() / "updated";
        fs::create_directories(repository);
        std::ofstream(repository / "README.md") << "changed today\n";
        fs::last_write_time(repository, fs::file_time_type::clock::now() - std::chrono::hours(24 * old));
        const Outcome ran = f.run();
        if (ran.status == 0 && f.kept("updated")) ++followed;
    }
    {
        const Fixture f("directory_touched", facts);
        const fs::path repository = f.knowledge() / "untouched";
        fs::create_directories(repository);
        std::ofstream(repository / "README.md") << "changed long ago\n";
        fs::last_write_time(repository / "README.md", fs::file_time_type::clock::now() - std::chrono::hours(24 * old));
        const Outcome ran = f.run();
        if (ran.status == 0 && !f.kept("untouched")) ++followed;
    }
    return followed;
}

int guardsHeld(const Facts& facts) {
    const int old = std::stoi(facts.at("max_age_days")) + 1;
    int held = 0;
    {
        const Fixture f("dry_run", facts);
        f.repository("old", old);
        const Outcome ran = f.run("--dry-run");
        if (ran.status == 0 && f.kept("old") && !fs::exists(f.archive().parent_path()) && says(ran, "Would archive old")) ++held;
    }
    {
        const Fixture f("protected", facts);
        f.repository("Critical-old", old);
        const Outcome ran = f.runDeleting("--strategy aggressive");
        if (ran.status == 0 && f.kept("Critical-old") && says(ran, "BLOCKED DELETE")) ++held;
    }
    for (const std::string manifest : {"requirements.txt", "package.json", "go.mod", "pom.xml"}) {
        const Fixture f("dependency_" + manifest.substr(0, manifest.find('.')), facts);
        f.repository("user", 0);
        std::ofstream(f.knowledge() / "user" / manifest) << "requires \"lib\"\n";
        f.repository("lib", old);
        const Outcome ran = f.runDeleting("--strategy aggressive");
        if (ran.status == 0 && f.kept("lib")) ++held;
    }
    {
        // Neither a longer name nor a repository's own name makes it a dependency.
        const Fixture f("exact_names", facts);
        f.repository("user", 0);
        std::ofstream(f.knowledge() / "user" / "requirements.txt") << "core-js==1.0\n";
        f.repository("core", old);
        std::ofstream(f.knowledge() / "core" / "package.json") << "{\"name\": \"core\"}\n";
        f.repository("core", old);
        const Outcome ran = f.run();
        if (ran.status == 0 && !f.kept("core")) ++held;
    }
    {
        const Fixture f("name_taken", facts);
        f.repository("old", old);
        fs::create_directories(f.archive() / "old");
        const Outcome ran = f.run();
        if (ran.status != 0 && f.kept("old") && !fs::exists(f.archive() / "old" / "old")) ++held;
    }
    {
        const Fixture f("archive_inside", facts);
        f.repository("archive", old);
        const Outcome ran = f.run("--strategy aggressive", facts.at("archive_threshold"), (f.knowledge() / "archive").generic_string());
        if (ran.status == 0 && f.kept("archive")) ++held;
    }
    {
        const Fixture f("not_a_number", facts);
        f.repository("old", old);
        const Outcome ran = f.run("--strategy aggressive", "often", f.archive().generic_string());
        if (ran.status != 0 && f.kept("old") && says(ran, "decision_thresholds.delete")) ++held;
    }
    return held;
}
}

// @Card: pruner_logic_verification
// @Is python_available == 1
// @Results pruner_logic_operational_score == 100
// @Results pruner_decisions_matched == 4
// @Results pruner_guards_held == 10
// @Results pruner_file_dates_followed == 2
void pruner_logic_verification_card(const Facts& facts) {
    std::cout << "pruner_logic_operational_score = " << logicScore(facts) << std::endl;
    std::cout << "pruner_decisions_matched = " << decisionsMatched(facts) << std::endl;
    std::cout << "pruner_guards_held = " << guardsHeld(facts) << std::endl;
    std::cout << "pruner_file_dates_followed = " << fileDatesFollowed(facts) << std::endl;
}

int main() {
    if (!std::filesystem::is_regular_file("tests/sdd/facts/pruner.fact")) {
        std::cerr << "Error: tests/sdd/facts/pruner.fact isn't here. Run this from the root of the repository." << std::endl;
        return 1;
    }
    const Sandbox sandbox;
    auto facts = FactReader::readFacts("tests/sdd/facts/pruner.fact");
    if (facts.empty()) {
        std::cerr << "Error: Could not read facts from tests/sdd/facts/pruner.fact" << std::endl;
        return 1;
    }
    std::map<std::string, std::string> measured;
    {
        MeasurementRecorder recorder(std::cout);
        pruner_logic_verification_card(facts);
        measured = recorder.measurements;
    }
    return validateMeasurements("tests/sdd/facts/pruner.fact", measured);
}
