#include "QuantaGliaClass.h"
#include <iostream>
#include "../cpp/util/fact_utils.h"
#include "../cpp/util/sandbox.h"

using namespace Sorrel::Sdd::Util;

int main() {
    if (!std::filesystem::is_regular_file("tests/sdd/facts/quanta_glia.fact")) {
        std::cerr << "Error: tests/sdd/facts/quanta_glia.fact isn't here. Run this from the root of the repository." << std::endl;
        return 1;
    }
    const Sandbox sandbox;
    auto facts = FactReader::readFacts("tests/sdd/facts/quanta_glia.fact");
    if (facts.empty()) {
        std::cerr << "Error: Could not read facts from tests/sdd/facts/quanta_glia.fact" << std::endl;
        return 1;
    }

    std::map<std::string, std::string> measured;
    {
        MeasurementRecorder recorder(std::cout);
        quanta_glia_extraction_card(facts);
        max_repos_limit_verification_card(facts);
        custom_config_verification_card(facts);
        no_target_files_verification_card(facts);
        repo_cloning_verification_card(facts);
        cache_pruning_verification_card(facts);
        measured = recorder.measurements;
    }
    return validateMeasurements("tests/sdd/facts/quanta_glia.fact", measured);
}
