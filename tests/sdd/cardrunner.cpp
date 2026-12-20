#include "util/bypass.h"
#include <iostream>
#include <functional>
#include <utility>
#include <vector>
#include <map>
#include <string>
#include <filesystem>
#include "util/fact_utils.h"
#include <algorithm>

namespace fs = std::filesystem;

void run_enhancements_card(const std::map<std::string, std::string>& facts);
void run_glia_audit_card();
void run_qtl_card();
void run_workflow_commands_card();

using Sorrel::Sdd::Util::Fact;
using Sorrel::Sdd::Util::FactReader;
using Sorrel::Sdd::Util::MeasurementRecorder;

// What each card measured.
using Measurements = std::map<std::string, std::map<std::string, std::string>>;

// A fact file is owned by the same-named card. Every Results entry must be measured by
// that card; a result from another card cannot accidentally satisfy the specification.
int checkFacts(const std::vector<Fact>& facts, const Measurements& measured, bool allCards) {
    int checked = 0;
    int mismatched = 0;
    std::cout << "--- Fact Check ---" << std::endl;
    for (const auto& fact : facts) {
        const std::string owner = fs::path(fact.file).stem().string();
        const auto card = measured.find(owner);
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
            if (allCards || (card != measured.end())) {
                ++mismatched;
                std::cout << "FACT_NOT_MEASURED [" << owner << "] " << fact.key << " (" << fact.file << ")" << std::endl;
            }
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
    std::map<std::string, std::string> facts;
    auto enh_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/enhancements.fact");
    auto audit_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/glia_audit.fact");
    auto qtl_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/qtl.fact");
    auto wf_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/workflow_commands.fact");
    facts.insert(wf_facts.begin(), wf_facts.end());
    facts.insert(enh_facts.begin(), enh_facts.end());
    facts.insert(audit_facts.begin(), audit_facts.end());
    facts.insert(qtl_facts.begin(), qtl_facts.end());

    // Every specification is loaded from a same-named card/fact pair.
    std::vector<Fact> expected;
    for (const char* name : {"enhancements", "glia_audit", "qtl", "workflow_commands"}) {
        const auto more = FactReader::readAll("tests/sdd/facts/" + std::string(name) + ".fact");
        if (more.empty()) {
            std::cerr << "No valid Results facts found for card " << name << std::endl;
            return 2;
        }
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
        if (argc < 2) measured["glia_audit"] = recorder.measurements;
    }
    if (!bypass.invalid().empty()) {
        for (const auto& problem : bypass.invalid()) std::cerr << "Invalid bypass: " << problem << std::endl;
        std::cerr << "Fix " << bypass.path() << " before running the SDD tests." << std::endl;
        return 2;
    }

    const std::vector<std::pair<std::string, std::function<void()>>> cards = {
        {"enhancements", [&] { run_enhancements_card(facts); }},
        {"glia_audit", [] { run_glia_audit_card(); }},
        {"qtl", [] { run_qtl_card(); }},
        {"workflow_commands", [] { run_workflow_commands_card(); }},
    };

    auto runCard = [&](const std::string& name, const std::function<void()>& card) {
        if (const auto* entry = bypass.cardEntry(name)) {
            std::cout << "BYPASSED_CARD [" << name << "]: " << entry->reason << std::endl;
            return;
        }
        MeasurementRecorder recorder(std::cout);
        card();
        auto& values = measured[name];
        values.insert(recorder.measurements.begin(), recorder.measurements.end());
    };

    if (argc < 2) {
        if (expected.empty()) {
            std::cerr << "No facts found in tests/sdd/facts. Run this from the root of the repository." << std::endl;
            return 2;
        }
        for (const auto& [name, card] : cards) runCard(name, card);
        return checkFacts(expected, measured, true) == 0 ? 0 : 1;
    }

    const std::string cardName = argv[1];
    for (const auto& [name, card] : cards) {
        if (name == cardName) {
            runCard(name, card);
            return checkFacts(expected, measured, false) == 0 ? 0 : 1;
        }
    }
    std::cerr << "Unknown logical card: " << cardName << std::endl;
    return 1;
}
