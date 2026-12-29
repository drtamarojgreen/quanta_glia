#include "tissdb_plugin.h"
#include "config_cmd.h"
#include "audit_cmd.h"
#include <chrono>
#include "trigger/trigger.h"
#include "annotate_cmd.h"
#include "status_cmd.h"
#include <iostream>
#include <vector>
#include <string>
#include "command.h"
#include "command_loader.h"
#include "lifecycle.h"
#include "version.h"
#include "help.h"
#include "about.h"
#include "init.h"
#include "capabilities.h"
#include "harvest_cmd.h"
#include "prune_cmd.h"
#include "report_cmd.h"
#include "glia_workflow_cmds.h"
#include "glia_plan_cmd.h"
#include "glia_update_cmd.h"
#include "sips_cmd.h"
#include "sip_cmd.h"
#include "../config/config.h"
#include "../core/state.h"
#include "../cli/cli.h"
#include "../util/fs_utils.h"
#include "../util/translator.h"

namespace {
// Only a failure is an error. A partial success has done what it says.
void report(const glia::core::CommandResult& result) {
    using glia::core::ExitCode;
    if (result.code != ExitCode::Success && result.code != ExitCode::PartialSuccess) {
        glia::app::Lifecycle::postRun(result);
        return;
    }
    if (!result.userMessage.empty()) std::cout << result.userMessage << "\n";
    for (const auto& hint : result.hints) std::cout << "  * " << hint << "\n";
}

int runSorrel(int argc, char** argv) {
    glia::app::Lifecycle::preRun();

    glia::config::Config appCfg;
    appCfg.load("config.yaml");
    const std::string rulesPath = glia::util::findRulesXml();
    auto globals = glia::app::CommandLoader::loadGlobals(rulesPath);
    glia::util::Translator::load(globals.uiStrings);
    glia::core::State::load(appCfg.statePath);

    glia::app::CommandRegistry registry;
    registry.registerCommand(std::make_unique<glia::app::AboutCommand>());
    registry.registerCommand(std::make_unique<glia::app::InitCommand>());
    registry.registerCommand(std::make_unique<glia::app::CapabilitiesCommand>());
    registry.registerCommand(std::make_unique<glia::app::HarvestCommand>());
    registry.registerCommand(std::make_unique<glia::app::PruneCommand>());
    registry.registerCommand(std::make_unique<glia::app::ReportCommand>());
    registry.registerCommand(std::make_unique<glia::app::StatusCommand>());
    registry.registerCommand(std::make_unique<glia::app::AnnotateCommand>());
    registry.registerCommand(std::make_unique<glia::app::AuditCommand>());
    registry.registerCommand(std::make_unique<glia::app::ConfigCommand>());
    registry.registerCommand(std::make_unique<glia::app::WorkflowCommand>());
    registry.registerCommand(std::make_unique<glia::app::TaskboxCommand>());
    registry.registerCommand(std::make_unique<glia::app::ReviewCommand>());
    registry.registerCommand(std::make_unique<glia::app::CleanCommand>());
    registry.registerCommand(std::make_unique<glia::app::PlanCommand>());
    registry.registerCommand(std::make_unique<glia::app::UpdateLocalCommand>());
    registry.registerCommand(std::make_unique<glia::app::SipsCommand>());
    registry.registerCommand(std::make_unique<glia::app::SipCommand>());

    // Their settings in rules.xml, as glia takes them, since both work on the same files.
    // A plugin can't change those of a command that sorrel has built in.
    for (const auto& meta : glia::app::CommandLoader::loadFromXml(rulesPath)) {
        if (!meta.plugin.empty() || meta.type != "internal") continue;
        if (auto* known = registry.getCommand(meta.name)) known->configure(meta);
    }
    for (const auto& name : registry.listCommands()) {
        registry.getCommand(name)->setRegistry(&registry);
    }

    glia::cli::ArgumentParser parser;
    parser.parse(argc, argv);

    std::vector<std::string> pos = parser.getPositional();
    std::string cmdName = pos.empty() ? "status" : pos[0];

    const auto topic = glia::app::helpTopic(parser);
    // An option alone would open the dashboard and wait for input.
    if (!topic && pos.empty() && !parser.getOptions().empty()) {
        std::cerr << "Error: Unknown option: " << parser.getOptions().begin()->first << ". Run sorrel --help for the list.\n";
        return static_cast<int>(glia::core::ExitCode::UsageError);
    }

    auto startTime = std::chrono::steady_clock::now();
    auto* cmd = registry.getCommand(cmdName);
    glia::core::CommandResult result;
    if (topic) {
        result = glia::app::showHelp(registry, "sorrel", *topic);
    } else if (cmd) {
        cmd->setOptions(parser.getOptions());
        result = cmd->execute(pos);
        // Sips are timed and listed in whichever repository is being worked on, and only its ledgers change.
        if (cmdName == glia::app::SipsCommand::kName || cmdName == glia::app::SipCommand::kName) {
            report(result);
            return static_cast<int>(result.code);
        }
        glia::core::State::save(appCfg.statePath);
    } else {
        result = {glia::core::ExitCode::UsageError, "Unknown command: " + cmdName};
    }

    report(result);
    auto endTime = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();
    // As glia records: what ran, and not the dashboard itself or a name that is mistyped.
    if (cmd && !topic && cmdName != "status") glia::trigger::TriggerEngine::record({cmdName, static_cast<int>(result.code), duration});
    return static_cast<int>(result.code);
}
}  // namespace

int main(int argc, char** argv) {
    if (glia::app::asksForVersion(argc, argv)) {
        std::cout << "sorrel " << glia::app::kVersion << std::endl;
        return static_cast<int>(glia::core::ExitCode::Success);
    }
    int code = static_cast<int>(glia::core::ExitCode::InternalFailure);
    try {
        // glia's own files are where glia keeps them: in TissDB while its plugin is on.
        glia::app::tissdb_plugin::useDatabase();
        code = runSorrel(argc, argv);
        for (const auto& notice : glia::app::tissdb_plugin::takeNotices()) std::cerr << "TissDB plugin: " << notice << std::endl;
    } catch (const std::exception& error) {
        std::cerr << "Fatal error: " << error.what() << "\n";
    }
    return code;
}
