#ifndef GLIA_UTIL_SHELL_UTILS_H
#define GLIA_UTIL_SHELL_UTILS_H
#include <string>
#include <vector>
#include <array>
#include <cstdio>
#include <functional>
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
    // Two readers: the program splits its command line at quotes, where backslashes before a
    // quote escape, and cmd.exe, before that, doesn't know those escapes. So the argument is
    // quoted for the program, and then every character that means something to cmd.exe is
    // escaped for it, the quotes too, so that it never takes data for an operator or variable.
    std::string quoted = "\"";
    size_t slashes = 0;
    for (char c : s) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        if (c == '%') {
            // Outside the quotes, so no variable name can be read between two percent signs.
            quoted.append(slashes * 2, '\\');
            quoted += "\"%\"";
        } else {
            quoted.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
            quoted += c == '\n' || c == '\r' ? ' ' : c;  // a command line can't hold a line break
        }
        slashes = 0;
    }
    quoted.append(slashes * 2, '\\');
    quoted += '"';
    const std::string special = "()%!^\"<>&|";
    std::string out;
    for (char c : quoted) {
        if (special.find(c) != std::string::npos) out += '^';
        out += c;
    }
    return out;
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

// Like exec, but also passes on each line as it arrives. A carriage return ends a line
// too, since that is how progress meters redraw themselves.
inline ExecResult execStreaming(const std::string& cmd, const std::function<void(const std::string&)>& onLine) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) throw std::runtime_error("popen");
    std::string result;
    std::string line;
    // fgetc rather than fread, which would wait until its whole buffer is full.
    for (int c = fgetc(pipe); c != EOF; c = fgetc(pipe)) {
        result += static_cast<char>(c);
        if (c != '\n' && c != '\r') {
            line += static_cast<char>(c);
        } else if (!line.empty()) {
            onLine(line);
            line.clear();
        }
    }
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
