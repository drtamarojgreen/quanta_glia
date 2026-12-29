#ifndef GLIA_UTIL_PROGRAMS_H
#define GLIA_UTIL_PROGRAMS_H

#include <filesystem>
#include <string>
#include <vector>

namespace glia::util {

// One of glia's companion programs, such as sorrel or visionlint: beside the running program,
// or in an absolute directory of PATH. Never in the current directory, which can be someone
// else's checkout. An empty path if there is none.
std::filesystem::path findCompanion(const std::string& name);

struct Run {
    std::string output;
    std::string errors;
    int exitCode = -1;
};

struct Invocation {
    std::filesystem::path program;  // a bare name is found by the shell
    std::vector<std::string> arguments;
    std::filesystem::path directory;  // to run it in, or empty for this one
    std::filesystem::path input;      // a file for its input, which is otherwise empty
    std::filesystem::path output;     // a file for its output, as that can be binary
};

// Runs a program without a shell reading any of its arguments, and keeps its errors apart from
// what it prints, as that is read by glia. The terminal is never its input.
Run run(const Invocation& invocation);

// A private temporary directory, removed with what is in it.
class ScratchDirectory {
public:
    ScratchDirectory();
    ~ScratchDirectory();
    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;
    const std::filesystem::path& path() const;

private:
    std::filesystem::path m_path;
};

}

#endif
