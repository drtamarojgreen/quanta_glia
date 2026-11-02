// Unit tests for the workflow, taskbox, review and clean commands.
// All filesystem state is isolated under a temporary GLIA_HOME.
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>
#include "app/glia_workflow_cmds.h"

namespace fs = std::filesystem;
using namespace glia::app;
using glia::core::ExitCode;

static fs::path g_home;

static std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}

static void writeFile(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p); f << content;
}

static void resetHome() {
    fs::remove_all(g_home);
    fs::create_directories(g_home);
}

static WorkflowDocument loadDoc() {
    return WorkflowStore().load();
}

static ExitCode runWorkflow(const std::vector<std::string>& args, const std::string& input = "",
                            std::string* output = nullptr) {
    WorkflowCommand cmd;
    std::istringstream in(input);
    std::ostringstream out;
    cmd.setStreams(&in, &out);
    auto res = cmd.execute(args);
    if (output) *output = out.str();
    return res.code;
}

void test_paths_use_glia_home() {
    assert(GliaPaths::home() == g_home.string());
    assert(GliaPaths::workflowFile() == (g_home / "workflow" / "workflow.md").string());
    assert(GliaPaths::taskboxFile() == (g_home / "workflow" / "taskbox.env").string());
    assert(GliaPaths::archiveDir() == (g_home / "archive").string());
    std::cout << "test_paths_use_glia_home passed." << std::endl;
}

void test_status_creates_default_sdlc_workflow() {
    resetHome();
    assert(!fs::exists(GliaPaths::workflowDir()));
    std::string out;
    assert(runWorkflow({"workflow"}, "", &out) == ExitCode::Success);
    assert(fs::exists(GliaPaths::workflowFile()));
    std::string md = slurp(GliaPaths::workflowFile());
    for (const char* h : {"# requirements", "# design", "# development", "# test", "# maintenance"})
        assert(md.find(h) != std::string::npos);
    assert(md.find("C++") != std::string::npos);
    assert(md.find("CMake") != std::string::npos);
    // every task line starts with '*' or '-'
    std::istringstream ss(md);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.empty() || line[0] == '#') continue;
        assert(line.rfind("- ", 0) == 0 || line.rfind("* ", 0) == 0);
    }
    assert(out.find("Progress: 0/16") != std::string::npos);
    std::cout << "test_status_creates_default_sdlc_workflow passed." << std::endl;
}

void test_parse_serialize_roundtrip() {
    auto cfg = WorkflowConfig::defaultSdlc();
    std::string text = "# requirements\n* done one\n- open one\n\n# design\n- d1\n";
    auto doc = WorkflowDocument::parseString(text, cfg);
    assert(doc.sections.size() == 2);
    assert(doc.sections[0].alias == "req");
    assert(doc.sections[0].tasks[0].done);
    assert(!doc.sections[0].tasks[1].done);
    assert(doc.serialize() == text);
    // The multiplication sign is accepted as "completed" as well.
    auto doc2 = WorkflowDocument::parseString("#development\n\xC3\x97 built\n", cfg);
    assert(doc2.sections[0].alias == "dev" && doc2.sections[0].tasks[0].done);
    assert(doc2.sections[0].tasks[0].text == "built");
    std::cout << "test_parse_serialize_roundtrip passed." << std::endl;
}

void test_reference_resolution() {
    auto doc = WorkflowDocument::fromTemplate(WorkflowConfig::defaultSdlc());
    TaskRef r;
    assert(doc.resolve("dev2", r) && r.section == 2 && r.task == 1);
    assert(doc.resolve("req1", r) && r.section == 0 && r.task == 0);
    assert(doc.resolve("des", r) && r.section == 1 && r.task == -1);
    assert(doc.resolve("main3", r) && r.section == 4 && r.task == 2);
    assert(doc.resolve("test1", r) && r.section == 3);
    assert(doc.resolve("maintenance", r) && r.section == 4);
    assert(!doc.resolve("xyz1", r));
    assert(!doc.resolve("dev0", r));
    assert(doc.refName(2, 1) == "dev2");
    std::cout << "test_reference_resolution passed." << std::endl;
}

void test_edit_replaces_line() {
    resetHome();
    assert(runWorkflow({"workflow", "edit", "dev2", "Add XML parser."}) == ExitCode::Success);
    auto doc = loadDoc();
    assert(doc.sections[2].tasks[1].text == "Add XML parser.");
    assert(slurp(GliaPaths::workflowFile()).find("- Add XML parser.") != std::string::npos);
    assert(runWorkflow({"workflow", "edit", "dev99", "x"}) == ExitCode::UsageError);
    std::cout << "test_edit_replaces_line passed." << std::endl;
}

void test_interactive_edit_scroll() {
    resetHome();
    // keep first, replace second, go back, replace first, quit.
    std::string out;
    assert(runWorkflow({"workflow", "edit"}, "\nSecond req\n:b\n:b\nFirst req\n:q\n", &out) == ExitCode::Success);
    auto doc = loadDoc();
    assert(doc.sections[0].tasks[0].text == "First req");
    assert(doc.sections[0].tasks[1].text == "Second req");
    assert(doc.sections[0].tasks[2].text.find("Identify target platforms") == 0);
    std::cout << "test_interactive_edit_scroll passed." << std::endl;
}

void test_delete_removes_line() {
    resetHome();
    auto before = loadDoc();
    std::string second = before.sections[0].tasks[1].text;
    assert(runWorkflow({"workflow", "delete", "req1"}) == ExitCode::Success);
    auto doc = loadDoc();
    assert(doc.sections[0].tasks.size() == before.sections[0].tasks.size() - 1);
    assert(doc.sections[0].tasks[0].text == second);
    assert(runWorkflow({"workflow", "delete", "req"}) == ExitCode::UsageError);
    std::cout << "test_delete_removes_line passed." << std::endl;
}

void test_add_with_text_and_prompt() {
    resetHome();
    size_t n = loadDoc().sections[1].tasks.size();
    assert(runWorkflow({"workflow", "add", "des", "Create a UML chart."}) == ExitCode::Success);
    auto doc = loadDoc();
    assert(doc.sections[1].tasks.size() == n + 1);
    assert(doc.sections[1].tasks.back().text == "Create a UML chart.");
    assert(!doc.sections[1].tasks.back().done);

    std::string out;
    assert(runWorkflow({"workflow", "add", "des"}, "Review sequence diagrams\n", &out) == ExitCode::Success);
    assert(out.find("Add design step") != std::string::npos);
    assert(loadDoc().sections[1].tasks.back().text == "Review sequence diagrams");
    assert(runWorkflow({"workflow", "add", "des"}, "") == ExitCode::UsageError);
    std::cout << "test_add_with_text_and_prompt passed." << std::endl;
}

void test_update_status() {
    resetHome();
    assert(runWorkflow({"workflow", "update", "dev1", "*"}) == ExitCode::Success);
    assert(loadDoc().sections[2].tasks[0].done);
    assert(slurp(GliaPaths::workflowFile()).find("* Set up the CMake project") != std::string::npos);
    assert(runWorkflow({"workflow", "update", "dev1", "-"}) == ExitCode::Success);
    assert(!loadDoc().sections[2].tasks[0].done);
    // interactive: mark first two, invalid input re-prompts, keep third, quit
    assert(runWorkflow({"workflow", "update"}, "*\n?\n*\n\n:q\n") == ExitCode::Success);
    auto doc = loadDoc();
    assert(doc.sections[0].tasks[0].done && doc.sections[0].tasks[1].done && !doc.sections[0].tasks[2].done);
    std::cout << "test_update_status passed." << std::endl;
}

void test_completion_prompts_archive() {
    resetHome();
    int total = loadDoc().totalTasks();
    std::string answers;
    for (int i = 0; i < total; ++i) answers += "*\n";
    std::string out;
    // decline first
    assert(runWorkflow({"workflow", "update"}, answers + "n\n", &out) == ExitCode::Success);
    assert(out.find("Archive this workflow?") != std::string::npos);
    assert(loadDoc().allComplete());
    assert(!fs::exists(GliaPaths::archiveDir()));
    // status prompts again; accept
    assert(runWorkflow({"workflow"}, "y\n", &out) == ExitCode::Success);
    fs::path archived = fs::path(GliaPaths::archiveDir()) / (Archiver::today() + "-1");
    assert(fs::exists(archived / "workflow.md"));
    assert(WorkflowDocument::parseString(slurp(archived / "workflow.md"), WorkflowConfig::defaultSdlc()).allComplete());
    assert(loadDoc().completedTasks() == 0);  // reset to template
    std::cout << "test_completion_prompts_archive passed." << std::endl;
}

void test_archive_numbering() {
    resetHome();
    std::string d = "2024-01-31";
    assert(fs::path(Archiver::nextArchivePath(d)).filename() == "2024-01-31-1");
    fs::create_directories(fs::path(GliaPaths::archiveDir()) / "2024-01-31-1");
    assert(fs::path(Archiver::nextArchivePath(d)).filename() == "2024-01-31-2");
    std::cout << "test_archive_numbering passed." << std::endl;
}

void test_configurable_stages() {
    resetHome();
    writeFile(GliaPaths::configFile(),
              "stage plan pl\nstage do\nstage check chk\nstage act\ntask plan Define the objective\n");
    std::string out;
    assert(runWorkflow({"workflow"}, "", &out) == ExitCode::Success);
    std::string md = slurp(GliaPaths::workflowFile());
    assert(md.find("# plan\n- Define the objective") != std::string::npos);
    assert(md.find("# requirements") == std::string::npos);
    assert(runWorkflow({"workflow", "add", "chk", "Measure results"}) == ExitCode::Success);
    assert(runWorkflow({"workflow", "edit", "pl1", "Define goals"}) == ExitCode::Success);
    auto doc = loadDoc();
    assert(doc.sections[2].tasks[0].text == "Measure results");
    assert(doc.sections[0].tasks[0].text == "Define goals");

    // rules.xml style metadata
    CommandMetadata meta;
    meta.lists["stages"] = {"discovery|disc", "delivery|del"};
    meta.lists["template"] = {"delivery|Ship it"};
    WorkflowConfig c = WorkflowConfig::defaultSdlc();
    c.applyMetadata(meta);
    assert(c.stages.size() == 2 && c.stages[1].alias == "del");
    assert(c.templateTasks["delivery"].front() == "Ship it");
    std::cout << "test_configurable_stages passed." << std::endl;
}

void test_taskbox_store_and_env_format() {
    resetHome();
    TaskboxCommand cmd;
    std::ostringstream out;
    cmd.setOutput(&out);
    assert(cmd.execute({"taskbox", "store", "*1", "~/1/out.txt"}).code == ExitCode::Success);
    assert(cmd.execute({"taskbox", "store", "*2", "/tmp/two.txt"}).code == ExitCode::Success);
    assert(cmd.execute({"taskbox", "store", "*1", "~/1/new.txt"}).code == ExitCode::Success);
    std::string env = slurp(GliaPaths::taskboxFile());
    assert(env == "*1 \"~/1/new.txt\"\n*2 \"/tmp/two.txt\"\n");
    auto parsed = TaskboxEnv::load();
    assert(parsed.first("*2") == "/tmp/two.txt");
    assert(TaskboxEnv::splitQuoted("review \"term one\" \"term2\" 'x'").size() == 4);
    std::cout << "test_taskbox_store_and_env_format passed." << std::endl;
}

static void setupCompareFiles() {
    resetHome();
    writeFile(g_home / "a.txt", "alpha\nkeyword here\nbeta\n");
    writeFile(g_home / "b.txt", "alpha\ngamma\nbeta\n");
    TaskboxEnv env;
    env.set("*1", {(g_home / "a.txt").string()});
    env.set("*2", {(g_home / "b.txt").string()});
    env.save();
}

void test_taskbox_compare() {
    setupCompareFiles();
    TaskboxCommand cmd;
    std::ostringstream out;
    cmd.setOutput(&out);
    auto res = cmd.execute({"taskbox", "compare"});
    assert(res.code == ExitCode::Success);
    assert(out.str().find("-     2: keyword here") != std::string::npos);
    assert(out.str().find("+     2: gamma") != std::string::npos);
    assert(res.userMessage.find("2 difference") == 0);

    // directories
    writeFile(g_home / "d1" / "same.txt", "x\n");
    writeFile(g_home / "d1" / "only1.txt", "x\n");
    writeFile(g_home / "d2" / "same.txt", "y\n");
    std::ostringstream out2;
    int diffs = Comparer::compare((g_home / "d1").string(), (g_home / "d2").string(), out2);
    assert(diffs == 2);
    assert(out2.str().find("only1.txt") != std::string::npos);
    assert(out2.str().find("Files differ: same.txt") != std::string::npos);
    std::cout << "test_taskbox_compare passed." << std::endl;
}

void test_taskbox_search_side_by_side() {
    setupCompareFiles();
    TaskboxCommand cmd;
    std::ostringstream out;
    cmd.setOutput(&out);
    cmd.setWidth(81);
    auto res = cmd.execute({"taskbox", "search", "keyword"});
    assert(res.code == ExitCode::Success);
    std::istringstream ss(out.str());
    std::string title, counts, rule, first;
    std::getline(ss, title); std::getline(ss, counts); std::getline(ss, rule); std::getline(ss, first);
    assert(title.find("a.txt") != std::string::npos && title.find("b.txt") != std::string::npos);
    assert(title.find(" | ") == 39);                // half width columns
    assert(counts.find("1 result") == 0);
    assert(counts.find("0 results") != std::string::npos);
    assert(first.find("2: keyword here") == 0);
    std::cout << "test_taskbox_search_side_by_side passed." << std::endl;
}

void test_taskbox_context() {
    resetHome();
    std::string big;
    for (int i = 1; i <= 40; ++i) big += (i == 20 ? "the keyword line" : "line " + std::to_string(i)) + "\n";
    writeFile(g_home / "big.txt", big);
    int count = 0;
    auto hits = TextSearch::search((g_home / "big.txt").string(), "keyword", 10, &count);
    assert(count == 1);
    assert(hits.size() == 21);
    assert(hits.front().line == 10 && hits.back().line == 30);
    assert(hits[10].isMatch && !hits[0].isMatch);

    TaskboxEnv env;
    env.set("*1", {(g_home / "big.txt").string()});
    env.set("*2", {(g_home / "big.txt").string()});
    env.save();
    TaskboxCommand cmd;
    std::ostringstream out;
    cmd.setOutput(&out);
    cmd.setWidth(100);
    assert(cmd.execute({"taskbox", "context", "keyword"}).code == ExitCode::Success);
    assert(out.str().find("10- line 10") != std::string::npos);
    assert(out.str().find("30- line 30") != std::string::npos);
    assert(out.str().find("31- line 31") == std::string::npos);
    std::cout << "test_taskbox_context passed." << std::endl;
}

void test_review_terms() {
    setupCompareFiles();
    std::ofstream(GliaPaths::taskboxFile(), std::ios::app) << "review \"alpha\" \"beta\" \"missing\"\n";
    ReviewCommand cmd;
    std::ostringstream out;
    cmd.setOutput(&out);
    auto res = cmd.execute({"review"});
    assert(res.code == ExitCode::Success);
    std::string s = out.str();
    assert(s.find("\"alpha\": 1 result") != std::string::npos);
    assert(s.find("\"beta\": 1 result") != std::string::npos);
    assert(s.find("\"missing\": 0 results") != std::string::npos);
    // explicit file
    std::ostringstream out2;
    cmd.setOutput(&out2);
    assert(cmd.execute({"review", (g_home / "b.txt").string()}).code == ExitCode::Success);
    assert(out2.str().find("b.txt") != std::string::npos);
    // store replaces terms
    assert(cmd.execute({"review", "store", "gamma"}).code == ExitCode::Success);
    assert(TaskboxEnv::load().get("review") == std::vector<std::string>{"gamma"});
    std::cout << "test_review_terms passed." << std::endl;
}

void test_clean_archives_and_resets() {
    resetHome();
    runWorkflow({"workflow", "add", "dev", "Unique step"});
    TaskboxEnv env; env.set("*1", {"/x"}); env.save();
    CleanCommand clean;
    auto res = clean.execute({"clean"});
    assert(res.code == ExitCode::Success);
    fs::path archived = fs::path(GliaPaths::archiveDir()) / (Archiver::today() + "-1");
    assert(fs::exists(archived / "workflow.md"));
    assert(fs::exists(archived / "taskbox.env"));
    assert(slurp(archived / "workflow.md").find("Unique step") != std::string::npos);
    assert(fs::exists(GliaPaths::workflowFile()));
    assert(!fs::exists(GliaPaths::taskboxFile()));
    assert(slurp(GliaPaths::workflowFile()).find("Unique step") == std::string::npos);
    // a second clean on the same day increments the entry
    assert(clean.execute({"clean"}).code == ExitCode::Success);
    assert(fs::exists(fs::path(GliaPaths::archiveDir()) / (Archiver::today() + "-2")));
    std::cout << "test_clean_archives_and_resets passed." << std::endl;
}

int main() {
    g_home = fs::temp_directory_path() / ("glia_unit_" + std::to_string(::getpid()));
    setenv("GLIA_HOME", g_home.c_str(), 1);
    test_paths_use_glia_home();
    test_status_creates_default_sdlc_workflow();
    test_parse_serialize_roundtrip();
    test_reference_resolution();
    test_edit_replaces_line();
    test_interactive_edit_scroll();
    test_delete_removes_line();
    test_add_with_text_and_prompt();
    test_update_status();
    test_completion_prompts_archive();
    test_archive_numbering();
    test_configurable_stages();
    test_taskbox_store_and_env_format();
    test_taskbox_compare();
    test_taskbox_search_side_by_side();
    test_taskbox_context();
    test_review_terms();
    test_clean_archives_and_resets();
    fs::remove_all(g_home);
    std::cout << "All workflow command tests passed." << std::endl;
    return 0;
}
