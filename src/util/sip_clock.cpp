#include "sip_clock.h"
#include "string_utils.h"
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>

namespace glia::util::sips {

namespace {
const std::string kStarted = "  - Started: ";
const std::string kClosed = "  - Closed: ";
const std::string kTest = "  - Test: ";
const std::string kLimit = "  - Limit: ";
}

long long secondsNow() {
    const auto since = std::chrono::system_clock::now().time_since_epoch();
    const long long seconds = std::chrono::duration_cast<std::chrono::seconds>(since).count();
    return seconds;
}

std::string timeText(long long seconds) {
    const std::time_t when = static_cast<std::time_t>(seconds);
    char text[32] = "";
    if (const std::tm* utc = std::gmtime(&when)) std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", utc);
    return text;
}

bool readTime(const std::string& text, long long& seconds) {
    std::tm parts{};
    if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2dZ", &parts.tm_year, &parts.tm_mon, &parts.tm_mday, &parts.tm_hour,
                    &parts.tm_min, &parts.tm_sec) != 6) return false;
    parts.tm_year -= 1900;
    parts.tm_mon -= 1;
#ifdef _WIN32
    seconds = static_cast<long long>(_mkgmtime(&parts));
#else
    seconds = static_cast<long long>(timegm(&parts));
#endif
    return seconds >= 0;
}

std::string durationText(long long seconds) {
    if (seconds < 0) seconds = 0;
    char text[48];
    if (seconds < 60) std::snprintf(text, sizeof text, "%llds", seconds);
    else if (seconds < 3600) std::snprintf(text, sizeof text, "%lldm %02llds", seconds / 60, seconds % 60);
    else std::snprintf(text, sizeof text, "%lldh %02lldm", seconds / 3600, seconds / 60 % 60);
    return text;
}

bool readOpen(const std::string& checkins, OpenSip& sip) {
    std::istringstream lines(checkins);
    std::string before;
    bool open = false;
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        long long when = 0;
        if (startsWith(line, kStarted) && readTime(line.substr(kStarted.size()), when) && startsWith(before, "- ")) {
            const size_t colon = before.find(':');
            sip = OpenSip();
            sip.name = trim(before.substr(2, colon == std::string::npos ? colon : colon - 2));
            if (colon != std::string::npos) sip.objective = trim(before.substr(colon + 1));
            sip.started = when;
            open = true;
        } else if (open && startsWith(line, kLimit)) {
            long long limit = 0;
            if (std::sscanf(line.c_str() + kLimit.size(), "%lld", &limit) == 1 && limit > 0) sip.limit = limit;
        } else if (open && startsWith(line, kTest)) {
            std::istringstream words(line.substr(kTest.size()));
            std::string exited, took, limit;
            words >> exited >> took >> limit;
            int code = -1;
            long long milliseconds = 0;
            if (std::sscanf(exited.c_str(), "exit=%d", &code) == 1 && std::sscanf(took.c_str(), "ms=%lld", &milliseconds) == 1) {
                ++sip.tests;
                if (code != 0) ++sip.failures;
                sip.lastExit = code;
                sip.testMilliseconds += milliseconds;
                std::getline(words, sip.lastCommand);
                sip.lastCommand = trim(sip.lastCommand);
            }
        } else if (startsWith(line, kClosed)) {
            open = false;
        }
        before = line;
    }
    return open;
}

std::string append(const std::filesystem::path& file, const std::vector<std::string>& lines) {
    std::ifstream in(file, std::ios::binary);
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string newline = content.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    std::string added;
    if (!content.empty() && content.back() != '\n') added = newline;
    for (const auto& line : lines) added += line + newline;
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out << added;
    out.close();
    if (out) return "";
    return "Unable to write " + file.string();
}

}
