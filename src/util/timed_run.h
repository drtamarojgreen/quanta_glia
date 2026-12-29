#ifndef GLIA_UTIL_TIMED_RUN_H
#define GLIA_UTIL_TIMED_RUN_H

#include <string>
#include <vector>

namespace glia::util {

struct TimedRun {
    int exitCode = -1;
    long long milliseconds = 0;
    bool timedOut = false;
    std::string problem;  // why it couldn't be started, or ""
};

// Runs a program without a shell and with nothing to read, showing what it prints. At the limit
// it is stopped along with what it started, as a test that ran away usually started something.
TimedRun runTimed(const std::vector<std::string>& command, long long limitSeconds);

}

#endif
