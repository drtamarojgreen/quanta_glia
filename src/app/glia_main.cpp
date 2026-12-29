#include "command.h"
#include "command_loader.h"
#include "command_factory.h"
#include "plugins.h"
#include "tissdb_plugin.h"
#include "glia_tissdb_cmd.h"
#include "version.h"
#include "../util/benchmark_utils.h"
#include "glia_git_cmds.h"
#include "glia_workspace_cmds.h"
#include "glia_waste_cmds.h"
#include "glia_discovery_cmds.h"
#include "glia_score_cmds.h"
#include "glia_prune_cmd.h"
#include "glia_remove_binaries_cmd.h"
#include "glia_init_cmd.h"
#include "harvest_cmd.h"
#include "report_cmd.h"
#include "status_cmd.h"
#include "audit_cmd.h"
#include "prune_cmd.h"
#include "config_cmd.h"
#include "annotate_cmd.h"
#include "about.h"
#include "init.h"
#include "capabilities.h"
#include "genome_cmd.h"
#include "glia_qtl_cmd.h"
#include "glia_workflow_cmds.h"
#include "glia_plan_cmd.h"
#include "glia_update_cmd.h"
#include "../util/fs_utils.h"
#include <filesystem>
#include "../cli/cli.h"
#include "../util/translator.h"
#include "../core/state.h"
#include "../config/config.h"
#include "../trigger/trigger.h"
#include "lifecycle.h"
#include "help.h"
#include <chrono>
#include <iostream>
#include <vector>
#include <string>

using namespace glia::app;
using glia::util::Translator;
using glia::core::State;
using glia::config::Config;

// Maps a target in rules.xml to its class.
template <typename T>
void registerCommand(const std::string& target) {
    CommandFactory::registerCreator(target, [] {
        std::unique_ptr<Command> command = std::make_unique<T>();
        return command;
    });
}

void registerAllCreators() {
    registerCommand<CheckoutLatestCommand>("CheckoutLatestCommand");
    registerCommand<CommitChangesCommand>("CommitChangesCommand");
    registerCommand<UpdateRepoCommand>("UpdateRepoCommand");
    registerCommand<QuickCommitCommand>("QuickCommitCommand");
    registerCommand<GliaAddCommand>("GliaAddCommand");
    registerCommand<GliaAddAllCommand>("GliaAddAllCommand");
    registerCommand<WorkspaceStatusCommand>("WorkspaceStatusCommand");
    registerCommand<WorkspaceSyncCommand>("WorkspaceSyncCommand");
    registerCommand<WorkspaceMeshCommand>("WorkspaceMeshCommand");
    registerCommand<WasteScanCommand>("WasteScanCommand");
    registerCommand<VerifyStructureCommand>("VerifyStructureCommand");
    registerCommand<AuditRepetitionCommand>("AuditRepetitionCommand");
    registerCommand<AuditCommitsCommand>("AuditCommitsCommand");
    registerCommand<HarvestCommand>("HarvestCommand");
    registerCommand<ReportCommand>("ReportCommand");
    registerCommand<StatusCommand>("StatusCommand");
    registerCommand<AuditCommand>("AuditCommand");
    registerCommand<PruneCommand>("PruneCommand");
    registerCommand<PruneCurrentCommand>("PruneCurrentCommand");
    registerCommand<RemoveBinariesCommand>("RemoveBinariesCommand");
    registerCommand<GliaInitCommand>("GliaInitCommand");
    registerCommand<ConfigCommand>("ConfigCommand");
    registerCommand<AnnotateCommand>("AnnotateCommand");
    registerCommand<AboutCommand>("AboutCommand");
    registerCommand<InitCommand>("InitCommand");
    registerCommand<CapabilitiesCommand>("CapabilitiesCommand");
    registerCommand<GenomeCommand>("GenomeCommand");
    registerCommand<DiscoverCommand>("DiscoverCommand");
    registerCommand<GateCheckCommand>("GateCheckCommand");
    registerCommand<RestrictionsCommand>("RestrictionsCommand");
    registerCommand<ScoreCommand>("ScoreCommand");
    registerCommand<QtlCommand>("QtlCommand");
    registerCommand<WorkflowCommand>("WorkflowCommand");
    registerCommand<TaskboxCommand>("TaskboxCommand");
    registerCommand<ReviewCommand>("ReviewCommand");
    registerCommand<CleanCommand>("CleanCommand");
    registerCommand<PlanCommand>("PlanCommand");
    registerCommand<UpdateLocalCommand>("UpdateLocalCommand");
    registerCommand<TissdbCommand>("TissdbCommand");
}

int main(int argc, char** argv) {
    // Before anything is read, so that it answers without rules and writes nothing.
    if (asksForVersion(argc, argv)) {
        std::cout << "glia " << kVersion << std::endl;
        return static_cast<int>(glia::core::ExitCode::Success);
    }
    try {
        using glia::util::BenchmarkTimer;
        BenchmarkTimer::start("boot");
        registerAllCreators();

        Config appCfg;
        appCfg.load("config.yaml");

        const std::string rulesPath = glia::util::findRulesXml();

        CommandRegistry registry;
        auto metaList = CommandLoader::loadFromXml(rulesPath);
        auto globals = CommandLoader::loadGlobals(rulesPath);
        Translator::load(globals.uiStrings);
        State::load(appCfg.statePath);
        BenchmarkTimer::stop("boot");

        for (const auto& meta : metaList) {
            auto cmd = CommandFactory::create(meta);
            if (cmd) {
                cmd->configure(meta);
                registry.registerCommand(std::move(cmd));
            }
        }

        // Workflow tooling works from any directory, even without rules.xml.
        if (!registry.getCommand("workflow")) registry.registerCommand(std::make_unique<WorkflowCommand>());
        if (!registry.getCommand("taskbox")) registry.registerCommand(std::make_unique<TaskboxCommand>());
        if (!registry.getCommand("review")) registry.registerCommand(std::make_unique<ReviewCommand>());
        if (!registry.getCommand("clean")) registry.registerCommand(std::make_unique<CleanCommand>());
        if (!registry.getCommand("plan")) registry.registerCommand(std::make_unique<PlanCommand>());

        for (const auto& name : registry.listCommands()) {
            registry.getCommand(name)->setRegistry(&registry);
        }
        // Only now, so that a plugin which is turned on later has the registry too.
        registry.turnOffPlugins(plugins::turnedOff());
        // With the TissDB plugin on, the data directory is read from its database.
        tissdb_plugin::useDatabase();

        glia::cli::ArgumentParser parser;
        parser.parse(argc, argv);
        std::vector<std::string> pos = parser.getPositional();
        std::string cmdName = pos.empty() ? "status" : pos[0];

        const auto topic = helpTopic(parser);
        // An option alone would open the dashboard and wait for input.
        if (!topic && pos.empty() && !parser.getOptions().empty()) {
            std::cerr << "Error: Unknown option: " << parser.getOptions().begin()->first << ". Run glia --help for the list.\n";
            return static_cast<int>(glia::core::ExitCode::UsageError);
        }
        auto* cmd = registry.getCommand(cmdName);
        glia::core::CommandResult result;
        if (topic) {
            if (topic->empty()) std::cout << Translator::t("help_header") << "\n\n";
            result = showHelp(registry, "glia", *topic);
        } else if (cmd) {
            State::set("last_cmd", cmdName);
            cmd->setOptions(parser.getOptions());
            const auto cmdStart = std::chrono::steady_clock::now();
            result = cmd->execute(pos);
            const auto cmdMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - cmdStart).count();
            if (cmdName != "status") {
                glia::trigger::TriggerEngine::record({cmdName, static_cast<int>(result.code), cmdMs});
            }
            State::save(appCfg.statePath);
        } else {
            std::cerr << Translator::t("msg_error") << ": " << cmdName << "\n";
            const std::string plugin = registry.pluginOffWith(cmdName);
            if (!plugin.empty()) std::cerr << "The plugin " << plugin << " is turned off. Turn it on in File > Plugins.\n";
            std::error_code ec;
            if (!std::filesystem::exists(rulesPath, ec)) {
                std::cerr << "No rules found at " << rulesPath << ". Build glia to install them.\n";
            } else if (metaList.empty()) {
                std::cerr << "Rules file at " << rulesPath
                          << " is invalid or from an incompatible version. Rebuild or reinstall glia to update it.\n";
            }
            result = {glia::core::ExitCode::UsageError, ""};
        }

        if (!result.userMessage.empty()) {
            bool isSuccess = (result.code == glia::core::ExitCode::Success || result.code == glia::core::ExitCode::PartialSuccess);
            std::cout << (isSuccess ? Translator::t("msg_success") : Translator::t("msg_error"))
                      << ": " << result.userMessage << std::endl;
        }
        for (const auto& hint : result.hints) std::cout << "  * " << hint << std::endl;
        for (const auto& notice : tissdb_plugin::takeNotices()) std::cerr << "TissDB plugin: " << notice << std::endl;

        return static_cast<int>(result.code);
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
        return static_cast<int>(glia::core::ExitCode::InternalFailure);
    }
}
