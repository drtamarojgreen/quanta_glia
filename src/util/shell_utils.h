#ifndef GLIA_UTIL_SHELL_UTILS_H
#define GLIA_UTIL_SHELL_UTILS_H
#include <string>
#include <vector>
#include <array>
#include <cstdio>
#include <stdexcept>

#ifdef _WIN32
#include <io.h>
#define popen _popen
#define pclose _pclose
#else
#include <sys/wait.h>
#endif

namespace glia::util {

struct ExecResult {
    std::string output;
    int exitCode;
};

// Quotes one argument so the shell passes it through as literal data. Every value
// that didn't originate in this program must go through here before reaching a shell.
inline std::string shellQuote(const std::string& s) {
#ifdef _WIN32
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '\\';
        out += c;
    }
    return out + "\"";
#else
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
#endif
}

inline ExecResult exec(const char* cmd, const std::string& cwd = "") {
    std::array<char, 4096> buffer;
    std::string result;
    std::string fullCmd = cmd;
    if (!cwd.empty()) fullCmd = "cd " + shellQuote(cwd) + " && " + fullCmd;
    FILE* pipe = popen(fullCmd.c_str(), "r");
    if (!pipe) throw std::runtime_error("popen");
    // fread rather than fgets: "git ... -z" output contains NUL bytes.
    size_t count;
    while ((count = fread(buffer.data(), 1, buffer.size(), pipe)) > 0) result.append(buffer.data(), count);
    int status = pclose(pipe);
#ifdef _WIN32
    int exitCode = status;
#else
    int exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    return {result, exitCode};
}

}
#endif
