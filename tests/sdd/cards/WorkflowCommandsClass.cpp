#include "WorkflowCommandsClass.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include "app/glia_workflow_cmds.h"

namespace fs = std::filesystem;
using namespace glia::app;

namespace glia::test {

namespace {
std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}
int code(const glia::core::CommandResult& r) { return static_cast<int>(r.code); }
}

void workflow_commands_verification() {
    const char* previous = std::getenv("GLIA_HOME");
    std::string saved = previous ? previous : "";
    fs::path home = fs::temp_directory_path() / "glia_sdd_workflow_home";
    fs::remove_all(home);
    setenv("GLIA_HOME", home.c_str(), 1);

    // Workflow: creation from the SDLC template
    WorkflowCommand wf;
    std::istringstream noInput("");
    std::ostringstream sink;
    wf.setStreams(&noInput, &sink);
    std::cout << "workflow_status_code = " << code(wf.execute({"workflow"})) << std::endl;
    std::string md = slurp(GliaPaths::workflowFile());
    int headings = 0;
    for (const char* h : {"# requirements", "# design", "# development", "# test", "# maintenance"})
        headings += md.find(h) != std::string::npos ? 1 : 0;
    std::cout << "workflow_dir_created = " << fs::is_directory(GliaPaths::workflowDir()) << std::endl;
    std::cout << "workflow_sdlc_headings = " << headings << std::endl;
    std::cout << "workflow_cpp_template = " << (md.find("C++") != std::string::npos) << std::endl;

    // edit / delete / add / update
    wf.execute({"workflow", "edit", "dev2", "Add XML parser."});
    auto doc = WorkflowStore().load();
    std::cout << "workflow_edit_dev2 = " << (doc.sections[2].tasks[1].text == "Add XML parser.") << std::endl;
    size_t reqBefore = doc.sections[0].tasks.size();
    wf.execute({"workflow", "delete", "req1"});
    std::cout << "workflow_delete_req1 = " << (WorkflowStore().load().sections[0].tasks.size() == reqBefore - 1) << std::endl;
    wf.execute({"workflow", "add", "des", "Create a UML chart."});
    std::cout << "workflow_add_des = " << (WorkflowStore().load().sections[1].tasks.back().text == "Create a UML chart.") << std::endl;
    wf.execute({"workflow", "update", "dev1", "*"});
    std::cout << "workflow_update_marks_done = "
              << (slurp(GliaPaths::workflowFile()).find("* Set up the CMake project") != std::string::npos) << std::endl;

    // Completing everything prompts for archival
    int total = WorkflowStore().load().totalTasks();
    std::string answers;
    for (int i = 0; i < total; ++i) answers += "*\n";
    answers += "y\n";
    std::istringstream updIn(answers);
    std::ostringstream updOut;
    wf.setStreams(&updIn, &updOut);
    wf.execute({"workflow", "update"});
    std::cout << "workflow_archive_prompted = " << (updOut.str().find("Archive this workflow?") != std::string::npos) << std::endl;
    std::cout << "workflow_archive_dated_dir = "
              << fs::exists(fs::path(GliaPaths::archiveDir()) / (Archiver::today() + "-1") / "workflow.md") << std::endl;

    // Taskbox
    fs::path a = home / "one" / "out.txt", b = home / "two" / "out.txt";
    fs::create_directories(a.parent_path()); fs::create_directories(b.parent_path());
    std::ofstream(a) << "first\nshared keyword\nterm1 term2\n";
    std::ofstream(b) << "first\nsecond\n";
    TaskboxCommand tb;
    std::ostringstream tbOut;
    tb.setOutput(&tbOut);
    tb.setWidth(80);
    tb.execute({"taskbox", "store", "*1", a.string()});
    tb.execute({"taskbox", "store", "*2", b.string()});
    std::cout << "taskbox_env_written = "
              << (slurp(GliaPaths::taskboxFile()).find("*1 \"" + a.string() + "\"") != std::string::npos) << std::endl;
    auto cmp = tb.execute({"taskbox", "compare"});
    std::cout << "taskbox_compare_code = " << code(cmp) << std::endl;
    std::cout << "taskbox_compare_detects_diff = " << (cmp.userMessage.find("0 difference") != 0) << std::endl;
    tbOut.str("");
    tb.execute({"taskbox", "search", "keyword"});
    std::cout << "taskbox_search_zero_results_side = " << (tbOut.str().find("0 results") != std::string::npos) << std::endl;
    tbOut.str("");
    tb.execute({"taskbox", "context", "keyword"});
    std::cout << "taskbox_context_shows_neighbours = " << (tbOut.str().find("1- first") != std::string::npos) << std::endl;

    // Review
    std::ofstream(GliaPaths::taskboxFile(), std::ios::app) << "review \"term1\" \"term2\" \"term3\"\n";
    ReviewCommand rv;
    std::ostringstream rvOut;
    rv.setOutput(&rvOut);
    std::cout << "review_code = " << code(rv.execute({"review"})) << std::endl;
    std::cout << "review_terms_reported = "
              << ((rvOut.str().find("\"term1\": 1 result") != std::string::npos) +
                  (rvOut.str().find("\"term2\": 1 result") != std::string::npos) +
                  (rvOut.str().find("\"term3\": 0 results") != std::string::npos)) << std::endl;

    // Clean
    CleanCommand cl;
    std::cout << "clean_code = " << code(cl.execute({"clean"})) << std::endl;
    std::cout << "clean_archived_taskbox = "
              << fs::exists(fs::path(GliaPaths::archiveDir()) / (Archiver::today() + "-2") / "taskbox.env") << std::endl;
    std::cout << "clean_reset_workflow = "
              << (fs::exists(GliaPaths::workflowFile()) && !fs::exists(GliaPaths::taskboxFile())) << std::endl;

    fs::remove_all(home);
    if (previous) setenv("GLIA_HOME", saved.c_str(), 1); else unsetenv("GLIA_HOME");
}

}
