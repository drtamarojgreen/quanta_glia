#include "DynamicCommandClass.h"
#include <iostream>
#include "app/command_loader.h"
#include "app/command_factory.h"
#include "app/about.h"
#include "util/xml_parser.h"
#include <filesystem>
#include <fstream>
#include <memory>

void dynamic_command_verification() {
    // Use a static lambda or similar to avoid capture issues with -fanalyzer
    glia::app::CommandFactory::registerCreator("AboutCommand", []() -> std::unique_ptr<glia::app::Command> {
        return std::make_unique<glia::app::AboutCommand>();
    });

    // Create a temporary rule file
    std::string testRules = "test_rules_dynamic.xml";
    std::ofstream out(testRules);
    out << "<glia_rules>\n";
    out << "  <command name=\"test-cmd\" description=\"Test description\" type=\"internal\" target=\"AboutCommand\"/>\n";
    out << "</glia_rules>\n";
    out.close();

    auto metaList = glia::app::CommandLoader::loadFromXml(testRules);
    std::cout << "dynamic_cmds_loaded = " << metaList.size() << std::endl;
    if (!metaList.empty()) {
        std::cout << "dynamic_cmd_name = " << metaList[0].name << std::endl;
        auto cmd = glia::app::CommandFactory::create(metaList[0]);
        std::cout << "dynamic_cmd_created = " << (cmd != nullptr ? 1 : 0) << std::endl;
    }

    // Verify malformed XML (missing '>' in closing tag and unclosed comment) never hangs
    const std::string badRules = "test_rules_malformed.xml";
    {
        std::ofstream bad(badRules);
        bad << "<glia_rules><command name=\"broken\"></command";
    }
    const bool truncatedSafe = (glia::util::XmlParser::parse(badRules) == nullptr);
    {
        std::ofstream bad(badRules);
        bad << "<glia_rules><!-- unclosed";
    }
    const bool commentSafe = (glia::util::XmlParser::parse(badRules) == nullptr);
    std::cout << "xml_malformed_safe = " << (truncatedSafe && commentSafe ? 1 : 0) << std::endl;

    // Verify legacy <GliaRules> schema is rejected cleanly
    const std::string legacyRules = "test_rules_legacy.xml";
    {
        std::ofstream legacy(legacyRules);
        legacy << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               << "<GliaRules><Command><Name>old</Name></Command></GliaRules>\n";
    }
    const bool legacyRejected = glia::app::CommandLoader::loadFromXml(legacyRules).empty() &&
                                glia::app::CommandLoader::loadGlobals(legacyRules).extensions.empty();
    std::cout << "xml_legacy_rejected = " << (legacyRejected ? 1 : 0) << std::endl;

    for (const std::string& tmp : {testRules, badRules, legacyRules}) {
        if (std::filesystem::exists(tmp)) {
            std::filesystem::remove(tmp);
        }
    }
}
