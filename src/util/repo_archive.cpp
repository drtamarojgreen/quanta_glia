#include "repo_archive.h"
#include "shell_utils.h"
#include "string_utils.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace glia::util {

namespace {
const std::string kHostCharacters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_";

std::string firstLineOf(const std::string& text) {
    const size_t end = text.find_first_of("\r\n");
    return text.substr(0, end);
}

bool isHost(const std::string& host) {
    if (host.empty() || host[0] == '-') return false;
    return host.find_first_not_of(kHostCharacters) == std::string::npos;
}

bool isRepositoryPath(const std::string& path) {
    if (path.empty() || path[0] == '-') return false;
    for (unsigned char c : path) {
        if (c <= 0x20 || c == 0x7f) return false;
    }
    return true;
}

// The one directory everything in the archive is in, or "" if there is no such directory.
std::string topDirectory(const std::string& listing) {
    std::string top;
    std::stringstream lines(listing);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("./", 0) == 0) line.erase(0, 2);
        if (line.empty()) continue;
        std::stringstream parts(line);
        std::string first;
        for (std::string part; std::getline(parts, part, '/');) {
            if (part == "..") return "";
            if (first.empty()) first = part;
        }
        if (line[0] == '/' || first.empty() || first == "." || (!top.empty() && first != top)) return "";
        top = first;
    }
    return top;
}

std::string isolate(const fs::path& gitDirectory) {
    std::error_code error;
    const fs::path config = gitDirectory / "config";
    auto setting = [&](const std::string& key) {
        const auto result = runProgram({"git", "config", "--no-includes", "--file", config.string(), "--get", key}, false);
        return result.exitCode == 0 ? firstLineOf(result.output) : std::string();
    };
    const std::string origin = setting("remote.origin.url");
    const bool sha256 = setting("extensions.objectformat") == "sha256";

    for (const char* name : {"config", "config.worktree", "commondir", "hooks"}) {
        fs::remove_all(gitDirectory / name, error);
        if (error) return "Unable to remove " + (gitDirectory / name).string() + ": " + error.message();
    }
    std::ofstream file(config);
    file << "[core]\n\trepositoryformatversion = " << (sha256 ? 1 : 0) << "\n\tbare = false\n\tlogallrefupdates = true\n";
    if (sha256) file << "[extensions]\n\tobjectformat = sha256\n";
    file.close();
    if (!file) return "Unable to write " + config.string();
    if (origin.empty()) return "";
    const bool set = runProgram({"git", "config", "--file", config.string(), "remote.origin.url", origin}).exitCode == 0 &&
                     runProgram({"git", "config", "--file", config.string(), "remote.origin.fetch",
                                 "+refs/heads/*:refs/remotes/origin/*"}).exitCode == 0;
    return set ? "" : "Unable to write " + config.string();
}
}

std::string commandLine(const std::vector<std::string>& program, bool mergeErrors) {
    std::string command;
    for (const auto& word : program) command += (command.empty() ? "" : " ") + (command.empty() ? word : shellQuote(word));
#ifdef _WIN32
    return command + (mergeErrors ? " 2>&1" : " 2>nul");
#else
    return command + (mergeErrors ? " 2>&1" : " 2>/dev/null");
#endif
}

ProgramResult runProgram(const std::vector<std::string>& program, bool mergeErrors) {
    const auto result = exec(commandLine(program, mergeErrors).c_str());
    return {result.output, result.exitCode};
}

std::string sshUrl(const std::string& url) {
    const auto scheme = url.find("://");
    if (scheme == std::string::npos) {  // user@host:path, but not a path with a colon in it
        const auto colon = url.find(':');
        const auto at = url.find('@');
        if (colon == std::string::npos || at == std::string::npos || at > colon) return "";
        return isHost(url.substr(0, at)) && isHost(url.substr(at + 1, colon - at - 1)) &&
                       isRepositoryPath(url.substr(colon + 1)) ? url : "";
    }
    const std::string name = url.substr(0, scheme);
    const std::string rest = url.substr(scheme + 3);
    const auto slash = rest.find('/');
    if (slash == std::string::npos) return "";
    std::string host = rest.substr(0, slash);
    std::string path = rest.substr(slash + 1);
    const auto at = host.rfind('@');  // a password or token stays behind
    const std::string user = at == std::string::npos ? "" : host.substr(0, at);
    if (at != std::string::npos) host.erase(0, at + 1);
    const std::string hostName = host.substr(0, host.find(':'));
    if (!isHost(hostName) || !isRepositoryPath(path)) return "";
    if (name == "ssh") return user.empty() || isHost(user) ? url : "";
    if (name != "https" && name != "http") return "";
    while (!path.empty() && path.back() == '/') path.pop_back();
    return path.empty() ? "" : "git@" + hostName + ":" + path;  // a web port says nothing about SSH
}

std::string extractArchive(const fs::path& archive, const fs::path& parent, fs::path& extracted) {
    std::error_code error;
    if (!fs::is_regular_file(archive, error)) return "No such archive: " + archive.string();
    if (!fs::is_directory(parent, error)) return "No such directory: " + parent.string();
    const std::string file = fs::absolute(archive).string();  // tar takes "name:file" to be on another host

    const auto listing = runProgram({"tar", "-tf", file}, false);
    if (listing.exitCode != 0) return "Unable to read " + archive.string() + " as a tar archive";
    const std::string top = topDirectory(listing.output);
    if (top.empty()) return archive.string() + " doesn't hold a single directory";
    const fs::path target = parent / top;
    if (fs::exists(fs::symlink_status(target, error))) return target.string() + " already exists";

    auto discard = [&](const std::string& reason) {
        std::error_code ignored;
        fs::remove_all(target, ignored);
        return reason;
    };
    const auto unpacked = runProgram({"tar", "-x", "--no-same-owner", "-f", file, "-C", parent.string()});
    if (unpacked.exitCode != 0) return discard("Unable to extract " + archive.string() + ": " + firstLineOf(unpacked.output));
    if (!fs::is_directory(fs::symlink_status(target, error))) return discard(archive.string() + " doesn't hold a directory");

    const auto git = fs::symlink_status(target / ".git", error);
    if (fs::is_directory(git)) {
        const std::string problem = isolate(target / ".git");
        if (!problem.empty()) return discard(problem);
    }
    if (fs::exists(git) && !fs::is_directory(git)) return discard(archive.string() + " holds a linked repository, not a full clone");
    extracted = target;
    return "";
}

std::string useSshOrigin(const fs::path& repository, std::string& url) {
    const std::string path = repository.string();
    if (runProgram({"git", "-C", path, "rev-parse", "--git-dir"}).exitCode != 0) return path + " isn't a git repository";
    const auto current = runProgram({"git", "-C", path, "config", "--get", "remote.origin.url"}, false);
    const bool hasOrigin = current.exitCode == 0;
    if (url.empty() && !hasOrigin) return "There is no origin yet. Give the repository's URL";
    const std::string wanted = url.empty() ? firstLineOf(current.output) : url;
    const std::string ssh = sshUrl(wanted);
    if (ssh.empty()) return "There is no SSH form of " + wanted;

    const auto set = hasOrigin ? runProgram({"git", "-C", path, "config", "--replace-all", "remote.origin.url", ssh})
                               : runProgram({"git", "-C", path, "remote", "add", "origin", ssh});
    if (set.exitCode != 0) return "Unable to set origin: " + firstLineOf(set.output);
    // A separate push address would still be used instead of origin's. 5 means there was none.
    const int unset = runProgram({"git", "-C", path, "config", "--unset-all", "remote.origin.pushurl"}).exitCode;
    if (unset != 0 && unset != 5) return "Unable to remove origin's separate push address";
    url = ssh;
    return "";
}

}
