#include <iostream>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <vector>
#include "app/command_loader.h"
#include "app/glia_score_cmds.h"
#include "util/fs_utils.h"
#include "util/xml_parser.h"

namespace fs = std::filesystem;

void test_rules_discovery() {
    std::cout << "Running test_rules_discovery..." << std::endl;
    std::string path = glia::util::findRulesXml();
    std::cout << "Found path: " << path << std::endl;
    assert(!path.empty());
    assert(fs::exists(path));
    assert(path == (fs::path(glia::util::gliaHome()) / "rules.xml").string());
    std::cout << "test_rules_discovery passed." << std::endl;
}

void test_rules_loading() {
    std::cout << "Running test_rules_loading..." << std::endl;
    std::string path = glia::util::findRulesXml();
    auto cmds = glia::app::CommandLoader::loadFromXml(path);
    assert(!cmds.empty());

    bool foundQtl = false;
    for (const auto& cmd : cmds) {
        if (cmd.name == "qtl") {
            foundQtl = true;
            break;
        }
    }
    assert(foundQtl);
    std::cout << "test_rules_loading passed." << std::endl;
}

void test_xml_parser_malformed_and_legacy() {
    std::cout << "Running test_xml_parser_malformed_and_legacy..." << std::endl;
    const fs::path dir = glia::util::createPrivateDirectory("glia_xml_test_");
    assert(!dir.empty());

    const std::vector<std::string> malformed = {
        "<glia_rules><command name=\"a\"></command",
        "<glia_rules><!-- unclosed comment",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"",
        "<glia_rules><command broken/></glia_rules>",
        "<glia_rules><command name=\"unclosed/></glia_rules>",
        "<glia_rules><command name=\"a\">",
    };
    for (size_t i = 0; i < malformed.size(); ++i) {
        const fs::path bad = dir / ("bad_" + std::to_string(i) + ".xml");
        std::ofstream out(bad);
        out << malformed[i];
        out.close();
        assert(glia::util::XmlParser::parse(bad.string()) == nullptr);
    }

    const fs::path legacy = dir / "legacy_rules.xml";
    {
        std::ofstream out(legacy);
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            << "<GliaRules><Command><Name>old-cmd</Name></Command></GliaRules>\n";
    }
    assert(glia::app::CommandLoader::loadFromXml(legacy.string()).empty());
    assert(glia::app::CommandLoader::loadGlobals(legacy.string()).extensions.empty());

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_xml_parser_malformed_and_legacy passed." << std::endl;
}

void test_score_prunes_ignored_and_nested_repos() {
    std::cout << "Running test_score_prunes_ignored_and_nested_repos..." << std::endl;
    const fs::path dir = glia::util::createPrivateDirectory("glia_score_prune_");
    assert(!dir.empty());

    const fs::path original = fs::current_path();
    fs::create_directories(dir / ".git");
    fs::create_directories(dir / "src");
    fs::create_directories(dir / "build");
    fs::create_directories(dir / "node_modules" / "pkg");
    fs::create_directories(dir / ".cache");
    fs::create_directories(dir / "workspace" / "sub");
    fs::create_directories(dir / "nested_repo" / ".git");

    auto writeFile = [](const fs::path& p, const std::string& body) {
        std::ofstream out(p);
        out << body;
    };
    writeFile(dir / "src" / "clean.cpp", "int addValues(int a, int b) {\n    int sum = a + b;\n    return sum;\n}\n");
    const std::string badCode = "void bad() { ass" "ert(tr" "ue); }\n";
    writeFile(dir / ".git" / "bad.cpp", badCode);
    writeFile(dir / "build" / "bad.cpp", badCode);
    writeFile(dir / "node_modules" / "pkg" / "bad.js", badCode);
    writeFile(dir / ".cache" / "bad.cpp", badCode);
    writeFile(dir / "workspace" / "sub" / "bad.cpp", badCode);
    writeFile(dir / "nested_repo" / "bad.cpp", badCode);

    fs::current_path(dir);
    glia::app::ScoreCommand scoreCmd;
    const auto res = scoreCmd.compute();
    fs::current_path(original);

    assert(res.violations == 0);
    assert(res.healthIndex == 1.0);

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::cout << "test_score_prunes_ignored_and_nested_repos passed." << std::endl;
}

int main() {
    test_rules_discovery();
    test_rules_loading();
    test_xml_parser_malformed_and_legacy();
    test_score_prunes_ignored_and_nested_repos();
    return 0;
}
