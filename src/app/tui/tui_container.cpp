#include "tui_container.h"
#include "tui_screen.h"
#include "../../platform/platform.h"
#include "../../util/fs_utils.h"
#include "../../util/i18n.h"
#include "../../util/repo_archive.h"
#include "../../util/user_files.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>
#include <system_error>

namespace glia::app {

namespace fs = std::filesystem;
using glia::util::printable;
using glia::util::startsWith;
using glia::util::trim;
using glia::util::i18n::tr;
using glia::util::i18n::trText;

namespace {
constexpr int kMinLeftWidth = 38;
constexpr int kMinRightWidth = 30;
constexpr int kMinLabel = 12;  // left of a field's label beside its buttons
constexpr size_t kFailureLines = 6;
constexpr size_t kLargestFile = 1000000;  // bytes that can be viewed

const std::string kNameCharacters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-";
const std::string kHexDigits = "0123456789abcdefABCDEF";

bool isContainerName(const std::string& s) {
    if (s.empty() || s.find_first_of("_.-") == 0) return false;
    return s.find_first_not_of(kNameCharacters) == std::string::npos;
}

bool isCommitHash(const std::string& s) {
    if (s.size() < 4 || s.size() > 64) return false;
    return s.find_first_not_of(kHexDigits) == std::string::npos;
}

std::vector<std::string> split(const std::string& s, char separator) {
    std::vector<std::string> parts;
    std::stringstream stream(s);
    for (std::string part; std::getline(stream, part, separator);) {
        if (!part.empty()) parts.push_back(part);
    }
    return parts;
}

// The absolute form of a path in the container. Relative paths start at the home directory.
std::string containerPath(const std::string& home, const std::string& path) {
    std::string full = path;
    if (path == "~" || startsWith(path, "~/")) full = home + path.substr(1);
    else if (path[0] != '/') full = home + "/" + path;

    std::vector<std::string> kept;
    for (const auto& part : split(full, '/')) {
        if (part == "..") {
            if (!kept.empty()) kept.pop_back();
        } else if (part != ".") {
            kept.push_back(part);
        }
    }
    std::string result;
    for (const auto& part : kept) result += "/" + part;
    return result.empty() ? "/" : result;
}

std::string join(const std::string& directory, const std::string& name) {
    const std::string separator = directory == "/" ? "" : "/";
    return directory + separator + name;
}
}

std::string yamlString(const std::string& value) {
    std::string out = "\"";
    for (char c : value) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

// Reads a YAML scalar, with or without quotes.
bool yamlUnquote(const std::string& text, std::string& value) {
    value.clear();
    if (text.empty() || (text[0] != '"' && text[0] != '\'')) {
        value = trim(text.substr(0, text[0] == '#' ? 0 : text.find(" #")));
        return true;
    }
    for (size_t i = 1; i < text.size(); ++i) {
        if (text[i] == text[0]) {
            const std::string rest = trim(text.substr(i + 1));
            return rest.empty() || rest[0] == '#';
        }
        if (text[0] == '"' && text[i] == '\\' && i + 1 < text.size()) ++i;
        value += text[i];
    }
    return false;
}

std::string repositoryDirectory(const std::string& url) {
    auto dropSuffix = [](std::string& s, const std::string& suffix) {
        if (s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0) {
            s.resize(s.size() - suffix.size());
        }
    };
    std::string name = url;
    while (!name.empty() && name.back() == '/') name.pop_back();
    dropSuffix(name, "/.git");
    const auto separator = name.find_last_of("/:");
    if (separator != std::string::npos) name = name.substr(separator + 1);
    dropSuffix(name, ".git");

    const bool usable = !name.empty() && name != "." && name != ".." && name[0] != '-' &&
                        name.find_first_not_of(kNameCharacters) == std::string::npos;
    return usable ? name : std::string();
}

ContainerWorkspace::ContainerWorkspace(fs::path hostDir, Runner runner)
    : m_hostDir(std::move(hostDir)), m_runner(std::move(runner)) {}

const std::string ContainerWorkspace::kConfigName = "glia_container.yaml";

const std::vector<ContainerWorkspace::FieldInfo>& ContainerWorkspace::fieldInfo() {
    static const std::vector<FieldInfo> info = {
        {"1", "Container ID", "ID or name of a running container, as docker ps lists it.", "container_id", "2",
         &Fields::containerId},
        {"2", "Repository URL", "What git clone gets, such as https://host/org/repo.git.", "repository_url", "3",
         &Fields::repositoryUrl},
        {"3", "Commit hash", "The commit to start from: 4 to 64 hex digits.", "commit_hash", "S", &Fields::commitHash},
        {"4", "Path in the container", "File or directory to copy. Relative paths start at home.", "copy_path", "P",
         &Fields::copyPath},
    };
    return info;
}

const std::vector<ContainerWorkspace::ButtonInfo>& ContainerWorkspace::buttonInfo() {
    static const std::vector<ButtonInfo> info = {
        {"S", "Setup", "Clone, check out the commit, and copy REPO_start.tar to the host."},
        {"A", "Archive", "Copy the repository as it is now to the host, as REPO_end.tar."},
        {"C", "Clean", "Remove the repository and archives from the container. Asks first."},
        {"M", "Make Patch", "Write what changed since the commit to REPO.patch, in the container."},
        {"K", "Copy Patch", "Copy REPO.patch to the host, as Make Patch last wrote it."},
        {"P", "Copy", "Copy the path above to the host, file by file for a directory."},
        {"U", "Push Changes", "Commit the changes in REPO_end.tar on main and push them to origin. Asks first."},
        {"W", "Save config", "Write the fields to " + kConfigName + ", which is loaded when glia starts here."},
    };
    return info;
}

bool ContainerWorkspace::isSaved(const FieldInfo& field) const {
    const std::string& saved = m_saved.*field.value;
    return !saved.empty() && fields.*field.value == saved;
}

void ContainerWorkspace::revert(const FieldInfo& field) {
    const std::string& saved = m_saved.*field.value;
    if (!saved.empty()) fields.*field.value = saved;
}

ContainerWorkspace::Config ContainerWorkspace::loadConfig() {
    const fs::path path = m_hostDir / kConfigName;
    std::error_code error;
    if (!fs::exists(fs::symlink_status(path, error))) return m_config;

    auto unusable = [&](const std::string& reason) {
        m_config = Config::Unusable;
        fail("Unable to load " + kConfigName + ": " + reason);
        return m_config;
    };
    if (!fs::is_regular_file(path, error)) return unusable("it can't be read");
    std::ifstream file(path);
    if (!file) return unusable("it can't be read");
    Fields loaded;
    int number = 0;
    for (std::string line; std::getline(file, line);) {
        ++number;
        line = trim(line);
        if (line.empty() || line[0] == '#' || line == "---") continue;
        const auto colon = line.find(':');
        std::string value;
        const bool setting = colon != std::string::npos && yamlUnquote(trim(line.substr(colon + 1)), value);
        if (!setting || printable(value) != value) return unusable("line " + std::to_string(number) + " isn't a setting");
        for (const auto& field : fieldInfo()) {
            if (trim(line.substr(0, colon)) == field.configKey) loaded.*field.value = value;
        }
    }
    fields = m_saved = loaded;
    m_config = Config::Loaded;
    info("Loaded " + kConfigName);
    return m_config;
}

bool ContainerWorkspace::saveConfig() {
    m_log.assign(1, {Status::Heading, "Save config"});
    redraw();
    const bool replace = m_config != Config::Unusable ||
                         (m_confirm && m_confirm("Replace " + kConfigName + ", which couldn't be loaded?"));
    if (!replace) return fail("Cancelled: nothing was saved");
    const fs::path path = m_hostDir / kConfigName;
    std::string text = "# Container workspace fields, loaded when glia starts in this directory.\n";
    for (const auto& field : fieldInfo()) text += field.configKey + ": " + yamlString(fields.*field.value) + "\n";
    // The URL can hold a password or token, and the directory can be someone else's repository.
    const std::string problem = glia::util::writePrivately(path, text);
    if (!problem.empty()) return fail(problem);
    m_saved = fields;
    m_config = Config::Loaded;
    m_log.push_back({Status::Ok, "Saved " + kConfigName});
    redraw();
    return true;
}

void ContainerWorkspace::adopt(const Fields& values) {
    fields = m_saved = values;
    if (m_config != Config::Unusable) m_config = Config::Loaded;
    redraw();
}

void ContainerWorkspace::forget() {
    fields = m_saved = Fields();
    if (m_config != Config::Unusable) m_config = Config::None;
    redraw();
}

bool ContainerWorkspace::hasUnsavedFields() const {
    for (const auto& field : fieldInfo()) {
        if (!(fields.*field.value).empty() && !isSaved(field)) return true;
    }
    return false;
}

void ContainerWorkspace::redraw() const {
    if (m_redraw) m_redraw();
}

bool ContainerWorkspace::fail(const std::string& reason) {
    m_log.push_back({Status::Failed, printable(reason)});
    redraw();
    return false;
}

void ContainerWorkspace::info(const std::string& text) {
    m_log.push_back({Status::Info, printable(text)});
    redraw();
}

bool ContainerWorkspace::begin(const std::string& action, bool needsRepository) {
    m_log.assign(1, {Status::Heading, action});
    redraw();
    if (!isContainerName(fields.containerId)) return fail("Enter a valid container ID");
    if (needsRepository) {
        m_directory = repositoryDirectory(fields.repositoryUrl);
        if (m_directory.empty()) return fail("Enter a valid repository URL");
    }
    return true;
}

glia::util::ExecResult ContainerWorkspace::step(const std::string& label, const std::vector<std::string>& dockerArgs) {
    std::vector<std::string> program = {"docker"};
    program.insert(program.end(), dockerArgs.begin(), dockerArgs.end());
    return run(label, program);
}

glia::util::ExecResult ContainerWorkspace::run(const std::string& label, const std::vector<std::string>& program) {
    const std::string command = glia::util::commandLine(program, true);
    m_log.push_back({Status::Running, printable(label)});
    m_liveOutput.clear();
    redraw();
    // git reports progress far more often than the screen needs to change.
    using Clock = std::chrono::steady_clock;
    auto lastDraw = Clock::now();
    auto result = m_runner(command, [&](const std::string& line) {
        m_liveOutput = printable(line);
        if (Clock::now() - lastDraw < std::chrono::milliseconds(100)) return;
        redraw();
        lastDraw = Clock::now();
    });
    m_liveOutput.clear();
    m_log.back().status = result.exitCode == 0 ? Status::Ok : Status::Failed;
    if (result.exitCode != 0) {
        std::string text = result.output;
        std::replace(text.begin(), text.end(), '\r', '\n');
        const auto lines = split(text, '\n');
        for (size_t i = lines.size() > kFailureLines ? lines.size() - kFailureLines : 0; i < lines.size(); ++i) {
            m_log.push_back({Status::Output, printable(lines[i])});
        }
        if (lines.empty()) m_log.push_back({Status::Info, "Exit code " + std::to_string(result.exitCode)});
    }
    redraw();
    return result;
}

bool ContainerWorkspace::findHome() {
    const auto result = step("Find the home directory", {"exec", fields.containerId, "sh", "-c", "cd && pwd"});
    if (result.exitCode != 0) return false;
    m_home = result.output;
    while (!m_home.empty() && (m_home.back() == '\n' || m_home.back() == '\r')) m_home.pop_back();
    const bool absolute = !m_home.empty() && m_home[0] == '/' && m_home.find('\n') == std::string::npos;
    if (!absolute) return fail("Unexpected home directory: " + m_home);
    return true;
}

bool ContainerWorkspace::confirmOverwrite(const std::vector<fs::path>& hostPaths) {
    std::vector<fs::path> existing;
    for (const auto& path : hostPaths) {
        std::error_code error;
        if (fs::exists(fs::symlink_status(path, error))) existing.push_back(path);
    }
    if (existing.empty()) return true;
    std::string question = "Overwrite " + existing.front().string();
    if (existing.size() > 1) question += " and " + std::to_string(existing.size() - 1) + " more";
    if (m_confirm && m_confirm(printable(question) + " on the host?")) return true;
    return fail("Cancelled: nothing was overwritten");
}

bool ContainerWorkspace::copyFile(const std::string& path, const fs::path& hostPath) {
    const std::string name = hostPath.lexically_relative(m_hostDir).generic_string();
    return step("Copy " + name + " to the host",
                {"cp", "-L", fields.containerId + ":" + path, hostPath.string()}).exitCode == 0;
}

bool ContainerWorkspace::archiveToHost(const std::string& suffix) {
    const std::string name = m_directory + suffix + ".tar";
    return step("Create " + name,
                {"exec", "-w", m_home, fields.containerId, "tar", "-cf", name, m_directory}).exitCode == 0 &&
           copyFile(join(m_home, name), m_hostDir / name);
}

bool ContainerWorkspace::setup() {
    if (!begin("Setup", true)) return false;
    if (!isCommitHash(fields.commitHash)) return fail("Enter a valid commit hash");
    if (!confirmOverwrite({m_hostDir / (m_directory + "_start.tar")})) return false;
    if (!findHome()) return false;

    const std::string& id = fields.containerId;
    if (step("Clone " + m_directory, {"exec", "-w", m_home, id, "git", "clone", "--progress", "--",
                                      fields.repositoryUrl, m_directory}).exitCode != 0) return false;
    m_cloned.insert({id, m_directory});
    // --detach makes git read the hash as a commit, never as a file name.
    if (step("Check out " + fields.commitHash, {"exec", "-w", join(m_home, m_directory), id, "git", "checkout",
                                                  "--detach", fields.commitHash}).exitCode != 0 ||
        !archiveToHost("_start")) {
        info("The clone is still in the container. Use Clean before running Setup again.");
        return false;
    }
    info("Ready to edit " + join(m_home, m_directory));
    return true;
}

bool ContainerWorkspace::archive() {
    if (!begin("Archive", true)) return false;
    if (!confirmOverwrite({m_hostDir / (m_directory + "_end.tar")})) return false;
    if (!findHome() || !archiveToHost("_end")) return false;
    info("Archive finished");
    return true;
}

bool ContainerWorkspace::makePatch() {
    if (!begin("Make Patch", true)) return false;
    if (!isCommitHash(fields.commitHash)) return fail("Enter the commit hash that Setup started from");
    if (!findHome()) return false;
    // A separate index takes in files that git doesn't know yet, and leaves what is staged in
    // the repository alone. The patch replaces an older one only once it is complete.
    const std::string script =
        "patch=\"$PWD/$1.patch\" && cd \"$1\" && GIT_INDEX_FILE=\"$(git rev-parse --absolute-git-dir)/glia_patch_index\" && "
        "export GIT_INDEX_FILE && rm -f \"$GIT_INDEX_FILE\" && git read-tree \"$2^{commit}\" && git add -A && "
        "git diff --cached --binary --no-color --no-ext-diff --no-textconv --src-prefix=a/ --dst-prefix=b/ \"$2^{commit}\" > \"$patch.tmp\"; "
        "result=$?; rm -f \"$GIT_INDEX_FILE\"; "
        "if [ $result -eq 0 ] && [ ! -s \"$patch.tmp\" ]; then echo \"Nothing has changed since $2\"; result=1; fi; "
        "if [ $result -eq 0 ]; then mv \"$patch.tmp\" \"$patch\"; else rm -f \"$patch.tmp\"; exit $result; fi";
    if (step("Create " + m_directory + ".patch", {"exec", "-w", m_home, fields.containerId, "sh", "-c", script, "sh",
                                                  m_directory, fields.commitHash}).exitCode != 0) return false;
    info("Copy Patch brings it to the host");
    return true;
}

bool ContainerWorkspace::copyPatch() {
    if (!begin("Copy Patch", true)) return false;
    const std::string name = m_directory + ".patch";
    if (!findHome()) return false;
    const std::string check = "if [ ! -f \"$1\" ]; then echo 'There is no patch yet. Use Make Patch first.'; exit 1; fi";
    if (step("Look up " + name, {"exec", fields.containerId, "sh", "-c", check, "sh", join(m_home, name)}).exitCode != 0) return false;
    if (!confirmOverwrite({m_hostDir / name}) || !copyFile(join(m_home, name), m_hostDir / name)) return false;
    info("Apply it with: git apply " + name);
    return true;
}

bool ContainerWorkspace::clean() {
    // Everything set up in this container, and the repository in the field, which may be
    // from an earlier session.
    const std::string current = repositoryDirectory(fields.repositoryUrl);
    std::set<std::string> directories;
    for (const auto& [container, directory] : m_cloned) {
        if (container == fields.containerId) directories.insert(directory);
    }
    if (!current.empty()) directories.insert(current);
    if (!begin("Clean", directories.empty()) || !findHome()) return false;

    std::vector<std::string> args = {"exec", fields.containerId, "rm", "-rf", "--"};
    std::string question = "Remove from the container, with any edits that aren't archived:\n";
    for (const auto& directory : directories) {
        for (const char* suffix : {"", "_start.tar", "_end.tar", ".patch"}) {
            args.push_back(join(m_home, directory + suffix));
            question += "  " + printable(args.back()) + "\n";
        }
    }
    if (!m_confirm || !m_confirm(question + "Continue?")) return fail("Cancelled: nothing was removed");
    if (step("Remove repositories and archives", args).exitCode != 0) return false;
    for (const auto& directory : directories) m_cloned.erase({fields.containerId, directory});
    info("Clean finished");
    return true;
}

bool ContainerWorkspace::copy() {
    if (!begin("Copy", false)) return false;
    if (fields.copyPath.empty()) return fail("Enter a path to copy");
    if (!findHome()) return false;

    const std::string& id = fields.containerId;
    const std::string source = containerPath(m_home, fields.copyPath);
    if (source == "/") return fail("Enter a path below /");
    const fs::path target = m_hostDir / source.substr(source.rfind('/') + 1);

    const auto kind = step("Look up " + source, {"exec", id, "sh", "-c",
        "if [ -d \"$1\" ]; then echo directory; elif [ -e \"$1\" ]; then echo file; else echo 'No such path'; exit 1; fi",
        "sh", source});
    if (kind.exitCode != 0) return false;
    if (kind.output.rfind("directory", 0) != 0) {
        if (!confirmOverwrite({target}) || !copyFile(source, target)) return false;
        info("Copied 1 file");
        return true;
    }

    // Regular files, and links to them. Names are separated by NUL as they can hold newlines.
    const std::string prefix = source + "/";
    const auto listing = step("List the files", {"exec", id, "find", prefix, "(", "-type", "f", "-o", "-type", "l",
                                                 "-exec", "[", "-f", "{}", "]", ";", ")", "-print0"});
    if (listing.exitCode != 0) return false;
    std::vector<std::string> files = split(listing.output, '\0');
    std::sort(files.begin(), files.end());
    std::vector<fs::path> targets;
    for (const auto& file : files) {
        // The listing comes from the container, so it mustn't choose a place outside target.
        const auto parts = split(file, '/');
        const bool inside = startsWith(file, prefix) && std::find(parts.begin(), parts.end(), "..") == parts.end();
        if (!inside) return fail("Unexpected file in the listing: " + file);
        targets.push_back(target / file.substr(prefix.size()));
    }
    info("Found " + std::to_string(files.size()) + " files");
    if (!confirmOverwrite(targets)) return false;

    for (size_t i = 0; i < files.size(); ++i) {
        std::error_code error;
        fs::create_directories(targets[i].parent_path(), error);
        if (error) return fail("Unable to create " + targets[i].parent_path().string() + ": " + error.message());
        if (!copyFile(files[i], targets[i])) {
            info("Stopped after copying " + std::to_string(i) + " of " + std::to_string(files.size()) + " files");
            return false;
        }
    }
    info("Copied " + std::to_string(files.size()) + " files");
    return true;
}

std::vector<std::string> ContainerWorkspace::git(const fs::path& directory, const std::vector<std::string>& args) const {
    std::vector<std::string> program = {"git", "-C", directory.string(), "--literal-pathspecs", "-c", "submodule.recurse=false"};
    // ssh would ask for a password or about an unknown host over the top of the page, so make
    // it fail with a message instead, unless the user has set up a command of their own.
    using glia::platform::Environment;
    if (Environment::getVar("GIT_SSH_COMMAND").empty() && Environment::getVar("GIT_SSH").empty() &&
        glia::util::runProgram({"git", "config", "--get", "core.sshCommand"}, false).exitCode != 0) {
        program.insert(program.end(), {"-c", "core.sshCommand=ssh -o BatchMode=yes"});
    }
    program.insert(program.end(), args.begin(), args.end());
    return program;
}

std::string ContainerWorkspace::readFile(const std::string& path, std::string& content) const {
    if (!isContainerName(fields.containerId)) return "Enter a valid container ID on the Container page";
    // Both commands run in the home directory, so only "~/" needs replacing.
    std::string file = startsWith(path, "~/") ? path.substr(2) : path;
    if (file.empty() || file[0] != '/') file = "./" + file;
    const std::vector<std::string> shell = {"docker", "exec", fields.containerId, "sh", "-c"};

    auto check = shell;
    check.insert(check.end(), {"cd && if [ -d \"$1\" ]; then echo 'This is a directory'; exit 1; "
                               "elif [ ! -f \"$1\" ]; then echo 'No such file'; exit 1; "
                               "elif [ ! -r \"$1\" ]; then echo 'Permission denied'; exit 1; fi", "sh", file});
    const auto checked = glia::util::runProgram(check);
    if (checked.exitCode != 0) {
        const std::string reason = printable(trim(checked.output));
        return reason.empty() ? "Unable to read the file" : reason;
    }

    auto read = shell;
    read.insert(read.end(), {"cd && head -c " + std::to_string(kLargestFile + 1) + " \"$1\"", "sh", file});
    const auto result = glia::util::runProgram(read, false);
    if (result.exitCode != 0) return "Unable to read the file";
    if (result.output.size() > kLargestFile) return "The file is larger than 1 MB";
    if (result.output.find('\0') != std::string::npos) return "This is a binary file";
    content = result.output;
    return "";
}

std::string ContainerWorkspace::listFolder(const std::string& folder, size_t most, std::string& home, std::string& here,
                                           std::vector<std::pair<bool, std::string>>& found) const {
    found.clear();
    if (!isContainerName(fields.containerId)) return "Enter a valid container ID on the Container page";
    // Names are separated by NUL, as they can hold anything else.
    const std::string script =
        "cd || exit 1; h=$(pwd); "
        "if [ -n \"$1\" ]; then cd -- \"$1\" 2>/dev/null || { echo 'No such folder'; exit 1; }; fi; "
        "[ -r . ] || { echo 'Unable to list the folder'; exit 1; }; "
        "printf '%s\\0%s\\0' \"$h\" \"$(pwd)\"; n=0; "
        "for f in ./* ./.[!.]* ./..?*; do "
        "[ -e \"$f\" ] || [ -L \"$f\" ] || continue; "
        "if [ -d \"$f\" ]; then printf 'd%s\\0' \"${f#./}\"; else printf 'f%s\\0' \"${f#./}\"; fi; "
        "n=$((n+1)); [ $n -lt \"$2\" ] || break; done";
    const auto listed = glia::util::runProgram(
        {"docker", "exec", fields.containerId, "sh", "-c", script, "sh", folder, std::to_string(most)}, false);
    if (listed.exitCode != 0) {
        const std::string reason = printable(trim(listed.output));
        return reason.empty() ? "Unable to list the folder in the container" : reason;
    }
    const auto parts = split(listed.output, '\0');
    if (parts.size() < 2) return "Unable to list the folder in the container";
    home = parts[0];
    here = parts[1];
    for (size_t i = 2; i < parts.size(); ++i) {
        if (parts[i].size() > 1) found.emplace_back(parts[i][0] == 'd', parts[i].substr(1));
    }
    return "";
}

size_t ContainerWorkspace::Push::selected() const {
    size_t count = 0;
    for (const auto& change : changes) count += change.selected ? 1 : 0;
    return count;
}

bool ContainerWorkspace::Push::toggle(const std::string& number) {
    for (size_t i = 0; i < changes.size(); ++i) {
        if (std::to_string(i + 1) != number) continue;
        changes[i].selected = !changes[i].selected;
        return true;
    }
    return false;
}

void ContainerWorkspace::Push::toggleAll() {
    const bool all = selected() == changes.size();
    for (auto& change : changes) change.selected = !all;
}

bool ContainerWorkspace::preparePush() {
    endPush();
    m_log.assign(1, {Status::Heading, "Push Changes"});
    redraw();
    m_directory = repositoryDirectory(fields.repositoryUrl);
    if (m_directory.empty()) return fail("Enter a valid repository URL");
    const std::string remote = glia::util::sshUrl(fields.repositoryUrl);
    if (remote.empty()) return fail("There is no SSH form of the repository URL to push to");
    if (!isCommitHash(fields.commitHash)) return fail("Enter the commit hash that Setup started from");

    std::error_code error;
    const fs::path archivePath = m_hostDir / (m_directory + "_end.tar");
    if (!fs::exists(archivePath, error)) {
        if (!isContainerName(fields.containerId)) return fail("Enter a valid container ID");
        if (!findHome() || !archiveToHost("_end")) return false;
    }

    m_pushDirectory = glia::util::createPrivateDirectory("glia_push_");
    if (m_pushDirectory.empty()) return fail("Unable to create a temporary directory");

    info("Extracting " + archivePath.filename().string());
    const std::string problem = glia::util::extractArchive(archivePath, m_pushDirectory, m_pushRepository);
    if (!problem.empty()) return fail(problem);
    const fs::path original = m_pushDirectory / "container.git";
    fs::rename(m_pushRepository / ".git", original, error);
    if (error) return fail(archivePath.filename().string() + " doesn't hold a git repository");
    // Git would run with the settings of any repository further in, which are the container's.
    std::vector<fs::path> nested;
    for (auto it = fs::recursive_directory_iterator(m_pushRepository, error); !error && it != fs::recursive_directory_iterator();
         it.increment(error)) {
        if (glia::util::toLower(it->path().filename().string()) != ".git") continue;
        nested.push_back(it->path());
        it.disable_recursion_pending();
    }
    for (const auto& path : nested) {
        if (!error) fs::remove_all(path, error);
    }
    if (error) return fail("Unable to read the extracted files: " + error.message());

    // A repository of our own: the container's branches and settings play no part in it, and
    // its commits only save downloading them again.
    const fs::path& repository = m_pushRepository;
    if (run("Prepare a repository on the host", git(repository, {"init", "-q"})).exitCode != 0) return false;
    push.remote = remote;
    const std::string originProblem = glia::util::useSshOrigin(repository, push.remote);
    if (!originProblem.empty()) return fail(originProblem);
    if (run("Read the container's commits", git(repository, {"fetch", "-q", "--no-tags", original.string(),
                                                             "+HEAD:refs/glia/container"})).exitCode != 0) return false;
    if (run("Fetch " + push.remote, git(repository, {"fetch", "--progress", "--no-tags", "origin"})).exitCode != 0) {
        info("Pushing uses this computer's SSH keys. Check that git and ssh can reach origin from a shell.");
        return false;
    }

    auto query = [&](const std::vector<std::string>& args) {
        auto result = glia::util::runProgram(git(repository, args), false);
        while (!result.output.empty() && result.output.back() == '\n') result.output.pop_back();
        return result;
    };
    const std::string main = "refs/remotes/origin/main";
    if (query({"rev-parse", "--verify", "-q", main}).exitCode != 0) return fail("origin has no main branch");
    const auto base = query({"rev-parse", "--verify", "-q", fields.commitHash + "^{commit}"});
    const bool startsHere = base.exitCode == 0 &&
                            query({"merge-base", "--is-ancestor", base.output, "refs/glia/container"}).exitCode == 0;
    if (!startsHere) return fail(archivePath.filename().string() + " doesn't start from commit " + fields.commitHash);
    m_pushBase = base.output;
    if (!listChanges(m_pushBase)) return false;
    if (push.changes.empty()) return fail("There are no changes that main doesn't have");

    if (query({"merge-base", "--is-ancestor", m_pushBase, main}).exitCode != 0) {
        push.notes.push_back("The starting commit isn't on main. Only the changes below are added to it.");
    } else {
        const std::string newer = query({"rev-list", "--count", m_pushBase + ".." + main}).output;
        if (newer != "0") push.notes.push_back("main has " + newer + " newer commit(s). The changes go on top of them.");
    }
    push.message = "Update " + m_directory + " from container";
    return true;
}

// Compares everything in the directory with the starting commit, leaving out what main
// already has, such as changes that were pushed before.
bool ContainerWorkspace::listChanges(const std::string& base) {
    const auto atBase = run("Compare with " + fields.commitHash, git(m_pushRepository, {"update-ref", "--no-deref", "HEAD", base}));
    if (atBase.exitCode != 0 || glia::util::runProgram(git(m_pushRepository, {"reset", "-q"})).exitCode != 0) return fail("Unable to read the starting commit");
    auto added = glia::util::runProgram(git(m_pushRepository, {"add", "-A"}));
    if (added.exitCode != 0) return fail("Unable to read the changes: " + added.output);
    auto compare = [&](const std::string& with, std::vector<std::string>& parts) {
        const auto result = glia::util::runProgram(
            git(m_pushRepository, {"diff-index", "--cached", "--name-status", "--no-renames", "-z", with}), false);
        parts = split(result.output, '\0');
        return result.exitCode == 0 && parts.size() % 2 == 0;
    };
    std::vector<std::string> changed;
    std::vector<std::string> missing;
    if (!compare(base, changed) || !compare("refs/remotes/origin/main", missing)) return fail("Unable to list the changes");
    std::set<std::string> notOnMain;
    for (size_t i = 1; i < missing.size(); i += 2) notOnMain.insert(missing[i]);
    for (size_t i = 0; i + 1 < changed.size(); i += 2) {
        if (notOnMain.count(changed[i + 1])) push.changes.push_back({changed[i][0], changed[i + 1], true});
    }
    return true;
}

bool ContainerWorkspace::finishPush() {
    const fs::path& repository = m_pushRepository;
    const fs::path list = m_pushDirectory / "selected";
    size_t count = 0;
    {
        std::ofstream file(list, std::ios::binary);
        for (const auto& change : push.changes) {
            if (!change.selected) continue;
            file << change.path << '\0';
            ++count;
        }
        file.close();
        if (!file) return fail("Unable to write " + list.string());
    }
    if (count == 0) return fail("No files are selected");
    if (push.message.empty()) return fail("Enter a commit message");

    if (glia::util::runProgram(git(repository, {"reset", "-q"})).exitCode != 0) return fail("Unable to select the files");
    const std::string files = std::to_string(count) + (count == 1 ? " file" : " files");
    if (run("Select " + files, git(repository, {"add", "-A", "--pathspec-from-file=" + list.string(),
                                                "--pathspec-file-nul"})).exitCode != 0 ||
        run("Commit " + files, git(repository, {"commit", "-q", "-m", push.message})).exitCode != 0) return false;

    // The commit is made on the starting commit, and then applied to main as it is now.
    const fs::path main = m_pushDirectory / "main";
    std::string commit = glia::util::runProgram(git(repository, {"rev-parse", "HEAD"}), false).output;
    commit = commit.substr(0, commit.find('\n'));
    if (run("Check out main", git(repository, {"worktree", "add", "-q", "--no-track", "-B", "main", main.string(),
                                               "refs/remotes/origin/main"})).exitCode != 0) return false;
    if (run("Apply the commit to main", git(main, {"cherry-pick", commit})).exitCode != 0) {
        info("The changes don't fit on main as it is now. Nothing was pushed.");
        return false;
    }
    if (run("Push main to origin", git(main, {"push", "--progress", "origin", "refs/heads/main:refs/heads/main"})).exitCode != 0) {
        info("Nothing was pushed. The archive is still here, so you can try again.");
        return false;
    }
    const std::string pushed = glia::util::runProgram(git(main, {"rev-parse", "--short", "HEAD"}), false).output;
    info("Pushed " + files + " to main as " + pushed.substr(0, pushed.find('\n')));
    return true;
}

void ContainerWorkspace::endPush() {
    std::error_code error;
    if (!m_pushDirectory.empty()) fs::remove_all(m_pushDirectory, error);
    if (error) info("Unable to remove " + m_pushDirectory.string() + ": " + error.message());
    m_pushDirectory.clear();
    m_pushRepository.clear();
    push = Push();
}

void ContainerWorkspace::render(std::ostream& out, int width, int visibleRows, const Style& style, const Editing* editing) const {
    // Both sides grow with the terminal. The right one gets more of it, for long output.
    const int leftWidth = std::max(kMinLeftWidth, kMinLeftWidth + (width - 80) * 2 / 5);
    const int rightWidth = std::max(kMinRightWidth, width - leftWidth - 1);
    const int leftText = leftWidth - 4;
    const int rightText = rightWidth - 4;
    const bool compact = style.theme && width >= 80 && visibleRows > 0 && visibleRows < 28;

    auto field = [&](std::vector<std::string>& lines, const FieldInfo& info) {
        const bool edited = editing && editing->key == info.key;
        const std::string saved = m_saved.*info.value;
        const std::string current = edited ? editing->text : fields.*info.value;
        const std::string revert = saved.empty() || current == saved ? "" : style.theme ? " " + tr("Revert") + " " : "[Revert]";
        const std::string help = tr(info.help);
        const std::string key = style.theme ? style.paint(&Theme::header, info.key) + " " : "[" + info.key + "] ";
        // Only the path takes a file, and only a terminal has the browser.
        std::string browse;
        if (style.theme && visibleRows > 0 && info.configKey == "copy_path") {
            browse = browseButton(style, info.key, leftText - displayWidth(revert) - kMinLabel);
        }
        const int room = leftText - displayWidth(revert) - displayWidth(browse);
        const std::string label = style.theme ? fitText(tr(info.label), room - displayWidth(key)) : info.label;
        lines.push_back(link(info.key, help, padText(key + style.bold(label), room)) +
                        (revert.empty() ? "" : link("R" + info.key, tr("Put back {0}", {printable(saved)}), style.paint(&Theme::button, revert))) + browse);
        std::string shown = current.empty() ? tr("(empty)") : printable(current);
        if (edited) {
            shown = printable(current.substr(0, editing->cursor)) + kCursorMark + printable(current.substr(editing->cursor));
        }
        const std::string italic = style.theme && current.empty() ? "\033[3m" : "";
        for (const auto& row : wrapText(shown, leftText - 2)) {
            lines.push_back(link(info.key, help, style.paint(&Theme::field, italic + padText(" " + row, leftText))));
        }
    };
    // The first button is the main one. Buttons that don't fit go on the next row.
    auto buttons = [&](std::vector<std::string>& lines, const std::string& keys) {
        std::string row;
        for (const auto& button : buttonInfo()) {
            if (keys.find(button.key) == std::string::npos) continue;
            const std::string label = style.theme ? fitText(" " + button.key + " " + tr(button.label) + " ", leftText) : "[" + button.key + "] " + button.label;
            const bool main = button.key == "S" || button.key == "U";
            if (!row.empty() && displayWidth(row) + 1 + displayWidth(label) > leftText) {
                lines.push_back(row);
                // A terminal has its rows for the fields, so it gets no gap here.
                if (!compact) lines.emplace_back();
                row.clear();
            }
            row += (row.empty() ? "" : " ") + link(button.key, tr(button.help), style.paint(main ? &Theme::navActive : &Theme::button, label));
        }
        lines.push_back(row);
    };

    const auto& info = fieldInfo();
    std::vector<std::string> workspace;
    for (size_t i = 0; i < 3; ++i) {
        field(workspace, info[i]);
        workspace.push_back("");
    }
    buttons(workspace, "SAC");
    std::vector<std::string> host;
    field(host, info[3]);
    host.push_back("");
    buttons(host, "MKPUW");
    bool changed = false;
    for (const auto& f : info) changed = changed || fields.*f.value != m_saved.*f.value;
    host.push_back("");
    host.push_back(style.paint(&Theme::dim, tr("Config:") + " ") +
                   (m_config == Config::Unusable ? tr("can't be loaded") : changed ? tr("not saved") :
                    m_config == Config::Loaded ? tr("saved") : tr("none")));
    for (const auto& row : wrapText(tr("Host:") + " " + printable(m_hostDir.string()), leftText)) host.push_back(style.paint(&Theme::dim, row));

    std::vector<std::string> left = card(style, tr("Container Workspace"), workspace, leftWidth);
    // Both sides reach the bottom of a terminal.
    const size_t hostRows = style.theme && visibleRows > 0 ? static_cast<size_t>(std::max(0, visibleRows - static_cast<int>(left.size()) - 2)) : 0;
    for (const auto& row : card(style, tr("Host"), host, leftWidth, hostRows)) left.push_back(row);

    std::vector<std::string> progress;
    const int tagWidth = style.lines ? 2 : 7;
    auto entry = [&](const std::string Theme::*color, const std::string& tag, const std::string& text) {
        std::string lead = tag.empty() ? std::string(tagWidth, ' ') : style.paint(color, tag) + " ";
        for (const auto& row : wrapWords(text, rightText - tagWidth)) {
            progress.push_back(lead + row);
            lead = std::string(tagWidth, ' ');
        }
    };
    for (const auto& item : m_log) {
        switch (item.status) {
            case Status::Heading: progress.push_back(style.bold(trText(item.text))); break;
            case Status::Info: entry(&Theme::dim, "", trText(item.text)); break;
            case Status::Output: entry(&Theme::dim, "", tr(item.text)); break;
            case Status::Running: entry(&Theme::warning, style.lines ? "\u25cf" : "[ .. ]", trText(item.text)); break;
            case Status::Ok: entry(&Theme::success, style.lines ? "\u2713" : "[ OK ]", trText(item.text)); break;
            case Status::Failed: entry(&Theme::error, style.lines ? "\u2717" : "[FAIL]", trText(item.text)); break;
        }
    }
    if (!m_liveOutput.empty()) entry(&Theme::dim, "", m_liveOutput);
    if (progress.empty()) progress.push_back(style.paint(&Theme::dim, fitText(tr("Nothing has run yet."), rightText)));

    // The newest progress stays visible once there is more than fits beside the fields.
    size_t height = left.size() - 2;
    if (visibleRows > 0) height = std::min<size_t>(height, std::max(6, visibleRows - 2));
    if (progress.size() > height) progress.erase(progress.begin(), progress.end() - static_cast<std::ptrdiff_t>(height));
    for (const auto& row : beside(left, leftWidth, card(style, tr("Progress"), progress, rightWidth, height))) out << row << "\n";
}

}
