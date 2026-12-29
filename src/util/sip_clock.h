#ifndef GLIA_UTIL_SIP_CLOCK_H
#define GLIA_UTIL_SIP_CLOCK_H

#include <filesystem>
#include <string>
#include <vector>

// The sip that is open, and when it was opened and completed. sorrel_checkins.md holds it while
// it is open, and sorrel_checkouts.md once it is closed. Both are only ever appended to:
//
//   - name_sip: The objective
//     - Started: 2026-12-28T13:00:00Z
//     - Limit: 600s
//     - Test: exit=0 ms=420 limit=30s command and arguments
//     - Closed: 2026-12-28T13:02:10Z
namespace glia::util::sips {

constexpr long long kSipLimit = 600;  // seconds
constexpr int kMostFailures = 3;      // then the sip was too big

struct OpenSip {
    std::string name;
    std::string objective;
    long long started = 0;  // seconds since 1970
    long long limit = kSipLimit;
    int tests = 0;
    int failures = 0;
    long long testMilliseconds = 0;  // of all of them
    int lastExit = -1;               // -1 before there is one
    std::string lastCommand;
};

long long secondsNow();
std::string timeText(long long seconds);  // in UTC, as 2026-12-28T13:00:00Z
bool readTime(const std::string& text, long long& seconds);
std::string durationText(long long seconds);  // as 45s, 2m 10s or 1h 05m

// False if no sip is open.
bool readOpen(const std::string& checkins, OpenSip& sip);
// Returns what went wrong, or "".
std::string append(const std::filesystem::path& file, const std::vector<std::string>& lines);

}

#endif
