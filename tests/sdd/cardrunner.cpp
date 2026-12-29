#include "util/bypass.h"
#include <iostream>
#include <functional>
#include <utility>
#include <vector>
#include <map>
#include <string>
#include <filesystem>
#include "util/fact_utils.h"
#include "util/sandbox.h"
#include "cards/card_parts.h"
#include <algorithm>

namespace fs = std::filesystem;

void run_qtl_card();
void run_workflow_commands_card();

using Sorrel::Sdd::Util::Fact;
using Sorrel::Sdd::Util::FactReader;
using Sorrel::Sdd::Util::MeasurementRecorder;

// What each card measured.
using Measurements = std::map<std::string, std::map<std::string, std::string>>;

// Which facts a run checks: all of them, those of the cards that ran, or only those that the
// part that ran measured. A malformed fact of a card that is checked always fails.
enum class Scope { All, CardsRun, Measured };

// A fact file is owned by the same-named card. Every Results entry must be measured by
// that card; a result from another card cannot accidentally satisfy the specification.
int checkFacts(const std::vector<Fact>& facts, const Measurements& measured, Scope scope, int missingFiles) {
    int checked = 0;
    int mismatched = missingFiles;
    std::cout << "--- Fact Check ---" << std::endl;
    for (const auto& fact : facts) {
        const std::string owner = fs::path(fact.file).stem().string();
        const auto card = measured.find(owner);
        if (scope != Scope::All && card == measured.end()) continue;
        if (fact.key.empty()) {
            ++mismatched;
            std::cout << "FACT_INVALID [" << owner << "] " << fact.line << " (" << fact.file << ")" << std::endl;
            continue;
        }
        std::string observed;
        bool found = false;
        if (card != measured.end()) {
            const auto value = card->second.find(fact.key);
            if (value != card->second.end()) {
                observed = value->second;
                found = true;
            }
        }
        if (!found) {
            // A part measures only some of its card's facts.
            if (scope == Scope::Measured) continue;
            ++mismatched;
            std::cout << "FACT_NOT_MEASURED [" << owner << "] " << fact.key << " (" << fact.file << ")" << std::endl;
            continue;
        }
        ++checked;
        if (!Sorrel::Sdd::Util::holds(fact, observed)) {
            ++mismatched;
            std::cout << "FACT_MISMATCH [" << owner << "] " << fact.key << ": expected " << fact.comparison << " " << fact.value
                      << ", measured " << observed << " (" << fact.file << ")" << std::endl;
        }
    }
    std::cout << "sdd_facts_checked = " << checked << std::endl;
    std::cout << "sdd_facts_mismatched = " << mismatched << std::endl;
    return mismatched;
}

int main(int argc, char** argv) {
    const std::string factsDir = "tests/sdd/facts/";
    if (argc < 2 && !fs::is_directory(factsDir)) {
        std::cerr << "No facts found in " << factsDir << ". Run this from the root of the repository." << std::endl;
        return 2;
    }
    const Sorrel::Sdd::Util::Sandbox sandbox;
    std::map<std::string, std::string> facts;
    for (const char* name : {"workflow_commands", "enhancements", "glia_audit", "qtl"}) {
        const auto more = Sorrel::Sdd::Util::FactReader::readFacts(factsDir + name + ".fact");
        facts.insert(more.begin(), more.end());
    }

    // Each card's specification is its same-named fact file. A card without one can't be
    // checked, which fails a run of the whole suite.
    const std::vector<std::string> cardNames = {"enhancements", "glia_audit", "qtl", "workflow_commands"};
    std::vector<Fact> expected;
    std::vector<std::string> withoutFacts;
    for (const auto& name : cardNames) {
        const auto more = FactReader::readAll(factsDir + name + ".fact");
        if (more.empty()) withoutFacts.push_back(name);
        expected.insert(expected.end(), more.begin(), more.end());
    }
    Measurements measured;

    // Review this repository's exceptions before any card runs. An exception without
    // a reason isn't accepted, so nothing runs until it is corrected.
    const auto bypass = glia::util::Bypass::load();
    {
        MeasurementRecorder recorder(std::cout);
        std::cout << "--- Bypass Review ---" << std::endl;
        std::cout << "bypass_entries = " << bypass.entries().size() << std::endl;
        std::cout << "bypass_invalid_entries = " << bypass.invalid().size() << std::endl;
        // They are the glia_audit card's, and checked when it runs.
        if (argc < 2 || std::string(argv[1]) == "glia_audit") measured["glia_audit"] = recorder.measurements;
    }
    if (!bypass.invalid().empty()) {
        for (const auto& problem : bypass.invalid()) std::cerr << "Invalid bypass: " << problem << std::endl;
        std::cerr << "Fix " << bypass.path() << " before running the SDD tests." << std::endl;
        return 2;
    }

    // The cards, each as its parts. A card and any of its parts can be run, and bypassed, by name.
    const std::vector<std::pair<std::string, std::vector<CardPart>>> cards = {
        {"enhancements", enhancements_parts(facts)},
        {"glia_audit", glia_audit_parts()},
        {"qtl", {{"qtl", [] { run_qtl_card(); }}}},
        {"workflow_commands", {{"workflow_commands", [] { run_workflow_commands_card(); }}}},
    };

    auto runPart = [&](const std::string& card, const CardPart& part) {
        const auto* entry = bypass.cardEntry(part.name);
        if (!entry) entry = bypass.cardEntry(card);
        if (entry) {
            std::cout << "BYPASSED_CARD [" << part.name << "]: " << entry->reason << std::endl;
            measured[card];  // it ran, so its facts are checked and reported unmeasured
            return;
        }
        MeasurementRecorder recorder(std::cout);
        part.run();
        auto& values = measured[card];
        values.insert(recorder.measurements.begin(), recorder.measurements.end());
    };

    if (argc < 2) {
        if (expected.empty()) {
            std::cerr << "No facts found in " << factsDir << ". Run this from the root of the repository." << std::endl;
            return 2;
        }
        for (const auto& [card, parts] : cards) {
            for (const auto& part : parts) runPart(card, part);
        }
        for (const auto& name : withoutFacts) {
            std::cout << "FACTS_MISSING [" << name << "] " << factsDir << name << ".fact" << std::endl;
        }
        return checkFacts(expected, measured, Scope::All, static_cast<int>(withoutFacts.size())) == 0 ? 0 : 1;
    }

    const std::string wanted = argv[1];
    for (const auto& [card, parts] : cards) {
        if (card == wanted) {
            for (const auto& part : parts) runPart(card, part);
            return checkFacts(expected, measured, Scope::CardsRun, 0) == 0 ? 0 : 1;
        }
        for (const auto& part : parts) {
            if (part.name != wanted) continue;
            runPart(card, part);
            return checkFacts(expected, measured, Scope::Measured, 0) == 0 ? 0 : 1;
        }
    }
    std::cerr << "Unknown logical card: " << wanted << std::endl;
    return 1;
}
