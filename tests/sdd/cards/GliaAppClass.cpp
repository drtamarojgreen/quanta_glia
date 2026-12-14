#include "util/bypass.h"
#include <functional>
#include <utility>
#include <vector>
#include <iostream>
#include <map>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include "util/fact_utils.h"
#include "config/config.h"
#include "report/reporter.h"
#include "harvest/harvester.h"
#include "prune/pruner.h"
#include "EnhancementsClass.h"
#include "WorkflowClass.h"
#include "WasteClass.h"
#include "RobustnessClass.h"
#include "DynamicCommandClass.h"
#include "ScoringClass.h"
#include "QtlClass.h"
#include "TuiAdvancedClass.h"
#include "WorkflowCommandsClass.h"

namespace fs = std::filesystem;

void sorrel_glia_config_serialization_card(const std::map<std::string, std::string>& facts) {
    fs::path p = fs::temp_directory_path() / "test_config_emp.txt";
    std::ofstream out(p);
    out << "knowledge_base = /tmp/kb\nmax_repos = 50\nlog_level = DEBUG\n";
    out.close();
    glia::config::Config load;
    load.load(p.string());
    std::cout << "config_xml_max_repos = " << load.maxRepos << std::endl;
    std::cout << "config_xml_kb = " << load.knowledgeBase << std::endl;
    std::cout << "config_xml_log_level = " << load.logLevel << std::endl;
    fs::remove(p);
}

using Sorrel::Sdd::Util::Fact;
using Sorrel::Sdd::Util::FactReader;
using Sorrel::Sdd::Util::MeasurementRecorder;

// What each card measured.
using Measurements = std::map<std::string, std::map<std::string, std::string>>;

// Compares the facts with the measurements, and returns how many don't hold. A card that
// ran on its own only answers for what it measures. After all of them, a fact that nothing
// measured doesn't hold either.
int checkFacts(const std::vector<Fact>& facts, const Measurements& measured, bool allCards) {
    // Commands that the other cards run print a tally of their own under this name.
    const std::map<std::string, std::string> owners = {{"bypassed_violations", "scoring"}};
    int checked = 0;
    int mismatched = 0;
    std::cout << "--- Fact Check ---" << std::endl;
    for (const auto& fact : facts) {
        const auto owner = owners.find(fact.key);
        bool found = false;
        for (const auto& [card, values] : measured) {
            const auto value = values.find(fact.key);
            if (value == values.end() || (owner != owners.end() && owner->second != card)) continue;
            found = true;
            ++checked;
            if (Sorrel::Sdd::Util::holds(fact, value->second)) continue;
            ++mismatched;
            std::cout << "FACT_MISMATCH [" << card << "] " << fact.key << ": the fact is " << fact.comparison << " " << fact.value
                      << ", measured " << value->second << " (" << fact.file << ")" << std::endl;
        }
        if (found || !allCards) continue;
        ++mismatched;
        std::cout << "FACT_NOT_MEASURED " << fact.key << " (" << fact.file << ")" << std::endl;
    }
    std::cout << "sdd_facts_checked = " << checked << std::endl;
    std::cout << "sdd_facts_mismatched = " << mismatched << std::endl;
    return mismatched;
}

int main(int argc, char** argv) {
    auto facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/environment.facts");
    auto enh_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/enhancements.facts");
    auto audit_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/glia_audit.facts");
    auto qtl_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/qtl.facts");
    auto wf_facts = Sorrel::Sdd::Util::FactReader::readFacts("tests/sdd/facts/workflow_commands.facts");
    facts.insert(wf_facts.begin(), wf_facts.end());
    facts.insert(enh_facts.begin(), enh_facts.end());
    facts.insert(audit_facts.begin(), audit_facts.end());
    facts.insert(qtl_facts.begin(), qtl_facts.end());

    // environment.facts describes the machine these cards are for, and isn't measured by them.
    std::vector<Fact> expected;
    for (const char* name : {"enhancements", "glia_audit", "qtl", "workflow_commands"}) {
        const auto more = FactReader::readAll("tests/sdd/facts/" + std::string(name) + ".facts");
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
        if (argc < 2) measured["bypass_review"] = recorder.measurements;
    }
    if (!bypass.invalid().empty()) {
        for (const auto& problem : bypass.invalid()) std::cerr << "Invalid bypass: " << problem << std::endl;
        std::cerr << "Fix " << bypass.path() << " before running the SDD tests." << std::endl;
        return 2;
    }

    const std::vector<std::pair<std::string, std::function<void()>>> cards = {
        {"config_serialization", [&] { sorrel_glia_config_serialization_card(facts); }},
        {"reporting", [&] { reporting_enhancement_verification(facts); }},
        {"harvester", [&] { harvester_enhancement_verification(facts); }},
        {"pruner", [&] { pruner_enhancement_verification(facts); }},
        {"harvester_collision", [&] { harvester_collision_verification(facts); }},
        {"audit", [] { audit_verification(); }},
        {"safety", [] { safety_verification(); }},
        {"qprocess", [] { qprocess_verification(); }},
        {"workflow", [] { workflow_verification(); }},
        {"waste", [] { waste_verification(); }},
        {"robustness", [] { robustness_verification(); }},
        {"dynamic_command", [] { dynamic_command_verification(); }},
        {"scoring", [] { scoring_verification(); }},
        {"tui", [] { tui_verification(); }},
        {"tui_advanced", [] { advanced_tui_verification(); }},
        {"qtl", [] { glia::test::qtl_empirical_verification(); }},
        {"workflow_commands", [] { glia::test::workflow_commands_verification(); }},
    };

    auto runCard = [&](const std::string& name, const std::function<void()>& card) {
        if (const auto* entry = bypass.cardEntry(name)) {
            std::cout << "BYPASSED_CARD [" << name << "]: " << entry->reason << std::endl;
            return;
        }
        MeasurementRecorder recorder(std::cout);
        card();
        measured[name] = recorder.measurements;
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
