#include "sips_cmd.h"
#include "../util/fs_utils.h"
#include "../util/sip_clock.h"
#include "../util/sip_ledger.h"
#include "../util/string_utils.h"
#include "../util/user_files.h"
#include <filesystem>
#include <iostream>
#include <system_error>

namespace glia::app {

namespace {
constexpr size_t kLargestLedger = 8 * 1024 * 1024;
}

const char* const SipsCommand::kName = "sips";

std::string SipsCommand::name() const {
    const std::string name = kName;
    return name;
}

std::string SipsCommand::description() const {
    const std::string text = "List the completed sips in sorrel_checkouts.md";
    return text;
}

glia::core::CommandResult SipsCommand::execute(const std::vector<std::string>& args) {
    namespace fs = std::filesystem;
    using glia::core::ExitCode;
    using glia::util::printable;

    std::string given = args.size() > 1 ? args[1] : "";
    bool porcelain = false;
    for (const auto& [option, value] : m_options) {
        if (option != "--porcelain") return {ExitCode::UsageError, "Unknown option: " + option};
        porcelain = true;
        // The parser takes a file that follows the option as its value.
        if (given.empty()) given = value;
    }

    std::error_code error;
    fs::path file = given.empty() ? fs::path(glia::util::findRepoRoot()) : fs::path(glia::util::expandUser(given));
    if (fs::is_directory(file, error)) {
        const fs::path found = glia::util::sips::find(file);
        if (found.empty()) return {ExitCode::FilesystemError, "There is no sorrel_checkouts.md in " + printable(file.string())};
        file = found;
    }
    std::string content;
    const std::string problem = glia::util::readUserFile(file, content, kLargestLedger);
    if (!problem.empty()) return {ExitCode::FilesystemError, problem + ": " + printable(file.string())};

    const auto ledger = glia::util::sips::parse(content);
    const std::string path = printable(fs::absolute(file, error).lexically_normal().string());
    if (porcelain) {
        // A record for each line, with tabs between its values. printable() leaves none in them.
        std::cout << "file\t" << path << "\n";
        std::cout << "failed\t" << ledger.failed << "\n";
        for (const auto& sip : ledger.completed) {
            std::cout << "sip\t" << sip.line;
            for (const auto* value : {&sip.name, &sip.summary, &sip.artifacts, &sip.measurement, &sip.observation, &sip.notes,
                                      &sip.started, &sip.completed, &sip.duration}) {
                std::cout << "\t" << printable(*value);
            }
            std::cout << "\n";
        }
        return {ExitCode::Success, ""};
    }

    std::cout << "Completed sips in " << path << "\n\n";
    int number = 0;
    int timed = 0;
    long long seconds = 0;
    for (const auto& sip : ledger.completed) {
        std::cout << "  " << ++number << ". " << printable(sip.name) << "  (line " << sip.line << ")\n";
        long long began = 0;
        long long ended = 0;
        if (glia::util::sips::readTime(sip.started, began) && glia::util::sips::readTime(sip.completed, ended)) {
            std::cout << "       completed " << printable(sip.completed) << " in " << glia::util::sips::durationText(ended - began) << "\n";
            ++timed;
            seconds += ended - began;
        }
        if (!sip.observation.empty() && sip.observation != sip.name) std::cout << "       " << printable(sip.observation) << "\n";
    }
    std::cout << "\nsips_completed_count = " << ledger.completed.size() << "\n";
    std::cout << "sips_failed_count = " << ledger.failed << "\n";
    std::cout << "sips_timed_count = " << timed << "\n";
    std::cout << "sips_timed_seconds = " << seconds << "\n";
    return {ExitCode::Success, ""};
}

}
