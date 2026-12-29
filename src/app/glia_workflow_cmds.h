#ifndef GLIA_APP_WORKFLOW_CMDS_H
#define GLIA_APP_WORKFLOW_CMDS_H

// Workflow, taskbox, review and clean commands.
//
//   ~/.glia/workflow/workflow.md   - staged task list ("* " done, "- " queued)
//   ~/.glia/workflow/repos/NAME/TEMPLATE.md - task list for a repository cloned with --repo
//   ~/.glia/workflow/taskbox.env   - wildcard -> path entries and review terms
//   ~/.glia/archive/YYYY-MM-DD-N/  - archived workflows
//   ~/.glia/workflow.conf          - optional stage/template configuration
//   ~/.glia/templates/NAME.conf    - custom or overriding repository templates
//
// The base directory (~/.glia) can be overridden with the GLIA_HOME
// environment variable, which the test-suites use for isolation.

#include "command.h"
#include <istream>
#include <ostream>
#include <map>
#include <string>
#include <vector>

namespace glia::app {

// ---------------------------------------------------------------- paths ---
struct GliaPaths {
    static std::string home();          // ~/.glia (or $GLIA_HOME)
    static std::string workflowDir();   // <home>/workflow
    static std::string archiveDir();    // <home>/archive
    static std::string workflowFile();  // <home>/workflow/workflow.md
    static std::string taskboxFile();   // <home>/workflow/taskbox.env
    static std::string configFile();    // <home>/workflow.conf
    static std::string templateDir();   // <home>/templates
    static std::string repoWorkflowDir(const std::string& repo); // <home>/workflow/repos/<repo>
    static std::string repoWorkflowFile(const std::string& repo, const std::string& tmpl); // .../<repo>/<tmpl>.md
    static std::string expandUser(const std::string& path);
};

// --------------------------------------------------------------- config ---
struct WorkflowStage {
    std::string name;   // heading, e.g. "development"
    std::string alias;  // short reference, e.g. "dev" (dev2 == 2nd dev task)
};

// A repository checked out under ./workspace for a per-repo task list.
struct RepoTarget {
    std::string name;    // e.g. "quanta_ethos"
    std::string path;    // absolute path of the clone
    std::string commit;  // abbreviated pinned or checked-out commit, "HEAD" if the repo has none
    std::string branch;  // branch checked out for the task list, "HEAD" if detached
    bool cloned = false; // false when an existing clone was reused
};

struct WorkflowConfig {
    std::vector<WorkflowStage> stages;
    std::map<std::string, std::vector<std::string>> templateTasks; // stage -> tasks

    // Software development life cycle with C++ application steps.
    static WorkflowConfig defaultSdlc();
    // Applies "stage <name> [alias]" / "task <stage> <text>" lines.
    // Returns true if the stream defined at least one stage.
    bool loadFromStream(std::istream& in);
    bool loadFromFile(const std::string& path);
    // Applies rules.xml lists: "stages" (name|alias) and "template" (stage|text).
    void applyMetadata(const CommandMetadata& meta);
    // Default configuration, overridden by rules.xml metadata then workflow.conf.
    static WorkflowConfig resolve(const CommandMetadata* meta = nullptr);
    // Copy with {repo}, {commit}, {branch} and {path} substituted in the task template.
    WorkflowConfig forRepo(const RepoTarget& target) const;
    // The "stage" and "task" lines that loadFromStream reads back.
    std::string serialize() const;
    // Why the stages and tasks can't be saved, or "" if they can.
    std::string problem() const;
    // A stage name or alias: one word of lower-case letters, digits, - and _.
    static bool validStageName(const std::string& name);
};

// ------------------------------------------------------------- document ---
struct WorkflowTask {
    bool done = false;
    std::string text;
};

struct WorkflowSection {
    std::string name;
    std::string alias;
    std::vector<WorkflowTask> tasks;
};

struct TaskRef {
    int section = -1;  // index into sections
    int task = -1;     // zero-based index, -1 when only a section was given
};

class WorkflowDocument {
public:
    std::vector<WorkflowSection> sections;

    static WorkflowDocument fromTemplate(const WorkflowConfig& cfg);
    static WorkflowDocument parse(std::istream& in, const WorkflowConfig& cfg);
    static WorkflowDocument parseString(const std::string& text, const WorkflowConfig& cfg);
    std::string serialize() const;

    // "dev2" -> {development, 1}; "des" -> {design, -1}. Prefixes of the
    // section name are accepted too ("develop3"). Returns false if unknown.
    bool resolve(const std::string& ref, TaskRef& out) const;
    std::string refName(int section, int task) const; // {2,1} -> "dev2"

    int totalTasks() const;
    int completedTasks() const;
    bool allComplete() const;   // true only when there is at least one task
};

// Loads (creating directory + template when missing) and saves a task list:
// workflow.md by default, or the given file.
class WorkflowStore {
public:
    explicit WorkflowStore(WorkflowConfig cfg = WorkflowConfig::resolve(), std::string file = "");
    bool ensure();                     // creates the directory + task list
    WorkflowDocument load();
    bool save(const WorkflowDocument& doc);
    const WorkflowConfig& config() const { return m_cfg; }
    const std::string& file() const { return m_file; }
private:
    WorkflowConfig m_cfg;
    std::string m_file;
};

// ----------------------------------------------------------- repository ---
struct RepoWorkspace {
    // "https://host/org/name.git" or "git@host:org/name.git" -> "name". Returns
    // "" when no name usable as a single path component can be derived.
    static std::string nameFromSpec(const std::string& spec);
    // Clones spec into ./workspace/<name> unless it is already there. When a
    // commit is given, checks out branch glia/<tmpl>-<commit>, creating it at that
    // commit if needed. A bare name selects an existing clone.
    static bool prepare(const std::string& spec, const std::string& commit, const std::string& tmpl,
                        RepoTarget& out, std::string& error);
};

// Named task-list templates: assessment, feature, testing and merge are built in;
// ~/.glia/templates/<name>.conf adds to or overrides them, in workflow.conf format.
struct RepoTemplates {
    static const char* defaultName() { return "assessment"; }
    static std::vector<std::string> names();
    static bool isBuiltin(const std::string& name);
    static bool load(const std::string& name, WorkflowConfig& out, std::string& error);
    static bool validName(const std::string& name);
    // <templateDir>/<name>.conf, which replaces a built-in template of the same name.
    static std::string filePath(const std::string& name);
    static bool hasFile(const std::string& name);
    static bool save(const std::string& name, const WorkflowConfig& cfg, std::string& error);
    // Removes the file: a built-in template is as it was again, and a custom one is gone.
    static bool removeFile(const std::string& name, std::string& error);
    // Templates with an existing task list for the repository.
    static std::vector<std::string> listsFor(const std::string& repo);
};

// -------------------------------------------------------------- archive ---
struct Archiver {
    // Next free "<archiveDir>/YYYY-MM-DD-N" for the given date (N starts at 1).
    static std::string nextArchivePath(const std::string& date = "");
    static std::string today();
    // Copies the listed entries (or the whole workflow dir when empty) into a
    // new archive directory. Returns the archive path or "" on failure.
    static std::string archiveWorkflow(const std::vector<std::string>& onlyFiles = {});
};

// -------------------------------------------------------------- taskbox ---
class TaskboxEnv {
public:
    // key -> quoted values. Wildcards hold a single value, "review" many.
    std::vector<std::pair<std::string, std::vector<std::string>>> entries;

    static TaskboxEnv load(const std::string& path = "");
    bool save(const std::string& path = "") const;
    void set(const std::string& key, const std::vector<std::string>& values);
    bool has(const std::string& key) const;
    std::vector<std::string> get(const std::string& key) const;
    std::string first(const std::string& key) const;

    // Wildcard key -> stored path (expanded); otherwise the argument itself.
    std::string resolvePath(const std::string& keyOrPath) const;
    static std::vector<std::string> splitQuoted(const std::string& line);
};

struct SearchHit {
    std::string file;    // path relative to the searched root (empty for files)
    int line = 0;        // 1-based
    std::string text;
    bool isMatch = true; // false for context lines
    bool separator = false;
};

struct TextSearch {
    // Searches a file or (recursively) a directory for a literal keyword.
    // context > 0 adds that many surrounding lines around each match.
    static std::vector<SearchHit> search(const std::string& path, const std::string& keyword,
                                         int context = 0, int* matchCount = nullptr);
    static std::vector<std::string> formatHits(const std::vector<SearchHit>& hits);
    static int terminalWidth();
    // Renders two result columns, each half of the given width.
    static void printSideBySide(std::ostream& os, const std::string& leftTitle,
                                const std::vector<std::string>& left, int leftCount,
                                const std::string& rightTitle,
                                const std::vector<std::string>& right, int rightCount,
                                int width);
};

struct Comparer {
    // Unified-style line diff of two files or a structural diff of two
    // directories. Returns number of differences found.
    static int compare(const std::string& a, const std::string& b, std::ostream& os);
};

// ------------------------------------------------------------- commands ---
class WorkflowCommand : public Command {
public:
    std::string name() const override { return "workflow"; }
    std::string description() const override { return "Track staged workflow tasks in ~/.glia/workflow/workflow.md"; }
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;

    // Streams are injectable so the interactive flows can be unit-tested.
    void setStreams(std::istream* in, std::ostream* out) { m_in = in; m_out = out; }
private:
    std::istream* m_in = nullptr;
    std::ostream* m_out = nullptr;
    std::istream& in() const;
    std::ostream& out() const;
    std::string ask(const std::string& prompt) const;
    void printStatus(const WorkflowDocument& doc, const std::string& file) const;
    void offerArchive(WorkflowStore& store, const WorkflowDocument& doc);
};

class TaskboxCommand : public Command {
public:
    std::string name() const override { return "taskbox"; }
    std::string description() const override { return "Store wildcards and compare/search files or directories"; }
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
    void setOutput(std::ostream* out) { m_out = out; }
    void setWidth(int w) { m_width = w; }
private:
    std::ostream* m_out = nullptr;
    int m_width = 0;
    std::ostream& out() const;
    glia::core::CommandResult runSearch(const std::vector<std::string>& args, int context);
};

class ReviewCommand : public Command {
public:
    std::string name() const override { return "review"; }
    std::string description() const override { return "Search the default wildcard file for stored review terms"; }
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
    void setOutput(std::ostream* out) { m_out = out; }
private:
    std::ostream* m_out = nullptr;
    std::ostream& out() const;
};

class CleanCommand : public Command {
public:
    std::string name() const override { return "clean"; }
    std::string description() const override { return "Archive the workflow directory and reset ~/.glia/workflow"; }
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
