#include "local_update.h"
#include "fs_utils.h"
#include "programs.h"
#include "string_utils.h"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace glia::util::update {

namespace {
using Paths = std::vector<std::string>;

struct Entry {
    std::string mode;
    std::string blob;  // both empty where there is no file
    bool operator==(const Entry& other) const;
};

bool Entry::operator==(const Entry& other) const {
    const bool same = mode == other.mode && blob == other.blob;
    return same;
}

using Tree = std::map<std::string, Entry>;

const char* const kSubmodule = "160000";
constexpr int kFewRemovals = 1;
constexpr int kFewFiles = 1;

Entry at(const Tree& tree, const std::string& path) {
    const auto found = tree.find(path);
    return found == tree.end() ? Entry() : found->second;
}

void put(Tree& tree, const std::string& path, const Entry& entry) {
    if (entry.mode.empty()) tree.erase(path);
    else tree[path] = entry;
}

bool isSubmodule(const Entry& entry) {
    const bool submodule = entry.mode == kSubmodule;
    return submodule;
}

bool isLink(const Entry& entry) {
    const bool link = entry.mode == "120000";
    return link;
}

bool isFile(const Entry& entry) {
    const bool file = entry.mode == "100644" || entry.mode == "100755";
    return file;
}

Paths splitNul(const std::string& text) {
    Paths parts;
    size_t start = 0;
    for (size_t end; (end = text.find('\0', start)) != std::string::npos; start = end + 1) {
        parts.push_back(text.substr(start, end - start));
    }
    return parts;
}

// "MODE BLOB STAGE<tab>PATH" of ls-files, or "MODE TYPE BLOB<tab>PATH" of ls-tree.
Tree readListing(const std::string& text, bool fromIndex) {
    Tree tree;
    for (const auto& record : splitNul(text)) {
        const size_t tab = record.find('\t');
        if (tab == std::string::npos) continue;
        std::istringstream words(record.substr(0, tab));
        std::string mode, second, third;
        words >> mode >> second >> third;
        if (fromIndex && third != "0") throw std::runtime_error("There are unmerged files. Resolve them first: " + record.substr(tab + 1));
        tree[record.substr(tab + 1)] = Entry{mode, fromIndex ? second : third};
    }
    return tree;
}

std::string firstLines(const std::string& text) {
    std::istringstream lines(text);
    std::string kept;
    int count = 0;
    for (std::string line; count < 6 && std::getline(lines, line);) {
        if (trim(line).empty()) continue;
        kept += (kept.empty() ? "" : "\n") + printable(line);
        ++count;
    }
    return kept;
}

Run git(const std::vector<std::string>& arguments, const fs::path& input = {}, const fs::path& output = {}) {
    Invocation invocation;
    invocation.program = "git";
    // A repository's fsmonitor setting is a program, and reading one mustn't run it.
    invocation.arguments = {"-c", "core.fsmonitor=false", "-c", "core.quotepath=false"};
    invocation.arguments.insert(invocation.arguments.end(), arguments.begin(), arguments.end());
    invocation.input = input;
    invocation.output = output;
    const Run finished = run(invocation);
    return finished;
}

std::string mustSucceed(const Run& result, const std::string& doing) {
    if (result.exitCode != 0) {
        const std::string why = firstLines(result.errors.empty() ? result.output : result.errors);
        throw std::runtime_error(doing + (why.empty() ? "" : ": " + why));
    }
    return result.output;
}

// A repository that glia was given.
struct Repository {
    fs::path root;
    fs::path gitDirectory;
    fs::path common;
    std::string head;  // empty before the first commit
    bool symlinks = true;  // false where links are checked out as files, as git for Windows does
    bool ignoresCase = false;  // as on Windows and macOS
    std::vector<std::string> conversion;  // its settings for how files are read

    Run call(const std::vector<std::string>& arguments, const fs::path& input = {}) const;
    std::string ask(const std::vector<std::string>& arguments, const std::string& doing) const;
};

Run Repository::call(const std::vector<std::string>& arguments, const fs::path& input) const {
    std::vector<std::string> all = {"-C", root.string()};
    all.insert(all.end(), arguments.begin(), arguments.end());
    const Run finished = git(all, input);
    return finished;
}

std::string Repository::ask(const std::vector<std::string>& arguments, const std::string& doing) const {
    const std::string output = mustSucceed(call(arguments), doing);
    return output;
}

Repository openRepository(const fs::path& path) {
    std::error_code error;
    Repository repository;
    repository.root = path;
    const Run top = repository.call({"rev-parse", "--show-toplevel"});
    if (top.exitCode != 0) {
        throw std::runtime_error("The local directory isn't a git repository: " + path.string() + "\n" + firstLines(top.errors));
    }
    const fs::path actual(trim(top.output));
    if (!fs::equivalent(actual, repository.root, error)) {
        throw std::runtime_error("The local directory is inside a repository. Give the repository's own directory: " + actual.string());
    }
    repository.gitDirectory = trim(repository.ask({"rev-parse", "--absolute-git-dir"}, "Unable to read the repository"));
    repository.common = repository.gitDirectory;
    std::ifstream shared(repository.gitDirectory / "commondir");  // in a linked worktree
    std::string line;
    if (shared && std::getline(shared, line)) repository.common = fs::canonical(repository.gitDirectory / trim(line));
    const Run head = repository.call({"rev-parse", "-q", "--verify", "HEAD"});
    if (head.exitCode == 0) repository.head = trim(head.output);
    for (const std::string key : {"core.autocrlf", "core.eol", "core.filemode", "core.symlinks", "core.ignorecase"}) {
        const Run value = repository.call({"config", "--get", key});
        if (value.exitCode != 0) continue;
        repository.conversion.push_back("-c");
        repository.conversion.push_back(key + "=" + trim(value.output));
    }
    const Run symlinks = repository.call({"config", "--type=bool", "--get", "core.symlinks"});
    repository.symlinks = symlinks.exitCode != 0 || trim(symlinks.output) != "false";
    const Run ignorecase = repository.call({"config", "--type=bool", "--get", "core.ignorecase"});
    repository.ignoresCase = ignorecase.exitCode == 0 && trim(ignorecase.output) == "true";
    return repository;
}

fs::path openDirectory(const std::string& typed, const std::string& which) {
    const std::string given = trim(typed);
    if (given.empty()) throw std::runtime_error("Give the " + which + " directory");
    const fs::path path(expandUser(given));
    std::error_code error;
    if (!fs::is_directory(path, error)) throw std::runtime_error("The " + which + " directory doesn't exist: " + given);
    const fs::path canonical = fs::canonical(path);
    return canonical;
}

bool within(const fs::path& inner, const fs::path& outer) {
    const auto differs = std::mismatch(outer.begin(), outer.end(), inner.begin(), inner.end());
    const bool inside = differs.first == outer.end();
    return inside;
}

// The directories above a path, the nearest last.
Paths parentsOf(const std::string& path) {
    Paths parents;
    for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1)) {
        parents.push_back(path.substr(0, slash));
    }
    return parents;
}

bool belowLink(const fs::path& root, const std::string& path) {
    bool linked = false;
    for (const auto& parent : parentsOf(path)) {
        std::error_code error;
        linked = linked || fs::is_symlink(fs::symlink_status(root / fs::u8path(parent), error));
    }
    return linked;
}

// What is at the path. An error other than there being nothing mustn't pass for a removed file.
fs::file_status statusOf(const fs::path& root, const std::string& path) {
    std::error_code error;
    const auto status = fs::symlink_status(root / fs::u8path(path), error);
    if (status.type() != fs::file_type::not_found && error) {
        throw std::runtime_error("Unable to read " + path + " in " + root.string() + ": " + error.message());
    }
    return status;
}

bool hidden(const std::string& path) {
    const size_t dot = path.rfind("/.");
    const bool hides = (!path.empty() && path[0] == '.') || dot != std::string::npos;
    return hides;
}

void appendFile(std::string& to, const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return;
    to.append(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (!to.empty() && to.back() != '\n') to += '\n';
}

struct Survey {
    Plan plan;
    Tree localTree;
};

// Does the work in a bare repository of its own. The source is only ever that repository's
// working tree, so it needs no .git, and none that it has is used.
class Engine {
public:
    Engine(const std::string& source, const std::string& local, ArtifactCheck isArtifact);
    Survey survey();
    std::string write(const Survey& survey);
    std::string commit(const Plan& applied, const std::string& message);

private:
    Run scratch(const std::vector<std::string>& arguments, const fs::path& input = {}, const fs::path& output = {}) const;
    std::string inScratch(const std::vector<std::string>& arguments, const std::string& doing, const fs::path& input = {}) const;
    Run over(const fs::path& worktree, const std::vector<std::string>& arguments, const fs::path& input = {}) const;
    fs::path listFile(const Paths& records);
    void load(const Tree& tree);
    std::string writeTree(const Tree& tree);
    Tree treeOf(const std::string& revision) const;
    Tree worktreeOf(const fs::path& root, const Tree& indexed, const Paths& paths);
    Paths listSource(std::set<std::string>& nested, Paths& ignored);
    Tree sourceTree(const Paths& files, const Tree& local);
    std::set<std::string> ignoredIn(const fs::path& worktree, const Paths& paths);
    std::set<std::string> ignoredByMissingRules(const Tree& local, const Paths& paths);
    void readUpstream(Plan& plan) const;

    fs::path m_source;
    Repository m_local;
    ArtifactCheck m_isArtifact;
    ScratchDirectory m_directory;
    fs::path m_git;
    int m_files = 0;
};

Engine::Engine(const std::string& source, const std::string& local, ArtifactCheck isArtifact)
    : m_source(openDirectory(source, "source")), m_local(openRepository(openDirectory(local, "local"))),
      m_isArtifact(std::move(isArtifact)) {
    if (within(m_source, m_local.root) || within(m_local.root, m_source)) {
        throw std::runtime_error("The source and local directories have to be two separate directories");
    }
    for (const char* state : {"MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD", "rebase-merge", "rebase-apply"}) {
        std::error_code error;
        if (fs::exists(m_local.gitDirectory / state, error)) {
            throw std::runtime_error("The local repository is in the middle of a merge, rebase, cherry-pick or revert. Finish that first");
        }
    }
    m_git = m_directory.path() / "scratch.git";
    std::vector<std::string> init = {"init", "-q", "--bare", "--template="};
    const Run format = m_local.call({"config", "--get", "extensions.objectformat"});
    if (format.exitCode == 0 && trim(format.output) == "sha256") init.push_back("--object-format=sha256");
    init.push_back(m_git.string());
    mustSucceed(git(init), "Unable to make a temporary repository");
    inScratch({"config", "core.bare", "false"}, "Unable to set up the temporary repository");

    fs::create_directories(m_git / "objects" / "info");
    fs::create_directories(m_git / "info");
    std::ofstream alternates(m_git / "objects" / "info" / "alternates", std::ios::binary);
    alternates << (m_local.common / "objects").generic_string() << "\n";
    alternates.close();

    // Rules that aren't in files of the tree: the local repository's, and the source's if it has any.
    std::string exclude, attributes;
    appendFile(exclude, m_local.common / "info" / "exclude");
    appendFile(exclude, m_source / ".git" / "info" / "exclude");
    appendFile(attributes, m_local.common / "info" / "attributes");
    std::ofstream excludeFile(m_git / "info" / "exclude", std::ios::binary);
    excludeFile << exclude;
    excludeFile.close();
    std::ofstream attributesFile(m_git / "info" / "attributes", std::ios::binary);
    attributesFile << attributes;
    attributesFile.close();
    if (!alternates || !excludeFile || !attributesFile) throw std::runtime_error("Unable to write to the temporary directory");
}

Run Engine::scratch(const std::vector<std::string>& arguments, const fs::path& input, const fs::path& output) const {
    std::vector<std::string> all = {"--git-dir=" + m_git.string()};
    all.insert(all.end(), arguments.begin(), arguments.end());
    const Run finished = git(all, input, output);
    return finished;
}

std::string Engine::inScratch(const std::vector<std::string>& arguments, const std::string& doing, const fs::path& input) const {
    const std::string output = mustSucceed(scratch(arguments, input), doing);
    return output;
}

// The temporary repository with a directory as its working tree, read as the local one reads files.
Run Engine::over(const fs::path& worktree, const std::vector<std::string>& arguments, const fs::path& input) const {
    std::vector<std::string> all = {"-C", worktree.string()};
    all.insert(all.end(), m_local.conversion.begin(), m_local.conversion.end());
    all.push_back("--git-dir=" + m_git.string());
    all.push_back("--work-tree=" + worktree.string());
    all.insert(all.end(), arguments.begin(), arguments.end());
    const Run finished = git(all, input);
    return finished;
}

// Paths go to git in files, as there can be more of them than a command line holds.
fs::path Engine::listFile(const Paths& records) {
    const fs::path file = m_directory.path() / ("list" + std::to_string(++m_files));
    std::ofstream out(file, std::ios::binary);
    for (const auto& record : records) out << record << '\0';
    out.close();
    if (!out) throw std::runtime_error("Unable to write to the temporary directory");
    return file;
}

void Engine::load(const Tree& tree) {
    inScratch({"read-tree", "--empty"}, "Unable to clear the temporary index");
    if (tree.empty()) return;
    Paths records;
    for (const auto& [path, entry] : tree) records.push_back(entry.mode + " " + entry.blob + "\t" + path);
    inScratch({"update-index", "-z", "--index-info"}, "Unable to list the files", listFile(records));
}

std::string Engine::writeTree(const Tree& tree) {
    load(tree);
    const std::string written = trim(inScratch({"write-tree"}, "Unable to write the file list"));
    return written;
}

Tree Engine::treeOf(const std::string& revision) const {
    if (revision.empty()) return Tree();
    const Tree tree = readListing(inScratch({"ls-tree", "-r", "-z", "--full-tree", revision}, "Unable to read " + revision), false);
    return tree;
}

// The paths as they are in the working tree, converted as git would to commit them. It starts
// from what is committed, so that line endings that were committed as they are stay so.
Tree Engine::worktreeOf(const fs::path& root, const Tree& indexed, const Paths& paths) {
    Tree before = indexed;
    Paths files;
    for (const auto& path : paths) {
        // No file is there if a directory took its place, or a link or a file one of its parents'.
        // That is looked at first, as a link can lead round in a circle.
        bool gone = belowLink(root, path);
        if (!gone) {
            const auto there = statusOf(root, path);
            gone = there.type() == fs::file_type::not_found || fs::is_directory(there);
        }
        if (gone) before.erase(path);
        else files.push_back(path);
    }
    if (files.empty()) return before;
    load(before);
    mustSucceed(over(root, {"update-index", "--add", "--remove", "--replace", "-z", "--stdin"}, listFile(files)),
                "Unable to read the files in " + root.string());
    const Tree tree = readListing(inScratch({"ls-files", "-s", "-z"}, "Unable to read the file list"), true);
    return tree;
}

// Every file of the source that isn't ignored. git knows of none of them, so all are "other".
Paths Engine::listSource(std::set<std::string>& nested, Paths& ignored) {
    load(Tree());
    const Run listed = over(m_source, {"ls-files", "-z", "--others", "--exclude-standard"});
    mustSucceed(listed, "Unable to list the source's files");
    // git goes on past rules and folders that it can't read, and what they hide mustn't be copied or removed.
    for (const char* sign : {"Permission denied", "could not open", "unable to access"}) {
        if (listed.errors.find(sign) != std::string::npos) {
            throw std::runtime_error("Part of the source can't be read, so nothing was compared: " + firstLines(listed.errors));
        }
    }
    Paths files;
    for (auto path : splitNul(listed.output)) {
        if (path.empty() || path.back() != '/') {
            files.push_back(path);
            continue;
        }
        path.pop_back();  // a repository inside the source
        nested.insert(path);
    }
    const Run left = over(m_source, {"ls-files", "-z", "--others", "--ignored", "--exclude-standard", "--directory"});
    for (const auto& path : splitNul(mustSucceed(left, "Unable to list the source's ignored files"))) ignored.push_back(path);
    return files;
}

Tree Engine::sourceTree(const Paths& files, const Tree& local) {
    Tree known;
    for (const auto& path : files) {
        const Entry entry = at(local, path);
        if (!entry.mode.empty() && !isSubmodule(entry)) known[path] = entry;
    }
    Tree tree = worktreeOf(m_source, known, files);

    // A zip made on Windows has no executable bits, and a FAT drive has them on everything.
    // Either says nothing of the files, so then they keep the modes that they have.
    int regular = 0;
    int executable = 0;
    bool localHasExecutables = false;
    for (const auto& [path, entry] : tree) {
        if (!isFile(entry)) continue;
        ++regular;
        if (entry.mode == "100755") ++executable;
        localHasExecutables = localHasExecutables || at(local, path).mode == "100755";
    }
    const bool none = executable == 0 && localHasExecutables;
    const bool all = regular > kFewFiles && executable == regular;
    if (!none && !all) return tree;
    for (auto& [path, entry] : tree) {
        if (!isFile(entry)) continue;
        const Entry before = at(local, path);
        entry.mode = isFile(before) ? before.mode : std::string("100644");
    }
    return tree;
}

// Of paths that needn't exist, those that the rules in the worktree match.
std::set<std::string> Engine::ignoredIn(const fs::path& worktree, const Paths& paths) {
    std::set<std::string> matched;
    Paths asked;
    // With ./ in front, a name that starts with a colon isn't read as a pattern.
    for (const auto& path : paths) {
        if (!belowLink(worktree, path)) asked.push_back("./" + path);
    }
    if (asked.empty()) return matched;
    load(Tree());
    const Run result = over(worktree, {"check-ignore", "--no-index", "-z", "--stdin"}, listFile(asked));
    if (result.exitCode != 1) mustSucceed(result, "Unable to read the ignore rules");  // 1 is for none
    for (const auto& path : splitNul(result.output)) matched.insert(path.substr(2));
    return matched;
}

// A source that was copied without its dotfiles has no rules, and the local repository's then hold.
std::set<std::string> Engine::ignoredByMissingRules(const Tree& local, const Paths& paths) {
    const std::string name = ".gitignore";
    const fs::path rules = m_directory.path() / "rules";
    fs::create_directories(rules);
    bool any = false;
    for (const auto& [path, entry] : local) {
        const size_t slash = path.rfind('/');
        if (!isFile(entry) || path.substr(slash == std::string::npos ? 0 : slash + 1) != name) continue;
        if (statusOf(m_source, path).type() != fs::file_type::not_found) continue;
        const fs::path file = rules / fs::u8path(path);
        fs::create_directories(file.parent_path());
        mustSucceed(scratch({"cat-file", "blob", entry.blob}, {}, file), "Unable to read the local ignore rules");
        any = true;
    }
    if (!any) return std::set<std::string>();
    const auto matched = ignoredIn(rules, paths);
    return matched;
}

void Engine::readUpstream(Plan& plan) const {
    if (plan.localHead.empty()) return;
    const Run named = m_local.call({"rev-parse", "--abbrev-ref", "@{upstream}"});
    if (named.exitCode != 0) return;
    plan.upstream = trim(named.output);
    const Run apart = m_local.call({"rev-list", "--left-right", "--count", "HEAD...@{upstream}"});
    if (apart.exitCode != 0) return;
    std::istringstream counts(apart.output);
    counts >> plan.ahead >> plan.behind;
}

Survey Engine::survey() {
    Survey result;
    Plan& plan = result.plan;
    plan.source = m_source;
    plan.local = m_local.root;
    plan.localHead = m_local.head;
    const Run branch = m_local.call({"symbolic-ref", "--short", "-q", "HEAD"});
    plan.branch = branch.exitCode == 0 ? trim(branch.output) : "(detached HEAD)";
    readUpstream(plan);

    result.localTree = treeOf(m_local.head);
    const Tree& local = result.localTree;
    plan.tracked = static_cast<int>(local.size());

    std::set<std::string> nested;
    const Paths files = listSource(nested, plan.ignoredInSource);
    if (files.empty()) throw std::runtime_error("The source directory has no files to take, so nothing was compared");
    const Tree source = sourceTree(files, local);

    bool sourceHasHidden = false;
    for (fs::directory_iterator entry(m_source), end; entry != end; ++entry) {
        const std::string name = entry->path().filename().string();
        sourceHasHidden = sourceHasHidden || (name[0] == '.' && name != ".git");
    }
    std::set<std::string> outsideCheckout;  // of a sparse checkout
    for (const auto& record : splitNul(m_local.ask({"ls-files", "-v", "-z"}, "Unable to list the local files"))) {
        if (record.size() > 2 && (record[0] == 'S' || record[0] == 's')) outsideCheckout.insert(record.substr(2));
    }

    std::set<std::string> considered;
    for (const auto& item : local) considered.insert(item.first);
    for (const auto& item : source) considered.insert(item.first);

    // Where case is ignored, a file and its other-case name are one file, which git can neither
    // remove and add by name nor commit.
    std::map<std::string, int> spellings;
    std::set<std::string> caseOnly;
    if (m_local.ignoresCase) {
        for (const auto& path : considered) ++spellings[toLower(path)];
        for (const auto& path : considered) {
            if (spellings[toLower(path)] > 1) caseOnly.insert(path);
        }
    }

    Paths differing;
    for (const auto& path : considered) {
        const Entry s = at(source, path);
        const Entry l = at(local, path);
        if (s == l) continue;
        bool inRepository = isSubmodule(l) || isSubmodule(s) || nested.count(path) > 0;
        bool linkInTheWay = false;
        for (const auto& parent : parentsOf(path)) {
            inRepository = inRepository || nested.count(parent) > 0 || isSubmodule(at(local, parent));
            // A link that the update itself takes away is no obstacle.
            const bool linked = fs::is_symlink(statusOf(m_local.root, parent));
            const bool goes = !at(local, parent).mode.empty() && at(source, parent).mode.empty();
            // Nor is the source's link, written where the files of a directory were.
            bool replacement = false;
            if (linked && s.mode.empty() && fs::is_symlink(statusOf(m_source, parent))) {
                const fs::path name = fs::u8path(parent);
                replacement = !at(source, parent).mode.empty() && fs::read_symlink(m_local.root / name) == fs::read_symlink(m_source / name);
            }
            linkInTheWay = linkInTheWay || (linked && !goes && !replacement);
            if (linked) break;
        }
        // git apply writes a link as a file there, which would then differ from what was planned.
        const bool link = !m_local.symlinks && (isLink(s) || isLink(l));
        if (inRepository) plan.excluded.push_back({Reason::Submodule, path});
        else if (link) plan.skipped.push_back({Reason::Link, path});
        else if (caseOnly.count(path)) plan.skipped.push_back({Reason::Case, path});
        else if (linkInTheWay || outsideCheckout.count(path)) plan.skipped.push_back({Reason::Blocked, path});
        else differing.push_back(path);
    }

    Paths absent;
    for (const auto& path : differing) {
        if (at(source, path).mode.empty()) absent.push_back(path);
    }
    const auto ignoredBySource = ignoredIn(m_source, absent);
    const auto ignoredByLocal = ignoredByMissingRules(local, differing);

    std::map<std::string, Change> wanted;
    for (const auto& path : differing) {
        const Entry s = at(source, path);
        const Entry l = at(local, path);
        if (ignoredByLocal.count(path) || ignoredBySource.count(path)) {
            plan.excluded.push_back({Reason::Ignored, path});
            continue;
        }
        if (s.mode.empty()) {
            // Removed means that it isn't there. What is there and wasn't listed is ignored, or can't be copied.
            bool there = false;
            bool replacedParent = false;
            for (const auto& parent : parentsOf(path)) {
                const auto status = statusOf(m_source, parent);
                if (status.type() == fs::file_type::not_found || fs::is_directory(status)) continue;
                replacedParent = true;
                there = at(source, parent).mode.empty();
                break;
            }
            if (!replacedParent) {
                const auto status = statusOf(m_source, path);
                there = status.type() != fs::file_type::not_found && !fs::is_directory(status);
            }
            if (there) {
                plan.excluded.push_back({Reason::Ignored, path});
            } else if (!sourceHasHidden && hidden(path)) {
                plan.excluded.push_back({Reason::Hidden, path});
            } else {
                wanted[path] = Change{Action::Remove, path, "", ""};
            }
            continue;
        }
        if (l.mode.empty() && isFile(s) && m_isArtifact && m_isArtifact(m_source / fs::u8path(path))) {
            plan.excluded.push_back({Reason::Artifact, path});
            continue;
        }
        wanted[path] = Change{l.mode.empty() ? Action::Add : Action::Replace, path, s.mode, s.blob};
    }

    std::set<std::string> touched;
    const std::string status = m_local.ask({"--no-optional-locks", "status", "--porcelain", "-z", "--untracked-files=all", "--no-renames"},
                                           "Unable to read the local repository's changes");
    for (const auto& record : splitNul(status)) {
        if (record.size() > 3 && wanted.count(record.substr(3))) touched.insert(record.substr(3));
    }
    // status doesn't list an ignored file, which is as much in the way of an added one.
    for (const auto& [path, change] : wanted) {
        // Nor does it always list what was removed from below a link, as when the link leads round in a circle.
        if (change.removes() && belowLink(m_local.root, path)) touched.insert(path);
        if (change.action != Action::Add || belowLink(m_local.root, path)) continue;
        const auto there = statusOf(m_local.root, path);
        if (there.type() != fs::file_type::not_found && !fs::is_directory(there)) touched.insert(path);
    }
    if (!touched.empty()) {
        const Paths paths(touched.begin(), touched.end());
        const Tree now = worktreeOf(m_local.root, local, paths);
        const Tree staged = readListing(m_local.ask({"ls-files", "-s", "-z"}, "Unable to read the local index"), true);
        for (const auto& path : paths) {
            Change& change = wanted[path];
            const Entry target{change.mode, change.blob};
            const Entry index = at(staged, path);
            // What an earlier update wrote and wasn't committed is ready to be.
            if (at(now, path) == target && (index == target || index == at(local, path))) {
                change.action = Action::Ready;
            } else {
                wanted.erase(path);
                plan.skipped.push_back({Reason::Uncommitted, path});
            }
        }
    }

    // A file can't be where a directory stays, nor the other way around. Leaving one can block another.
    for (bool settled = false; !settled;) {
        settled = true;
        Tree after = local;
        for (const auto& [path, change] : wanted) put(after, path, Entry{change.mode, change.blob});
        std::set<std::string> directories;
        for (const auto& item : after) {
            for (const auto& parent : parentsOf(item.first)) directories.insert(parent);
        }
        Paths blocked;
        for (const auto& [path, change] : wanted) {
            if (change.removes() || change.action == Action::Ready) continue;
            bool inTheWay = directories.count(path) > 0;
            for (const auto& parent : parentsOf(path)) {
                inTheWay = inTheWay || after.count(parent) > 0;
                const auto there = statusOf(m_local.root, parent);
                if (there.type() == fs::file_type::not_found || fs::is_directory(there)) continue;
                const auto going = wanted.find(parent);
                inTheWay = inTheWay || going == wanted.end() || !going->second.removes();
                break;
            }
            if (!inTheWay && !belowLink(m_local.root, path) && fs::is_directory(statusOf(m_local.root, path))) {
                // Only a directory that the update empties can give way to a file.
                const fs::path directory = m_local.root / fs::u8path(path);
                for (fs::recursive_directory_iterator entry(directory), end; entry != end && !inTheWay; ++entry) {
                    if (!entry->is_symlink() && entry->is_directory()) continue;
                    const auto going = wanted.find(entry->path().lexically_relative(m_local.root).generic_u8string());
                    inTheWay = going == wanted.end() || !going->second.removes();
                }
            }
            if (inTheWay) blocked.push_back(path);
        }
        for (const auto& path : blocked) {
            wanted.erase(path);
            plan.skipped.push_back({Reason::Blocked, path});
            settled = false;
        }
    }

    for (const auto& item : wanted) plan.changes.push_back(item.second);
    std::stable_partition(plan.changes.begin(), plan.changes.end(), [](const Change& change) {
        const bool first = change.removes();
        return first;
    });
    for (auto* list : {&plan.skipped, &plan.excluded}) {
        std::sort(list->begin(), list->end(), [](const Left& left, const Left& right) {
            const bool before = left.path < right.path;
            return before;
        });
    }
    return result;
}

std::string Engine::write(const Survey& survey) {
    Tree target = survey.localTree;
    bool writes = false;
    for (const auto& change : survey.plan.changes) {
        if (change.action == Action::Ready) continue;
        put(target, change.path, Entry{change.mode, change.blob});
        writes = true;
    }
    if (!writes) return "";
    const std::string before = writeTree(survey.localTree);
    const std::string after = writeTree(target);
    const fs::path patch = m_directory.path() / "update.patch";
    inScratch({"diff-tree", "-r", "-p", "--binary", "--full-index", "--no-renames", "--no-ext-diff", "--no-textconv", "--no-color",
               "--src-prefix=a/", "--dst-prefix=b/", "--output=" + patch.string(), before, after},
              "Unable to work out the changes");
    // git apply checks every file before it writes any.
    const Run applied = m_local.call({"apply", "--whitespace=nowarn", patch.string()});
    return applied.exitCode == 0 ? "" : "The update couldn't be written: " + firstLines(applied.errors);
}

bool sameChanges(const std::vector<Change>& shown, const std::vector<Change>& current, bool applied) {
    if (shown.size() != current.size()) return false;
    for (size_t i = 0; i < shown.size(); ++i) {
        const Change& a = shown[i];
        const Change& b = current[i];
        if (a.path != b.path || a.mode != b.mode || a.blob != b.blob) return false;
        if (applied ? b.action != Action::Ready : a.action != b.action) return false;
    }
    return true;
}

std::string Engine::commit(const Plan& applied, const std::string& message) {
    if (trim(message).empty()) return "A commit needs a message";
    const Survey now = survey();
    const bool same = now.plan.localHead == applied.localHead && sameChanges(applied.changes, now.plan.changes, true);
    if (!same) return "The files changed after the update, so they weren't committed. Run Update Local again to review them";
    std::set<std::string> becameFiles, becameDirectories;
    for (const auto& change : applied.changes) {
        if (change.removes()) continue;
        becameFiles.insert(change.path);
        for (const auto& parent : parentsOf(change.path)) becameDirectories.insert(parent);
    }
    Paths all, present;
    for (const auto& change : applied.changes) {
        // git can't commit a removal by name once a directory, a file or a link has taken the
        // place. What took it stands for the removal in the commit.
        bool takenOver = change.removes() && becameDirectories.count(change.path) > 0;
        if (change.removes()) {
            for (const auto& parent : parentsOf(change.path)) takenOver = takenOver || becameFiles.count(parent) > 0;
        }
        if (!takenOver) all.push_back(change.path);
        if (!change.removes() && at(now.localTree, change.path).mode.empty()) present.push_back(change.path);
    }
    if (!present.empty()) {
        const Run added = m_local.call({"--literal-pathspecs", "add", "-f", "--pathspec-from-file=" + listFile(present).string(),
                                        "--pathspec-file-nul"});
        if (added.exitCode != 0) return "Unable to add the files: " + firstLines(added.errors);
    }
    const fs::path text = m_directory.path() / "message";
    std::ofstream(text, std::ios::binary) << trim(message) << "\n";
    // Only these paths, so that what else is staged stays staged.
    const Run committed = m_local.call({"--literal-pathspecs", "commit", "-q", "--only", "--cleanup=whitespace", "-F", text.string(),
                                        "--pathspec-from-file=" + listFile(all).string(), "--pathspec-file-nul"});
    if (committed.exitCode == 0) return "";
    const std::string why = committed.errors.empty() ? committed.output : committed.errors;
    return "git didn't commit: " + firstLines(why);
}

}  // namespace

bool Change::removes() const {
    const bool gone = mode.empty();
    return gone;
}

int Plan::count(Action action) const {
    int total = 0;
    for (const auto& change : changes) {
        if (change.action == action) ++total;
    }
    return total;
}

bool Plan::removesMost() const {
    const int removals = count(Action::Remove);
    const bool most = removals > kFewRemovals && removals * 2 > tracked;
    return most;
}

char letter(Action action) {
    switch (action) {
        case Action::Add: return 'A';
        case Action::Replace: return 'M';
        case Action::Remove: return 'D';
        case Action::Ready: return '=';
    }
    return '?';
}

const char* describe(Action action) {
    switch (action) {
        case Action::Add: return "added";
        case Action::Replace: return "replaced";
        case Action::Remove: return "removed";
        case Action::Ready: return "updated already, not committed yet";
    }
    return "";
}

const char* describe(Reason reason) {
    switch (reason) {
        case Reason::Uncommitted: return "has uncommitted local changes";
        case Reason::Blocked: return "a file, directory or link is in the way";
        case Reason::Ignored: return "is ignored";
        case Reason::Artifact: return "is a compiled file that isn't tracked";
        case Reason::Submodule: return "is in a repository of its own";
        case Reason::Hidden: return "is hidden, and the source has no hidden files";
        case Reason::Case: return "differs from another file only in letter case, which this repository ignores (core.ignorecase=true)";
        case Reason::Link: return "is a symbolic link, and this repository checks links out as files (core.symlinks=false)";
    }
    return "";
}

Plan prepare(const std::string& source, const std::string& local, const ArtifactCheck& isArtifact) {
    Plan plan;
    try {
        Engine engine(source, local, isArtifact);
        plan = engine.survey().plan;
    } catch (const std::exception& error) {
        plan.problem = error.what();
    }
    return plan;
}

std::string apply(const Plan& shown, const ArtifactCheck& isArtifact) {
    std::string problem;
    try {
        Engine engine(shown.source.string(), shown.local.string(), isArtifact);
        const Survey current = engine.survey();
        const bool same = current.plan.localHead == shown.localHead && sameChanges(shown.changes, current.plan.changes, false);
        problem = same ? engine.write(current) : "The directories changed after the preview, so nothing was written. Run Update Local again";
    } catch (const std::exception& error) {
        problem = error.what();
    }
    return problem;
}

std::string suggestedMessage(const Plan& plan) {
    const std::string message = "Update from " + plan.source.filename().string();
    return message;
}

std::string commit(const Plan& applied, const std::string& message, const ArtifactCheck& isArtifact) {
    std::string problem;
    try {
        Engine engine(applied.source.string(), applied.local.string(), isArtifact);
        problem = engine.commit(applied, message);
    } catch (const std::exception& error) {
        problem = error.what();
    }
    return problem;
}

}
