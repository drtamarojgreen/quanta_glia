#include <iostream>
#include <fstream>
#include <filesystem>
#include <cstdlib>
#include <string>
#include <map>
#include "../cpp/util/fact_utils.h"
#include "../cpp/util/sandbox.h"

namespace fs = std::filesystem;
using namespace Sorrel::Sdd::Util;

// @Card: logging_setup_verification
// @Is python_available == 1
// @Results logging_setup_operational_score == 100
void logging_setup_verification_card(const std::map<std::string, std::string>& facts) {
    std::string log_file = facts.at("log_file_path");
    std::string message = facts.at("test_message");

    // We use a small python snippet to trigger the setup_logging and log a message
    std::string python_cmd = "python3 -c \"from agent_utils.logging_utils import setup_logging; import logging; setup_logging('" + log_file + "'); logging.info('" + message + "')\"";

    std::system(python_cmd.c_str());

    bool operational = 0;
    if (fs::exists(log_file)) {
        std::ifstream f(log_file);
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (content.find(message) != std::string::npos && content.find("INFO") != std::string::npos) {
            operational = 1;
        }
        f.close();
        fs::remove(log_file);
    }

    std::cout << "logging_setup_operational_score = " << (operational ? 100 : 0) << std::endl;
}

int main() {
    if (!std::filesystem::is_regular_file("tests/sdd/facts/agent_utils.fact")) {
        std::cerr << "Error: tests/sdd/facts/agent_utils.fact isn't here. Run this from the root of the repository." << std::endl;
        return 1;
    }
    const Sandbox sandbox;
    auto facts = FactReader::readFacts("tests/sdd/facts/agent_utils.fact");
    if (facts.empty()) {
        std::cerr << "Error: Could not read facts from tests/sdd/facts/agent_utils.fact" << std::endl;
        return 1;
    }
    std::map<std::string, std::string> measured;
    {
        MeasurementRecorder recorder(std::cout);
        logging_setup_verification_card(facts);
        measured = recorder.measurements;
    }
    return validateMeasurements("tests/sdd/facts/agent_utils.fact", measured);
}
