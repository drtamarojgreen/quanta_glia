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
#include "app/tui/tui_workflows.h"
#include <algorithm>
#include <set>
#include "cli/cli.h"
#include "util/shell_utils.h"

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

// Creates a local origin with two commits; returns {path, first sha}.
static std::pair<std::string, std::string> makeOrigin(const std::string& rel) {
    fs::path origin = g_home / "origins" / rel;
    fs::create_directories(origin);
    std::string git = "git -C '" + origin.string() + "' -c user.name=t -c user.email=t@t ";
    auto sh = [](const std::string& c) { assert(std::system(c.c_str()) == 0); };
    sh("git init -q '" + origin.string() + "'");
    writeFile(origin / "f.txt", "one\n");
    sh(git + "add . && " + git + "commit -qm one");
    std::string sha = glia::util::exec((git + "rev-parse HEAD").c_str()).output;
    sha.erase(sha.find_last_not_of("\n") + 1);
    writeFile(origin / "f.txt", "two\n");
    sh(git + "commit -qam two");
    return {origin.string(), sha};
}

// Resets GLIA_HOME and works inside it, so ./workspace stays under g_home.
static void enterHome() {
    resetHome();
    fs::current_path(g_home);
}

static glia::core::CommandResult runRepo(const std::map<std::string, std::string>& options,
                                         const std::vector<std::string>& args = {"workflow"},
                                         std::string* output = nullptr) {
    WorkflowCommand cmd;
    std::istringstream in("");
    std::ostringstream out;
    cmd.setStreams(&in, &out);
    cmd.setOptions(options);
    auto res = cmd.execute(args);
    if (output) *output = out.str();
    return res;
}

void test_repo_name_from_spec() {
    assert(RepoWorkspace::nameFromSpec("https://github.com/org/quanta_ethos.git") == "quanta_ethos");
    assert(RepoWorkspace::nameFromSpec("https://github.com/org/quanta_ethos/") == "quanta_ethos");
    assert(RepoWorkspace::nameFromSpec("git@github.com:org/name.git") == "name");
    assert(RepoWorkspace::nameFromSpec("/srv/git/name") == "name");
    assert(RepoWorkspace::nameFromSpec("name") == "name");
    assert(RepoWorkspace::nameFromSpec("https://host/org/..").empty());
    assert(RepoWorkspace::nameFromSpec("/.git").empty());
    assert(RepoWorkspace::nameFromSpec("https://host/a;b").empty());
    std::cout << "test_repo_name_from_spec passed." << std::endl;
}

static std::string currentBranch(const std::string& repo) {
    std::string out = glia::util::exec(("git -C '" + (g_home / "workspace" / repo).string() +
                                        "' symbolic-ref --short HEAD 2>&1").c_str()).output;
    out.erase(out.find_last_not_of("\n") + 1);
    return out;
}

void test_repo_clones_and_creates_custom_list() {
    enterHome();
    auto [origin, sha] = makeOrigin("proj");
    std::string out;
    auto res = runRepo({{"--repo", origin}}, {"workflow"}, &out);
    assert(res.code == ExitCode::Success);
    assert(fs::exists(g_home / "workspace" / "proj" / ".git"));
    assert(slurp(g_home / "workspace" / "proj" / "f.txt") == "two\n");
    assert(out.find("(cloned)") != std::string::npos && out.find("Template: assessment") != std::string::npos);
    std::string md = slurp(GliaPaths::repoWorkflowFile("proj", "assessment"));
    assert(md.find("# survey") != std::string::npos);
    assert(md.find("proj README") != std::string::npos);
    assert(md.find('{') == std::string::npos);        // every token substituted
    assert(md.find((g_home / "workspace" / "proj").string()) != std::string::npos);
    assert(!fs::exists(GliaPaths::workflowFile()));   // the personal workflow is untouched
    assert(currentBranch("proj") != "");              // no --commit: stays on the default branch
    assert(currentBranch("proj").rfind("glia/", 0) != 0);
    std::cout << "test_repo_clones_and_creates_custom_list passed." << std::endl;
}

void test_repo_commit_pins_checkout_on_new_branch() {
    enterHome();
    auto [origin, sha] = makeOrigin("pinned");
    std::string out, shortSha = sha.substr(0, 12);
    assert(runRepo({{"--repo", origin}, {"--commit", sha}, {"--template", "feature"}}, {"workflow"}, &out).code == ExitCode::Success);
    assert(slurp(g_home / "workspace" / "pinned" / "f.txt") == "one\n");
    assert(currentBranch("pinned") == "glia/feature-" + shortSha);
    assert(out.find("Branch: glia/feature-" + shortSha) != std::string::npos);
    std::string md = slurp(GliaPaths::repoWorkflowFile("pinned", "feature"));
    assert(md.find("at " + shortSha) != std::string::npos);
    assert(md.find("on glia/feature-" + shortSha) != std::string::npos);

    // Re-running switches back to the branch without losing work committed on it.
    fs::path clone = g_home / "workspace" / "pinned";
    writeFile(clone / "f.txt", "work\n");
    std::string git = "git -C '" + clone.string() + "' -c user.name=t -c user.email=t@t ";
    assert(std::system((git + "commit -qam work").c_str()) == 0);
    assert(std::system((git + "checkout -q --detach").c_str()) == 0);
    assert(runRepo({{"--repo", origin}, {"--commit", sha}, {"--template", "feature"}}).code == ExitCode::Success);
    assert(currentBranch("pinned") == "glia/feature-" + shortSha);
    assert(slurp(clone / "f.txt") == "work\n");

    // An unknown commit is an error and creates no list or branch.
    auto [origin2, sha2] = makeOrigin("bad");
    auto res = runRepo({{"--repo", origin2}, {"--commit", "0123456789abcdef0123456789abcdef01234567"}});
    assert(res.code != ExitCode::Success);
    assert(RepoTemplates::listsFor("bad").empty());
    assert(currentBranch("bad").rfind("glia/", 0) != 0);
    std::cout << "test_repo_commit_pins_checkout_on_new_branch passed." << std::endl;
}

void test_builtin_templates_each_create_their_own_list() {
    enterHome();
    auto [origin, sha] = makeOrigin("multi");
    const std::vector<std::pair<std::string, std::string>> expected = {
        {"assessment", "# analysis"}, {"feature", "# release"}, {"testing", "# coverage"}, {"merge", "# integration"}};
    for (const auto& [name, heading] : expected) {
        assert(runRepo({{"--repo", origin}, {"--template", name}}).code == ExitCode::Success);
        std::string md = slurp(GliaPaths::repoWorkflowFile("multi", name));
        assert(md.find(heading) != std::string::npos);
        assert(md.find('{') == std::string::npos);
    }
    assert(RepoTemplates::listsFor("multi").size() == 4);

    // Template aliases resolve, and the lists stay independent.
    assert(runRepo({{"--repo", "multi"}, {"--template", "merge"}}, {"workflow", "update", "int3", "*"}).code == ExitCode::Success);
    assert(slurp(GliaPaths::repoWorkflowFile("multi", "merge")).find("* Merge ") != std::string::npos);
    assert(slurp(GliaPaths::repoWorkflowFile("multi", "feature")).find("* ") == std::string::npos);

    // With several lists: status summarises them, anything that needs one list asks.
    std::string out;
    assert(runRepo({{"--repo", "multi"}}, {"workflow"}, &out).code == ExitCode::Success);
    assert(out.find("merge") != std::string::npos && out.find("1/9") != std::string::npos);
    assert(runRepo({{"--repo", "multi"}}, {"workflow", "update", "int1"}).code == ExitCode::UsageError);
    assert(runRepo({{"--repo", "multi"}, {"--commit", sha}}).code == ExitCode::UsageError);
    assert(currentBranch("multi").rfind("glia/", 0) != 0);
    std::cout << "test_builtin_templates_each_create_their_own_list passed." << std::endl;
}

void test_repo_rerun_keeps_progress_and_actions_apply() {
    enterHome();
    auto [origin, sha] = makeOrigin("again");
    assert(runRepo({{"--repo", origin}, {"--template", "testing"}}).code == ExitCode::Success);
    // The only list is selected without --template.
    assert(runRepo({{"--repo", "again"}}, {"workflow", "update", "base1", "*"}).code == ExitCode::Success);
    std::string out;
    assert(runRepo({{"--repo", origin}}, {"workflow"}, &out).code == ExitCode::Success);
    assert(out.find("(existing clone)") != std::string::npos && out.find("kept existing") != std::string::npos);
    std::string file = GliaPaths::repoWorkflowFile("again", "testing");
    assert(slurp(file).find("* Build again") != std::string::npos);
    // Archiving a repo list resets it from the instantiated template.
    assert(runRepo({{"--repo", "again"}}, {"workflow", "archive"}).code == ExitCode::Success);
    fs::path archived = fs::path(GliaPaths::archiveDir()) / (Archiver::today() + "-1") / "repos" / "again" / "testing.md";
    assert(slurp(archived).find("* Build again") != std::string::npos);
    std::string reset = slurp(file);
    assert(reset.find("- Build again") != std::string::npos && reset.find('{') == std::string::npos);
    std::cout << "test_repo_rerun_keeps_progress_and_actions_apply passed." << std::endl;
}

void test_repo_rejects_unusable_input() {
    enterHome();
    assert(runRepo({{"--repo", ""}}).code == ExitCode::UsageError);
    assert(runRepo({{"--commit", "abc"}}).code == ExitCode::UsageError);
    assert(runRepo({{"--template", "feature"}}).code == ExitCode::UsageError);
    auto [origin, sha] = makeOrigin("x");
    assert(runRepo({{"--repo", origin}, {"--commit", ""}}).code == ExitCode::UsageError);
    assert(runRepo({{"--repo", origin}, {"--template", ""}}).code == ExitCode::UsageError);
    assert(runRepo({{"--repo", "missing"}}).code != ExitCode::Success);
    // A bad template is caught before anything is cloned, and can't escape the directory.
    assert(runRepo({{"--repo", origin}, {"--template", "nope"}}).code == ExitCode::UsageError);
    assert(runRepo({{"--repo", origin}, {"--template", "../../evil"}}).code == ExitCode::UsageError);
    assert(!fs::exists(g_home / "workspace" / "x"));
    // Shell metacharacters in the URL reach git as data, never the shell.
    std::string marker = (g_home / "pwned").string();
    assert(runRepo({{"--repo", "/nonexistent/';touch " + marker + ";'/repo"}}).code != ExitCode::Success);
    assert(runRepo({{"--repo", "/nonexistent/$(touch " + marker + ")/repo"}}).code != ExitCode::Success);
    assert(!fs::exists(marker));
    // A leading dash can't be passed through to git as an option.
    assert(runRepo({{"--repo", origin}, {"--commit", "--upload-pack=x"}}).code != ExitCode::Success);
    // An existing clone of something else is never silently reused.
    assert(runRepo({{"--repo", origin}}).code == ExitCode::Success);
    auto [other, sha2] = makeOrigin("elsewhere/x");
    assert(runRepo({{"--repo", other}}).code != ExitCode::Success);
    // Neither is a non-repo directory, while an empty placeholder is cloned into.
    writeFile(g_home / "workspace" / "plain" / "keep.txt", "keep\n");
    auto [plain, sha3] = makeOrigin("plain");
    assert(runRepo({{"--repo", plain}}).code != ExitCode::Success);
    assert(slurp(g_home / "workspace" / "plain" / "keep.txt") == "keep\n");
    fs::create_directories(g_home / "workspace" / "hollow");
    auto [hollow, sha4] = makeOrigin("hollow");
    assert(runRepo({{"--repo", hollow}}).code == ExitCode::Success);
    assert(fs::exists(g_home / "workspace" / "hollow" / ".git"));
    std::cout << "test_repo_rejects_unusable_input passed." << std::endl;
}

void test_templates_are_configurable() {
    enterHome();
    fs::path dir = GliaPaths::templateDir();
    // A custom template, with every token.
    writeFile(dir / "audit.conf", "stage plan pl\ntask plan Plan {repo} at {commit} on {branch} in {path}\n");
    auto [origin, sha] = makeOrigin("conf");
    assert(runRepo({{"--repo", origin}, {"--commit", sha}, {"--template", "audit"}}).code == ExitCode::Success);
    std::string shortSha = sha.substr(0, 12);
    std::string md = slurp(GliaPaths::repoWorkflowFile("conf", "audit"));
    assert(md.find("- Plan conf at " + shortSha + " on glia/audit-" + shortSha + " in ") != std::string::npos);
    assert(currentBranch("conf") == "glia/audit-" + shortSha);
    // A file named after a built-in replaces it.
    writeFile(dir / "merge.conf", "stage land\ntask land Land {repo}\n");
    assert(runRepo({{"--repo", origin}, {"--template", "merge"}}).code == ExitCode::Success);
    md = slurp(GliaPaths::repoWorkflowFile("conf", "merge"));
    assert(md.find("- Land conf") != std::string::npos && md.find("# integration") == std::string::npos);
    // A template without stages is an error rather than an empty list.
    writeFile(dir / "broken.conf", "task plan Orphan\n");
    assert(runRepo({{"--repo", origin}, {"--template", "broken"}}).code == ExitCode::UsageError);
    // workflow.conf configures the personal workflow only.
    writeFile(GliaPaths::configFile(), "stage plan pl\ntask plan Personal\n");
    assert(runRepo({{"--repo", origin}, {"--template", "testing"}}).code == ExitCode::Success);
    assert(slurp(GliaPaths::repoWorkflowFile("conf", "testing")).find("Personal") == std::string::npos);
    // The listing covers built-in and custom templates.
    std::string out;
    assert(runRepo({}, {"workflow", "templates"}, &out).code == ExitCode::Success);
    for (const char* name : {"assessment", "feature", "testing", "merge", "audit"})
        assert(out.find(name) != std::string::npos);
    std::cout << "test_templates_are_configurable passed." << std::endl;
}

void test_help_and_templates_have_no_side_effects() {
    enterHome();
    assert(runRepo({}, {"workflow", "help"}).code == ExitCode::Success);
    assert(runRepo({}, {"workflow", "templates"}).code == ExitCode::Success);
    assert(!fs::exists(GliaPaths::workflowFile()));
    std::cout << "test_help_and_templates_have_no_side_effects passed." << std::endl;
}

void test_template_serialize_roundtrip() {
    const WorkflowConfig sdlc = WorkflowConfig::defaultSdlc();
    std::istringstream in(sdlc.serialize());
    WorkflowConfig read;
    assert(read.loadFromStream(in));
    assert(read.stages.size() == sdlc.stages.size());
    for (size_t i = 0; i < sdlc.stages.size(); ++i) {
        assert(read.stages[i].name == sdlc.stages[i].name && read.stages[i].alias == sdlc.stages[i].alias);
    }
    assert(read.templateTasks == sdlc.templateTasks);
    WorkflowConfig bad = sdlc;
    bad.stages.push_back({"Two Words", "tw"});
    assert(!bad.problem().empty() && sdlc.problem().empty());
    std::cout << "test_template_serialize_roundtrip passed." << std::endl;
}

void test_template_editor_saves_and_restores() {
    enterHome();
    WorkflowTemplates templates;
    assert(templates.names().front() == WorkflowTemplates::kMain);
    for (const char* name : {"assessment", "feature", "testing", "merge"}) {
        assert(std::find(templates.names().begin(), templates.names().end(), name) != templates.names().end());
    }
    // Changing a built-in template saves a file that replaces it.
    assert(templates.open("feature") && !RepoTemplates::hasFile("feature"));
    const int dev = templates.findStage("dev");
    assert(dev >= 0 && templates.findStage("development") == dev && templates.findStage(std::to_string(dev + 1)) == dev);
    assert(templates.setTask(dev, 0, "Implement it behind a flag on {branch}"));
    assert(RepoTemplates::hasFile("feature") && templates.origin("feature") == "built-in, changed");
    WorkflowConfig read;
    std::string error;
    assert(RepoTemplates::load("feature", read, error));
    assert(read.templateTasks["development"].front() == "Implement it behind a flag on {branch}");
    // Stages are added after the selected one, and tasks after the selected task.
    templates.select(dev, -1);
    assert(templates.addStage("review", "rev"));
    assert(templates.addTask(templates.findStage("rev"), "Ask for a review"));
    assert(RepoTemplates::load("feature", read, error));
    assert(read.stages[static_cast<size_t>(dev) + 1].name == "review");
    assert(read.templateTasks["review"] == std::vector<std::string>{"Ask for a review"});
    assert(templates.moveStage(dev + 1, -1) && templates.config().stages[static_cast<size_t>(dev)].name == "review");
    assert(templates.renameStage(dev, "peer-review", "pr"));
    assert(templates.tasksOf(dev) == std::vector<std::string>{"Ask for a review"});
    // What can't be read back isn't saved.
    const std::string before = slurp(RepoTemplates::filePath("feature"));
    assert(!templates.addStage("two words", ""));
    assert(!templates.renameStage(0, "design", "x"));  // a second "design"
    assert(!templates.addTask(0, "   "));
    assert(slurp(RepoTemplates::filePath("feature")) == before);
    // Restoring removes the file, and the built-in template is as it was.
    assert(templates.restore() && !RepoTemplates::hasFile("feature"));
    assert(templates.current() == "feature" && templates.findStage("pr") < 0);
    // Templates of one's own are made and removed.
    assert(templates.create("release-train", true) && templates.current() == "release-train");
    assert(RepoTemplates::hasFile("release-train") && templates.origin("release-train") == "custom");
    assert(!templates.create("release-train", false) && !templates.create("bad name", false) &&
           !templates.create(WorkflowTemplates::kMain, false));
    assert(templates.create("blank-one", false) && templates.config().stages.size() == 1);
    assert(templates.restore() && !RepoTemplates::hasFile("blank-one") && templates.current() == WorkflowTemplates::kMain);
    assert(templates.open("release-train") && templates.restore() && !RepoTemplates::hasFile("release-train"));
    // The main workflow is kept in workflow.conf, which glia workflow reads.
    assert(templates.open(WorkflowTemplates::kMain) && !fs::exists(GliaPaths::configFile()));
    assert(templates.addTask(0, "Agree on the scope"));
    const WorkflowConfig personal = WorkflowConfig::resolve();
    const auto& tasks = personal.templateTasks.at(personal.stages.front().name);
    assert(std::find(tasks.begin(), tasks.end(), "Agree on the scope") != tasks.end());
    assert(templates.restore() && !fs::exists(GliaPaths::configFile()));
    std::cout << "test_template_editor_saves_and_restores passed." << std::endl;
}

void test_template_tasks_are_marked_once_in_the_taskbox() {
    enterHome();
    WorkflowTemplates templates;
    assert(templates.open("feature"));
    const int dev = templates.findStage("dev");
    assert(templates.sourceOf(dev) == "workflow feature/development");
    const std::string first = templates.tasksOf(dev).front();
    std::set<std::string> inTaskbox = {WorkflowTemplates::taskboxKey(templates.sourceOf(dev), "  " + first + " ")};
    const auto rows = [&](const std::set<std::string>& there) {
        std::string all;
        for (const auto& row : templates.panel(PanelSpace{90, 40, 30, true}, Style{}, there).lines) all += row + "\n";
        return all;
    };
    const std::string none = rows({});
    const std::string some = rows(inTaskbox);
    // Each task and stage has a + that adds it, and a task in the Taskbox has a mark instead.
    const auto plus = [](const std::string& rows, const std::string& item) {
        const bool found = rows.find(workflows::kToTaskbox + item + "\x1f") != std::string::npos;  // the input, then its help
        return found;
    };
    const std::string stage = std::to_string(dev);
    assert(plus(none, stage + ":0") && plus(none, stage + ":1") && plus(none, stage));
    assert(!plus(some, stage + ":0") && plus(some, stage + ":1") && plus(some, stage));
    assert(some.find("2 tasks  1 in the Taskbox") != std::string::npos && none.find("1 in the Taskbox") == std::string::npos);
    for (const auto& task : templates.tasksOf(dev)) inTaskbox.insert(WorkflowTemplates::taskboxKey(templates.sourceOf(dev), task));
    const std::string all = rows(inTaskbox);
    assert(!plus(all, stage) && !plus(all, stage + ":1") && all.find("2 in the Taskbox") != std::string::npos);
    std::cout << "test_template_tasks_are_marked_once_in_the_taskbox passed." << std::endl;
}

void test_parser_exposes_options() {
    glia::cli::ArgumentParser p;
    const char* argv[] = {"glia", "workflow", "--repo", "url", "--commit=abc", "update", "--bare"};
    p.parse(7, const_cast<char**>(argv));
    auto opts = p.getOptions();
    assert(opts.at("--repo") == "url" && opts.at("--commit") == "abc" && opts.at("--bare").empty());
    assert((p.getPositional() == std::vector<std::string>{"workflow", "update"}));
    std::cout << "test_parser_exposes_options passed." << std::endl;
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
    test_repo_name_from_spec();
    test_repo_clones_and_creates_custom_list();
    test_repo_commit_pins_checkout_on_new_branch();
    test_builtin_templates_each_create_their_own_list();
    test_repo_rerun_keeps_progress_and_actions_apply();
    test_repo_rejects_unusable_input();
    test_templates_are_configurable();
    test_help_and_templates_have_no_side_effects();
    test_template_serialize_roundtrip();
    test_template_editor_saves_and_restores();
    test_template_tasks_are_marked_once_in_the_taskbox();
    test_parser_exposes_options();
    fs::current_path(fs::temp_directory_path());
    fs::remove_all(g_home);
    std::cout << "All workflow command tests passed." << std::endl;
    return 0;
}
