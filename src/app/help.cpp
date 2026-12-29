#include "help.h"
#include "status_cmd.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <vector>

namespace glia::app {

namespace {
// Arguments of the commands that take any.
const std::map<std::string, std::vector<std::string>>& arguments() {
    static const std::map<std::string, std::vector<std::string>> list = {
        {"audit", {"[\"query\"]"}},
        {"commit-changes", {"[\"message\"]"}},
        {"config", {"[SETTING]"}},
        {"discover", {"sdd|facts"}},
        {"genome", {"QUERY"}},
        {"harvest", {"URL [URL ...]"}},
        {"prune", {"[--dry-run]"}},
        {"qtl", {"[--filename FILE]"}},
        {"quick-commit", {"[\"message\"]"}},
        {"remove-binaries", {"[path] [--dry-run] [--yes|-y]"}},
        {"review", {"[file|wildcard]", "store \"term1\" \"term2\"", "add \"term3\""}},
        {"sip", {"", "start NAME_sip OBJECTIVE [--limit 10m]", "test [--limit 30s] -- COMMAND [ARGUMENTS]",
                 "done --artifacts FILES", "stop REASON"}},
        {"sips", {"[FILE|DIRECTORY] [--porcelain]"}},
        {"taskbox", {"[list]", "store \"*1\" \"path\"", "compare [*1 *2]", "search \"keyword\" [*1 *2]",
                     "context \"keyword\" [*1 *2]"}},
        {"update-local", {"[SOURCE LOCAL] [--dry-run] [--yes|-y] [--remove-many] [--message TEXT]"}},
        {"workflow", {"[ACTION ...]", "--repo URL [--commit SHA] [--template NAME] [ACTION ...]"}},
    };
    return list;
}
}

std::optional<std::string> helpTopic(const glia::cli::ArgumentParser& parser) {
    const auto positional = parser.getPositional();
    const auto options = parser.getOptions();
    for (const char* flag : {"--help", "-h"}) {
        const auto option = options.find(flag);
        if (option == options.end()) continue;
        // In "--help prune" the parser takes the name as the flag's value.
        return positional.empty() ? option->second : positional[0] == "help" ? std::string() : positional[0];
    }
    if (positional.empty() || positional[0] != "help") return std::nullopt;
    return positional.size() > 1 ? positional[1] : std::string();
}

glia::core::CommandResult showHelp(CommandRegistry& registry, const std::string& program, const std::string& topic) {
    using glia::core::ExitCode;
    if (topic.empty()) {
        std::cout << "Usage:\n"
                  << "  " << program << "                      Open the dashboard\n"
                  << "  " << program << " COMMAND [ARGUMENTS]  Run a command\n"
                  << "  " << program << " COMMAND --help       Show a command's arguments, without running it\n"
                  << "  " << program << " --help, -h, help     Show this message\n"
                  << "  " << program << " --version            Print the version\n\nCommands:\n";
        auto names = registry.listCommands();
        std::sort(names.begin(), names.end());
        for (const auto& name : names) {
            std::cout << "  " << name << "\t" << registry.getCommand(name)->description() << "\n";
        }
        std::cout << "\n";
        StatusCommand::printHelp(std::cout);
        return {ExitCode::Success, ""};
    }

    auto* command = registry.getCommand(topic);
    if (!command) return {ExitCode::UsageError, "Unknown command: " + topic + ". Run " + program + " --help for the list."};
    if (topic == "workflow") return command->execute({topic, "help"});
    if (topic == "remove-binaries") {
        command->setOptions({{"--help", ""}});
        return command->execute({topic});
    }
    std::cout << command->description() << "\n\nUsage:\n";
    const auto usage = arguments().find(topic);
    if (usage == arguments().end()) std::cout << "  " << program << " " << topic << "\n";
    else for (const auto& line : usage->second) std::cout << "  " << program << " " << topic << " " << line << "\n";
    if (topic == "status") {
        std::cout << "\n";
        StatusCommand::printHelp(std::cout);
    }
    return {ExitCode::Success, ""};
}

}
