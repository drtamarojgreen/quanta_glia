#include "glia_workflow_cmds.h"
#include "../util/app_files.h"
#include "../util/fs_utils.h"
#include "../util/repo_archive.h"
#include "../util/shell_utils.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#ifndef _WIN32
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using glia::core::CommandResult;
using glia::core::ExitCode;

namespace glia::app {

namespace {

const std::string kTimesSign = "\xC3\x97"; // UTF-8 multiplication sign

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string joinFrom(const std::vector<std::string>& args, size_t start) {
    std::string out;
    for (size_t i = start; i < args.size(); ++i) {
        if (!out.empty()) out += " ";
        out += args[i];
    }
    return out;
}

// A file of glia's own, from TissDB while its plugin keeps them, and from the disk otherwise.
std::string readOwn(const std::string& path) {
    std::string content;
    bool exists = false;
    glia::util::appfiles::read(path, content, exists);
    return content;
}

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::vector<std::string> splitLines(const std::string& content) {
    std::vector<std::string> lines;
    std::stringstream ss(content);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

bool looksBinary(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    char buf[4096];
    f.read(buf, sizeof(buf));
    std::streamsize n = f.gcount();
    for (std::streamsize i = 0; i < n; ++i) if (buf[i] == '\0') return true;
    return false;
}

std::vector<std::string> listFiles(const fs::path& root) {
    std::vector<std::string> files;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_directory() && it->path().filename() == ".git") { it.disable_recursion_pending(); continue; }
        if (it->is_regular_file()) files.push_back(fs::relative(it->path(), root).generic_string());
    }
    std::sort(files.begin(), files.end());
    return files;
}

// Truncates/pads to a display width, never splitting UTF-8 sequences.
std::string fitColumn(std::string s, size_t width) {
    std::string expanded;
    for (char c : s) {
        if (c == '\t') expanded += "    ";
        else expanded += c;
    }
    size_t cols = 0, i = 0, cut = expanded.size();
    while (i < expanded.size()) {
        unsigned char c = expanded[i];
        size_t len = (c < 0x80) ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
        if (cols + 1 > width) { cut = i; break; }
        cols++;
        i += len;
    }
    if (cut < expanded.size()) {
        expanded = expanded.substr(0, cut);
    }
    if (cols < width) expanded += std::string(width - cols, ' ');
    return expanded;
}

std::string resultLabel(int n) { return std::to_string(n) + (n == 1 ? " result" : " results"); }

std::string relativeToWorkflowDir(const std::string& file) {
    return fs::path(file).lexically_relative(GliaPaths::workflowDir()).generic_string();
}

const CommandMetadata* workflowMeta(CommandRegistry* reg, const CommandMetadata& own) {
    if (!own.lists.empty() || own.name == "workflow") return &own;
    if (reg) {
        if (auto* wf = reg->getCommand("workflow")) return &wf->metadata();
    }
    return nullptr;
}

} // namespace

// ================================================================ paths ===
std::string GliaPaths::home() { return glia::util::gliaHome(); }
std::string GliaPaths::workflowDir() { return (fs::path(home()) / "workflow").string(); }
std::string GliaPaths::archiveDir() { return (fs::path(home()) / "archive").string(); }
std::string GliaPaths::workflowFile() { return (fs::path(workflowDir()) / "workflow.md").string(); }
std::string GliaPaths::taskboxFile() { return (fs::path(workflowDir()) / "taskbox.env").string(); }
std::string GliaPaths::configFile() { return (fs::path(home()) / "workflow.conf").string(); }
std::string GliaPaths::templateDir() { return (fs::path(home()) / "templates").string(); }
std::string GliaPaths::repoWorkflowDir(const std::string& repo) {
    return (fs::path(workflowDir()) / "repos" / repo).string();
}
std::string GliaPaths::repoWorkflowFile(const std::string& repo, const std::string& tmpl) {
    return (fs::path(repoWorkflowDir(repo)) / (tmpl + ".md")).string();
}

std::string GliaPaths::expandUser(const std::string& path) { return glia::util::expandUser(path); }

// =============================================================== config ===
WorkflowConfig WorkflowConfig::defaultSdlc() {
    WorkflowConfig c;
    c.stages = {{"requirements", "req"}, {"design", "des"}, {"development", "dev"},
                {"test", "test"}, {"maintenance", "main"}};
    c.templateTasks["requirements"] = {
        "Gather functional requirements for the C++ application",
        "Define non-functional requirements (performance, portability, C++ standard)",
        "Identify target platforms, compilers and third-party dependencies"};
    c.templateTasks["design"] = {
        "Define the module and class architecture",
        "Design public headers and interfaces",
        "Choose the build system (CMake) and project layout"};
    c.templateTasks["development"] = {
        "Set up the CMake project and directory structure",
        "Implement core classes and functions",
        "Integrate third-party libraries",
        "Enforce coding standards with clang-format and clang-tidy"};
    c.templateTasks["test"] = {
        "Write unit tests for core components",
        "Run integration and system tests",
        "Check memory safety with sanitizers and Valgrind"};
    c.templateTasks["maintenance"] = {
        "Package and release the application",
        "Track bugs and apply fixes",
        "Refactor and update dependencies"};
    return c;
}

bool WorkflowConfig::loadFromStream(std::istream& in) {
    std::vector<WorkflowStage> stages;
    std::map<std::string, std::vector<std::string>> tasks;
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        std::stringstream ss(line);
        std::string kind, stage;
        ss >> kind >> stage;
        kind = lower(kind);
        stage = lower(stage);
        if (stage.empty()) continue;
        std::string rest;
        std::getline(ss, rest);
        rest = trim(rest);
        if (kind == "stage") {
            stages.push_back({stage, rest.empty() ? stage : lower(rest)});
        } else if (kind == "task") {
            if (!rest.empty()) tasks[stage].push_back(rest);
        }
    }
    if (!stages.empty()) {
        this->stages = stages;
        templateTasks = tasks;
        return true;
    }
    for (auto& [k, v] : tasks) templateTasks[k] = v;
    return false;
}

bool WorkflowConfig::loadFromFile(const std::string& path) {
    std::string content;
    bool exists = false;
    if (!glia::util::appfiles::read(path, content, exists).empty() || !exists) return false;
    std::istringstream f(content);
    loadFromStream(f);
    return true;
}

void WorkflowConfig::applyMetadata(const CommandMetadata& meta) {
    auto st = meta.lists.find("stages");
    if (st != meta.lists.end() && !st->second.empty()) {
        stages.clear();
        templateTasks.clear();
        for (const auto& item : st->second) {
            auto bar = item.find('|');
            std::string name = lower(trim(item.substr(0, bar)));
            std::string alias = bar == std::string::npos ? name : lower(trim(item.substr(bar + 1)));
            if (!name.empty()) stages.push_back({name, alias.empty() ? name : alias});
        }
    }
    auto tp = meta.lists.find("template");
    if (tp != meta.lists.end() && !tp->second.empty()) {
        templateTasks.clear();
        for (const auto& item : tp->second) {
            auto bar = item.find('|');
            if (bar == std::string::npos) continue;
            templateTasks[lower(trim(item.substr(0, bar)))].push_back(trim(item.substr(bar + 1)));
        }
    }
}

WorkflowConfig WorkflowConfig::resolve(const CommandMetadata* meta) {
    WorkflowConfig c = defaultSdlc();
    if (meta) c.applyMetadata(*meta);
    c.loadFromFile(GliaPaths::configFile());
    return c;
}

WorkflowConfig WorkflowConfig::forRepo(const RepoTarget& target) const {
    const std::vector<std::pair<std::string, std::string>> tokens = {
        {"{repo}", target.name}, {"{commit}", target.commit},
        {"{branch}", target.branch}, {"{path}", target.path}};
    WorkflowConfig c = *this;
    c.templateTasks.clear();
    for (const auto& [stage, tasks] : templateTasks) {
        for (std::string text : tasks) {
            for (const auto& [token, value] : tokens) {
                for (size_t pos = text.find(token); pos != std::string::npos;
                     pos = text.find(token, pos + value.size()))
                    text.replace(pos, token.size(), value);
            }
            c.templateTasks[stage].push_back(text);
        }
    }
    return c;
}

bool WorkflowConfig::validStageName(const std::string& name) {
    if (name.empty() || name.size() > 40) return false;
    for (unsigned char c : name) {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!allowed) return false;
    }
    return true;
}

std::string WorkflowConfig::problem() const {
    if (stages.empty()) return "A template needs at least one stage";
    std::set<std::string> seen;
    for (const auto& st : stages) {
        if (!validStageName(st.name)) return "Invalid stage name: " + st.name;
        if (!validStageName(st.alias)) return "Invalid stage alias: " + st.alias;
        if (!seen.insert(st.name).second) return "Two stages are named " + st.name;
        auto it = templateTasks.find(st.name);
        if (it == templateTasks.end()) continue;
        for (const auto& text : it->second) {
            if (trim(text).empty()) return "A task of " + st.name + " has no text";
            const bool lines = text.find('\n') != std::string::npos || text.find('\r') != std::string::npos;
            if (lines) return "A task of " + st.name + " has more than one line";
        }
    }
    return "";
}

std::string WorkflowConfig::serialize() const {
    std::ostringstream out;
    out << "# glia workflow template. \"stage NAME ALIAS\" starts a stage, and \"task STAGE TEXT\" adds a task\n"
        << "# to it. {repo}, {commit}, {branch} and {path} are filled in for a repository.\n";
    for (const auto& st : stages) {
        out << "stage " << st.name << (st.alias.empty() || st.alias == st.name ? "" : " " + st.alias) << "\n";
        auto it = templateTasks.find(st.name);
        if (it == templateTasks.end()) continue;
        for (const auto& text : it->second) out << "task " << st.name << " " << trim(text) << "\n";
    }
    return out.str();
}

// ============================================================= document ===
WorkflowDocument WorkflowDocument::fromTemplate(const WorkflowConfig& cfg) {
    WorkflowDocument d;
    for (const auto& st : cfg.stages) {
        WorkflowSection s{st.name, st.alias, {}};
        auto it = cfg.templateTasks.find(st.name);
        if (it != cfg.templateTasks.end())
            for (const auto& t : it->second) s.tasks.push_back({false, t});
        d.sections.push_back(s);
    }
    return d;
}

WorkflowDocument WorkflowDocument::parse(std::istream& in, const WorkflowConfig& cfg) {
    WorkflowDocument d;
    std::string raw;
    while (std::getline(in, raw)) {
        std::string line = trim(raw);
        if (line.empty()) continue;
        if (line[0] == '#') {
            std::string name = trim(line.substr(line.find_first_not_of('#')));
            WorkflowSection s;
            s.name = name;
            s.alias = lower(name);
            for (const auto& st : cfg.stages)
                if (lower(st.name) == lower(name)) s.alias = st.alias;
            d.sections.push_back(s);
            continue;
        }
        bool done;
        std::string text;
        if (line.rfind(kTimesSign, 0) == 0) { done = true; text = line.substr(kTimesSign.size()); }
        else if (line[0] == '*') { done = true; text = line.substr(1); }
        else if (line[0] == '-') { done = false; text = line.substr(1); }
        else continue;
        if (d.sections.empty()) d.sections.push_back({"general", "general", {}});
        d.sections.back().tasks.push_back({done, trim(text)});
    }
    return d;
}

WorkflowDocument WorkflowDocument::parseString(const std::string& text, const WorkflowConfig& cfg) {
    std::stringstream ss(text);
    return parse(ss, cfg);
}

std::string WorkflowDocument::serialize() const {
    std::stringstream ss;
    for (size_t i = 0; i < sections.size(); ++i) {
        if (i) ss << "\n";
        ss << "# " << sections[i].name << "\n";
        for (const auto& t : sections[i].tasks) ss << (t.done ? "* " : "- ") << t.text << "\n";
    }
    return ss.str();
}

bool WorkflowDocument::resolve(const std::string& ref, TaskRef& out) const {
    std::string r = lower(trim(ref));
    size_t pos = r.size();
    while (pos > 0 && std::isdigit(static_cast<unsigned char>(r[pos - 1]))) --pos;
    std::string key = r.substr(0, pos);
    std::string num = r.substr(pos);
    if (key.empty()) return false;

    int found = -1;
    for (size_t i = 0; i < sections.size() && found < 0; ++i)
        if (sections[i].alias == key) found = static_cast<int>(i);
    for (size_t i = 0; i < sections.size() && found < 0; ++i)
        if (lower(sections[i].name) == key) found = static_cast<int>(i);
    if (found < 0) {
        int matches = 0;
        for (size_t i = 0; i < sections.size(); ++i)
            if (lower(sections[i].name).rfind(key, 0) == 0) { found = static_cast<int>(i); ++matches; }
        if (matches != 1) return false;
    }
    out.section = found;
    out.task = -1;
    if (!num.empty()) {
        int n = std::atoi(num.c_str());
        if (n < 1) return false;
        out.task = n - 1;
    }
    return true;
}

std::string WorkflowDocument::refName(int section, int task) const {
    return sections[section].alias + std::to_string(task + 1);
}

int WorkflowDocument::totalTasks() const {
    int n = 0;
    for (const auto& s : sections) n += static_cast<int>(s.tasks.size());
    return n;
}

int WorkflowDocument::completedTasks() const {
    int n = 0;
    for (const auto& s : sections)
        for (const auto& t : s.tasks) n += t.done ? 1 : 0;
    return n;
}

bool WorkflowDocument::allComplete() const {
    return totalTasks() > 0 && completedTasks() == totalTasks();
}

// ================================================================ store ===
WorkflowStore::WorkflowStore(WorkflowConfig cfg, std::string file)
    : m_cfg(std::move(cfg)), m_file(file.empty() ? GliaPaths::workflowFile() : std::move(file)) {}

bool WorkflowStore::ensure() {
    std::error_code ec;
    fs::path dir = fs::path(m_file).parent_path();
    fs::create_directories(dir, ec);
    if (!fs::is_directory(dir)) return false;
    if (!glia::util::appfiles::exists(m_file)) return save(WorkflowDocument::fromTemplate(m_cfg));
    return true;
}

WorkflowDocument WorkflowStore::load() {
    ensure();
    std::istringstream f(readOwn(m_file));
    return WorkflowDocument::parse(f, m_cfg);
}

bool WorkflowStore::save(const WorkflowDocument& doc) {
    if (glia::util::appfiles::held(m_file)) return glia::util::appfiles::write(m_file, doc.serialize()).empty();
    std::error_code ec;
    fs::create_directories(fs::path(m_file).parent_path(), ec);
    std::ofstream f(m_file, std::ios::trunc);
    if (!f.is_open()) return false;
    f << doc.serialize();
    return static_cast<bool>(f);
}

// =========================================================== repository ===
namespace {

// Runs git with every argument quoted, so a URL is never interpreted by the shell.
glia::util::ExecResult runGit(const std::vector<std::string>& args) {
    std::string cmd = "git";
    for (const auto& a : args) cmd += " " + glia::util::shellQuote(a);
    cmd += " 2>&1";
    auto res = glia::util::exec(cmd.c_str());
    res.output = trim(res.output);
    return res;
}

std::string stripRepoSuffix(std::string s) {
    auto stripSlashes = [&] { while (!s.empty() && (s.back() == '/' || s.back() == '\\')) s.pop_back(); };
    stripSlashes();
    if (s.size() >= 4 && s.compare(s.size() - 4, 4, ".git") == 0) s.resize(s.size() - 4);
    stripSlashes();
    return s;
}

// Local paths compare by location, URLs by text without a trailing ".git" or "/".
std::string comparableRemote(const std::string& remote) {
    std::error_code ec;
    if (fs::exists(remote, ec)) {
        fs::path p = fs::weakly_canonical(remote, ec);
        if (!ec) return stripRepoSuffix(p.string());
    }
    return stripRepoSuffix(remote);
}

} // namespace

std::string RepoWorkspace::nameFromSpec(const std::string& spec) {
    std::string s = stripRepoSuffix(trim(spec));
    auto cut = s.find_last_of("/\\:");
    std::string name = cut == std::string::npos ? s : s.substr(cut + 1);
    if (name.empty() || name == "." || name == "..") return "";
    for (unsigned char c : name)
        if (!std::isalnum(c) && c != '.' && c != '_' && c != '-') return "";
    return name;
}

bool RepoWorkspace::prepare(const std::string& spec, const std::string& commit, const std::string& tmpl,
                            RepoTarget& out, std::string& error) {
    if (!commit.empty() && commit[0] == '-') { error = "Invalid commit: " + commit; return false; }
    std::string name = nameFromSpec(spec);
    if (name.empty()) { error = "Cannot derive a repository name from: " + spec; return false; }

    std::error_code ec;
    bool bareName = spec.find_first_of("/\\:") == std::string::npos;
    fs::path dest = fs::absolute(fs::path("workspace") / name, ec);
    if (ec) { error = "Unable to resolve workspace path: " + ec.message(); return false; }
    std::string destStr = dest.string();

    out = RepoTarget{};
    out.name = name;
    out.path = destStr;

    // Test .git directly: inside this project an empty workspace/<name> placeholder
    // would otherwise resolve to the enclosing repository.
    if (fs::exists(dest / ".git", ec)) {
        if (!bareName) {
            auto origin = runGit({"-C", destStr, "remote", "get-url", "origin"});
            if (origin.exitCode != 0 || comparableRemote(origin.output) != comparableRemote(spec)) {
                error = "workspace/" + name + " already exists with a different origin (" +
                        (origin.exitCode == 0 ? origin.output : "none") + ")";
                return false;
            }
        }
    } else if (bareName) {
        error = "No clone named " + name + " under workspace/; pass its URL to clone it";
        return false;
    } else if (fs::exists(dest, ec) && !fs::is_empty(dest, ec)) {
        error = "workspace/" + name + " exists and is not a git repository";
        return false;
    } else {
        auto clone = runGit({"clone", "--", spec, destStr});
        if (clone.exitCode != 0) {
            error = "Failed to clone " + spec + ": " + clone.output;
            return false;
        }
        out.cloned = true;
    }

    if (!commit.empty()) {
        // The commit may be absent locally, or only reachable by fetching it directly.
        auto target = runGit({"-C", destStr, "rev-parse", "--verify", "--quiet", commit + "^{commit}"});
        if (target.exitCode != 0) {
            auto fetch = runGit({"-C", destStr, "fetch", "origin", commit});
            if (fetch.exitCode != 0) {
                error = "Commit " + commit + " not found in " + name + ": " + fetch.output;
                return false;
            }
            target = runGit({"-C", destStr, "rev-parse", "--verify", "--quiet", "FETCH_HEAD^{commit}"});
            if (target.exitCode != 0) {
                error = "Commit " + commit + " not found in " + name;
                return false;
            }
        }
        // An existing branch is switched to, not reset, so work on it is kept.
        out.commit = target.output.substr(0, 12);
        out.branch = "glia/" + tmpl + "-" + out.commit;
        bool exists = runGit({"-C", destStr, "rev-parse", "--verify", "--quiet", "refs/heads/" + out.branch}).exitCode == 0;
        auto checkout = exists ? runGit({"-C", destStr, "checkout", "--quiet", out.branch})
                               : runGit({"-C", destStr, "checkout", "--quiet", "-b", out.branch, target.output});
        if (checkout.exitCode != 0) {
            error = "Failed to check out " + out.branch + " in " + name + ": " + checkout.output;
            return false;
        }
        return true;
    }

    auto head = runGit({"-C", destStr, "rev-parse", "--verify", "--quiet", "--short=12", "HEAD"});
    out.commit = head.exitCode == 0 ? head.output : "HEAD";
    auto branch = runGit({"-C", destStr, "symbolic-ref", "--quiet", "--short", "HEAD"});
    out.branch = branch.exitCode == 0 ? branch.output : "HEAD";
    return true;
}

// ============================================================ templates ===
namespace {

const std::vector<std::pair<std::string, std::string>>& builtinTemplates() {
    static const std::vector<std::pair<std::string, std::string>> templates = {
        {"assessment", R"(
stage survey sur
task survey Review the {repo} README and documentation at commit {commit}
task survey Map the module structure and public interfaces of {repo}
task survey Identify the build system, dependencies and supported platforms of {repo}
stage analysis ana
task analysis Build {repo} from {path} and record any failures
task analysis Run the {repo} test suite and record the baseline at {commit}
task analysis Note code quality, security and maintenance risks in {repo}
stage report rep
task report Summarize the {repo} findings with their severity
task report Recommend and prioritize next steps for {repo}
)"},
        {"feature", R"(
stage requirements req
task requirements Define the goal and acceptance criteria of the {repo} feature
task requirements Identify the {repo} modules and interfaces the feature affects
stage design des
task design Design the change against {repo} at {commit}
task design Record the design decisions and trade-offs
stage development dev
task development Implement the feature on {branch}
task development Update the {repo} documentation for the feature
stage test test
task test Add tests covering the feature
task test Run the full {repo} test suite on {branch}
stage release rel
task release Open a pull request from {branch}
task release Address the review feedback
)"},
        {"testing", R"(
stage baseline base
task baseline Build {repo} from {path}
task baseline Run the existing {repo} test suite at {commit} and record the results
task baseline Record the failing and flaky {repo} tests
stage coverage cov
task coverage Measure the {repo} test coverage
task coverage Identify the untested, high-risk paths in {repo}
stage implementation impl
task implementation Add tests for the highest-risk gaps on {branch}
task implementation Fix or document the failures the new tests find
stage automation auto
task automation Run the {repo} test suite in continuous integration
task automation Document how to run the {repo} tests
)"},
        {"merge", R"(
stage preparation prep
task preparation Update {branch} with the latest target branch
task preparation Resolve any merge conflicts on {branch}
stage verification ver
task verification Build {repo} and run its test suite on {branch}
task verification Review the full diff of {branch} against the target branch
stage integration int
task integration Open or update the pull request for {branch}
task integration Obtain the required approvals
task integration Merge {branch} into the target branch
stage cleanup cln
task cleanup Confirm the target branch builds and passes its tests after the merge
task cleanup Delete {branch}
)"},
    };
    return templates;
}

// Template names become file and branch name components.
bool validTemplateName(const std::string& name) {
    if (name.empty()) return false;
    for (unsigned char c : name)
        if (!std::isalnum(c) && c != '_' && c != '-') return false;
    return true;
}

std::vector<std::string> stemsIn(const std::string& dir, const std::string& extension) {
    std::vector<std::string> stems;
    for (const auto& name : glia::util::appfiles::list(dir)) {
        const fs::path entry(name);
        if (entry.extension() == extension && validTemplateName(entry.stem().string())) stems.push_back(entry.stem().string());
    }
    std::sort(stems.begin(), stems.end());
    return stems;
}

} // namespace

bool RepoTemplates::isBuiltin(const std::string& name) {
    for (const auto& [builtin, text] : builtinTemplates()) if (builtin == name) return true;
    return false;
}

std::vector<std::string> RepoTemplates::names() {
    std::vector<std::string> out;
    for (const auto& [builtin, text] : builtinTemplates()) out.push_back(builtin);
    for (const auto& custom : stemsIn(GliaPaths::templateDir(), ".conf"))
        if (!isBuiltin(custom)) out.push_back(custom);
    return out;
}

bool RepoTemplates::load(const std::string& name, WorkflowConfig& out, std::string& error) {
    if (!validTemplateName(name)) { error = "Invalid template name: " + name; return false; }
    out = WorkflowConfig{};
    fs::path custom = fs::path(GliaPaths::templateDir()) / (name + ".conf");
    if (glia::util::appfiles::exists(custom)) {
        std::istringstream f(readOwn(custom.string()));
        if (!out.loadFromStream(f)) { error = "Template defines no stages: " + custom.string(); return false; }
        return true;
    }
    for (const auto& [builtin, text] : builtinTemplates()) {
        if (builtin == name) {
            std::istringstream in(text);
            out.loadFromStream(in);
            return true;
        }
    }
    error = "Unknown template: " + name;
    return false;
}

bool RepoTemplates::validName(const std::string& name) {
    const bool valid = validTemplateName(name) && name.size() <= 64;
    return valid;
}

std::string RepoTemplates::filePath(const std::string& name) {
    const std::string path = (fs::path(GliaPaths::templateDir()) / (name + ".conf")).string();
    return path;
}

bool RepoTemplates::hasFile(const std::string& name) {
    std::error_code ec;
    const bool found = validTemplateName(name) && glia::util::appfiles::exists(filePath(name));
    static_cast<void>(ec);
    return found;
}

bool RepoTemplates::save(const std::string& name, const WorkflowConfig& cfg, std::string& error) {
    if (!validTemplateName(name)) {
        error = "Invalid template name: " + name;
        return false;
    }
    error = cfg.problem();
    if (!error.empty()) return false;
    std::error_code ec;
    const fs::path target = filePath(name);
    if (glia::util::appfiles::held(target)) {
        error = glia::util::appfiles::write(target, cfg.serialize());
        return error.empty();
    }
    fs::create_directories(GliaPaths::templateDir(), ec);
    const fs::path temporary = target.string() + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << cfg.serialize();
        if (!out.good()) {
            error = "Unable to write " + temporary.string();
            return false;
        }
    }
    fs::rename(temporary, target, ec);
    if (ec) {
        error = "Unable to save " + target.string() + ": " + ec.message();
        fs::remove(temporary, ec);
        return false;
    }
    return true;
}

bool RepoTemplates::removeFile(const std::string& name, std::string& error) {
    if (!hasFile(name)) {
        error = "No file for the template " + name;
        return false;
    }
    error = glia::util::appfiles::remove(filePath(name));
    return error.empty();
}

std::vector<std::string> RepoTemplates::listsFor(const std::string& repo) {
    return stemsIn(GliaPaths::repoWorkflowDir(repo), ".md");
}

// ============================================================== archive ===
std::string Archiver::today() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

std::string Archiver::nextArchivePath(const std::string& date) {
    std::string d = date.empty() ? today() : date;
    for (int n = 1;; ++n) {
        fs::path p = fs::path(GliaPaths::archiveDir()) / (d + "-" + std::to_string(n));
        if (!fs::exists(p)) return p.string();
    }
}

std::string Archiver::archiveWorkflow(const std::vector<std::string>& onlyFiles) {
    std::error_code ec;
    fs::path src = GliaPaths::workflowDir();
    if (!fs::is_directory(src)) return "";
    fs::path dest = nextArchivePath();
    fs::create_directories(dest, ec);
    if (ec) return "";
    if (onlyFiles.empty()) {
        fs::copy(src, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    } else {
        for (const auto& f : onlyFiles) {
            if (fs::exists(src / f))
                fs::create_directories((dest / f).parent_path(), ec);
            if (!ec && fs::exists(src / f))
                fs::copy(src / f, dest / f, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
            if (ec) break;
        }
    }
    return ec ? "" : dest.string();
}

// ============================================================== taskbox ===
std::vector<std::string> TaskboxEnv::splitQuoted(const std::string& line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        char q = line[i];
        if (q == '"' || q == '\'') {
            size_t end = line.find(q, i + 1);
            if (end == std::string::npos) end = line.size();
            out.push_back(line.substr(i + 1, end - i - 1));
            i = end + 1;
        } else {
            size_t end = i;
            while (end < line.size() && !std::isspace(static_cast<unsigned char>(line[end]))) ++end;
            out.push_back(line.substr(i, end - i));
            i = end;
        }
    }
    return out;
}

TaskboxEnv TaskboxEnv::load(const std::string& path) {
    TaskboxEnv env;
    std::istringstream f(readOwn(path.empty() ? GliaPaths::taskboxFile() : path));
    std::string line;
    while (std::getline(f, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        auto parts = splitQuoted(t);
        if (parts.empty()) continue;
        std::string key = parts[0];
        // Accept the KEY="value" form as well.
        auto eq = key.find('=');
        if (eq != std::string::npos && parts.size() == 1) {
            std::string val = key.substr(eq + 1);
            key = key.substr(0, eq);
            auto vals = splitQuoted(val);
            env.set(key, vals);
            continue;
        }
        env.set(key, std::vector<std::string>(parts.begin() + 1, parts.end()));
    }
    return env;
}

bool TaskboxEnv::save(const std::string& path) const {
    std::string p = path.empty() ? GliaPaths::taskboxFile() : path;
    std::ostringstream text;
    for (const auto& [key, vals] : entries) {
        text << key;
        for (const auto& v : vals) text << " \"" << v << "\"";
        text << "\n";
    }
    if (glia::util::appfiles::held(p)) return glia::util::appfiles::write(p, text.str()).empty();
    std::error_code ec;
    fs::create_directories(fs::path(p).parent_path(), ec);
    std::ofstream f(p, std::ios::trunc);
    if (!f.is_open()) return false;
    f << text.str();
    return static_cast<bool>(f);
}

void TaskboxEnv::set(const std::string& key, const std::vector<std::string>& values) {
    for (auto& e : entries)
        if (e.first == key) { e.second = values; return; }
    entries.push_back({key, values});
}

bool TaskboxEnv::has(const std::string& key) const {
    for (const auto& e : entries) if (e.first == key) return true;
    return false;
}

std::vector<std::string> TaskboxEnv::get(const std::string& key) const {
    for (const auto& e : entries) if (e.first == key) return e.second;
    return {};
}

std::string TaskboxEnv::first(const std::string& key) const {
    auto v = get(key);
    return v.empty() ? "" : v.front();
}

std::string TaskboxEnv::resolvePath(const std::string& keyOrPath) const {
    if (has(keyOrPath)) return GliaPaths::expandUser(first(keyOrPath));
    return GliaPaths::expandUser(keyOrPath);
}

// =============================================================== search ===
std::vector<SearchHit> TextSearch::search(const std::string& path, const std::string& keyword,
                                          int context, int* matchCount) {
    std::vector<SearchHit> hits;
    int matches = 0;
    auto scan = [&](const fs::path& file, const std::string& label) {
        if (looksBinary(file.string())) return;
        auto lines = splitLines(readFile(file.string()));
        std::vector<int> found;
        for (size_t i = 0; i < lines.size(); ++i)
            if (lines[i].find(keyword) != std::string::npos) found.push_back(static_cast<int>(i));
        matches += static_cast<int>(found.size());
        if (found.empty()) return;
        if (context <= 0) {
            for (int i : found) hits.push_back({label, i + 1, lines[i], true, false});
            return;
        }
        std::set<int> matchSet(found.begin(), found.end());
        int lastPrinted = -1;
        bool firstBlock = true;
        for (int m : found) {
            int start = std::max(0, m - context);
            int end = std::min(static_cast<int>(lines.size()) - 1, m + context);
            if (start <= lastPrinted) start = lastPrinted + 1;
            else if (!firstBlock) hits.push_back({label, 0, "", false, true});
            for (int i = start; i <= end; ++i)
                hits.push_back({label, i + 1, lines[i], matchSet.count(i) > 0, false});
            if (end > lastPrinted) lastPrinted = end;
            firstBlock = false;
        }
    };
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
        for (const auto& rel : listFiles(path)) {
            size_t before = hits.size();
            scan(fs::path(path) / rel, rel);
            if (context > 0 && hits.size() > before && before > 0)
                hits.insert(hits.begin() + before, {rel, 0, "", false, true});
        }
    } else if (fs::is_regular_file(path, ec)) {
        scan(path, "");
    }
    if (matchCount) *matchCount = matches;
    return hits;
}

std::vector<std::string> TextSearch::formatHits(const std::vector<SearchHit>& hits) {
    std::vector<std::string> out;
    for (const auto& h : hits) {
        if (h.separator) { out.push_back("--"); continue; }
        std::string sep = h.isMatch ? ":" : "-";
        std::string prefix = h.file.empty() ? "" : h.file + sep;
        out.push_back(prefix + std::to_string(h.line) + sep + " " + h.text);
    }
    return out;
}

int TextSearch::terminalWidth() {
#ifndef _WIN32
    struct winsize w{};
    if (isatty(STDOUT_FILENO) && ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0 && w.ws_col > 0) return w.ws_col;
#endif
    if (const char* c = std::getenv("COLUMNS")) {
        int n = std::atoi(c);
        if (n > 0) return n;
    }
    return 80;
}

void TextSearch::printSideBySide(std::ostream& os, const std::string& leftTitle,
                                 const std::vector<std::string>& left, int leftCount,
                                 const std::string& rightTitle,
                                 const std::vector<std::string>& right, int rightCount,
                                 int width) {
    if (width < 20) width = 20;
    size_t col = static_cast<size_t>((width - 3) / 2);
    auto row = [&](const std::string& l, const std::string& r) {
        std::string line = fitColumn(l, col) + " | " + fitColumn(r, col);
        while (!line.empty() && line.back() == ' ') line.pop_back();
        os << line << "\n";
    };
    // Titles keep their tail (the file name) when too long for the column.
    auto tail = [&](const std::string& t) {
        if (t.size() <= col || col < 4) return t;
        size_t start = t.size() - (col - 3);
        while (start < t.size() && (static_cast<unsigned char>(t[start]) & 0xC0) == 0x80) ++start;
        return "..." + t.substr(start);
    };
    row(tail(leftTitle), tail(rightTitle));
    row(resultLabel(leftCount), resultLabel(rightCount));
    os << std::string(col, '-') << "-+-" << std::string(col, '-') << "\n";
    size_t n = std::max(left.size(), right.size());
    for (size_t i = 0; i < n; ++i)
        row(i < left.size() ? left[i] : "", i < right.size() ? right[i] : "");
}

// ============================================================== compare ===
namespace {
int diffLines(const std::vector<std::string>& a, const std::vector<std::string>& b, std::ostream& os) {
    size_t n = a.size(), m = b.size();
    int diffs = 0;
    if (n * m > 40'000'000ULL) {  // too large for LCS: positional comparison
        for (size_t i = 0; i < std::max(n, m); ++i) {
            if (i < n && i < m && a[i] == b[i]) continue;
            if (i < n) os << "-" << std::setw(6) << i + 1 << ": " << a[i] << "\n";
            if (i < m) os << "+" << std::setw(6) << i + 1 << ": " << b[i] << "\n";
            ++diffs;
        }
        return diffs;
    }
    std::vector<std::vector<int>> lcs(n + 1, std::vector<int>(m + 1, 0));
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            lcs[i][j] = a[i] == b[j] ? lcs[i + 1][j + 1] + 1 : std::max(lcs[i + 1][j], lcs[i][j + 1]);
    size_t i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && a[i] == b[j]) { ++i; ++j; }
        else if (j < m && (i >= n || lcs[i][j + 1] > lcs[i + 1][j])) {
            os << "+" << std::setw(6) << j + 1 << ": " << b[j] << "\n"; ++j; ++diffs;
        } else {
            os << "-" << std::setw(6) << i + 1 << ": " << a[i] << "\n"; ++i; ++diffs;
        }
    }
    return diffs;
}
}

int Comparer::compare(const std::string& a, const std::string& b, std::ostream& os) {
    std::error_code ec;
    bool da = fs::is_directory(a, ec), db = fs::is_directory(b, ec);
    if (da != db) {
        os << "Cannot compare a file with a directory.\n";
        return 1;
    }
    if (!da) {
        os << "--- " << a << "\n+++ " << b << "\n";
        return diffLines(splitLines(readFile(a)), splitLines(readFile(b)), os);
    }
    auto fa = listFiles(a), fb = listFiles(b);
    std::set<std::string> sa(fa.begin(), fa.end()), sb(fb.begin(), fb.end());
    int diffs = 0;
    os << "--- " << a << "\n+++ " << b << "\n";
    for (const auto& f : fa)
        if (!sb.count(f)) { os << "Only in " << a << ": " << f << "\n"; ++diffs; }
    for (const auto& f : fb)
        if (!sa.count(f)) { os << "Only in " << b << ": " << f << "\n"; ++diffs; }
    for (const auto& f : fa) {
        if (!sb.count(f)) continue;
        if (readFile((fs::path(a) / f).string()) != readFile((fs::path(b) / f).string())) {
            os << "Files differ: " << f << "\n";
            ++diffs;
        }
    }
    return diffs;
}

// ============================================================= workflow ===
std::istream& WorkflowCommand::in() const { return m_in ? *m_in : std::cin; }
std::ostream& WorkflowCommand::out() const { return m_out ? *m_out : std::cout; }

std::string WorkflowCommand::ask(const std::string& prompt) const {
    out() << prompt << std::flush;
    std::string line;
    if (!std::getline(in(), line)) return "\x04";  // EOF marker
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return line;
}

void WorkflowCommand::printStatus(const WorkflowDocument& doc, const std::string& file) const {
    out() << "Workflow: " << file << "\n";
    for (size_t s = 0; s < doc.sections.size(); ++s) {
        const auto& sec = doc.sections[s];
        int done = 0;
        for (const auto& t : sec.tasks) done += t.done ? 1 : 0;
        out() << "\n# " << sec.name << " (" << done << "/" << sec.tasks.size() << ")\n";
        for (size_t t = 0; t < sec.tasks.size(); ++t) {
            out() << "  " << std::left << std::setw(8) << doc.refName(static_cast<int>(s), static_cast<int>(t))
                  << (sec.tasks[t].done ? "* " : "- ") << sec.tasks[t].text << "\n";
        }
    }
    out() << "\nProgress: " << doc.completedTasks() << "/" << doc.totalTasks() << " tasks completed\n";
}

void WorkflowCommand::offerArchive(WorkflowStore& store, const WorkflowDocument& doc) {
    if (!doc.allComplete()) return;
    std::string ans = ask("All workflow tasks are complete. Archive this workflow? [y/N]: ");
    if (ans.empty() || (ans[0] != 'y' && ans[0] != 'Y')) {
        out() << "Workflow kept.\n";
        return;
    }
    std::string dest = Archiver::archiveWorkflow({relativeToWorkflowDir(store.file())});
    if (dest.empty()) { out() << "Archive failed.\n"; return; }
    store.save(WorkflowDocument::fromTemplate(store.config()));
    out() << "Workflow archived to " << dest << "\n";
}

CommandResult WorkflowCommand::execute(const std::vector<std::string>& args) {
    std::string sub = args.size() > 1 ? lower(args[1]) : "status";

    if (sub == "help") {
        out() << "Usage:\n"
                 "  glia workflow                      Show workflow status\n"
                 "  glia workflow edit                 Step through tasks and edit (Enter keeps)\n"
                 "  glia workflow edit dev2 \"text\"     Replace the 2nd development task\n"
                 "  glia workflow delete req1          Delete the 1st requirement\n"
                 "  glia workflow add des [\"text\"]     Add a design task (prompts if no text)\n"
                 "  glia workflow update               Step through tasks and set * or -\n"
                 "  glia workflow update dev2 [*|-]    Set (or toggle) a task status\n"
                 "  glia workflow archive              Archive the workflow now\n"
                 "  glia workflow templates            List the repository task-list templates\n"
                 "\n"
                 "Repositories from a container:\n"
                 "  glia workflow extract ARCHIVE [DIR]\n"
                 "      Extract a repository archive, such as REPO_end.tar, into DIR (default: here).\n"
                 "      Its hooks and git settings other than origin are left out.\n"
                 "  glia workflow ssh [DIR] [URL]\n"
                 "      Make the repository in DIR (default: here) use SSH, with origin set to the\n"
                 "      SSH form of URL (default: the origin it has).\n"
                 "\n"
                 "Repository task lists:\n"
                 "  glia workflow --repo URL [--commit SHA] [--template NAME] [ACTION ...]\n"
                 "      Clone URL into workspace/<name> (reused if present) and create\n"
                 "      ~/.glia/workflow/repos/<name>/<template>.md. --commit pins the checkout\n"
                 "      to SHA on a new branch, glia/<template>-<sha>. --template selects\n"
                 "      assessment (default), feature, testing, merge or a custom template.\n"
                 "      ACTION is any action above, applied to that list; --repo <name> selects\n"
                 "      an existing clone.\n";
        return {ExitCode::Success, ""};
    }

    if (sub == "templates") {
        out() << "Repository task-list templates (default: " << RepoTemplates::defaultName() << "):\n";
        for (const auto& name : RepoTemplates::names()) {
            bool custom = glia::util::appfiles::exists(fs::path(GliaPaths::templateDir()) / (name + ".conf"));
            out() << "  " << std::left << std::setw(14) << name << std::setw(11)
                  << (custom ? "custom" : "built-in");
            WorkflowConfig tmpl;
            std::string err;
            if (RepoTemplates::load(name, tmpl, err)) {
                for (size_t i = 0; i < tmpl.stages.size(); ++i)
                    out() << (i ? ", " : "") << tmpl.stages[i].name << " (" << tmpl.stages[i].alias << ")";
            } else {
                out() << err;
            }
            out() << "\n";
        }
        out() << "Add or override templates in " << GliaPaths::templateDir() << "/<name>.conf\n";
        return {ExitCode::Success, ""};
    }

    if (sub == "extract") {
        if (args.size() < 3 || args.size() > 4) return {ExitCode::UsageError, "Use: glia workflow extract ARCHIVE [DIR]"};
        fs::path extracted;
        const std::string problem = glia::util::extractArchive(args[2], args.size() > 3 ? args[3] : ".", extracted);
        if (!problem.empty()) return {ExitCode::FilesystemError, problem};
        const std::string path = extracted.lexically_normal().string();
        std::vector<std::string> hints;
        if (fs::exists(extracted / ".git")) hints.push_back("To push over SSH, run: glia workflow ssh " + path);
        return {ExitCode::Success, "Extracted to " + path, "", hints};
    }

    if (sub == "ssh") {
        if (args.size() > 4) return {ExitCode::UsageError, "Use: glia workflow ssh [DIR] [URL]"};
        std::string directory = args.size() > 2 ? args[2] : ".";
        std::string url = args.size() > 3 ? args[3] : "";
        if (args.size() == 3 && !fs::is_directory(directory) && directory.find(':') != std::string::npos) {
            url = directory;
            directory = ".";
        }
        const std::string problem = glia::util::useSshOrigin(directory, url);
        if (!problem.empty()) return {ExitCode::UsageError, problem};
        return {ExitCode::Success, "origin is now " + url};
    }

    WorkflowConfig cfg = WorkflowConfig::resolve(workflowMeta(m_registry, m_meta));
    std::string listFile, tmplName;
    RepoTarget repo;
    auto repoOpt = m_options.find("--repo");
    auto commitOpt = m_options.find("--commit");
    auto tmplOpt = m_options.find("--template");
    bool hasCommit = commitOpt != m_options.end(), hasTmpl = tmplOpt != m_options.end();
    if (repoOpt != m_options.end()) {
        if (repoOpt->second.empty()) return {ExitCode::UsageError, "--repo needs a repository URL or path"};
        if (hasCommit && commitOpt->second.empty())
            return {ExitCode::UsageError, "--commit needs a commit, tag or branch"};
        if (hasTmpl && tmplOpt->second.empty()) return {ExitCode::UsageError, "--template needs a template name"};
        std::string repoName = RepoWorkspace::nameFromSpec(repoOpt->second);
        if (repoName.empty()) return {ExitCode::UsageError, "Cannot derive a repository name from: " + repoOpt->second};

        // Without --template: the repository's only list, or the default if it has none.
        auto lists = RepoTemplates::listsFor(repoName);
        if (hasTmpl) tmplName = tmplOpt->second;
        else if (lists.size() == 1) tmplName = lists.front();
        else if (lists.empty()) tmplName = RepoTemplates::defaultName();
        if (tmplName.empty()) {
            bool isStatus = sub == "status" || sub == "show" || sub == "list";
            if (!isStatus || hasCommit)
                return {ExitCode::UsageError, repoName + " has several task lists; choose one with --template",
                        "", {"Lists: " + joinFrom(lists, 0)}};
            out() << "Task lists for " << repoName << ":\n";
            for (const auto& name : lists) {
                std::string file = GliaPaths::repoWorkflowFile(repoName, name);
                std::istringstream f(readOwn(file));
                WorkflowDocument doc = WorkflowDocument::parse(f, cfg);
                out() << "  " << std::left << std::setw(14) << name << std::setw(8)
                      << (std::to_string(doc.completedTasks()) + "/" + std::to_string(doc.totalTasks())) << file << "\n";
            }
            return {ExitCode::Success, std::to_string(lists.size()) + " task lists"};
        }

        // Check the template first so a typo doesn't leave a clone behind.
        std::string err;
        WorkflowConfig tmpl;
        if (!RepoTemplates::load(tmplName, tmpl, err))
            return {ExitCode::UsageError, err, "", {"Run: glia workflow templates"}};
        if (!RepoWorkspace::prepare(repoOpt->second, hasCommit ? commitOpt->second : "", tmplName, repo, err))
            return {ExitCode::InternalFailure, err};
        cfg = tmpl.forRepo(repo);
        listFile = GliaPaths::repoWorkflowFile(repo.name, tmplName);
    } else if (hasCommit || hasTmpl) {
        return {ExitCode::UsageError, std::string(hasCommit ? "--commit" : "--template") + " requires --repo"};
    }

    WorkflowStore store(std::move(cfg), listFile);
    bool listExisted = glia::util::appfiles::exists(store.file());
    if (!store.ensure())
        return {ExitCode::FilesystemError, "Unable to create " + fs::path(store.file()).parent_path().string()};
    WorkflowDocument doc = store.load();
    if (!listFile.empty()) {
        out() << "Repository: " << repo.path << " at " << repo.commit
              << (repo.cloned ? " (cloned)" : " (existing clone)") << "\n"
              << "Branch: " << repo.branch << "\n"
              << "Template: " << tmplName << "\n"
              << "Task list: " << (listExisted ? "kept existing " : "created ") << store.file() << "\n\n";
    }

    auto needRef = [&](size_t idx, bool needTask, TaskRef& ref, std::string& err) {
        if (args.size() <= idx) { err = "Missing task reference (e.g. dev2)"; return false; }
        if (!doc.resolve(args[idx], ref)) { err = "Unknown workflow reference: " + args[idx]; return false; }
        if (needTask) {
            if (ref.task < 0) { err = "Reference needs a task number: " + args[idx]; return false; }
            if (ref.task >= static_cast<int>(doc.sections[ref.section].tasks.size())) {
                err = "No such task: " + args[idx];
                return false;
            }
        }
        return true;
    };

    if (sub == "status" || sub == "show" || sub == "list") {
        printStatus(doc, store.file());
        offerArchive(store, doc);
        return {ExitCode::Success, "Workflow status displayed"};
    }

    if (sub == "edit") {
        TaskRef ref;
        std::string err;
        if (args.size() >= 3) {
            if (!needRef(2, true, ref, err)) return {ExitCode::UsageError, err};
            auto& task = doc.sections[ref.section].tasks[ref.task];
            std::string text = joinFrom(args, 3);
            if (text.empty()) {
                out() << doc.refName(ref.section, ref.task) << " " << (task.done ? "* " : "- ") << task.text << "\n";
                text = ask("New text (Enter keeps current): ");
                if (text == "\x04") text.clear();
            }
            if (trim(text).empty()) return {ExitCode::Success, "No changes"};
            task.text = trim(text);
            store.save(doc);
            return {ExitCode::Success, "Updated " + doc.refName(ref.section, ref.task) + ": " + task.text};
        }
        // Interactive scroll: Enter keeps, text replaces and saves, :b back, :q quit.
        std::vector<std::pair<int, int>> order;
        for (size_t s = 0; s < doc.sections.size(); ++s)
            for (size_t t = 0; t < doc.sections[s].tasks.size(); ++t) order.push_back({(int)s, (int)t});
        if (order.empty()) return {ExitCode::Success, "Workflow has no tasks"};
        out() << "Editing workflow. Enter keeps a step, typed text replaces it and saves. "
                 ":b goes back, :q quits.\n";
        int changes = 0;
        for (size_t i = 0; i < order.size();) {
            auto [s, t] = order[i];
            auto& task = doc.sections[s].tasks[t];
            out() << "[" << i + 1 << "/" << order.size() << "] " << doc.refName(s, t) << " "
                  << (task.done ? "* " : "- ") << task.text << "\n";
            std::string ans = ask("> ");
            if (ans == "\x04" || ans == ":q") break;
            if (ans == ":b") { if (i > 0) --i; continue; }
            if (!trim(ans).empty()) {
                task.text = trim(ans);
                store.save(doc);
                ++changes;
                out() << "Saved " << doc.refName(s, t) << "\n";
            }
            ++i;
        }
        return {ExitCode::Success, std::to_string(changes) + " workflow step(s) edited"};
    }

    if (sub == "delete" || sub == "remove" || sub == "rm") {
        TaskRef ref;
        std::string err;
        if (!needRef(2, true, ref, err)) return {ExitCode::UsageError, err};
        std::string label = doc.refName(ref.section, ref.task);
        auto& tasks = doc.sections[ref.section].tasks;
        std::string text = tasks[ref.task].text;
        tasks.erase(tasks.begin() + ref.task);
        store.save(doc);
        return {ExitCode::Success, "Deleted " + label + ": " + text};
    }

    if (sub == "add") {
        TaskRef ref;
        std::string err;
        if (!needRef(2, false, ref, err)) return {ExitCode::UsageError, err};
        auto& sec = doc.sections[ref.section];
        std::string text = joinFrom(args, 3);
        if (trim(text).empty()) {
            text = ask("Add " + sec.name + " step: ");
            if (text == "\x04") text.clear();
        }
        text = trim(text);
        if (text.empty()) return {ExitCode::UsageError, "No step text supplied"};
        int pos = static_cast<int>(sec.tasks.size());
        if (ref.task >= 0 && ref.task < pos) pos = ref.task;
        sec.tasks.insert(sec.tasks.begin() + pos, {false, text});
        store.save(doc);
        return {ExitCode::Success, "Added " + doc.refName(ref.section, pos) + ": " + text};
    }

    if (sub == "update") {
        if (args.size() >= 3) {
            TaskRef ref;
            std::string err;
            if (!needRef(2, true, ref, err)) return {ExitCode::UsageError, err};
            auto& task = doc.sections[ref.section].tasks[ref.task];
            if (args.size() >= 4) {
                std::string s = lower(args[3]);
                if (s == "*" || s == "x" || s == kTimesSign || s == "done") task.done = true;
                else if (s == "-" || s == "todo" || s == "queued") task.done = false;
                else return {ExitCode::UsageError, "Status must be * (done) or - (queued)"};
            } else {
                task.done = !task.done;
            }
            store.save(doc);
            out() << doc.refName(ref.section, ref.task) << " " << (task.done ? "* " : "- ") << task.text << "\n";
            offerArchive(store, doc);
            return {ExitCode::Success, "Task status updated"};
        }
        out() << "Updating workflow. Enter * (done) or - (queued); Enter keeps, :b back, :q quits.\n";
        std::vector<std::pair<int, int>> order;
        for (size_t s = 0; s < doc.sections.size(); ++s)
            for (size_t t = 0; t < doc.sections[s].tasks.size(); ++t) order.push_back({(int)s, (int)t});
        int changes = 0;
        for (size_t i = 0; i < order.size();) {
            auto [s, t] = order[i];
            auto& task = doc.sections[s].tasks[t];
            out() << "[" << i + 1 << "/" << order.size() << "] " << doc.refName(s, t) << " "
                  << (task.done ? "* " : "- ") << task.text << "\n";
            std::string ans = trim(ask("status [*/-]> "));
            if (ans == "\x04" || ans == ":q" || ans == "q") break;
            if (ans == ":b") { if (i > 0) --i; continue; }
            if (ans == "*" || ans == "x" || ans == "X" || ans == kTimesSign) {
                if (!task.done) { task.done = true; ++changes; store.save(doc); }
            } else if (ans == "-") {
                if (task.done) { task.done = false; ++changes; store.save(doc); }
            } else if (!ans.empty()) {
                out() << "Please enter * or -\n";
                continue;
            }
            ++i;
        }
        out() << "Progress: " << doc.completedTasks() << "/" << doc.totalTasks() << " tasks completed\n";
        offerArchive(store, doc);
        return {ExitCode::Success, std::to_string(changes) + " task status change(s)"};
    }

    if (sub == "archive") {
        std::string dest = Archiver::archiveWorkflow({relativeToWorkflowDir(store.file())});
        if (dest.empty()) return {ExitCode::FilesystemError, "Archive failed"};
        store.save(WorkflowDocument::fromTemplate(store.config()));
        return {ExitCode::Success, "Workflow archived to " + dest};
    }

    return {ExitCode::UsageError, "Unknown workflow action: " + args[1], "",
            {"Use: glia workflow [status|edit|delete|add|update|archive|templates|extract|ssh|help]"}};
}

// ============================================================== taskbox ===
std::ostream& TaskboxCommand::out() const { return m_out ? *m_out : std::cout; }

CommandResult TaskboxCommand::runSearch(const std::vector<std::string>& args, int context) {
    if (args.size() < 3 || args[2].empty())
        return {ExitCode::UsageError, "Missing keyword", "", {"glia taskbox " + args[1] + " \"keyword\" [*1] [*2]"}};
    TaskboxEnv env = TaskboxEnv::load();
    std::string keyword = args[2];
    std::string ka = args.size() > 3 ? args[3] : "*1";
    std::string kb = args.size() > 4 ? args[4] : "*2";
    auto side = [&](const std::string& key, std::string& title, std::vector<std::string>& lines, int& count) {
        std::string path = env.resolvePath(key);
        count = 0;
        if (!env.has(key) && !fs::exists(path)) { title = key + " (not set)"; return; }
        title = path;
        if (!fs::exists(path)) { title += " (missing)"; return; }
        lines = TextSearch::formatHits(TextSearch::search(path, keyword, context, &count));
    };
    std::string ta, tb;
    std::vector<std::string> la, lb;
    int ca = 0, cb = 0;
    side(ka, ta, la, ca);
    side(kb, tb, lb, cb);
    int width = m_width > 0 ? m_width : TextSearch::terminalWidth();
    TextSearch::printSideBySide(out(), ta, la, ca, tb, lb, cb, width);
    return {ExitCode::Success, "\"" + keyword + "\": " + resultLabel(ca) + " / " + resultLabel(cb)};
}

CommandResult TaskboxCommand::execute(const std::vector<std::string>& args) {
    std::error_code ec;
    fs::create_directories(GliaPaths::workflowDir(), ec);
    std::string sub = args.size() > 1 ? lower(args[1]) : "list";

    if (sub == "store" || sub == "set") {
        if (args.size() < 4)
            return {ExitCode::UsageError, "Usage: glia taskbox store \"*1\" \"~/1/out.txt\""};
        TaskboxEnv env = TaskboxEnv::load();
        env.set(args[2], std::vector<std::string>(args.begin() + 3, args.end()));
        if (!env.save()) return {ExitCode::FilesystemError, "Unable to write " + GliaPaths::taskboxFile()};
        return {ExitCode::Success, "Stored " + args[2] + " -> " + joinFrom(args, 3)};
    }
    if (sub == "list" || sub == "show") {
        TaskboxEnv env = TaskboxEnv::load();
        out() << "Taskbox: " << GliaPaths::taskboxFile() << "\n";
        if (env.entries.empty()) out() << "  (no entries)\n";
        for (const auto& [k, v] : env.entries) {
            out() << "  " << k;
            for (const auto& s : v) out() << " \"" << s << "\"";
            out() << "\n";
        }
        return {ExitCode::Success, ""};
    }
    if (sub == "compare") {
        TaskboxEnv env = TaskboxEnv::load();
        std::string ka = args.size() > 2 ? args[2] : "*1";
        std::string kb = args.size() > 3 ? args[3] : "*2";
        std::string a = env.resolvePath(ka), b = env.resolvePath(kb);
        if (!fs::exists(a)) return {ExitCode::FilesystemError, "Not found for " + ka + ": " + a};
        if (!fs::exists(b)) return {ExitCode::FilesystemError, "Not found for " + kb + ": " + b};
        int diffs = Comparer::compare(a, b, out());
        if (diffs == 0) out() << "No differences.\n";
        return {ExitCode::Success, std::to_string(diffs) + " difference(s) between " + ka + " and " + kb};
    }
    if (sub == "search") return runSearch(args, 0);
    if (sub == "context") {
        int ctx = 10;
        auto it = m_meta.params.find("context_lines");
        if (it != m_meta.params.end() && std::atoi(it->second.c_str()) > 0) ctx = std::atoi(it->second.c_str());
        return runSearch(args, ctx);
    }
    return {ExitCode::UsageError, "Unknown taskbox action: " + args[1], "",
            {"Use: glia taskbox [store|list|compare|search|context]"}};
}

// =============================================================== review ===
std::ostream& ReviewCommand::out() const { return m_out ? *m_out : std::cout; }

CommandResult ReviewCommand::execute(const std::vector<std::string>& args) {
    std::error_code ec;
    fs::create_directories(GliaPaths::workflowDir(), ec);
    TaskboxEnv env = TaskboxEnv::load();
    std::string sub = args.size() > 1 ? args[1] : "";

    if (sub == "store" || sub == "add") {
        if (args.size() < 3) return {ExitCode::UsageError, "Usage: glia review store \"term1\" \"term2\""};
        std::vector<std::string> terms = sub == "add" ? env.get("review") : std::vector<std::string>{};
        terms.insert(terms.end(), args.begin() + 2, args.end());
        env.set("review", terms);
        if (!env.save()) return {ExitCode::FilesystemError, "Unable to write " + GliaPaths::taskboxFile()};
        return {ExitCode::Success, "Review terms: " + std::to_string(terms.size())};
    }

    auto terms = env.get("review");
    if (terms.empty())
        return {ExitCode::UsageError, "No review terms stored in " + GliaPaths::taskboxFile(), "",
                {"Add a line such as: review \"term1\" \"term2\" \"term3\"",
                 "or run: glia review store \"term1\" \"term2\""}};

    std::string key = sub.empty() ? "*1" : sub;
    std::string path = env.resolvePath(key);
    if (!env.has(key) && sub.empty())
        return {ExitCode::UsageError, "Default wildcard *1 is not set", "", {"glia taskbox store \"*1\" \"path\""}};
    if (!fs::exists(path)) return {ExitCode::FilesystemError, "Not found: " + path};

    out() << path << "\n";
    int total = 0;
    for (const auto& term : terms) {
        int count = 0;
        auto lines = TextSearch::formatHits(TextSearch::search(path, term, 0, &count));
        total += count;
        out() << "\n== \"" << term << "\": " << resultLabel(count) << "\n";
        for (const auto& l : lines) out() << "  " << l << "\n";
    }
    return {ExitCode::Success, std::to_string(terms.size()) + " review term(s), " + resultLabel(total)};
}

// ================================================================ clean ===
CommandResult CleanCommand::execute(const std::vector<std::string>&) {
    std::error_code ec;
    fs::path dir = GliaPaths::workflowDir();
    std::string dest;
    if (fs::is_directory(dir) && !fs::is_empty(dir, ec)) {
        dest = Archiver::archiveWorkflow();
        if (dest.empty()) return {ExitCode::FilesystemError, "Unable to archive " + dir.string()};
    }
    fs::remove_all(dir, ec);
    if (ec) return {ExitCode::FilesystemError, "Unable to reset " + dir.string() + ": " + ec.message()};
    WorkflowStore store(WorkflowConfig::resolve(workflowMeta(m_registry, m_meta)));
    if (!store.ensure()) return {ExitCode::FilesystemError, "Unable to recreate " + dir.string()};
    if (dest.empty()) return {ExitCode::Success, "Workflow directory reset (nothing to archive)"};
    return {ExitCode::Success, "Workflow archived to " + dest + " and reset"};
}

}
