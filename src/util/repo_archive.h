#ifndef GLIA_UTIL_REPO_ARCHIVE_H
#define GLIA_UTIL_REPO_ARCHIVE_H

#include <filesystem>
#include <string>
#include <vector>

namespace glia::util {

// Runs a program with its arguments quoted. Errors are part of the output if merged, and
// dropped otherwise, for output that is read by this program.
struct ProgramResult {
    std::string output;
    int exitCode;
};
std::string commandLine(const std::vector<std::string>& program, bool mergeErrors);
ProgramResult runProgram(const std::vector<std::string>& program, bool mergeErrors = true);

// The SSH form of a repository URL: https://host/org/repo.git becomes git@host:org/repo.git.
// One that uses SSH already is kept. Returns "" for anything else, such as a local path.
std::string sshUrl(const std::string& url);

// Unpacks an archive that holds one directory into parent, and sets extracted to it. Archives
// come from containers, so one that would write anywhere else is refused, and a repository
// in it loses its hooks and its git settings other than origin: both can run commands.
// Returns what went wrong, or "".
std::string extractArchive(const std::filesystem::path& archive, const std::filesystem::path& parent,
                           std::filesystem::path& extracted);

// Points origin at the SSH form of url, or of the URL it has if that is empty, and sets url
// to it. Returns what went wrong, or "".
std::string useSshOrigin(const std::filesystem::path& repository, std::string& url);

}

#endif
