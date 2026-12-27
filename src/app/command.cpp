#include "command.h"
#include <algorithm>
#include "../util/translator.h"
#include <algorithm>
#include <iostream>

namespace glia::app {
void CommandRegistry::registerCommand(std::unique_ptr<Command> cmd) {
    commands.push_back(std::move(cmd));
}
Command* CommandRegistry::getCommand(const std::string& name) {
    for (auto& cmd : commands) {
        if (cmd->name() == name && !isOff(*cmd)) return cmd.get();
    }
    return nullptr;
}
void CommandRegistry::turnOffPlugins(std::set<std::string> names) {
    m_off = std::move(names);
}
bool CommandRegistry::isOff(const Command& command) const {
    const std::string& plugin = command.metadata().plugin;
    return !plugin.empty() && m_off.count(plugin) > 0;
}
std::string CommandRegistry::pluginOffWith(const std::string& name) const {
    for (const auto& cmd : commands) {
        if (cmd->name() == name && isOff(*cmd)) return cmd->metadata().plugin;
    }
    return "";
}
std::vector<std::string> CommandRegistry::listCommands() const {
    std::vector<std::string> names;
    for (auto& cmd : commands) {
        // A plugin can reuse a name, and the first with it is the one that runs.
        const std::string name = cmd->name();
        if (!isOff(*cmd) && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    return names;
}

glia::core::CommandResult ExternalCommand::execute(const std::vector<std::string>& args) {
    using glia::util::Translator;
    std::string target = m_meta.target;
    if (target.empty()) return {glia::core::ExitCode::ConfigError, Translator::t("msg_error")};

    int res = std::system(target.c_str());
    if (res == 0) return {glia::core::ExitCode::Success, Translator::t("msg_done")};
    return {glia::core::ExitCode::InternalFailure, std::to_string(res)};
}
}
