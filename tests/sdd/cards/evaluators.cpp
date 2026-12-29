#include <iostream>
#include <fstream>
#include <string>
#include <cstdlib>
#include <map>
#include "../cpp/util/fact_utils.h"
#include "../cpp/util/sandbox.h"

using namespace Sorrel::Sdd::Util;

// @Card: keyword_validator_verification
// @Is python_available == 1
// @Results keyword_validator_operational_score == 100
void keyword_validator_verification_card(const std::map<std::string, std::string>& facts) {
    std::string text = facts.at("keyword_text");
    std::string keyword = facts.at("keyword_target");

    std::string python_cmd = "python3 -c \"from scripts.app import evaluators; point = {'type': 'keyword', 'params': {'keywords': ['" + keyword + "'], 'min_count': 1}}; ok, _, _, _ = evaluators.run_evaluation_point('" + text + "', point); print(ok)\"";

    // Using popen to capture output
    FILE* pipe = popen(python_cmd.c_str(), "r");
    if (!pipe) {
        std::cout << "keyword_validator_operational_score = 0" << std::endl;
        return;
    }
    char buffer[128];
    std::string result = "";
    while (fgets(buffer, sizeof(buffer), pipe) != NULL) {
        result += buffer;
    }
    pclose(pipe);

    bool operational = (result.find("True") != std::string::npos);
    std::cout << "keyword_validator_operational_score = " << (operational ? 100 : 0) << std::endl;
}

// @Card: citation_validator_verification
// @Is python_available == 1
// @Results citation_validator_operational_score == 100
void citation_validator_verification_card(const std::map<std::string, std::string>& facts) {
    std::string text = facts.at("citation_text");
    std::string min_count = facts.at("citation_min_count");

    std::string python_cmd = "python3 -c \"from scripts.app import evaluators; point = {'type': 'citation', 'params': {'min_count': " + min_count + "}}; ok, _, _, _ = evaluators.run_evaluation_point('" + text + "', point); print(ok)\"";

    FILE* pipe = popen(python_cmd.c_str(), "r");
    if (!pipe) {
        std::cout << "citation_validator_operational_score = 0" << std::endl;
        return;
    }
    char buffer[128];
    std::string result = "";
    while (fgets(buffer, sizeof(buffer), pipe) != NULL) {
        result += buffer;
    }
    pclose(pipe);

    bool operational = (result.find("True") != std::string::npos);
    std::cout << "citation_validator_operational_score = " << (operational ? 100 : 0) << std::endl;
}

int main() {
    if (!std::filesystem::is_regular_file("tests/sdd/facts/evaluators.fact")) {
        std::cerr << "Error: tests/sdd/facts/evaluators.fact isn't here. Run this from the root of the repository." << std::endl;
        return 1;
    }
    const Sandbox sandbox;
    auto facts = FactReader::readFacts("tests/sdd/facts/evaluators.fact");
    if (facts.empty()) {
        std::cerr << "Error: Could not read facts from tests/sdd/facts/evaluators.fact" << std::endl;
        return 1;
    }

    std::map<std::string, std::string> measured;
    {
        MeasurementRecorder recorder(std::cout);
        keyword_validator_verification_card(facts);
        citation_validator_verification_card(facts);
        measured = recorder.measurements;
    }
    return validateMeasurements("tests/sdd/facts/evaluators.fact", measured);
}
