#include "tissdb_service.h"
#include "fs_utils.h"
#include "string_utils.h"
#include "tissdb_client.h"
#include "tissdb_store.h"
#include "user_files.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace glia::util::tissdb {

namespace fs = std::filesystem;

const char* const kRepositoryUrl = "https://github.com/drtamarojgreen/quanta_tissu.git";

namespace {
constexpr size_t kLargestSettings = 64 * 1024;
constexpr int kStartWaitMs = 15000;
constexpr int kStopWaitMs = 8000;
constexpr int kPollMs = 100;

bool answers(int port) {
    const Client client(port);
    const bool healthy = client.health().empty();
    return healthy;
}

bool waitFor(int port, bool up, int milliseconds) {
    for (int waited = 0; waited <= milliseconds; waited += kPollMs) {
        if (answers(port) == up) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(kPollMs));
    }
    return false;
}

std::string lastLines(const fs::path& file) {
    std::string content;
    readUserFile(file, content, 1024 * 1024);
    std::vector<std::string> lines;
    std::istringstream in(content);
    for (std::string line; std::getline(in, line);) {
        if (!trim(line).empty()) lines.push_back(trim(line));
    }
    std::string kept;
    for (size_t i = lines.size() > 5 ? lines.size() - 5 : 0; i < lines.size(); ++i) kept += "\n  " + lines[i];
    return kept;
}

#ifdef _WIN32
std::string launch(const Settings& settings, long long& pid) {
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE log = CreateFileW(logFile().wstring().c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE) return "Unable to write " + logFile().string();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = log;
    startup.hStdError = log;
    startup.hStdInput = nullptr;
    std::wstring command = L"\"" + settings.binary.wstring() + L"\" --port " + std::to_wstring(settings.port) + L" --data-dir \"" +
                           serverDataDirectory().wstring() + L"\"";
    PROCESS_INFORMATION process{};
    const BOOL made = CreateProcessW(nullptr, &command[0], nullptr, nullptr, TRUE, DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr,
                                     serverDataDirectory().wstring().c_str(), &startup, &process);
    CloseHandle(log);
    if (!made) return "Unable to start " + settings.binary.string() + ": error " + std::to_string(GetLastError());
    pid = static_cast<long long>(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return "";
}

std::string signalStop(long long pid) {
    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!process) return "";
    const BOOL ended = TerminateProcess(process, 0);
    CloseHandle(process);
    return ended ? "" : "Unable to stop the TissDB server, process " + std::to_string(pid);
}

bool isTissdb(long long) {
    const auto result = true;
    return result;
}
#else
std::string launch(const Settings& settings, long long& pid) {
    const std::string binary = settings.binary.string();
    const std::string port = std::to_string(settings.port);
    const std::string data = serverDataDirectory().string();
    const int log = open(logFile().c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (log < 0) return "Unable to write " + logFile().string();
    const int nothing = open("/dev/null", O_RDONLY);
    int channel[2] = {-1, -1};
    if (nothing < 0 || pipe(channel) != 0) {
        close(log);
        if (nothing >= 0) close(nothing);
        return "Unable to start " + binary;
    }
    // The server is a grandchild, in a session of its own: it goes on once glia and its terminal
    // have gone, and glia has no child of its own to wait for.
    const pid_t child = fork();
    if (child == 0) {
        close(channel[0]);
        setsid();
        const pid_t server = fork();
        if (server == 0) {
            close(channel[1]);
            dup2(nothing, 0);
            dup2(log, 1);
            dup2(log, 2);
            if (chdir(data.c_str()) != 0) _exit(126);
            execl(binary.c_str(), binary.c_str(), "--port", port.c_str(), "--data-dir", data.c_str(), static_cast<char*>(nullptr));
            _exit(127);
        }
        const long long number = server;
        const ssize_t written = write(channel[1], &number, sizeof(number));
        _exit(server > 0 && written == static_cast<ssize_t>(sizeof(number)) ? 0 : 1);
    }
    close(channel[1]);
    close(log);
    close(nothing);
    long long number = 0;
    const ssize_t got = child > 0 ? read(channel[0], &number, sizeof(number)) : 0;
    close(channel[0]);
    int status = 0;
    if (child > 0) waitpid(child, &status, 0);
    if (child < 0 || got != static_cast<ssize_t>(sizeof(number)) || number <= 0) return "Unable to start " + binary;
    pid = number;
    return "";
}

std::string signalStop(long long pid) {
    // SIGINT lets it shut down as it does at Ctrl+C.
    if (kill(static_cast<pid_t>(pid), SIGINT) != 0 && errno != ESRCH) return "Unable to stop the TissDB server, process " + std::to_string(pid);
    return "";
}

// A process id that was written down can be another program's since.
bool isTissdb(long long pid) {
    std::ifstream command("/proc/" + std::to_string(pid) + "/cmdline", std::ios::binary);
    if (!command) return kill(static_cast<pid_t>(pid), 0) == 0;  // no /proc, as on macOS
    std::string text((std::istreambuf_iterator<char>(command)), std::istreambuf_iterator<char>());
    return text.find("tissdb") != std::string::npos;
}
#endif

}

fs::path home() {
    const auto result = fs::path(gliaHome()) / "tissdb";
    return result;
}
fs::path settingsFile() {
    const auto result = home() / "tissdb.conf";
    return result;
}
fs::path backupDirectory() {
    const auto result = home() / "backups";
    return result;
}
fs::path serverDataDirectory() {
    const auto result = home() / "data";
    return result;
}
fs::path logFile() {
    const auto result = home() / "tissdb.log";
    return result;
}
fs::path pidFile() {
    const auto result = home() / "tissdb.pid";
    return result;
}

bool validPort(int port) {
    const bool valid = port >= 1024 && port <= 65535;
    return valid;
}

std::string loadSettings(Settings& settings) {
    settings = Settings();
    std::error_code error;
    if (!fs::exists(settingsFile(), error)) return "";
    std::string content;
    std::string problem = readUserFile(settingsFile(), content, kLargestSettings);
    if (!problem.empty()) return problem;
    std::istringstream in(content);
    int number = 0;
    for (std::string line; std::getline(in, line);) {
        ++number;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) return settingsFile().string() + ":" + std::to_string(number) + " isn't key=value";
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));
        if (key == "state") settings.on = value == "on";
        else if (key == "installed") settings.installed = value == "yes";
        else if (key == "port") {
            settings.port = std::atoi(value.c_str());
            if (!validPort(settings.port) || std::to_string(settings.port) != value) {
                const auto result = settingsFile().string() + ":" + std::to_string(number) + ": the port has to be a number from 1024 to 65535";
                return result;
            }
        } else if (key == "source") settings.source = value;
        else if (key == "source_path") settings.sourcePath = fs::u8path(value);
        else if (key == "binary") settings.binary = fs::u8path(value);
        else if (key == "repository") settings.repository = fs::u8path(value);
        else if (key == "installed_at") settings.installedAt = value;
        else if (key == "last_backup") settings.lastBackup = value;
    }
    return "";
}

std::string saveSettings(const Settings& settings) {
    std::ostringstream out;
    out << "# The TissDB plugin of glia. File > Plugins changes it.\n";
    out << "state=" << (settings.on ? "on" : "off") << "\n";
    out << "installed=" << (settings.installed ? "yes" : "no") << "\n";
    out << "port=" << settings.port << "\n";
    out << "source=" << settings.source << "\n";
    out << "source_path=" << settings.sourcePath.u8string() << "\n";
    out << "binary=" << settings.binary.u8string() << "\n";
    out << "repository=" << settings.repository.u8string() << "\n";
    out << "installed_at=" << settings.installedAt << "\n";
    out << "last_backup=" << settings.lastBackup << "\n";
    std::error_code error;
    fs::create_directories(home(), error);
    if (error) return "Unable to make " + home().string() + ": " + error.message();
    return writePrivately(settingsFile(), out.str());
}

std::vector<fs::path> backups() {
    std::vector<fs::path> list;
    std::error_code error;
    for (fs::directory_iterator it(backupDirectory(), error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() == ".sql" && it->is_regular_file()) list.push_back(it->path());
    }
    // The newest first, by when they were written: live.sql is rewritten at each change.
    std::sort(list.begin(), list.end(), [](const fs::path& a, const fs::path& b) {
        std::error_code ignored;
        const auto first = fs::last_write_time(a, ignored);
        const auto second = fs::last_write_time(b, ignored);
        const bool newer = first != second ? first > second : a.filename() > b.filename();
        return newer;
    });
    return list;
}

fs::path newBackupFile() {
    std::string stamp = utcNow();
    stamp.erase(std::remove(stamp.begin(), stamp.end(), ':'), stamp.end());
    fs::path file = backupDirectory() / ("glia-" + stamp + ".sql");
    for (int i = 2; fs::exists(file); ++i) file = backupDirectory() / ("glia-" + stamp + "-" + std::to_string(i) + ".sql");
    return file;
}

std::string startServer(const Settings& settings, bool& started) {
    started = false;
    if (!validPort(settings.port)) return "The port has to be a number from 1024 to 65535";
    if (answers(settings.port)) return "";
    std::error_code error;
    if (settings.binary.empty() || !fs::is_regular_file(settings.binary, error)) {
        const auto result = "The TissDB server isn't there: " + settings.binary.string() + ". Install the plugin again";
        return result;
    }
    fs::create_directories(serverDataDirectory(), error);
    if (error) return "Unable to make " + serverDataDirectory().string() + ": " + error.message();
    long long pid = 0;
    std::string problem = launch(settings, pid);
    if (!problem.empty()) return problem;
    problem = writePrivately(pidFile(), std::to_string(pid) + "\n");
    if (!problem.empty()) return problem;
    if (!waitFor(settings.port, true, kStartWaitMs)) {
            const auto result = "The TissDB server didn't answer on port " + std::to_string(settings.port) +
               ". The port may be in use. What it printed, in " + logFile().string() + ":" + lastLines(logFile());
            return result;
    }
    started = true;
    return "";
}

std::string ensureServing(const Settings& settings, std::string& notice) {
    notice.clear();
    bool started = false;
    std::string problem = startServer(settings, started);
    if (!problem.empty()) return problem;
    const Client client(settings.port);
    Counts counts;
    problem = countFiles(client, counts);
    // A database that isn't there yet can't be listed either.
    std::vector<std::string> names;
    if (!problem.empty() && client.databases(names).empty() && std::find(names.begin(), names.end(), kDatabase) == names.end()) {
        problem.clear();
        counts = Counts();
    }
    if (!problem.empty()) return problem;
    // Only a server that was just started has lost what it held. One that ran can be empty.
    if (counts.files > 0 || !started) {
        if (started) notice = "The TissDB server was started on port " + std::to_string(settings.port) + ".";
        return "";
    }
    const auto list = backups();
    if (list.empty()) return "The TissDB database has no files, and there is no backup to restore them from. Turn the plugin off and on again";
    problem = restoreSqlBackup(client, list.front(), counts);
    if (!problem.empty()) return problem;
    notice = std::string(started ? "The TissDB server was started on port " + std::to_string(settings.port) + ", and" : "The TissDB database was empty, and") +
             " its " + std::to_string(counts.files) + (counts.files == 1 ? " file was" : " files were") + " restored from " + list.front().string() + ".";
    return "";
}

std::string stopServer(const Settings& settings) {
    std::string content;
    std::error_code error;
    if (!fs::exists(pidFile(), error)) return "";
    std::string problem = readUserFile(pidFile(), content, 64);
    if (!problem.empty()) return problem;
    const long long pid = std::atoll(trim(content).c_str());
    if (pid > 0 && isTissdb(pid)) {
        problem = signalStop(pid);
        if (!problem.empty()) return problem;
        if (!waitFor(settings.port, false, kStopWaitMs)) return "The TissDB server on port " + std::to_string(settings.port) + " didn't stop";
    }
    fs::remove(pidFile(), error);
    return "";
}

}
