#include "sip_cmd.h"
#include "../util/fs_utils.h"
#include "../util/sip_clock.h"
#include "../util/sip_ledger.h"
#include "../util/string_utils.h"
#include "../util/timed_run.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>

namespace glia::app {

namespace sips = glia::util::sips;
using glia::core::CommandResult;
using glia::core::ExitCode;
using glia::util::printable;
using glia::util::trim;

namespace {
constexpr long long kTestLimit = 30;       // seconds
constexpr long long kLongest = 3600;      // more than this is more than a sip

CommandResult failed(const std::string& why) {
    CommandResult result{ExitCode::UsageError, why, "", {}};
    return result;
}

CommandResult succeeded(const std::string& what) {
    CommandResult result{ExitCode::Success, what, "", {}};
    return result;
}

void printStatus(bool open, const sips::OpenSip& sip, long long now) {
    std::cout << "SIP RULES\n"
              << "  1. One capability, and the least code for it\n"
              << "  2. One small test of that capability, with a time limit\n"
              << "  3. After " << sips::kMostFailures << " failures or the sip's time, stop and make the sip smaller\n"
              << "  4. Check it out with the time it took, then start the next\n\n";
    if (!open) {
        std::cout << "sip_open = 0\n";
        return;
    }
    std::cout << "Open: " << printable(sip.name) << ": " << printable(sip.objective) << "\n"
              << "sip_open = 1\n"
              << "sip_elapsed_seconds = " << now - sip.started << "\n"
              << "sip_remaining_seconds = " << std::max(0LL, sip.limit - (now - sip.started)) << "\n"
              << "sip_test_runs = " << sip.tests << "\n"
              << "sip_test_failures = " << sip.failures << "\n";
}

// 30, 30s or 2m, in seconds.
bool readLimit(const std::string& text, long long& seconds) {
    std::string digits = text;
    long long unit = 1;
    if (!digits.empty() && (digits.back() == 's' || digits.back() == 'm')) {
        if (digits.back() == 'm') unit = 60;
        digits.pop_back();
    }
    if (digits.empty() || digits.size() > 4 || digits.find_first_not_of("0123456789") != std::string::npos) return false;
    seconds = std::stoll(digits) * unit;
    return seconds > 0 && seconds <= kLongest;
}

bool validName(const std::string& name) {
    const std::string allowed = "abcdefghijklmnopqrstuvwxyz0123456789_";
    const std::string ending = "_sip";
    if (name.size() <= ending.size() || name.find_first_not_of(allowed) != std::string::npos) return false;
    return name.compare(name.size() - ending.size(), ending.size(), ending) == 0;
}

std::string joined(const std::vector<std::string>& words, size_t from) {
    std::string text;
    for (size_t i = from; i < words.size(); ++i) text += (text.empty() ? "" : " ") + words[i];
    return printable(text);
}
}

const char* const SipCommand::kName = "sip";

std::string SipCommand::name() const {
    const std::string name = kName;
    return name;
}

std::string SipCommand::description() const {
    const std::string text = "Work in small timed increments, each with a targeted check";
    return text;
}

CommandResult SipCommand::execute(const std::vector<std::string>& args) {
    const auto checkouts = sips::find(glia::util::findRepoRoot());
    if (checkouts.empty()) return failed("There is no sorrel_checkouts.md in this repository");
    const auto checkins = checkouts.parent_path() / "sorrel_checkins.md";
    std::ifstream in(checkins, std::ios::binary);
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();

    sips::OpenSip sip;
    const bool open = sips::readOpen(content, sip);
    const long long now = sips::secondsNow();
    const std::string action = args.size() > 1 ? args[1] : "";
    const std::string invoked = "sip " + action;  // as it is typed

    if (action == "start") {
        if (open) return failed(sip.name + " is still open. One sip at a time: close it first");
        const std::string objective = trim(joined(args, 3));
        if (args.size() < 4 || objective.empty() || !validName(args[2]))
            return failed("Usage: sip start NAME_sip OBJECTIVE. The name is lower case, digits and _");
        long long limit = sips::kSipLimit;
        const auto given = m_options.find("--limit");
        if (given != m_options.end() && !readLimit(given->second, limit)) return failed("A limit is such as 90s or 5m, and at most 60m");
        const std::string problem = sips::append(checkins, {"", "- " + args[2] + ": " + objective,
                                                            "  - Started: " + sips::timeText(now),
                                                            "  - Limit: " + std::to_string(limit) + "s"});
        if (!problem.empty()) return failed(problem);
        return succeeded("Started " + args[2] + " at " + sips::timeText(now));
    }
    if (invoked == "sip test") {
        if (!open) return failed("No sip is open. Start one first");
        const std::string split = ". Close it with: sip stop REASON, then start a smaller sip";
        const long long left = sip.limit - (now - sip.started);
        if (left <= 0) return failed(sip.name + " is out of its " + sips::durationText(sip.limit) + split);
        if (sip.failures >= sips::kMostFailures) return failed(sip.name + " has failed " + std::to_string(sip.failures) + " tests" + split);
        long long limit = kTestLimit;
        const auto given = m_options.find("--limit");
        if (args.size() < 3 || (given != m_options.end() && !readLimit(given->second, limit)))
            return failed("Usage: sip test [--limit 30s] -- COMMAND [ARGUMENTS]. A limit is at most 60m");
        limit = std::min(limit, left);  // a test can't outlast its sip
        std::cout.flush();
        const auto run = glia::util::runTimed(std::vector<std::string>(args.begin() + 2, args.end()), limit);
        if (!run.problem.empty()) return failed(run.problem);
        const std::string line = "  - Test: exit=" + std::to_string(run.exitCode) + " ms=" + std::to_string(run.milliseconds) +
                                 " limit=" + std::to_string(limit) + "s " + joined(args, 2);
        const std::string problem = sips::append(checkins, {line});
        if (!problem.empty()) return failed(problem);
        const std::string took = std::to_string(run.milliseconds) + "ms";
        if (run.timedOut) return failed("Stopped at the limit of " + sips::durationText(limit) + ". Make the test smaller");
        if (run.exitCode != 0) return failed("The test failed with " + std::to_string(run.exitCode) + " after " + took);
        return succeeded("The test passed in " + took);
    }
    if (action == "done") {
        if (!open) return failed("No sip is open");
        if (sip.lastExit != 0) return failed("The last test of " + sip.name + " hasn't passed. Run one with: sip test -- COMMAND");
        const auto given = m_options.find("--artifacts");
        if (given == m_options.end() || trim(given->second).empty()) return failed("Usage: sip done --artifacts FILES");
        const long long took = now - sip.started;
        std::string problem = sips::append(checkouts, {"", "- Artifacts: " + printable(given->second),
                                                       "- Started: " + sips::timeText(sip.started),
                                                       "- Completed: " + sips::timeText(now),
                                                       "- Duration: " + sips::durationText(took),
                                                       "- Measurement: sip_duration_seconds = " + std::to_string(took) +
                                                           ", test_exit_code = 0, test_runs = " + std::to_string(sip.tests) +
                                                           ", test_failures = " + std::to_string(sip.failures) +
                                                           ", test_total_ms = " + std::to_string(sip.testMilliseconds),
                                                       "- Notes: Targeted test: " + sip.lastCommand,
                                                       "- Observation: " + sip.name + " = 1"});
        if (problem.empty()) problem = sips::append(checkins, {"  - Closed: " + sips::timeText(now)});
        if (!problem.empty()) return failed(problem);
        return succeeded("Completed " + sip.name + " in " + sips::durationText(took));
    }
    if (action == "stop") {
        if (!open) return failed("No sip is open");
        const std::string reason = trim(joined(args, 2));
        if (reason.empty()) return failed("Usage: sip stop REASON");
        const long long took = now - sip.started;
        std::string problem = sips::append(checkouts, {"", "- Artifacts: none, the sip was stopped",
                                                       "- Started: " + sips::timeText(sip.started),
                                                       "- Stopped: " + sips::timeText(now),
                                                       "- Duration: " + sips::durationText(took),
                                                       "- Measurement: sip_duration_seconds = " + std::to_string(took) +
                                                           ", test_runs = " + std::to_string(sip.tests) +
                                                           ", test_failures = " + std::to_string(sip.failures),
                                                       "- Notes: " + reason,
                                                       "- Observation: " + sip.name + " = 0"});
        if (problem.empty()) problem = sips::append(checkins, {"  - Closed: " + sips::timeText(now)});
        if (!problem.empty()) return failed(problem);
        return succeeded("Stopped " + sip.name + " after " + sips::durationText(took));
    }
    if (action.empty()) {
        printStatus(open, sip, now);
        return succeeded("");
    }
    return failed("Usage: sip start NAME_sip OBJECTIVE [--limit 10m] | test [--limit 30s] -- COMMAND | done --artifacts FILES | stop REASON");
}

}
