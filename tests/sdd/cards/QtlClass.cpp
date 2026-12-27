#include "QtlClass.h"
#include <iostream>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include "app/glia_qtl_cmd.h"
#include "util/fs_utils.h"

namespace fs = std::filesystem;

namespace glia::test {

namespace {
struct Report {
    std::set<std::string> tasks;
    long violations = 0;
};

// Runs the command, and returns what it reports about the repository.
Report analyze(glia::app::QtlCommand& command, int& code) {
    std::ostringstream output;
    auto* original = std::cout.rdbuf(output.rdbuf());
    code = static_cast<int>(command.execute({"qtl"}).code);
    std::cout.rdbuf(original);

    Report report;
    const std::string text = output.str();
    std::cout << text;
    const std::regex task("\\[(TASK-[^\\]]+)\\]");
    for (std::sregex_iterator it(text.begin(), text.end(), task), end; it != end; ++it) report.tasks.insert((*it)[1]);
    const std::regex status("Status: ([0-9]+) potential violations");
    for (std::sregex_iterator it(text.begin(), text.end(), status), end; it != end; ++it) report.violations += std::stol((*it)[1]);
    return report;
}
}

void qtl_empirical_verification() {
    glia::app::QtlCommand qtlCmd;

    // Test 1: Load and Execute (Console)
    std::cout << "--- QTL Console Analysis ---" << std::endl;
    int code = -1;
    const Report before = analyze(qtlCmd, code);
    std::cout << "qtl_execution_code = " << code << std::endl;

    // Detection is active if a file with a known violation adds to what is found.
    const fs::path fixture = fs::path(glia::util::findRepoRoot()) / "qtl_sdd_fixture.cpp";
    std::ofstream(fixture) << "// TO" "DO: measure this\n";
    const Report after = analyze(qtlCmd, code);
    fs::remove(fixture);
    std::cout << "qtl_tasks_loaded = " << after.tasks.size() << std::endl;
    std::cout << "qtl_violation_detection_active = " << (after.violations > before.violations ? 1 : 0) << std::endl;

    // Test 2: File output
    std::string testFile = "qtl_sdd_test.txt";
    std::cout << "--- QTL File Output Analysis ---" << std::endl;
    auto res2 = qtlCmd.execute({"qtl", "--filename", testFile});

    if (fs::exists(testFile)) {
        std::cout << "qtl_output_file_created = 1" << std::endl;
        std::ifstream f(testFile);
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (content.find("[TASK-") != std::string::npos || content.find("No major QTL violations") != std::string::npos) {
            std::cout << "qtl_report_contains_task_id = 1" << std::endl;
        }
        f.close();
        fs::remove(testFile);
    } else {
        std::cout << "qtl_output_file_created = 0" << std::endl;
    }
}

}
