# Violation Justifications

Every violation `glia score` reports on this tree, with a verdict for each. It covers 276 hits. `data/rules.xml` is unchanged. To reproduce the count, run `glia score` from the repository root on a clean tree.

Justified hits are bypassed for this repository in `data/bypass.xml`, so they no longer count towards the score. Anything not justified still counts.

A hit counts once for each occurrence and each rule list that has the rule, so three rules appear under both `restrictions` and `verify-structure`.

## Summary

| Verdict | Hits | Meaning |
|---|---|---|
| Not justified | 0 | The rule found a real problem. Fix the code |
| Partly justified | 0 | The code is needed, but could be better |
| Justified | 276 | The code is correct as written. The rule matched something it wasn't meant to |

## By rule

| Rule | Hits | Not justified | Partly | Justified |
|---|---:|---:|---:|---:|
| One-line return | 137 | 0 | 0 | 137 |
| Meaningless Assertion | 42 | 0 | 0 | 42 |
| TODO/FIXME | 36 | 0 | 0 | 36 |
| Raw Pointer Management | 24 | 0 | 0 | 24 |
| Boilerplate words | 13 | 0 | 0 | 13 |
| Magic Prototype Placeholder | 11 | 0 | 0 | 11 |
| AI phrases | 5 | 0 | 0 | 5 |
| Empty Catch Block | 4 | 0 | 0 | 4 |
| Elided code | 2 | 0 | 0 | 2 |
| Implement logic | 1 | 0 | 0 | 1 |
| Arbitrary Magic Number | 1 | 0 | 0 | 1 |

## Not justified

None.

## Partly justified

None.

## Justified: reasons

| Reason | Hits |
|---|---:|
| Test data: this scenario checks that the detectors find this pattern, so the text has to be here. | 82 |
| Normal code: a small accessor or helper with a real caller, and no logic to add. | 48 |
| Required: maps a `target` in rules.xml to a class. C++ has no reflection, so the factory needs one creator per command. | 37 |
| Required: a command's name and description, which the `Command` interface needs. | 30 |
| Detector definition: this line is the pattern text glia searches for, or describes it. | 21 |
| Ordinary English: the word is prose or a string, not a `new` or `delete` expression. | 20 |
| Test code: a helper or a small program used as test input. | 12 |
| Normal code: a branch that returns a real result. The rule matched the `{ return ...; }` block, not a stub. | 10 |
| Test or sample data, where the literal value doesn't matter. | 6 |
| Real data: `"test"` is a value this code needs, not a placeholder. | 5 |
| A real value: `todo` is an accepted status word for a task. | 2 |
| Ordinary English: the word doesn't mark unfinished code here. | 2 |
| Path text: a comment showing `.../<repo>`, not elided code. | 1 |

## Every justified hit

| Location | List | Rule | Code | Reason |
|---|---|---|---|---|
| `scripts/app/research_examples.py:43` | verify-structure | Magic Prototype Placeholder | `'{"user_id": 123, "user_name": "test"}',` | Test or sample data, where the literal value doesn't matter. |
| `scripts/app/research_examples.py:44` | verify-structure | Magic Prototype Placeholder | `'{"user_id": 123, "user_name": "test", "is_active": true}'` | Test or sample data, where the literal value doesn't matter. |
| `scripts/pruner.py:219` | restrictions | Raw Pointer Management | `logger.error(f"Failed to delete {repo_record.name}: {e}", extra=log_extra)` | Ordinary English |
| `scripts/pruner.py:219` | verify-structure | Raw Pointer Management | `logger.error(f"Failed to delete {repo_record.name}: {e}", extra=log_extra)` | Ordinary English |
| `src/app/about.h:7` | waste-scan | One-line return | `std::string name() const override { return "about"; }` | Required |
| `src/app/about.h:8` | waste-scan | One-line return | `std::string description() const override { return "Display application information"; }` | Required |
| `src/app/annotate_cmd.h:7` | waste-scan | One-line return | `std::string name() const override { return "annotate"; }` | Required |
| `src/app/annotate_cmd.h:8` | waste-scan | One-line return | `std::string description() const override { return "Generate semantic tags for records"; }` | Required |
| `src/app/audit_cmd.h:7` | waste-scan | One-line return | `std::string name() const override { return "audit"; }` | Required |
| `src/app/audit_cmd.h:8` | waste-scan | One-line return | `std::string description() const override { return "Search and display audit ledger"; }` | Required |
| `src/app/capabilities.h:7` | waste-scan | One-line return | `std::string name() const override { return "capabilities"; }` | Required |
| `src/app/capabilities.h:8` | waste-scan | One-line return | `std::string description() const override { return "List available Glia functions"; }` | Required |
| `src/app/command.h:19` | waste-scan | One-line return | `virtual std::string name() const { return m_meta.name; }` | Required |
| `src/app/command.h:20` | waste-scan | One-line return | `virtual std::string description() const { return m_meta.description; }` | Required |
| `src/app/command.h:25` | waste-scan | One-line return | `const CommandMetadata& metadata() const { return m_meta; }` | Normal code |
| `src/app/config_cmd.h:7` | waste-scan | One-line return | `std::string name() const override { return "config"; }` | Required |
| `src/app/config_cmd.h:8` | waste-scan | One-line return | `std::string description() const override { return "Manage system configuration"; }` | Required |
| `src/app/glia_git_cmds.cpp:14` | waste-scan | One-line return | `int run(const std::string& cmd) {` | Normal code |
| `src/app/glia_git_cmds.cpp:29` | waste-scan | One-line return | `std::vector<std::string> modifiedFiles() {` | Normal code |
| `src/app/glia_git_cmds.cpp:49` | waste-scan | One-line return | `int commitWithMessage(const std::string& message) {` | Normal code |
| `src/app/glia_main.cpp:43` | waste-scan | One-line return | `CommandFactory::registerCreator(target, [creator](){ return creator(); });` | Required |
| `src/app/glia_main.cpp:46` | waste-scan | One-line return | `reg("CheckoutLatestCommand", [](){ return std::make_unique<CheckoutLatestCommand>(); });` | Required |
| `src/app/glia_main.cpp:47` | waste-scan | One-line return | `reg("CommitChangesCommand", [](){ return std::make_unique<CommitChangesCommand>(); });` | Required |
| `src/app/glia_main.cpp:48` | waste-scan | One-line return | `reg("UpdateRepoCommand", [](){ return std::make_unique<UpdateRepoCommand>(); });` | Required |
| `src/app/glia_main.cpp:49` | waste-scan | One-line return | `reg("QuickCommitCommand", [](){ return std::make_unique<QuickCommitCommand>(); });` | Required |
| `src/app/glia_main.cpp:50` | waste-scan | One-line return | `reg("GliaAddCommand", [](){ return std::make_unique<GliaAddCommand>(); });` | Required |
| `src/app/glia_main.cpp:51` | waste-scan | One-line return | `reg("GliaAddAllCommand", [](){ return std::make_unique<GliaAddAllCommand>(); });` | Required |
| `src/app/glia_main.cpp:52` | waste-scan | One-line return | `reg("WorkspaceStatusCommand", [](){ return std::make_unique<WorkspaceStatusCommand>(); });` | Required |
| `src/app/glia_main.cpp:53` | waste-scan | One-line return | `reg("WorkspaceSyncCommand", [](){ return std::make_unique<WorkspaceSyncCommand>(); });` | Required |
| `src/app/glia_main.cpp:54` | waste-scan | One-line return | `reg("WorkspaceMeshCommand", [](){ return std::make_unique<WorkspaceMeshCommand>(); });` | Required |
| `src/app/glia_main.cpp:55` | waste-scan | One-line return | `reg("WasteScanCommand", [](){ return std::make_unique<WasteScanCommand>(); });` | Required |
| `src/app/glia_main.cpp:56` | waste-scan | One-line return | `reg("VerifyStructureCommand", [](){ return std::make_unique<VerifyStructureCommand>(); });` | Required |
| `src/app/glia_main.cpp:57` | waste-scan | One-line return | `reg("AuditRepetitionCommand", [](){ return std::make_unique<AuditRepetitionCommand>(); });` | Required |
| `src/app/glia_main.cpp:58` | waste-scan | One-line return | `reg("AuditCommitsCommand", [](){ return std::make_unique<AuditCommitsCommand>(); });` | Required |
| `src/app/glia_main.cpp:59` | waste-scan | One-line return | `reg("HarvestCommand", [](){ return std::make_unique<HarvestCommand>(); });` | Required |
| `src/app/glia_main.cpp:60` | waste-scan | One-line return | `reg("ReportCommand", [](){ return std::make_unique<ReportCommand>(); });` | Required |
| `src/app/glia_main.cpp:61` | waste-scan | One-line return | `reg("StatusCommand", [](){ return std::make_unique<StatusCommand>(); });` | Required |
| `src/app/glia_main.cpp:62` | waste-scan | One-line return | `reg("AuditCommand", [](){ return std::make_unique<AuditCommand>(); });` | Required |
| `src/app/glia_main.cpp:63` | waste-scan | One-line return | `reg("PruneCommand", [](){ return std::make_unique<PruneCommand>(); });` | Required |
| `src/app/glia_main.cpp:64` | waste-scan | One-line return | `reg("PruneCurrentCommand", [](){ return std::make_unique<PruneCurrentCommand>(); });` | Required |
| `src/app/glia_main.cpp:65` | waste-scan | One-line return | `reg("GliaInitCommand", [](){ return std::make_unique<GliaInitCommand>(); });` | Required |
| `src/app/glia_main.cpp:66` | waste-scan | One-line return | `reg("ConfigCommand", [](){ return std::make_unique<ConfigCommand>(); });` | Required |
| `src/app/glia_main.cpp:67` | waste-scan | One-line return | `reg("AnnotateCommand", [](){ return std::make_unique<AnnotateCommand>(); });` | Required |
| `src/app/glia_main.cpp:68` | waste-scan | One-line return | `reg("AboutCommand", [](){ return std::make_unique<AboutCommand>(); });` | Required |
| `src/app/glia_main.cpp:69` | waste-scan | One-line return | `reg("InitCommand", [](){ return std::make_unique<InitCommand>(); });` | Required |
| `src/app/glia_main.cpp:70` | waste-scan | One-line return | `reg("CapabilitiesCommand", [](){ return std::make_unique<CapabilitiesCommand>(); });` | Required |
| `src/app/glia_main.cpp:71` | waste-scan | One-line return | `reg("GenomeCommand", [](){ return std::make_unique<GenomeCommand>(); });` | Required |
| `src/app/glia_main.cpp:72` | waste-scan | One-line return | `reg("DiscoverCommand", [](){ return std::make_unique<DiscoverCommand>(); });` | Required |
| `src/app/glia_main.cpp:73` | waste-scan | One-line return | `reg("GateCheckCommand", [](){ return std::make_unique<GateCheckCommand>(); });` | Required |
| `src/app/glia_main.cpp:74` | waste-scan | One-line return | `reg("RestrictionsCommand", [](){ return std::make_unique<RestrictionsCommand>(); });` | Required |
| `src/app/glia_main.cpp:75` | waste-scan | One-line return | `reg("ScoreCommand", [](){ return std::make_unique<ScoreCommand>(); });` | Required |
| `src/app/glia_main.cpp:76` | waste-scan | One-line return | `reg("QtlCommand", [](){ return std::make_unique<QtlCommand>(); });` | Required |
| `src/app/glia_main.cpp:77` | waste-scan | One-line return | `reg("WorkflowCommand", [](){ return std::make_unique<WorkflowCommand>(); });` | Required |
| `src/app/glia_main.cpp:78` | waste-scan | One-line return | `reg("TaskboxCommand", [](){ return std::make_unique<TaskboxCommand>(); });` | Required |
| `src/app/glia_main.cpp:79` | waste-scan | One-line return | `reg("ReviewCommand", [](){ return std::make_unique<ReviewCommand>(); });` | Required |
| `src/app/glia_main.cpp:80` | waste-scan | One-line return | `reg("CleanCommand", [](){ return std::make_unique<CleanCommand>(); });` | Required |
| `src/app/glia_qtl_cmd.cpp:48` | waste-scan | One-line return | `} else {` | Normal code |
| `src/app/glia_qtl_cmd.cpp:95` | waste-scan | TODO/FIXME | `{"TODO comments", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:95` | waste-scan | TODO/FIXME | `{"TODO comments", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:95` | waste-scan | TODO/FIXME | `{"TODO comments", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:97` | restrictions | Meaningless Assertion | `{"assert(true)", std::regex("assert\\s*\\(\\s*(true\|1\|!false\|!!true)\\s*\\)")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:97` | verify-structure | Meaningless Assertion | `{"assert(true)", std::regex("assert\\s*\\(\\s*(true\|1\|!false\|!!true)\\s*\\)")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:103` | waste-scan | TODO/FIXME | `{"TODO\|FIXME", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:103` | waste-scan | TODO/FIXME | `{"TODO\|FIXME", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:103` | waste-scan | TODO/FIXME | `{"TODO\|FIXME", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:103` | waste-scan | TODO/FIXME | `{"TODO\|FIXME", std::regex("TODO\|FIXME")},` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:106` | waste-scan | Boilerplate words | `{"boilerplate\|skeletal\|placeholder\|stub", std::regex("boilerplate\|skeletal\|placeholde` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:107` | waste-scan | AI phrases | `{"as an AI language model\|certainly, I can help", std::regex("as an AI language model\|ce` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:107` | waste-scan | AI phrases | `{"as an AI language model\|certainly, I can help", std::regex("as an AI language model\|ce` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:107` | waste-scan | AI phrases | `{"as an AI language model\|certainly, I can help", std::regex("as an AI language model\|ce` | Detector definition |
| `src/app/glia_qtl_cmd.cpp:107` | waste-scan | AI phrases | `{"as an AI language model\|certainly, I can help", std::regex("as an AI language model\|ce` | Detector definition |
| `src/app/glia_workflow_cmds.cpp:38` | waste-scan | One-line return | `std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c)` | Normal code |
| `src/app/glia_workflow_cmds.cpp:113` | waste-scan | One-line return | `std::string resultLabel(int n) { return std::to_string(n) + (n == 1 ? " result" : " result` | Normal code |
| `src/app/glia_workflow_cmds.cpp:115` | waste-scan | One-line return | `std::string relativeToWorkflowDir(const std::string& file) {` | Normal code |
| `src/app/glia_workflow_cmds.cpp:130` | waste-scan | One-line return | `std::string GliaPaths::home() { return glia::util::gliaHome(); }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:131` | waste-scan | One-line return | `std::string GliaPaths::workflowDir() { return (fs::path(home()) / "workflow").string(); }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:132` | waste-scan | One-line return | `std::string GliaPaths::archiveDir() { return (fs::path(home()) / "archive").string(); }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:133` | waste-scan | One-line return | `std::string GliaPaths::workflowFile() { return (fs::path(workflowDir()) / "workflow.md").s` | Normal code |
| `src/app/glia_workflow_cmds.cpp:134` | waste-scan | One-line return | `std::string GliaPaths::taskboxFile() { return (fs::path(workflowDir()) / "taskbox.env").st` | Normal code |
| `src/app/glia_workflow_cmds.cpp:135` | waste-scan | One-line return | `std::string GliaPaths::configFile() { return (fs::path(home()) / "workflow.conf").string()` | Normal code |
| `src/app/glia_workflow_cmds.cpp:136` | waste-scan | One-line return | `std::string GliaPaths::templateDir() { return (fs::path(home()) / "templates").string(); }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:137` | waste-scan | One-line return | `std::string GliaPaths::repoWorkflowDir(const std::string& repo) {` | Normal code |
| `src/app/glia_workflow_cmds.cpp:140` | waste-scan | One-line return | `std::string GliaPaths::repoWorkflowFile(const std::string& repo, const std::string& tmpl) ` | Normal code |
| `src/app/glia_workflow_cmds.cpp:144` | waste-scan | One-line return | `std::string GliaPaths::expandUser(const std::string& path) { return glia::util::expandUser` | Normal code |
| `src/app/glia_workflow_cmds.cpp:150` | verify-structure | Magic Prototype Placeholder | `{"test", "test"}, {"maintenance", "main"}};` | Real data |
| `src/app/glia_workflow_cmds.cpp:150` | verify-structure | Magic Prototype Placeholder | `{"test", "test"}, {"maintenance", "main"}};` | Real data |
| `src/app/glia_workflow_cmds.cpp:164` | verify-structure | Magic Prototype Placeholder | `c.templateTasks["test"] = {` | Real data |
| `src/app/glia_workflow_cmds.cpp:347` | waste-scan | One-line return | `std::string WorkflowDocument::refName(int section, int task) const {` | Normal code |
| `src/app/glia_workflow_cmds.cpp:364` | waste-scan | One-line return | `bool WorkflowDocument::allComplete() const {` | Normal code |
| `src/app/glia_workflow_cmds.cpp:455` | waste-scan | Boilerplate words | `// Test .git directly: inside this project an empty workspace/<name> placeholder` | Ordinary English |
| `src/app/glia_workflow_cmds.cpp:561` | restrictions | Raw Pointer Management | `task implementation Fix or document the failures the new tests find` | Ordinary English |
| `src/app/glia_workflow_cmds.cpp:561` | verify-structure | Raw Pointer Management | `task implementation Fix or document the failures the new tests find` | Ordinary English |
| `src/app/glia_workflow_cmds.cpp:639` | waste-scan | One-line return | `std::vector<std::string> RepoTemplates::listsFor(const std::string& repo) {` | Normal code |
| `src/app/glia_workflow_cmds.cpp:930` | waste-scan | One-line return | `std::istream& WorkflowCommand::in() const { return m_in ? *m_in : std::cin; }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:931` | waste-scan | One-line return | `std::ostream& WorkflowCommand::out() const { return m_out ? *m_out : std::cout; }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:977` | restrictions | Raw Pointer Management | `"  glia workflow delete req1          Delete the 1st requirement\n"` | Ordinary English |
| `src/app/glia_workflow_cmds.cpp:977` | verify-structure | Raw Pointer Management | `"  glia workflow delete req1          Delete the 1st requirement\n"` | Ordinary English |
| `src/app/glia_workflow_cmds.cpp:1060` | waste-scan | One-line return | `} else if (hasCommit \|\| hasTmpl) {` | Normal code |
| `src/app/glia_workflow_cmds.cpp:1180` | waste-scan | TODO/FIXME | `else if (s == "-" \|\| s == "todo" \|\| s == "queued") task.done = false;` | A real value |
| `src/app/glia_workflow_cmds.cpp:1230` | waste-scan | One-line return | `std::ostream& TaskboxCommand::out() const { return m_out ? *m_out : std::cout; }` | Normal code |
| `src/app/glia_workflow_cmds.cpp:1304` | waste-scan | One-line return | `std::ostream& ReviewCommand::out() const { return m_out ? *m_out : std::cout; }` | Normal code |
| `src/app/glia_workflow_cmds.h:35` | waste-scan | Elided code | `static std::string repoWorkflowFile(const std::string& repo, const std::string& tmpl); // ` | Path text |
| `src/app/glia_workflow_cmds.h:116` | waste-scan | One-line return | `const WorkflowConfig& config() const { return m_cfg; }` | Normal code |
| `src/app/glia_workflow_cmds.h:117` | waste-scan | One-line return | `const std::string& file() const { return m_file; }` | Normal code |
| `src/app/glia_workflow_cmds.h:138` | waste-scan | One-line return | `static const char* defaultName() { return "assessment"; }` | Normal code |
| `src/app/glia_workflow_cmds.h:152` | restrictions | Raw Pointer Management | `// new archive directory. Returns the archive path or "" on failure.` | Ordinary English |
| `src/app/glia_workflow_cmds.h:152` | verify-structure | Raw Pointer Management | `// new archive directory. Returns the archive path or "" on failure.` | Ordinary English |
| `src/app/glia_workflow_cmds.h:206` | waste-scan | One-line return | `std::string name() const override { return "workflow"; }` | Required |
| `src/app/glia_workflow_cmds.h:207` | waste-scan | One-line return | `std::string description() const override { return "Track staged workflow tasks in ~/.glia/` | Required |
| `src/app/glia_workflow_cmds.h:224` | waste-scan | One-line return | `std::string name() const override { return "taskbox"; }` | Required |
| `src/app/glia_workflow_cmds.h:225` | waste-scan | One-line return | `std::string description() const override { return "Store wildcards and compare/search file` | Required |
| `src/app/glia_workflow_cmds.h:238` | waste-scan | One-line return | `std::string name() const override { return "review"; }` | Required |
| `src/app/glia_workflow_cmds.h:239` | waste-scan | One-line return | `std::string description() const override { return "Search the default wildcard file for st` | Required |
| `src/app/glia_workflow_cmds.h:249` | waste-scan | One-line return | `std::string name() const override { return "clean"; }` | Required |
| `src/app/glia_workflow_cmds.h:250` | waste-scan | One-line return | `std::string description() const override { return "Archive the workflow directory and rese` | Required |
| `src/app/harvest_cmd.h:7` | waste-scan | One-line return | `std::string name() const override { return "harvest"; }` | Required |
| `src/app/harvest_cmd.h:8` | waste-scan | One-line return | `std::string description() const override { return "Clone and extract information from repo` | Required |
| `src/app/init.cpp:10` | waste-scan | One-line return | `if (glia::storage::Storage::init(config.knowledgeBase, config.repoCache)) {` | Normal code |
| `src/app/init.h:7` | waste-scan | One-line return | `std::string name() const override { return "init"; }` | Required |
| `src/app/init.h:8` | waste-scan | One-line return | `std::string description() const override { return "Initialize development workspace and st` | Required |
| `src/app/prune_cmd.h:7` | waste-scan | One-line return | `std::string name() const override { return "prune"; }` | Required |
| `src/app/prune_cmd.h:8` | waste-scan | One-line return | `std::string description() const override { return "Evaluate and prune the knowledge base";` | Required |
| `src/app/report_cmd.h:7` | waste-scan | One-line return | `std::string name() const override { return "report"; }` | Required |
| `src/app/report_cmd.h:8` | waste-scan | One-line return | `std::string description() const override { return "Generate analytics report"; }` | Required |
| `src/app/status_cmd.cpp:337` | waste-scan | One-line return | `try {` | Normal code |
| `src/app/status_cmd.h:14` | waste-scan | One-line return | `std::string name() const override { return "status"; }` | Required |
| `src/app/status_cmd.h:15` | waste-scan | One-line return | `std::string description() const override { return "Show system status dashboard"; }` | Required |
| `src/app/tui/tui_core.cpp:13` | waste-scan | One-line return | `std::string UndoRedoManager::undo() {` | Normal code |
| `src/app/tui/tui_core.cpp:17` | waste-scan | One-line return | `std::string UndoRedoManager::redo() {` | Normal code |
| `src/app/tui/tui_core.h:62` | waste-scan | One-line return | `const std::deque<Toast>& history() const { return m_history; }` | Normal code |
| `src/app/tui/tui_core.h:72` | waste-scan | One-line return | `const std::vector<std::string>& getMacro() const { return m_macro; }` | Normal code |
| `src/app/tui/tui_input.cpp:23` | waste-scan | One-line return | `std::string KeyMapper::getAction(const std::string& key) const {` | Normal code |
| `src/app/tui/tui_widgets.cpp:35` | waste-scan | One-line return | `const Theme& ThemeManager::current() const {` | Normal code |
| `src/app/tui/tui_widgets.cpp:39` | waste-scan | One-line return | `std::string ThemeManager::currentName() const {` | Normal code |
| `src/cli/cli.cpp:83` | waste-scan | One-line return | `std::string ArgumentParser::getOption(const std::string& name) const { return options.coun` | Normal code |
| `src/cli/cli.cpp:84` | waste-scan | One-line return | `bool ArgumentParser::hasFlag(const std::string& name) const { return flags.count(name); }` | Normal code |
| `src/cli/cli.cpp:85` | waste-scan | One-line return | `std::vector<std::string> ArgumentParser::getPositional() const { return positional; }` | Normal code |
| `src/platform/platform.cpp:22` | waste-scan | One-line return | `bool Environment::isTerminal() {` | Normal code |
| `src/report/reporter.cpp:54` | verify-structure | Magic Prototype Placeholder | `if (fullPathLower.find("test") != std::string::npos) {` | Real data |
| `src/util/benchmark_utils.h:26` | waste-scan | One-line return | `static double get(const std::string& name) {` | Normal code |
| `src/util/bypass.h:11` | restrictions | Raw Pointer Management | `//     <bypass rule="Raw Pointer Management" file="src/a.cpp" contains="the new tests">` | Ordinary English |
| `src/util/bypass.h:11` | verify-structure | Raw Pointer Management | `//     <bypass rule="Raw Pointer Management" file="src/a.cpp" contains="the new tests">` | Ordinary English |
| `src/util/bypass.h:92` | waste-scan | One-line return | `const std::string& path() const { return m_path; }` | Normal code |
| `src/util/bypass.h:93` | waste-scan | One-line return | `const std::vector<Entry>& entries() const { return m_entries; }` | Normal code |
| `src/util/bypass.h:94` | waste-scan | One-line return | `const std::vector<std::string>& invalid() const { return m_invalid; }` | Normal code |
| `src/util/bypass.h:95` | waste-scan | One-line return | `int bypassed() const { return m_bypassed; }` | Normal code |
| `src/util/bypass.h:98` | waste-scan | One-line return | `int unused() const {` | Normal code |
| `src/util/bypass.h:113` | waste-scan | One-line return | `if (!entry.card.empty()) {` | Normal code |
| `src/util/bypass.h:118` | waste-scan | One-line return | `if (file.is_absolute() \|\| std::find(file.begin(), file.end(), fs::path("..")) != file.en` | Normal code |
| `src/util/fs_utils.h:14` | waste-scan | One-line return | `if (fs::exists(curr / "data" / "rules.xml") \|\| fs::exists(curr / ".git")) {` | Normal code |
| `src/util/fs_utils.h:49` | waste-scan | One-line return | `inline std::string findRulesXml() {` | Normal code |
| `src/util/string_utils.h:36` | waste-scan | One-line return | `stripped.erase(std::remove_if(stripped.begin(), stripped.end(), [](unsigned char ch){ retu` | Normal code |
| `src/util/string_utils.h:65` | waste-scan | One-line return | `} catch (const std::regex_error&) {` | Normal code |
| `src/util/string_utils.h:77` | waste-scan | One-line return | `} catch (const std::regex_error&) { return false; }` | Normal code |
| `src/util/xml_parser.h:17` | waste-scan | One-line return | `std::string getAttribute(const std::string& key) const {` | Normal code |
| `src/vision/analyze_lines.cpp:10` | waste-scan | One-line return | `[](char ch1, char ch2) {` | Normal code |
| `src/vision/produce_resolutions.cpp:23` | waste-scan | One-line return | `if (match.size() > 1) {` | Normal code |
| `test/test_core_modules.cpp:31` | waste-scan | One-line return | `std::string text() const { return m_out.str(); }` | Test code |
| `test/test_core_modules.cpp:40` | waste-scan | One-line return | `std::string title() const override { return "Widget Title"; }` | Test code |
| `test/test_environment.cpp:20` | waste-scan | One-line return | `const std::string mainContent = "int main(){return 0;}\n";` | Test code |
| `test/test_integration.cpp:45` | waste-scan | One-line return | `const std::string initialMainContent = "int main() { return 0; }\n";` | Test code |
| `test/test_try_alternatives.cpp:17` | waste-scan | One-line return | `const std::string mainContent = "int main(){return 0;}\n";` | Test code |
| `test/test_workflow.cpp:36` | waste-scan | One-line return | `static WorkflowDocument loadDoc() {` | Test code |
| `test/test_workflow.cpp:547` | waste-scan | Boilerplate words | `// Neither is a non-repo directory, while an empty placeholder is cloned into.` | Ordinary English |
| `tests/bdd/test_bypass_bdd.py:11` | restrictions | Meaningless Assertion | `BAD = "assert(true);\n"` | Test data |
| `tests/bdd/test_bypass_bdd.py:11` | verify-structure | Meaningless Assertion | `BAD = "assert(true);\n"` | Test data |
| `tests/bdd/test_bypass_bdd.py:69` | restrictions | Meaningless Assertion | `source(home, text="assert(true); // known\nassert(true); // new\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:69` | restrictions | Meaningless Assertion | `source(home, text="assert(true); // known\nassert(true); // new\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:69` | verify-structure | Meaningless Assertion | `source(home, text="assert(true); // known\nassert(true); // new\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:69` | verify-structure | Meaningless Assertion | `source(home, text="assert(true); // known\nassert(true); // new\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:75` | restrictions | Meaningless Assertion | `source(home, text="assert(true); // long comment\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:75` | verify-structure | Meaningless Assertion | `source(home, text="assert(true); // long comment\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:76` | restrictions | Meaningless Assertion | `bypass(home, entry(contains="assert(true);"), entry(contains="assert(true); // long commen` | Test data |
| `tests/bdd/test_bypass_bdd.py:76` | restrictions | Meaningless Assertion | `bypass(home, entry(contains="assert(true);"), entry(contains="assert(true); // long commen` | Test data |
| `tests/bdd/test_bypass_bdd.py:76` | verify-structure | Meaningless Assertion | `bypass(home, entry(contains="assert(true);"), entry(contains="assert(true); // long commen` | Test data |
| `tests/bdd/test_bypass_bdd.py:76` | verify-structure | Meaningless Assertion | `bypass(home, entry(contains="assert(true);"), entry(contains="assert(true); // long commen` | Test data |
| `tests/bdd/test_bypass_bdd.py:84` | waste-scan | TODO/FIXME | `source(home, text="// TODO later\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:85` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO", contains="later"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:87` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO\|FIXME", contains="later"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:87` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO\|FIXME", contains="later"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:92` | waste-scan | TODO/FIXME | `source(home, text='// TODO a &lt; "b"\n'.replace("&lt;", "<"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:93` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO\|FIXME", contains="a &lt; &quot;b&quot;"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:93` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO\|FIXME", contains="a &lt; &quot;b&quot;"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:156` | waste-scan | TODO/FIXME | `source(home, text="// TODO keep\n// TODO other\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:156` | waste-scan | TODO/FIXME | `source(home, text="// TODO keep\n// TODO other\n")` | Test data |
| `tests/bdd/test_bypass_bdd.py:157` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO\|FIXME", contains="keep"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:157` | waste-scan | TODO/FIXME | `bypass(home, entry(rule="TODO\|FIXME", contains="keep"))` | Test data |
| `tests/bdd/test_bypass_bdd.py:159` | waste-scan | TODO/FIXME | `assert "TODO other" in r.stdout and "TODO keep" not in r.stdout` | Test data |
| `tests/bdd/test_bypass_bdd.py:159` | waste-scan | TODO/FIXME | `assert "TODO other" in r.stdout and "TODO keep" not in r.stdout` | Test data |
| `tests/bdd/test_commands_bdd.py:275` | waste-scan | TODO/FIXME | `write_source(home, "a.cpp", "int a;\n// TODO: finish this\nint a_long_line_that_mentions_a` | Test data |
| `tests/bdd/test_commands_bdd.py:275` | waste-scan | Boilerplate words | `write_source(home, "a.cpp", "int a;\n// TODO: finish this\nint a_long_line_that_mentions_a` | Test data |
| `tests/bdd/test_commands_bdd.py:278` | waste-scan | TODO/FIXME | `assert "a.cpp" in r.stdout and "TODO: finish this" in r.stdout` | Test data |
| `tests/bdd/test_commands_bdd.py:284` | waste-scan | TODO/FIXME | `write_source(home, "notes.xyz", "TODO not a source file\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:285` | waste-scan | TODO/FIXME | `write_source(home, "build/gen.cpp", "// TODO generated\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:292` | verify-structure | Arbitrary Magic Number | `write_source(home, "bad.cpp", 'void f() {\n  try { g(); } catch (...) { }\n  assert(true);` | Test data |
| `tests/bdd/test_commands_bdd.py:292` | restrictions | Empty Catch Block | `catch (...) { }` | Test data |
| `tests/bdd/test_commands_bdd.py:292` | verify-structure | Empty Catch Block | `catch (...) { }` | Test data |
| `tests/bdd/test_commands_bdd.py:292` | restrictions | Meaningless Assertion | `write_source(home, "bad.cpp", 'void f() {\n  try { g(); } catch (...) { }\n  assert(true);` | Test data |
| `tests/bdd/test_commands_bdd.py:292` | verify-structure | Meaningless Assertion | `write_source(home, "bad.cpp", 'void f() {\n  try { g(); } catch (...) { }\n  assert(true);` | Test data |
| `tests/bdd/test_commands_bdd.py:302` | restrictions | Meaningless Assertion | `write_source(home, "skip.txt", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:302` | verify-structure | Meaningless Assertion | `write_source(home, "skip.txt", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:303` | restrictions | Meaningless Assertion | `write_source(home, "build/gen.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:303` | verify-structure | Meaningless Assertion | `write_source(home, "build/gen.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:342` | restrictions | Meaningless Assertion | `write_source(home, "ignored.txt", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:342` | verify-structure | Meaningless Assertion | `write_source(home, "ignored.txt", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:343` | restrictions | Meaningless Assertion | `write_source(home, "build/gen.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:343` | verify-structure | Meaningless Assertion | `write_source(home, "build/gen.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:347` | restrictions | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:347` | verify-structure | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:360` | restrictions | Meaningless Assertion | `write_source(home, "skip.txt", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:360` | verify-structure | Meaningless Assertion | `write_source(home, "skip.txt", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:374` | restrictions | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\n" * 40)` | Test data |
| `tests/bdd/test_commands_bdd.py:374` | verify-structure | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\n" * 40)` | Test data |
| `tests/bdd/test_commands_bdd.py:386` | restrictions | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\nassert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:386` | restrictions | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\nassert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:386` | verify-structure | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\nassert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:386` | verify-structure | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\nassert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:392` | restrictions | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:392` | verify-structure | Meaningless Assertion | `write_source(home, "bad.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:397` | waste-scan | TODO/FIXME | `write_source(home, "bad.cpp", "// TODO one\n// TODO two\n// TODO three\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:397` | waste-scan | TODO/FIXME | `write_source(home, "bad.cpp", "// TODO one\n// TODO two\n// TODO three\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:397` | waste-scan | TODO/FIXME | `write_source(home, "bad.cpp", "// TODO one\n// TODO two\n// TODO three\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:401` | waste-scan | TODO/FIXME | `@pytest.mark.parametrize("text", ["// TODO later\n", "// FIXME later\n", "// boilerplate\n` | Test data |
| `tests/bdd/test_commands_bdd.py:401` | waste-scan | TODO/FIXME | `@pytest.mark.parametrize("text", ["// TODO later\n", "// FIXME later\n", "// boilerplate\n` | Test data |
| `tests/bdd/test_commands_bdd.py:401` | waste-scan | Boilerplate words | `@pytest.mark.parametrize("text", ["// TODO later\n", "// FIXME later\n", "// boilerplate\n` | Test data |
| `tests/bdd/test_commands_bdd.py:401` | waste-scan | Boilerplate words | `@pytest.mark.parametrize("text", ["// TODO later\n", "// FIXME later\n", "// boilerplate\n` | Test data |
| `tests/bdd/test_commands_bdd.py:402` | waste-scan | Implement logic | `"// Implement the logic\n", "// Your logic here\n", "// as an AI language model\n"])` | Test data |
| `tests/bdd/test_commands_bdd.py:402` | waste-scan | AI phrases | `"// Implement the logic\n", "// Your logic here\n", "// as an AI language model\n"])` | Test data |
| `tests/bdd/test_commands_bdd.py:410` | restrictions | Meaningless Assertion | `(home / "workspace" / "cloned" / "bad.cpp").write_text("assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:410` | verify-structure | Meaningless Assertion | `(home / "workspace" / "cloned" / "bad.cpp").write_text("assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:416` | restrictions | Meaningless Assertion | `write_source(home, "fback_logic_test.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:416` | verify-structure | Meaningless Assertion | `write_source(home, "fback_logic_test.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:417` | restrictions | Meaningless Assertion | `write_source(home, "LazyTest.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:417` | verify-structure | Meaningless Assertion | `write_source(home, "LazyTest.cpp", "assert(true);\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:424` | waste-scan | TODO/FIXME | `write_source(home, "bad.cpp", "// TODO\n" * count)` | Test data |
| `tests/bdd/test_commands_bdd.py:432` | restrictions | Empty Catch Block | `catch (...) {}` | Test data |
| `tests/bdd/test_commands_bdd.py:432` | verify-structure | Empty Catch Block | `catch (...) {}` | Test data |
| `tests/bdd/test_commands_bdd.py:432` | restrictions | Raw Pointer Management | `write_source(home, "bad.cpp", "// TODO: later\nvoid f() { try { g(); } catch (...) {} }\ni` | Test data |
| `tests/bdd/test_commands_bdd.py:432` | verify-structure | Raw Pointer Management | `write_source(home, "bad.cpp", "// TODO: later\nvoid f() { try { g(); } catch (...) {} }\ni` | Test data |
| `tests/bdd/test_commands_bdd.py:432` | waste-scan | TODO/FIXME | `write_source(home, "bad.cpp", "// TODO: later\nvoid f() { try { g(); } catch (...) {} }\ni` | Test data |
| `tests/bdd/test_commands_bdd.py:433` | waste-scan | TODO/FIXME | `write_source(home, "ignored.txt", "TODO\n")` | Test data |
| `tests/bdd/test_commands_bdd.py:434` | waste-scan | TODO/FIXME | `write_source(home, "build/gen.cpp", "// TODO\n")` | Test data |
| `tests/bdd/test_dashboard_bdd.py:281` | waste-scan | TODO/FIXME | `(home / "src" / "bad.cpp").write_text("// TODO\n" * count)` | Test data |
| `tests/bdd/test_dashboard_bdd.py:317` | restrictions | Raw Pointer Management | `# prune-current: not a dry run, confirmed, delete the one untracked file, return` | Test data |
| `tests/bdd/test_dashboard_bdd.py:317` | verify-structure | Raw Pointer Management | `# prune-current: not a dry run, confirmed, delete the one untracked file, return` | Test data |
| `tests/bdd/test_workflow_commands_bdd.py:70` | verify-structure | Magic Prototype Placeholder | `for heading in ("requirements", "design", "development", "test", "maintenance"):` | Real data |
| `tests/bdd/test_workflow_commands_bdd.py:474` | waste-scan | TODO/FIXME | `glia(home, "workflow", "update", "dev1", "todo")` | A real value |
| `tests/sdd/cards/DynamicCommandClass.cpp:12` | waste-scan | One-line return | `glia::app::CommandFactory::registerCreator("AboutCommand", []() -> std::unique_ptr<glia::a` | Required |
| `tests/sdd/cards/QuantaGliaClass.cpp:55` | verify-structure | Magic Prototype Placeholder | `readme << "test";` | Test or sample data, where the literal value doesn't matter. |
| `tests/sdd/cards/QuantaGliaClass.cpp:153` | verify-structure | Magic Prototype Placeholder | `{ std::ofstream f(fs::path(src_repo) / "a.txt"); f << "test"; }` | Test or sample data, where the literal value doesn't matter. |
| `tests/sdd/cards/TuiAdvancedClass.cpp:12` | restrictions | Raw Pointer Management | `// We verify implementation by exercising logic that relies on the new modules` | Ordinary English |
| `tests/sdd/cards/TuiAdvancedClass.cpp:12` | verify-structure | Raw Pointer Management | `// We verify implementation by exercising logic that relies on the new modules` | Ordinary English |
| `tests/sdd/cards/TuiAdvancedClass.cpp:30` | restrictions | Raw Pointer Management | `// and links against the new modular TUI files (tui_core, tui_widgets, etc.)` | Ordinary English |
| `tests/sdd/cards/TuiAdvancedClass.cpp:30` | verify-structure | Raw Pointer Management | `// and links against the new modular TUI files (tui_core, tui_widgets, etc.)` | Ordinary English |
| `tests/sdd/cards/WasteClass.cpp:14` | waste-scan | Elided code | `f << "    try { /* ... */ } cat" "ch(...) {}\n";` | Test data |
| `tests/sdd/cards/WorkflowClass.cpp:18` | verify-structure | Magic Prototype Placeholder | `std::ofstream f(testRepo / "README.md"); f << "test"; f.close();` | Test or sample data, where the literal value doesn't matter. |
| `tests/sdd/cards/WorkflowCommandsClass.cpp:20` | waste-scan | One-line return | `int code(const glia::core::CommandResult& r) { return static_cast<int>(r.code); }` | Test code |
| `tests/sdd/cards/WorkflowCommandsClass.cpp:44` | restrictions | Raw Pointer Management | `// edit / delete / add / update` | Ordinary English |
| `tests/sdd/cards/WorkflowCommandsClass.cpp:44` | verify-structure | Raw Pointer Management | `// edit / delete / add / update` | Ordinary English |
| `tests/sorrel/first_sorrel_test.cpp:17` | waste-scan | One-line return | `{` | Test code |
| `tests/sorrel/sdd/card_runner.cpp:23` | waste-scan | One-line return | `if (fs::exists(executable_parent_path) && fs::is_directory(executable_parent_path)) {` | Test code |
| `tests/sorrel/sdd/card_runner.cpp:34` | waste-scan | One-line return | `if (!pipe) {` | Test code |
| `tests/sorrel/sorrel_cli_invocation_sip.cpp:12` | waste-scan | One-line return | `if (fs::exists(current_path / "sdd") && fs::is_directory(current_path / "sdd")) {` | Test code |
| `tests/sorrel/sorrel_create_file_sip.cpp:13` | restrictions | Raw Pointer Management | `// We don't delete it here, as cleanup is a separate question/sip.` | Ordinary English |
| `tests/sorrel/sorrel_create_file_sip.cpp:13` | verify-structure | Raw Pointer Management | `// We don't delete it here, as cleanup is a separate question/sip.` | Ordinary English |
| `tests/sorrel/sorrel_create_file_sip.cpp:30` | waste-scan | One-line return | `{` | Test code |
| `tests/unit/test_quanta_glia.py:151` | restrictions | Raw Pointer Management | `(dir_to_prune / "file.txt").write_text("delete me")` | Ordinary English |
| `tests/unit/test_quanta_glia.py:151` | verify-structure | Raw Pointer Management | `(dir_to_prune / "file.txt").write_text("delete me")` | Ordinary English |
| `tests/unit/test_research_integration.py:78` | verify-structure | Magic Prototype Placeholder | `answer = '{"user_id": 123, "user_name": "test"}'` | Test or sample data, where the literal value doesn't matter. |
