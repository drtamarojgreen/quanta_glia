#include "timed_run.h"
#include "shell_utils.h"
#include <chrono>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace glia::util {

namespace {
using Clock = std::chrono::steady_clock;

long long millisecondsSince(Clock::time_point start) {
    const long long passed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
    return passed;
}

#ifdef _WIN32
// As the program's own startup code splits a command line.
std::string argument(const std::string& text) {
    // Quoted only if it has to be, as cmd /c doesn't know a quoted "exit".
    if (!text.empty() && text.find_first_of(" \t\n\v\"") == std::string::npos) return text;
    std::string quoted = "\"";
    size_t slashes = 0;
    for (const char c : text) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        quoted.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        quoted += c;
        slashes = 0;
    }
    quoted.append(slashes * 2, '\\');
    return quoted + "\"";
}
#else
volatile sig_atomic_t runningGroup = 0;

// The test has a process group of its own, so Ctrl-C has to be passed on to it.
void stopGroup(int signalNumber) {
    if (runningGroup > 0) kill(-static_cast<pid_t>(runningGroup), SIGKILL);
    _exit(128 + signalNumber);
}
#endif
}

TimedRun runTimed(const std::vector<std::string>& command, long long limitSeconds) {
    TimedRun result;
    const auto start = Clock::now();
    const long long limit = limitSeconds * 1000;
#ifdef _WIN32
    std::string line;
    for (const auto& word : command) line += (line.empty() ? "" : " ") + argument(word);
    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION information{};
    information.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &information, sizeof information);
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE nothing = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOA startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing;
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    if (!CreateProcessA(nullptr, &line[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &startup, &process)) {
        result.problem = "Unable to start " + command.front();
    } else {
        AssignProcessToJobObject(job, process.hProcess);
        ResumeThread(process.hThread);
        result.timedOut = WaitForSingleObject(process.hProcess, static_cast<DWORD>(limit)) == WAIT_TIMEOUT;
        TerminateJobObject(job, 124);
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(process.hProcess, &code);
        result.exitCode = static_cast<int>(code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(nothing);
    CloseHandle(job);
#else
    std::vector<char*> arguments;
    for (const auto& word : command) arguments.push_back(const_cast<char*>(word.c_str()));
    arguments.push_back(nullptr);
    const pid_t child = fork();
    if (child == 0) {
        setpgid(0, 0);
        const int nothing = open("/dev/null", O_RDONLY);
        if (nothing >= 0) dup2(nothing, STDIN_FILENO);
        execvp(arguments[0], arguments.data());
        _exit(127);
    }
    if (child < 0) {
        result.problem = "Unable to start " + command.front();
    } else {
        setpgid(child, child);
        runningGroup = child;
        const auto interrupted = std::signal(SIGINT, stopGroup);
        const auto terminated = std::signal(SIGTERM, stopGroup);
        int status = 0;
        while (true) {
            const pid_t ended = waitpid(child, &status, WNOHANG);
            if (ended == child || (ended < 0 && errno != EINTR)) break;
            if (millisecondsSince(start) >= limit) {
                result.timedOut = true;
                kill(-child, SIGKILL);
                waitpid(child, &status, 0);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        kill(-child, SIGKILL);  // what it left running
        runningGroup = 0;
        std::signal(SIGINT, interrupted);
        std::signal(SIGTERM, terminated);
        result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }
#endif
    if (result.timedOut) result.exitCode = 124;
    result.milliseconds = millisecondsSince(start);
    return result;
}

}
