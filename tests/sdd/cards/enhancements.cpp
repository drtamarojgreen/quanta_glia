#include "EnhancementsClass.h"
#include "config/config.h"
#include <filesystem>
#include <fstream>
#include <iostream>

void sorrel_glia_config_serialization_card(const std::map<std::string, std::string>&) {
    const auto path = std::filesystem::temp_directory_path() / "test_config_emp.txt";
    std::ofstream out(path);
    out << "knowledge_base = /tmp/kb\nmax_repos = 50\nlog_level = DEBUG\n";
    out.close();
    glia::config::Config config;
    config.load(path.string());
    std::cout << "config_xml_max_repos = " << config.maxRepos << std::endl;
    std::cout << "config_xml_kb = " << config.knowledgeBase << std::endl;
    std::cout << "config_xml_log_level = " << config.logLevel << std::endl;
    std::filesystem::remove(path);
}

void run_enhancements_card(const std::map<std::string, std::string>& facts) {
    sorrel_glia_config_serialization_card(facts);
    reporting_enhancement_verification(facts);
    harvester_enhancement_verification(facts);
    pruner_enhancement_verification(facts);
    harvester_collision_verification(facts);
    audit_verification();
    safety_verification();
    qprocess_verification();
}
