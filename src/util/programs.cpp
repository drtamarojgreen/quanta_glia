#include "programs.h"
#include "fs_utils.h"
#include "shell_utils.h"
#include "string_utils.h"
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace glia::util {

namespace {
fs::path programDirectory() {
    std::error_code error;
    fs::path self;
#ifdef _WIN32
    std::wstring name(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, &name[0], static_cast<DWORD>(name.size()));
    name.resize(length);
    self = fs::path(name);
#elif defined(__APPLE__)
    std::vector<char> name(4096);
    std::uint32_t size = static_cast<std::uint32_t>(name.size());
    if (_NSGetExecutablePath(name.data(), &size) == 0) self = fs::canonical(name.data(), error);
#else
    self = fs::read_symlink("/proc/self/exe", error);
#endif
    if (error) self.clear();
    return self.parent_path();
}

// A path for the shell itself, as a redirection or the program. cmd.exe doesn't take the
// escapes of shellQuote there, and a file name can't hold a quote on Windows.
std::string shellPath(const fs::path& path) {
#ifdef _WIN32
    const std::string quoted = "\"" + path.string() + "\"";
#else
    const std::string quoted = shellQuote(path.string());
#endif
    return quoted;
}
}

fs::path findCompanion(const std::string& name) {
#ifdef _WIN32
    const std::string file = name + ".exe";
    const char separator = ';';
#else
    const std::string& file = name;
    const char separator = ':';
#endif
    std::vector<fs::path> directories = {programDirectory()};
    const char* path = std::getenv("PATH");
    std::stringstream entries(path ? path : "");
    for (std::string entry; std::getline(entries, entry, separator);) directories.emplace_back(entry);

    for (const auto& directory : directories) {
        if (!directory.is_absolute()) continue;
        std::error_code error;
        const fs::path candidate = directory / file;
        const auto status = fs::status(candidate, error);
        if (error || !fs::is_regular_file(status)) continue;
#ifndef _WIN32
        const auto executable = fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec;
        if ((status.permissions() & executable) == fs::perms::none) continue;
#endif
        return candidate;
    }
    return fs::path();
}

Run run(const Invocation& invocation) {
    const ScratchDirectory scratch;
    const fs::path errors = scratch.path() / "errors";
    std::string command = invocation.program.has_parent_path() ? shellPath(invocation.program) : invocation.program.string();
    for (const auto& argument : invocation.arguments) command += " " + shellQuote(argument);
#ifdef _WIN32
    const std::string nothing = "nul";
#else
    const std::string nothing = "/dev/null";
#endif
    command += " < " + (invocation.input.empty() ? nothing : shellPath(invocation.input));
    if (!invocation.output.empty()) command += " > " + shellPath(invocation.output);
    command += " 2> " + shellPath(errors);
#ifdef _WIN32
    if (!invocation.directory.empty()) command = "cd /d " + shellPath(invocation.directory) + " && " + command;
    // cmd.exe drops the first and the last quote of a command that starts with one.
    else if (command.front() == '"') command = "\"" + command + "\"";
#else
    if (!invocation.directory.empty()) command = "cd " + shellPath(invocation.directory) + " && " + command;
#endif
    const auto result = exec(command.c_str());
    Run finished{result.output, "", result.exitCode};
    std::ifstream file(errors, std::ios::binary);
    finished.errors.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return finished;
}

ScratchDirectory::ScratchDirectory() : m_path(createPrivateDirectory("glia_run_")) {
    if (m_path.empty()) throw std::runtime_error("Unable to make a temporary directory");
}

ScratchDirectory::~ScratchDirectory() {
    std::error_code error;
#ifdef _WIN32
    // git's objects are read-only, which keeps Windows from removing them.
    for (fs::recursive_directory_iterator it(m_path, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, ignored);
    }
#endif
    fs::remove_all(m_path, error);
}

const fs::path& ScratchDirectory::path() const {
    const fs::path& path = m_path;
    return path;
}

}
